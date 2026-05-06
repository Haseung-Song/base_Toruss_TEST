#include "pch.h"
#include "CVideoView.h"
#include <cmath>
#include "CvPainter.h"
#include "base_Toruss_TESTDlg.h"

// cv:: 
static cv::Mat StretchToSize(const cv::Mat& src, int w, int h)
{
    if (src.empty() || w <= 0 || h <= 0)
        return cv::Mat();

    cv::Mat out;
    cv::resize(src, out, cv::Size(w, h), 0, 0, cv::INTER_LINEAR);
    return out;
}

CVideoView::CVideoView()
{

    StartComposeThread();

    m_decoderColor.SetFrameArrivedCallback([this]()
        {
            MarkComposeDirty();
        });

    m_decoderThermal.SetFrameArrivedCallback([this]()
        {
            MarkComposeDirty();
        });

    m_decoderColor.SetStreamStateCallback([this](bool connected, bool gaveUp)
        {
            if (!connected && gaveUp)
            {
                std::lock_guard<std::mutex> lock(m_mtxColor);
                m_rawColorFrame.release();
                MarkComposeDirty();
            }
        });

    m_decoderThermal.SetStreamStateCallback([this](bool connected, bool gaveUp)
        {
            if (!connected && gaveUp)
            {
                std::lock_guard<std::mutex> lock(m_mtxThermal);
                m_rawThermalFrame.release();
                MarkComposeDirty();
            }
        });
}

CVideoView::~CVideoView()
{
    StopComposeThread();
    StopAIThread();
    CloseStreams();
}

void CVideoView::Initialize(CWnd* pOwner,
    CStatic* pSubColor,
    CStatic* pSubThermal)
{
    m_pOwner = pOwner;
    m_pColorPic = pSubColor;
    m_pThermalPic = pSubThermal;
}

void CVideoView::StartAIThread()
{
    if (m_aiRunning)
        return;

    m_aiRunning = true;
    m_aiThread = std::thread(&CVideoView::AIThreadProc, this);
}

void CVideoView::StopAIThread()
{
    m_aiRunning = false;
    if (m_aiThread.joinable())
        m_aiThread.join();
}

void CVideoView::AIThreadProc()
{
    while (m_aiRunning)
    {
        if (m_pMainDlg == nullptr)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        cv::Mat frame;
        {
            std::lock_guard<std::mutex> lock(m_aiMtx);
            if (!m_aiFrame.empty())
            {
                frame = m_aiFrame.clone();
                m_aiFrame.release();
            }
        }

        if (frame.empty())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }

        std::vector<DetectResult> detect = m_pMainDlg->m_DeepAI.detect(frame);

        SetTrackingResults(detect);
    }
}

void CVideoView::CloseStreams()
{
    m_decoderColor.Close();
    m_decoderThermal.Close();

    {
        std::lock_guard<std::mutex> lock1(m_mtxColor);
        m_rawColorFrame.release();
    }

    {
        std::lock_guard<std::mutex> lock2(m_mtxThermal);
        m_rawThermalFrame.release();
    }

    MarkComposeDirty();

}

void CVideoView::MarkComposeDirty()
{
    {
        std::lock_guard<std::mutex> lock(m_composeSrcMtx);
        m_composeDirty = true;
    }
    m_composeCv.notify_one();
}

void CVideoView::SetMainDlg(CbaseTorussTESTDlg* pMain)
{
    m_pMainDlg = pMain;
}

void CVideoView::StartComposeThread()
{
    if (m_composeRunning)
        return;

    m_composeRunning = true;
    m_composeThread = std::thread(&CVideoView::ComposeThreadProc, this);
}

void CVideoView::StopComposeThread()
{
    m_composeRunning = false;
    m_composeCv.notify_all();

    if (m_composeThread.joinable())
        m_composeThread.join();
}

void CVideoView::ComposeThreadProc()
{
    while (m_composeRunning)
    {
        {
            std::unique_lock<std::mutex> lock(m_composeSrcMtx);
            m_composeCv.wait(lock, [this]() {
                return !m_composeRunning || m_composeDirty;
                });

            if (!m_composeRunning)
                break;

            m_composeDirty = false;
        }

        VideoFrame vfColor;
        if (m_decoderColor.GetLatestFrame(vfColor))
            OnColorFrame(vfColor.bgr);

        VideoFrame vfThermal;
        if (m_decoderThermal.GetLatestFrame(vfThermal))
            OnThermalFrame(vfThermal.bgr);

        BuildPreparedFrames();
        RequestRender();
    }
}


void CVideoView::OnColorFrame(const cv::Mat& frame)
{
    if (frame.empty())
        return;

    {
        std::lock_guard<std::mutex> lock(m_mtxColor);
        m_rawColorFrame = frame.clone();
    }

    {
        std::lock_guard<std::mutex> lock(m_aiMtx);
        m_aiFrame = frame.clone();
    }
}

void CVideoView::OnThermalFrame(const cv::Mat& frame)
{
    if (frame.empty())
        return;

    std::lock_guard<std::mutex> lock(m_mtxThermal);
    m_rawThermalFrame = frame.clone();
}

bool CVideoView::OpenColorStream(const CString& url)
{
    bool expected = false;
    if (!m_colorOpening.compare_exchange_strong(expected, true))
    {
        OutputDebugString(L"[CVideoView] OpenColorStream skip - already opening\r\n");
        return false;
    }

    CStringA urlA(url);

    CString dbg;
    dbg.Format(L"[CVideoView] OpenColorStream = %s\r\n", url.GetString());
    OutputDebugString(dbg);

    m_decoderColor.SetLowLatency(true);
    m_decoderColor.SetReconnectIntervalMs(2000);
    m_decoderColor.SetReconnectTimeoutMs(15000);

    bool ok = m_decoderColor.Open(std::string(urlA.GetString()));
    if (ok)
        StartAIThread();

    OutputDebugString(ok ? L"[CVideoView] OpenColorStream OK\r\n"
        : L"[CVideoView] OpenColorStream FAIL\r\n");

    m_colorOpening = false;
    return ok;
}

bool CVideoView::OpenThermalStream(const CString& url)
{
    CStringA urlA(url);

    CString dbg;
    dbg.Format(L"[CVideoView] OpenThermalStream = %s\r\n", url.GetString());
    OutputDebugString(dbg);

    m_decoderThermal.SetLowLatency(true);
    m_decoderThermal.SetReconnectIntervalMs(2000);
    m_decoderThermal.SetReconnectTimeoutMs(15000); // 15

    bool ok = m_decoderThermal.Open(std::string(urlA.GetString()));

    OutputDebugString(ok ? L"[CVideoView] OpenThermalStream OK\r\n"
        : L"[CVideoView] OpenThermalStream FAIL\r\n");

    return ok;
}

void CVideoView::BuildPreparedFrames()
{
    cv::Mat colorFrame;
    cv::Mat thermalFrame;

    {
        std::lock_guard<std::mutex> lock(m_mtxColor);
        if (!m_rawColorFrame.empty())
            colorFrame = m_rawColorFrame;
    }
    {
        std::lock_guard<std::mutex> lock(m_mtxThermal);
        if (!m_rawThermalFrame.empty())
            thermalFrame = m_rawThermalFrame;
    }

    CRect rcMain, rcColor, rcThermal;
    if (!m_pColorPic || !m_pThermalPic)
        return;

    m_pColorPic->GetClientRect(&rcColor);
    m_pThermalPic->GetClientRect(&rcThermal);

    auto getSourceFrame = [&](VIEW_SOURCE src) -> cv::Mat
        {
            switch (src)
            {
            case VIEW_SOURCE::COLOR:   return colorFrame;
            case VIEW_SOURCE::THERMAL: return thermalFrame;
            default:                   return cv::Mat();
            }
        };

    cv::Mat preparedColorSub;
    cv::Mat preparedThermalSub;

    cv::Mat srcColorSub = getSourceFrame(m_subColorSource);
    cv::Mat srcThermalSub = getSourceFrame(m_subThermalSource);

    if (!srcColorSub.empty())
        preparedColorSub = StretchToSize(srcColorSub, rcColor.Width(), rcColor.Height());

    if (!srcThermalSub.empty())
        preparedThermalSub = StretchToSize(srcThermalSub, rcThermal.Width(), rcThermal.Height());

    std::lock_guard<std::mutex> lock(m_preparedMtx);
    if (!preparedColorSub.empty())
        m_preparedColorSubFrame = preparedColorSub;
    if (!preparedThermalSub.empty())
        m_preparedThermalSubFrame = preparedThermalSub;

    std::vector<DetectResult> detect;
    {
        std::lock_guard<std::mutex> lock(m_detectMtx);
        detect = m_detect;
    }

    const double scaleX = static_cast<double>(preparedColorSub.cols) / static_cast<double>(colorFrame.cols);
    const double scaleY = static_cast<double>(preparedColorSub.rows) / static_cast<double>(colorFrame.rows);

    for (const auto& t : detect)
    {
        cv::Rect box;
        box.x = static_cast<int>(std::round(t.box.x * scaleX));
        box.y = static_cast<int>(std::round(t.box.y * scaleY));
        box.width = static_cast<int>(std::round(t.box.width * scaleX));
        box.height = static_cast<int>(std::round(t.box.height * scaleY));

        box &= cv::Rect(0, 0, preparedColorSub.cols, preparedColorSub.rows);
        if (box.width <= 0 || box.height <= 0)
            continue;

        const cv::Scalar color = cv::Scalar(0, 0, 255);

        CStringA labelA;
        labelA.Format("Conf:%.2f cls:%d", t.prob, t.cls);

        cv::putText(
            preparedColorSub,
            std::string(labelA),
            cv::Point(box.x, std::max(20, box.y - 5)),
            cv::FONT_HERSHEY_SIMPLEX,
            0.6,
            color,
            2);

        cv::rectangle(preparedColorSub, box, color);
    }
}

void CVideoView::RequestRender()
{
    if (!m_pOwner || !::IsWindow(m_pOwner->GetSafeHwnd()))
        return;

    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        now - m_lastRenderTime).count();

    if (elapsed < 33)
        return;

    m_lastRenderTime = now;

    bool expected = false;
    if (m_renderPosted.compare_exchange_strong(expected, true))
    {
        BOOL ok = ::PostMessage(m_pOwner->GetSafeHwnd(), WM_VIDEO_RENDER, 0, 0);
    }
}


void CVideoView::PaintPreparedFrames()
{
    cv::Mat colorSub;
    cv::Mat thermalSub;

    {
        std::lock_guard<std::mutex> lock(m_preparedMtx);
        colorSub = m_preparedColorSubFrame;
        thermalSub = m_preparedThermalSubFrame;
    }

    if (!colorSub.empty() && m_pColorPic)
        CCvPainter::DrawMatToControl(m_pColorPic, colorSub);

    if (!thermalSub.empty() && m_pThermalPic)
        CCvPainter::DrawMatToControl(m_pThermalPic, thermalSub);
}


void CVideoView::OnRenderMessage()
{
    m_renderPosted = false;
    PaintPreparedFrames();
}
void CVideoView::SetTrackingResults(const std::vector<DetectResult>& detecting)
{
    {
        std::lock_guard<std::mutex> lock(m_detectMtx);
        m_detect = detecting;
    }

    MarkComposeDirty();
}