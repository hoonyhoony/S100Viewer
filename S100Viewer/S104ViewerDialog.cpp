#include "pch.h"
#include "S104ViewerDialog.h"
#include <cstring>
#include <limits>
#include <fstream>
#include <filesystem>

namespace {enum {Dataset=46101,Time,Previous,Next,Move,Query,Reload};}
const wchar_t* S104AdjustmentReason(uint32_t status) {
    switch(status) {
    case 1:return L"S104 적용 영역 없음";case 2:return L"수위 영역 일부 누락";case 3:return L"자료 시각 범위 밖";
    case 4:return L"수위 표본 결측";case 5:return L"기준면 미상";case 6:return L"기준면 불일치";
    case 7:return L"수직 좌표 확인 불가";case 8:return L"epoch 불일치";case 9:return L"엄격 모드: epoch 미확인";
    case 10:return L"엄격 모드: 불확실성 미상";case 11:return L"불확실성 한도 초과";
    case 12:return L"수위 자료 중첩";case 13:return L"표본 수 한도 초과";case 14:return L"원본 수심 결측";
    default:return L"미적용 사유 미상";
    }
}
int64_t S104CurrentUtc() {
    FILETIME file{};GetSystemTimeAsFileTime(&file);ULARGE_INTEGER ticks{};ticks.LowPart=file.dwLowDateTime;ticks.HighPart=file.dwHighDateTime;
    return int64_t(ticks.QuadPart/10000000ULL)-11644473600LL;
}
CString S104Utc(int64_t seconds) {
    CString text;
    if(seconds<0 || seconds>253402300799LL)return L"시각 없음";
    ULARGE_INTEGER ticks{};ticks.QuadPart=(uint64_t(seconds)+11644473600ULL)*10000000ULL;
    FILETIME file{ticks.LowPart,ticks.HighPart};SYSTEMTIME st{};
    if(!FileTimeToSystemTime(&file,&st))return L"시각 없음";
    text.Format(L"%04u-%02u-%02u %02u:%02u:%02u UTC",st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond);return text;
}
BEGIN_MESSAGE_MAP(CS104ViewerDialog,CDialogEx)
    ON_CBN_SELCHANGE(Dataset,&CS104ViewerDialog::OnDataset)
    ON_CBN_SELCHANGE(Time,&CS104ViewerDialog::OnTime)
    ON_BN_CLICKED(Previous,&CS104ViewerDialog::OnPrevious)
    ON_BN_CLICKED(Next,&CS104ViewerDialog::OnNext)
    ON_BN_CLICKED(Move,&CS104ViewerDialog::OnMove)
    ON_BN_CLICKED(Query,&CS104ViewerDialog::OnCenter)
    ON_BN_CLICKED(Reload,&CS104ViewerDialog::OnReload)
    ON_BN_CLICKED(46130,&CS104ViewerDialog::OnAdjustment)
    ON_BN_CLICKED(46131,&CS104ViewerDialog::OnAdjustment)
    ON_BN_CLICKED(46132,&CS104ViewerDialog::OnAdjustment)
    ON_BN_CLICKED(46133,&CS104ViewerDialog::OnTimePolicy)
    ON_CBN_SELCHANGE(46134,&CS104ViewerDialog::OnTimePolicy)
    ON_WM_TIMER()
END_MESSAGE_MAP()
bool CS104ViewerDialog::Open() {
    
    if(!GetSafeHwnd()) {
        std::vector<unsigned char> bytes(sizeof(DLGTEMPLATE),0);
        auto* d=reinterpret_cast<DLGTEMPLATE*>(bytes.data());
        d->style=WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_SETFONT;
        d->dwExtendedStyle=WS_EX_TOOLWINDOW;d->cx=350;d->cy=353;
        const auto word=[&](WORD v){const auto p=reinterpret_cast<const unsigned char*>(&v);bytes.insert(bytes.end(),p,p+sizeof(v));};
        const auto string=[&](const wchar_t* s){const auto p=reinterpret_cast<const unsigned char*>(s);bytes.insert(bytes.end(),p,p+(wcslen(s)+1)*sizeof(wchar_t));};
        word(0);word(0);string(L"S-104 수위 조회");word(9);string(L"맑은 고딕");
        
        if(!CreateIndirect(reinterpret_cast<LPCDLGTEMPLATE>(bytes.data()),CWnd::FromHandle(target_)))return false;
    }
    if(!adjustment_.GetSafeHwnd() || !strict_.GetSafeHwnd() || !map_.GetSafeHwnd()){DestroyWindow();return false;}
    ShowWindow(SW_SHOWNOACTIVATE);return true;
}
BOOL CS104ViewerDialog::OnInitDialog() {
    CDialogEx::OnInitDialog();font_.CreatePointFont(90,L"맑은 고딕");
    const auto rect=[&](int x,int y,int w,int h){CRect r(x,y,x+w,y+h);MapDialogRect(&r);return r;};
    heading_.Create(L"시험·평가용 수위 조회 · 신뢰 검증 안 됨",WS_CHILD|WS_VISIBLE,rect(10,8,330,14),this);
    datasetLabel_.Create(L"데이터셋",WS_CHILD|WS_VISIBLE,rect(10,28,45,12),this);
    datasets_.Create(WS_CHILD|WS_VISIBLE|WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,rect(58,26,282,110),this,Dataset);
    timeLabel_.Create(L"유효 시각",WS_CHILD|WS_VISIBLE,rect(10,51,45,12),this);
    times_.Create(WS_CHILD|WS_VISIBLE|WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,rect(58,49,208,160),this,Time);
    previous_.Create(L"이전",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,rect(269,49,34,16),this,Previous);
    next_.Create(L"다음",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,rect(306,49,34,16),this,Next);
    move_.Create(L"자료 위치로 이동",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,rect(10,75,105,18),this,Move);
    query_.Create(L"지도 중심 조회",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,rect(121,75,105,18),this,Query);
    reload_.Create(L"자료 다시 읽기",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,rect(232,75,108,18),this,Reload);
    adjustment_.Create(L"수심 보정 계산 (조회 전용, 지도 적용 안 함)",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX,rect(10,99,330,14),this,46130);
    strict_.Create(L"불확실성과 기준면 epoch 확인을 모두 요구",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX,rect(10,117,330,14),this,46131);
    map_.Create(L"지도 수심색 보정 (참고 시험 · 등심선/항로는 원본)",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX,rect(10,135,330,14),this,46132);
    if(!adjustment_.GetSafeHwnd() || !strict_.GetSafeHwnd() || !map_.GetSafeHwnd())return TRUE;
    current_.Create(L"현재 UTC 사용 (유효 기간 밖에서는 보정 안 함)",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX,rect(10,153,330,14),this,46133);
    durationLabel_.Create(L"계산 기간",WS_CHILD|WS_VISIBLE,rect(10,174,45,12),this);
    duration_.Create(WS_CHILD|WS_VISIBLE|WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,rect(58,171,282,130),this,46134);
    for(const wchar_t* label:{L"선택 시각 (순간)",L"선택 시각부터 1시간 최소",L"선택 시각부터 3시간 최소",L"선택 시각부터 6시간 최소",L"선택 시각부터 12시간 최소",L"선택 시각부터 24시간 최소",L"선택 시각부터 48시간 최소",L"선택 시각부터 72시간 최소",L"선택 시각부터 168시간 최소"})duration_.AddString(label);
    duration_.SetCurSel(0);SetTimer(104,1000,nullptr);
    hint_.Create(L"지도 위 3: 마우스 위치 조회 / F6: 창 열기\n시각 변경 시 마지막 위치를 다시 조회합니다.",WS_CHILD|WS_VISIBLE,rect(10,198,330,26),this);
    result_.Create(WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_BORDER|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL,rect(10,231,330,112),this,46120);
    for(CWnd* child=GetWindow(GW_CHILD);child;child=child->GetNextWindow())child->SetFont(&font_);
    SetFont(&font_);SetLoading(true);CenterWindow(GetParent());return TRUE;
}
void CS104ViewerDialog::Action(UINT action,int index){if(IsWindow(target_))::SendMessageW(target_,WM_S104_ACTION,action,LPARAM(index));}
void CS104ViewerDialog::OnDataset(){Action(S104DatasetChanged,datasets_.GetCurSel());}
void CS104ViewerDialog::OnTime(){Action(S104TimeChanged,times_.GetCurSel());}
void CS104ViewerDialog::OnMove(){Action(S104MoveToData);}
void CS104ViewerDialog::OnCenter(){Action(S104QueryCenter);}
void CS104ViewerDialog::OnReload(){Action(S104Reload);}
void CS104ViewerDialog::OnPrevious(){int i=times_.GetCurSel();if(i>0){times_.SetCurSel(i-1);OnTime();}}
void CS104ViewerDialog::OnNext(){int i=times_.GetCurSel();if(i>=0 && i+1<times_.GetCount()){times_.SetCurSel(i+1);OnTime();}}
void CS104ViewerDialog::OnAdjustment(){strict_.EnableWindow(adjustment_.GetCheck()==BST_CHECKED || map_.GetCheck()==BST_CHECKED);Action(S104AdjustmentChanged,(adjustment_.GetCheck()==BST_CHECKED?1:0)|(strict_.GetCheck()==BST_CHECKED?2:0)|(map_.GetCheck()==BST_CHECKED?4:0));}
void CS104ViewerDialog::OnTimePolicy(){
    const bool current=current_.GetCheck()==BST_CHECKED;
    times_.EnableWindow(!current);previous_.EnableWindow(!current);next_.EnableWindow(!current);
    const int choice=duration_.GetCurSel();if(choice<0 || choice>8)return;
    lastCurrentMinute_=S104CurrentUtc()/60;
    Action(S104TimePolicyChanged,(current?0x100:0)|choice);
}
void CS104ViewerDialog::OnTimer(UINT_PTR timer){
    if(timer==104 && current_.GetCheck()==BST_CHECKED && S104CurrentUtc()/60!=lastCurrentMinute_)OnTimePolicy();
    CDialogEx::OnTimer(timer);
}
void CS104ViewerDialog::OnOK(){OnCenter();}
void CS104ViewerDialog::OnCancel(){ShowWindow(SW_HIDE);}
void CS104ViewerDialog::SetLoading(bool loading) {
    for(CWnd* child : {static_cast<CWnd*>(&datasets_),static_cast<CWnd*>(&times_),static_cast<CWnd*>(&previous_),static_cast<CWnd*>(&next_),static_cast<CWnd*>(&move_),static_cast<CWnd*>(&query_)})child->EnableWindow(!loading);
    adjustment_.EnableWindow(!loading);map_.EnableWindow(!loading);current_.EnableWindow(!loading);duration_.EnableWindow(!loading);
    if(current_.GetCheck()==BST_CHECKED){times_.EnableWindow(FALSE);previous_.EnableWindow(FALSE);next_.EnableWindow(FALSE);}
    strict_.EnableWindow(!loading && (adjustment_.GetCheck()==BST_CHECKED || map_.GetCheck()==BST_CHECKED));
}
void CS104ViewerDialog::SetResult(const CString& status){if(result_.GetSafeHwnd())result_.SetWindowTextW(status);}
void CS104ViewerDialog::SetTimes(const std::vector<int64_t>& times,int selected) {
    times_.ResetContent();for(auto t:times)times_.AddString(S104Utc(t));
    times_.SetCurSel(times.empty()?-1:selected);
}
void CS104ViewerDialog::Populate(const std::vector<CString>& datasets,const std::vector<int64_t>& times,int selected) {
    datasets_.ResetContent();for(const auto& name:datasets)datasets_.AddString(name);
    datasets_.SetCurSel(0);SetTimes(times,selected);SetLoading(false);
}
