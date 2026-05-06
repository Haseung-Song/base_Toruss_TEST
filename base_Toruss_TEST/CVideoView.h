#pragma once

#include <mutex>
#include <atomic>
#include <vector>
#include <condition_variable>
#include <chrono>
#include "MOTWrapper.h"
#include "CRtspDecoder.h"

#define WM_VIDEO_RENDER (WM_APP + 400)

class CbaseTorussTESTDlg;

class CVideoView
{
public:
    CVideoView();
    ~CVideoView();
public:
    enum class VIEW_SOURCE
    {
        COLOR,
        THERMAL,
    };
    void Initialize(CWnd* pOwner,
        CStatic* pSubColor,
        CStatic* pSubThermal);

    CRtspDecoder m_decoderColor;
    CRtspDecoder m_decoderThermal;

    bool OpenColorStream(const CString& url);
    bool OpenThermalStream(const CString& url);
    void CloseStreams();

    void SetTrackingResults(const std::vector<DetectResult>& detecting);

    void StartComposeThread();
    void StopComposeThread();
    void ComposeThreadProc();
    void MarkComposeDirty();

    void BuildPreparedFrames();
    void PaintPreparedFrames();
    void OnRenderMessage();

    mutable std::mutex m_mtxColor;
    cv::Mat m_rawColorFrame;

    std::mutex m_mtxThermal;
    cv::Mat m_rawThermalFrame;

    std::thread m_aiThread;
    std::mutex m_aiMtx;
    cv::Mat m_aiFrame;

    std::atomic<bool> m_colorOpening = false;
    std::atomic<bool> m_thermalOpening = false;

    std::chrono::steady_clock::time_point m_lastRenderTime;
    std::atomic<bool> m_renderPosted = false;

    std::mutex m_detectMtx;
    std::vector<DetectResult> m_detect;



    std::atomic<bool> m_aiRunning = false;

    void SetMainDlg(CbaseTorussTESTDlg* pMain);
    CbaseTorussTESTDlg* m_pMainDlg = nullptr;
    CWnd* m_pOwner = nullptr;
    CStatic* m_pColorPic = nullptr;
    CStatic* m_pThermalPic = nullptr;
    CStatic* m_pMiniMapPic = nullptr;

    VIEW_SOURCE m_subColorSource = VIEW_SOURCE::COLOR;
    VIEW_SOURCE m_subThermalSource = VIEW_SOURCE::THERMAL;

    std::thread m_composeThread;
    std::atomic<bool> m_composeRunning = false;

    std::mutex m_composeSrcMtx;
    std::condition_variable m_composeCv;
    bool m_composeDirty = false;

    std::mutex m_preparedMtx;
    cv::Mat m_preparedColorSubFrame;
    cv::Mat m_preparedThermalSubFrame;

    void RequestRender();
    void OnColorFrame(const cv::Mat& frame);
    void OnThermalFrame(const cv::Mat& frame);
    void PaintAll();
    void PaintSourceToControl(VIEW_SOURCE src, CStatic* pCtrl, bool bMain);

    void StartAIThread();
    void StopAIThread();
    void AIThreadProc();
};

