#pragma once
#include "ViewerChrome.h"

class CMainFrame : public CFrameWndEx
{
protected:
    CMainFrame() noexcept;
    DECLARE_DYNCREATE(CMainFrame)

public:
    virtual BOOL PreCreateWindow(CREATESTRUCT& cs);
    virtual ~CMainFrame();
    void SetStatusText(const CString& text);
    void SetDisplayText(const CString& text);
    void SetNavigationText(const CString& text);
    void SetPointerCoordinates(double latitude, double longitude);
    void SetDisplayScale(double scale_denominator);
    CString GetRequestedScaleText() const;
    bool AreMapCommandsExpanded() const;

protected:
    CMFCRibbonBar m_ribbonBar;
    ViewerNavigationBar m_navigationBar;
    CString m_displayText;
    CString m_statusText;
    CString m_navigationText;
    void RefreshNavigationBar();

    afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
    afx_msg void OnSize(UINT type, int cx, int cy);
    DECLARE_MESSAGE_MAP()
};
