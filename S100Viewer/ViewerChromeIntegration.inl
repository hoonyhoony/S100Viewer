static CString CompactViewerActivity(const CString& text)
{
    CString lower=text;lower.MakeLower();
    for(const auto* token:{L"failed",L"error",L"invalid",L"unsupported",L"실패",L"오류"})
        if(lower.Find(token)>=0)return L"Attention - F2 for details";
    if(lower.Find(L"s-101 loaded")>=0)return L"Charts ready";
    for(const auto* token:{L"loading",L"preparing",L"checking",L"로딩",L"읽는 중",L"검사 중"})
        if(lower.Find(token)>=0)return L"Loading data...";
    if(lower.Find(L"route")>=0||lower.Find(L"항로")>=0)return L"Route updated - L for evidence";
    if(lower.Find(L"depth")>=0||lower.Find(L"sounding")>=0||lower.Find(L"수심")>=0)return L"Depth display updated";
    if(lower.Find(L"s-111")>=0)return L"Current layer updated";
    if(lower.Find(L"s-104")>=0)return L"Water level updated";
    return L"Ready - F2 for activity";
}

void CS100ViewerView::RefreshViewerChrome()
{
    if(!GetSafeHwnd())return;
    const UINT dpi=GetDpiForWindow(GetSafeHwnd());m_uiFonts.Ensure(dpi);
    CRect viewport;GetClientRect(&viewport);
    if(viewport.Width()<80||viewport.Height()<60)return;
    if(!m_shortcutHud.GetSafeHwnd()&&!m_shortcutHud.Create(this))return;
    m_shortcutHud.SetState(m_showShortcutGuide,m_scenePreparation||m_combinedRoutePending);
    const auto size=m_shortcutHud.Size(dpi,viewport);const int margin=MulDiv(12,dpi,96);
    CRect target(viewport.right-margin-size.cx,viewport.top+margin,viewport.right-margin,viewport.top+margin+size.cy);
    CRect current;m_shortcutHud.GetWindowRect(&current);ScreenToClient(&current);
    const bool needsOrder=::GetWindow(m_shortcutHud.GetSafeHwnd(),GW_HWNDPREV)!=nullptr;
    if(current!=target||needsOrder)m_shortcutHud.SetWindowPos(&wndTop,target.left,target.top,target.Width(),target.Height(),SWP_NOACTIVATE|SWP_SHOWWINDOW);
    if(auto* frame=DYNAMIC_DOWNCAST(CMainFrame,GetParentFrame())) {
        const wchar_t* modes[]{L"Base",L"Standard",L"Other"};const wchar_t* colors[]{L"Day",L"Dusk",L"Night"};
        CString display;display.Format(L"%s / %s   |   %u cells",modes[(std::min)(m_displayMode,2u)],colors[(std::min)(m_palette,2u)],m_hudCellCount);
        frame->SetDisplayText(display);
    }
}

int CS100ViewerView::ViewerPanelRight(const CRect& viewport) const
{
    if(!m_shortcutHud.GetSafeHwnd())return viewport.right-10;
    const auto size=m_shortcutHud.Size(GetDpiForWindow(GetSafeHwnd()),viewport);
    return (std::max)(viewport.left+120,viewport.right-size.cx-30);
}

int CS100ViewerView::ViewerUiRow() const {return MulDiv(22,GetDpiForWindow(GetSafeHwnd()),96);}
int CS100ViewerView::ViewerProductHeight() const {return ViewerUiRow()*2+MulDiv(12,GetDpiForWindow(GetSafeHwnd()),96);}
int CS100ViewerView::ViewerRouteRows(const CRect& viewport) const {
    const int reserved=(m_s102Enabled?ViewerProductHeight()+8:0)+(m_depthPanelVisible?ViewerProductHeight()+8:0)+60;
    return (std::min)(9,(std::max)(1,(viewport.Height()-reserved)/ViewerUiRow()-2));
}
int CS100ViewerView::ViewerRouteHeight(const CRect& viewport) const {
    return m_routeStatus.IsEmpty()?0:MulDiv(14,GetDpiForWindow(GetSafeHwnd()),96)+ViewerUiRow()*(2+(std::min)(int(m_routeDetails.size()),ViewerRouteRows(viewport)));
}

void CS100ViewerView::ShowViewerText(const CString& title,const CString& text)
{
    class TextDialog:public CDialog {
    public:
        CString title,text;bool verified=false;
        TextDialog(CWnd* parent):CDialog(IDD_ROUTE_EVIDENCE,parent){}
        BOOL OnInitDialog() override {
            CDialog::OnInitDialog();SetWindowTextW(title);
            auto* edit=static_cast<CEdit*>(GetDlgItem(IDC_EDIT_ROUTE_EVIDENCE));edit->SetLimitText(0x7ffffffe);
            edit->SetWindowTextW(text);CString received;edit->GetWindowTextW(received);
            verified=received==text && (edit->GetStyle()&ES_READONLY)!=0;
            if(wcsstr(GetCommandLineW(),L"--navigation-integration-smoke")||wcsstr(GetCommandLineW(),L"--viewer-chrome-smoke"))PostMessage(WM_COMMAND,IDOK);
            return TRUE;
        }
    } dialog(this);
    dialog.title=title;dialog.text=text;dialog.DoModal();
    if((wcsstr(GetCommandLineW(),L"--navigation-integration-smoke")||wcsstr(GetCommandLineW(),L"--viewer-chrome-smoke"))&&!dialog.verified)
        throw std::runtime_error("dialog text/read-only verification");
}

void CS100ViewerView::ShowViewerActivity()
{
    CString text=ViewerKeyboardReference()+L"\r\nRECENT ACTIVITY (UI local time; latest 160 messages)\r\n\r\n";
    for(const auto& line:m_activityLog)text+=line+L"\r\n";
    text+=L"\r\nPRODUCT STATUS\r\n"+m_s102Status+L"\r\n"+m_s102CompositionStatus+L"\r\n"+m_s104Status+L"\r\n"+m_s111Status+L"\r\n"+m_routeStatus+L"\r\n";
    if(m_context) {
        uint32_t size=0;
        if(nxGetSceneInfo(m_context,nullptr,0,&size)==NX_ERROR_BUFFER_TOO_SMALL&&size<=16u*1024u*1024u) {
            std::vector<char> buffer(size);
            if(nxGetSceneInfo(m_context,buffer.data(),size,&size)==NX_OK) {
                text+=L"\r\nSCENE DIAGNOSTICS\r\n";
                try {text+=Wide(nlohmann::json::parse(buffer.data()).dump(2).c_str());}catch(...){text+=Wide(buffer.data());}
            }
        }
    }
    ShowViewerText(L"NEXORA - Activity & keyboard reference",text);
}

bool CS100ViewerView::HandleViewerShortcut(UINT key,UINT flags)
{
    const auto* shortcut=FindViewerShortcut(key);if(!shortcut)return false;
    if((GetKeyState(VK_CONTROL)&0x8000)||(GetKeyState(VK_MENU)&0x8000)||(GetKeyState(VK_SHIFT)&0x8000))return false;
    if(!shortcut->repeat&&(flags&0x4000u))return true;
    switch(shortcut->action) {
    case ViewerAction::Help:m_showShortcutGuide=!m_showShortcutGuide;RefreshViewerChrome();return true;
    case ViewerAction::Activity:ShowViewerActivity();return true;
    case ViewerAction::Toggle111:OnS111Toggle();return true;
    case ViewerAction::Current111:{
        ++m_currentShortcutQueries;
        if(!m_s111Enabled){SetStatus(L"S-111 is disabled. Press F7 to enable currents before querying with 4.");return true;}
        CPoint cursor;if(::GetCursorPos(&cursor)){ScreenToClient(&cursor);CRect rect;GetClientRect(&rect);if(rect.PtInRect(cursor))QueueS111(rect,true,cursor);}return true;
    }
    case ViewerAction::Depth101:case ViewerAction::Depth102:case ViewerAction::Water104:{
        CPoint cursor;if(::GetCursorPos(&cursor)){ScreenToClient(&cursor);HandleDepthKey(shortcut->action==ViewerAction::Depth101?'D':shortcut->action==ViewerAction::Depth102?'F':'G',flags,cursor);}return true;
    }
    case ViewerAction::Open104:ShowS104();return true;
    case ViewerAction::Toggle102:OnToggleS102();return true;
    case ViewerAction::Move102:OnS102Alaska();return true;
    case ViewerAction::Korea:OnShowKorea();return true;
    case ViewerAction::Reload:OnLoadScene();return true;
    case ViewerAction::Fit:OnFitMap();return true;
    case ViewerAction::RouteDetails:
        if(m_routeDetails.empty())SetStatus(L"No route evidence yet. Use Route Check, add two points, then right-click.");
        else {++m_routeEvidenceShortcutOpens;ShowRouteEvidence();}return true;
    case ViewerAction::Previous:case ViewerAction::Next:
        if(!m_routeDetails.empty()){if(shortcut->action==ViewerAction::Next)++m_routePage;else if(m_routePage)--m_routePage;Invalidate(FALSE);}return true;
    case ViewerAction::Cancel:
        if(m_routeEditing||m_routeValidation||m_combinedRoutePending||!m_routeStatus.IsEmpty()){
            CancelRouteValidation();m_routeEditing=false;ClearRouteOverlays();SetStatus(L"Route cleared.");
        }return true;
    }
    return false;
}
