#include "pch.h"
#include "framework.h"
#include "S100Viewer.h"
#include "MainFrm.h"
#include <fstream>
#include <filesystem>

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

IMPLEMENT_DYNCREATE(CMainFrame, CFrameWndEx)

BEGIN_MESSAGE_MAP(CMainFrame, CFrameWndEx)
    ON_WM_CREATE()
    ON_WM_SIZE()
END_MESSAGE_MAP()

CMainFrame::CMainFrame() noexcept = default;
CMainFrame::~CMainFrame() = default;

BOOL CMainFrame::PreCreateWindow(CREATESTRUCT& cs)
{
    cs.style &= ~FWS_ADDTOTITLE;
    return CFrameWndEx::PreCreateWindow(cs);
}

int CMainFrame::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
    if (CFrameWndEx::OnCreate(lpCreateStruct) == -1)
        return -1;
    if (!m_ribbonBar.Create(this))
        return -1;
    if (!m_ribbonBar.LoadFromResource(IDR_RIBBON))
        return -1;
    // Keep core commands visible as optional panels give up space first.
    for (int categoryIndex = 0; categoryIndex < m_ribbonBar.GetCategoryCount(); ++categoryIndex) {
        auto* category = m_ribbonBar.GetCategory(categoryIndex);
        if (!category || !category->FindByID(ID_BUTTON_FUNC_DUALFUEL)) continue;

        CArray<int, int> order;
        for (int i = category->GetPanelCount() - 1; i >= 0; --i) {
            auto* panel = category->GetPanel(i);
            if (panel->FindByID(ID_BUTTON_FUNC_DUALFUEL) ||
                panel->FindByID(ID_BUTTON_FUNC_DISPLAY_MODE)) continue;
            order.Add(i);
            order.Add(-1);
        }
        category->SetCollapseOrder(order);
    }
    SetWindowTextW(L"NEXORA | S100Viewer");
    if (!m_navigationBar.Create(this, ID_STATUSBAR_NAVIGATION))
        return -1;
    m_statusText = L"Ready";
    m_navigationText = L"Center  LAT --  LON --  Scale --";
    RefreshNavigationBar();
    return 0;
}

void CMainFrame::OnSize(UINT type, int cx, int cy)
{
    CFrameWndEx::OnSize(type, cx, cy);
    if (!m_navigationBar.GetSafeHwnd() || cx <= 0 || cy <= 0) return;
    const int navigationHeight = MulDiv(30,GetDpiForWindow(GetSafeHwnd()),96);
    m_navigationBar.SetWindowPos(&wndTop, 0, max(0, cy - navigationHeight), cx, navigationHeight,
        SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void CMainFrame::SetStatusText(const CString& text)
{
    m_statusText = text;
    RefreshNavigationBar();
}

void CMainFrame::SetDisplayText(const CString& text) {m_displayText=text;RefreshNavigationBar();}

void CMainFrame::SetNavigationText(const CString& text)
{
    m_navigationText = text;
    RefreshNavigationBar();
}

void CMainFrame::RefreshNavigationBar()
{
    if (!m_navigationBar.GetSafeHwnd()) return;
    m_navigationBar.SetFields(m_navigationText,m_displayText,m_statusText);
}

void CMainFrame::SetPointerCoordinates(double latitude, double longitude)
{
    auto set = [this](UINT id, double value) {
        auto* edit = DYNAMIC_DOWNCAST(CMFCRibbonEdit, m_ribbonBar.FindByID(id));
        if (!edit) return;
        CString text;
        text.Format(L"%.6f", value);
        edit->SetEditText(text);
    };
    set(ID_EDIT_INFO_LAT, latitude);
    set(ID_EDIT_INFO_LON, longitude);
}

void CMainFrame::SetDisplayScale(double scaleDenominator)
{
    auto* combo = DYNAMIC_DOWNCAST(CMFCRibbonComboBox, m_ribbonBar.FindByID(ID_COMBO_INFO_SCALE));
    if (!combo) return;
    CString text;
    text.Format(L"%.0f", scaleDenominator);
    combo->SetEditText(text);
}

CString CMainFrame::GetRequestedScaleText() const
{
    auto* combo = DYNAMIC_DOWNCAST(CMFCRibbonComboBox, const_cast<CMFCRibbonBar&>(m_ribbonBar).FindByID(ID_COMBO_INFO_SCALE));
    return combo ? combo->GetEditText() : CString();
}

bool CMainFrame::AreMapCommandsExpanded() const
{
    wchar_t module[MAX_PATH]{};GetModuleFileNameW(nullptr,module,MAX_PATH);
    std::ofstream diagnostic(std::filesystem::path(module).parent_path()/L"ribbon-layout-probe.txt",std::ios::app);
    bool expanded=true;
    for (UINT id : {ID_BUTTON_FUNC_DISPLAY_MODE, ID_BUTTON_FUNC_DISPLAY_COLOR,
        ID_BUTTON_FUNC_ROTATE, ID_BUTTON_FUNC_DUALFUEL, ID_BUTTON_FUNC_ROUTE_CHECK, ID_BUTTON_FUNC_MAIN_SETTING}) {
        auto* element=const_cast<CMFCRibbonBar&>(m_ribbonBar).FindByID(id);
        const CRect r=element?element->GetRect():CRect(0,0,0,0);
        diagnostic<<"id="<<id<<" rect="<<r.left<<","<<r.top<<","<<r.right<<","<<r.bottom<<" hideFlags="<<m_ribbonBar.GetHideFlags()<<std::endl;
        if(!element || r.IsRectEmpty())expanded=false;
        if (element && id == ID_BUTTON_FUNC_DUALFUEL &&
            (CString(element->GetText()) != L"Dual Fuel" || element->IsChecked())) expanded = false;
    }
    if(auto* category=m_ribbonBar.GetCategory(0))for(int i=0;i<category->GetPanelCount();++i){
        auto* panel=category->GetPanel(i);const auto r=panel->GetRect();
        diagnostic<<"panel="<<i<<" collapsed="<<panel->IsCollapsed()<<" rect="<<r.left<<","<<r.top<<","<<r.right<<","<<r.bottom<<std::endl;
    }
    return expanded;
}