#pragma once
#include "afxdialogex.h"
#include <nexora.h>

// S-101 depth portrayal settings. The caller supplies the current Context values.
class CMainSetting : public CDialogEx
{
    DECLARE_DYNAMIC(CMainSetting)

public:
    explicit CMainSetting(CWnd* pParent = nullptr);
    virtual ~CMainSetting();
    NxDepthPortrayalSettings m_settings{ sizeof(NxDepthPortrayalSettings) };

#ifdef AFX_DESIGN_TIME
    enum { IDD = IDD_DIALOG_MAIN_SETTING };
#endif

protected:
    virtual void DoDataExchange(CDataExchange* pDX);
    virtual BOOL OnInitDialog();
    virtual void OnOK();
    afx_msg void OnShadeChanged();
    void UpdateContourControls();
    DECLARE_MESSAGE_MAP()
};
