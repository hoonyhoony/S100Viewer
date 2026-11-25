#pragma once
#include <afxdialogex.h>
#include <vector>
#include <cstdint>

constexpr UINT WM_S104_ACTION=WM_APP+105;
enum : UINT { S104DatasetChanged=1,S104TimeChanged,S104MoveToData,S104QueryCenter,S104Reload,S104AdjustmentChanged,S104TimePolicyChanged };
CString S104Utc(int64_t seconds);
int64_t S104CurrentUtc();
const wchar_t* S104AdjustmentReason(uint32_t status);

class CS104ViewerDialog : public CDialogEx {
public:
    explicit CS104ViewerDialog(CWnd* owner):CDialogEx(UINT(0),owner),target_(owner->GetSafeHwnd()){}
    bool Open();
    void Populate(const std::vector<CString>& datasets,const std::vector<int64_t>& times,int selected);
    void SetTimes(const std::vector<int64_t>& times,int selected);
    void SetResult(const CString& status);
    void SetLoading(bool loading);
    CComboBox datasets_,times_;
    CButton adjustment_,strict_,map_,current_;
    CComboBox duration_;
protected:
    BOOL OnInitDialog() override;
    void OnOK() override;
    void OnCancel() override;
    afx_msg void OnDataset();
    afx_msg void OnTime();
    afx_msg void OnMove();
    afx_msg void OnCenter();
    afx_msg void OnReload();
    DECLARE_MESSAGE_MAP()
private:
    HWND target_;CFont font_;
    CStatic heading_,datasetLabel_,timeLabel_,hint_,durationLabel_;
    CButton previous_,next_,move_,query_,reload_;
    CEdit result_;
    afx_msg void OnPrevious();
    afx_msg void OnNext();
    afx_msg void OnAdjustment();
    afx_msg void OnTimePolicy();
    afx_msg void OnTimer(UINT_PTR timer);
    int64_t lastCurrentMinute_=-1;
    void Action(UINT action,int index=0);
};
