#pragma once

#include "CVideoView.h"

#define WM_VIDEO_RENDER (WM_APP + 400)

// CbaseTorussTESTDlg 대화 상자
class CbaseTorussTESTDlg : public CDialogEx
{
public:
	CbaseTorussTESTDlg(CWnd* pParent = nullptr);

#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_BASE_TORUSS_TEST_DIALOG };
#endif

protected:
	virtual void DoDataExchange(CDataExchange* pDX);

	CVideoView m_VideoView;

protected:
	HICON m_hIcon;

	virtual BOOL OnInitDialog();
	afx_msg void OnSysCommand(UINT nID, LPARAM lParam);
	afx_msg void OnPaint();
	afx_msg HCURSOR OnQueryDragIcon();
	DECLARE_MESSAGE_MAP()

public:
	MOTWrapper m_DeepAI;

	static CbaseTorussTESTDlg* g_pFrameView;

	CStatic m_ColorCam;
	CStatic m_ThermalCam;

	afx_msg void OnBnClickedButtonConnect();
	afx_msg LRESULT OnVideoRender(WPARAM wParam, LPARAM lParam);

	std::atomic<bool> m_bRendering = false;

	afx_msg void OnBnClickedButtonDisconnect();
};