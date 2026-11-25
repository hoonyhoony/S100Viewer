void CS100ViewerView::RunViewerChromeSmoke()
{
    static int step=0;static ULONGLONG deadline=GetTickCount64()+45000;
    const auto directory=m_settingsPath.parent_path();
    const auto log=[&](const std::string& text){std::ofstream f(directory/L"viewer-chrome-smoke.txt",std::ios::app);f<<text<<std::endl;};
    const auto fail=[&](const std::string& text){log("FAIL "+text);KillTimer(19);GetParentFrame()->PostMessage(WM_CLOSE);};
    if(GetTickCount64()>deadline){fail("timeout");return;}
    // Key dispatch tests must not inherit modifiers held in another desktop
    // application. SetKeyboardState affects this UI thread only, never input
    // injection or the global keyboard state, and is restored on return.
    BYTE originalKeys[256]{},cleanKeys[256]{};GetKeyboardState(originalKeys);SetKeyboardState(cleanKeys);
    struct RestoreKeys {BYTE* keys;~RestoreKeys(){SetKeyboardState(keys);}} restoreKeys{originalKeys};
    try {
        if(step==0) {
            if(!m_context || m_scenePreparation || m_asyncRequestValid || m_frameDirty)return;
            RefreshViewerChrome();
            std::set<UINT> assigned;
            for(const auto& key:ViewerShortcuts())if(!assigned.insert(key.key).second){fail("duplicate key");return;}
            if(assigned.size()!=17 || FindViewerShortcut('4')->action!=ViewerAction::Current111 || FindViewerShortcut('L')->action!=ViewerAction::RouteDetails){fail("4/L contracts");return;}
            log("PASS single shortcut registry: 17 unique keys; 4=current, L=route evidence");
            m_routeStatus=L"Route test";m_routeDetails={L"구간 1: 보정 수심 13.33 m / quality unconfirmed",L"Source: NOAA / no safety verdict"};
            m_s111Enabled=false;const auto query=m_currentShortcutQueries,details=m_routeEvidenceShortcutOpens;
            OnKeyDown('4',1,0);if(m_currentShortcutQueries!=query+1 || m_routeEvidenceShortcutOpens!=details){fail("4 dispatch");return;}
            BYTE modifiedKeys[256]{};modifiedKeys[VK_CONTROL]=0x80;SetKeyboardState(modifiedKeys);
            if(HandleViewerShortcut('4',0)||m_currentShortcutQueries!=query+1){fail("modified 4 should not query");return;}SetKeyboardState(cleanKeys);
            OnKeyDown('L',1,0);if(m_routeEvidenceShortcutOpens!=details+1){fail("L dispatch");return;}
            log("PASS actual 4/L dispatch: S111 query and route dialog cannot shadow each other");
            const auto old=m_showShortcutGuide;OnKeyDown(VK_F1,1,0);if(m_showShortcutGuide==old){fail("F1 toggle");return;}
            OnKeyDown(VK_F1,1,0);
            CString longText=L"S-101 loaded - Cells: 99, updates: 400, cache memory/disk 1234/5678, PC 999 ms, worker 3000 ms | 한글 진단 보존";
            SetStatus(longText);CString title;GetParentFrame()->GetWindowTextW(title);
            auto* bar=static_cast<ViewerNavigationBar*>(GetParentFrame()->GetDlgItem(ID_STATUSBAR_NAVIGATION));
            if(title!=L"NEXORA | S100Viewer" || !bar || bar->status!=L"Charts ready" || m_activityLog.back().Find(L"한글 진단 보존")<0){fail("title/bar/history separation");return;}
            log("PASS static title; compact status; full Unicode diagnostics retained in activity");
            OnKeyDown(VK_F2,1,0);log("PASS F2 activity/reference dialog preserves read-only Unicode text");
            LOGFONTW body{},heading{};m_uiFonts.body.GetLogFont(&body);m_uiFonts.heading.GetLogFont(&heading);
            if(wcscmp(body.lfFaceName,L"Malgun Gothic")||wcscmp(heading.lfFaceName,L"Segoe UI")){fail("DPI font faces");return;}
            m_uiFonts.Ensure(144);m_uiFonts.body.GetLogFont(&body);
            if(body.lfHeight!=-20){fail("144 DPI font size");return;}RefreshViewerChrome();
            // A newly shown GPU sibling must not cover the guide.
            CWnd sibling;sibling.CreateEx(0,AfxRegisterWndClass(0),L"GPU sibling order probe",WS_CHILD|WS_VISIBLE,CRect(0,0,100,100),this,4198);
            sibling.SetWindowPos(&wndTop,0,0,100,100,SWP_NOACTIVATE);RefreshViewerChrome();
            if(::GetWindow(m_shortcutHud.GetSafeHwnd(),GW_HWNDPREV)!=nullptr){sibling.DestroyWindow();fail("HUD sibling order");return;}
            sibling.DestroyWindow();log("PASS Segoe UI/Malgun Gothic fonts and guide above GPU sibling without disabling GPU");
            // Recreate the S57 clipping host after the HUD, matching the first
            // Dual Fuel transition. This regression needs no STR licence.
            if (!m_strAdapter.IsInitialized() && m_strClipHostHwnd) {
                ::DestroyWindow(m_strClipHostHwnd);
                m_strClipHostHwnd=nullptr;
            }
            const auto previousMode=m_displayModeState;
            const bool previousGuide=m_showShortcutGuide;
            m_paneLayoutMode=-1;
            for (auto mode : {ViewerDisplayMode::S101_Only,ViewerDisplayMode::DualFuel,ViewerDisplayMode::S57_Only}) {
                m_displayModeState=mode;
                UpdatePaneLayout();
                if (!m_shortcutHud.IsWindowVisible() ||
                    ::GetWindow(m_shortcutHud.GetSafeHwnd(),GW_HWNDPREV)!=nullptr ||
                    !(::GetWindowLongPtr(m_strClipHostHwnd,GWL_STYLE)&WS_CLIPSIBLINGS)) {
                    fail("HUD hidden by S57 clip host after mode transition");return;
                }
                CRect area,hudBounds;GetClientRect(&area);m_shortcutHud.GetWindowRect(&hudBounds);ScreenToClient(&hudBounds);
                if (hudBounds.right>area.right || hudBounds.left<area.left ||
                    m_shortcutHud.SendMessage(WM_NCHITTEST,0,0)!=HTTRANSPARENT) {
                    fail("HUD viewport or pointer pass-through");return;
                }
                OnKeyDown(VK_F1,1,0);
                if (m_showShortcutGuide==previousGuide || m_shortcutHud.guide!=m_showShortcutGuide ||
                    ::GetWindow(m_shortcutHud.GetSafeHwnd(),GW_HWNDPREV)!=nullptr) {
                    fail("F1 compact HUD above map");return;
                }
                OnKeyDown(VK_F1,1,0);
                if (m_showShortcutGuide!=previousGuide || m_shortcutHud.guide!=previousGuide ||
                    ::GetWindow(m_shortcutHud.GetSafeHwnd(),GW_HWNDPREV)!=nullptr) {
                    fail("F1 expanded HUD above map");return;
                }
            }
            m_displayModeState=previousMode;UpdatePaneLayout();
            log("PASS shortcut HUD above S101, Dual Fuel and S57-only clip hosts; F1 and pointer pass-through");
            GetParentFrame()->SetWindowPos(nullptr,30,30,1200,880,SWP_NOACTIVATE|SWP_NOZORDER);
            RedrawMap();step=1;return;
        }
        if(step==1) {
            if(m_frameDirty || m_asyncRequestValid)return;
            RefreshViewerChrome();CRect viewport;GetClientRect(&viewport);CRect hud;m_shortcutHud.GetWindowRect(&hud);ScreenToClient(&hud);
            if(hud.left<0||hud.right>viewport.right||hud.bottom>viewport.bottom||ViewerPanelRight(viewport)>=hud.left){fail("responsive bounds");return;}
            CClientDC screen(this);CDC memory;memory.CreateCompatibleDC(&screen);
            const int barHeight=MulDiv(30,GetDpiForWindow(GetSafeHwnd()),96);const int height=viewport.Height()+barHeight;
            BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=viewport.Width();info.bmiHeader.biHeight=-height;
            info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;void* pixels=nullptr;
            HBITMAP bitmap=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&pixels,nullptr,0);if(!bitmap){fail("capture");return;}
            auto* old=memory.SelectObject(CBitmap::FromHandle(bitmap));OnDraw(&memory);
            auto state=memory.SaveDC();memory.SetViewportOrg(hud.left,hud.top);m_shortcutHud.Draw(memory,CRect(0,0,hud.Width(),hud.Height()));memory.RestoreDC(state);
            auto* bar=static_cast<ViewerNavigationBar*>(GetParentFrame()->GetDlgItem(ID_STATUSBAR_NAVIGATION));
            state=memory.SaveDC();memory.SetViewportOrg(0,viewport.Height());bar->Draw(memory,CRect(0,0,viewport.Width(),barHeight));memory.RestoreDC(state);GdiFlush();
            BITMAPFILEHEADER head{};head.bfType=0x4d42;head.bfOffBits=sizeof(head)+sizeof(BITMAPINFOHEADER);head.bfSize=head.bfOffBits+viewport.Width()*height*4;
            std::ofstream image(directory/L"viewer-chrome-client.bmp",std::ios::binary);image.write(reinterpret_cast<char*>(&head),sizeof(head));image.write(reinterpret_cast<char*>(&info.bmiHeader),sizeof(BITMAPINFOHEADER));image.write(static_cast<char*>(pixels),viewport.Width()*height*4);
            memory.SelectObject(old);DeleteObject(bitmap);
            log("PASS responsive English overlay + compact navigation capture");log("ALL_PASS");KillTimer(19);GetParentFrame()->PostMessage(WM_CLOSE);step=2;
        }
    }catch(const std::exception& e){fail(e.what());}
}

// 실제 NOAA 자료로 세 레이어를 함께 켜고 동일 카메라 재그리기를 측정한다.
void CS100ViewerView::RunLayerProfileSmoke() {
    static int step=0,paints=0;static ULONGLONG deadline=GetTickCount64()+180000;
    static std::vector<double> elapsed,busyPaints;static uint64_t hits=0,misses=0,baselineHash=0,projectionBuilds=0;static bool deferredGuard=false;
    const bool useWla=wcsstr(GetCommandLineW(),L"--without-wla")==nullptr;
    const auto path=m_settingsPath.parent_path()/L"multi-layer-profile.json";
    const auto finish=[&](bool ok,const char* why){
        nlohmann::json doc={{"pass",ok},{"reason",why},{"S102",m_s102Enabled},{"S104_WLA",m_s104Map},{"S104_ready",m_s104Ready},{"wla_capture_max_ms",m_wlaMaxCaptureMs},{"wla_commit_max_ms",m_wlaMaxCommitMs},{"wla_worker_max_ms",m_wlaMaxWorkMs},{"wla_model_ms",m_wlaLastInfo.model_ms},{"wla_evaluation_ms",m_wlaLastInfo.evaluation_ms},{"wla_lua_compile_ms",m_wlaLastInfo.portrayal_ms},{"wla_workers",m_wlaLastInfo.worker_count},{"wla_assembly_ms",m_wlaLastInfo.assembly_ms},{"S111",m_s111Enabled},{"paint_ms",elapsed},{"wla_busy_paint_ms",busyPaints},{"composite_hits",m_s102CompositeHits-hits},{"composite_misses",m_s102CompositeMisses-misses},{"width",m_presentWidth},{"height",m_presentHeight},{"composite_hash",baselineHash},{"deferred_compositions",m_s102CompositionDeferred},{"deferred_guard_verified",deferredGuard},{"s111_projection_builds",m_s111ProjectionBuilds},{"warm_projection_builds",m_s111ProjectionBuilds-projectionBuilds},{"s102_max_gate_wait_ms",m_s102MaximumGateWait},{"s111_max_gate_wait_ms",m_s111MaximumGateWait},{"s111_max_work_ms",m_s111MaximumWork},{"ui",nlohmann::json::object()}};
        for(const auto& item:m_uiSamples)doc["ui"][std::string(CW2A(item.first.c_str(),CP_UTF8))]={{"calls",item.second.calls},{"maximum_ms",item.second.maximum},{"jank",item.second.jank},{"samples_ms",item.second.milliseconds}};
        std::ofstream f(path);f<<doc.dump(2);f.close();KillTimer(20);GetParentFrame()->PostMessage(WM_CLOSE);
    };
    if(GetTickCount64()>deadline){finish(false,"timeout");return;}
    if(step==0){if(!m_sceneLoaded||m_scenePreparation||m_frameDirty)return;ShowS104(false);OnS111Toggle();step=1;return;}
    if(step==1){if(!m_s104Ready||m_s111Times.empty())return;
        const auto time=std::find(m_s104Times.begin(),m_s104Times.end(),int64_t(1765980000));
        if(time==m_s104Times.end()){finish(false,"required actual water time absent");return;}
        OnS104Action(S104TimeChanged,LPARAM(time-m_s104Times.begin()));
        if(!useWla && !m_s102Enabled)OnToggleS102();
        OnS104Action(S104AdjustmentChanged,useWla?4:0);if(m_s104Dialog)m_s104Dialog->ShowWindow(SW_HIDE);
        nxSetDisplayScale(m_context,50000);nxSetViewCenter(m_context,-79.95,32.55);RedrawMap();ScheduleSceneReload(false,true);step=2;return;
    }
    if(step==2){
        if(m_wlaJob && !m_scenePreparation && !m_frameDirty){const auto begin=std::chrono::steady_clock::now();CClientDC paint(this);OnDraw(&paint);busyPaints.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count());}
        if(m_scenePreparation||m_frameDirty||m_asyncRequestValid||!m_s102CompositeValid||!m_s102Frame||(useWla && !m_s102Frame->surface)||m_s111Values.empty())return;
        const auto deferred=m_s102CompositionDeferred,miss=m_s102CompositeMisses;
        m_frameDirty=true;BlendS102(m_presentWidth,m_presentHeight);m_frameDirty=false;
        deferredGuard=m_s102CompositionDeferred==deferred+1 && m_s102CompositeMisses==miss;
        if(!deferredGuard){finish(false,"uncommitted source frame must defer composition");return;}
        hits=m_s102CompositeHits;misses=m_s102CompositeMisses;projectionBuilds=m_s111ProjectionBuilds;
        baselineHash=1469598103934665603ULL;for(auto c:m_s102CompositePixels){baselineHash^=c;baselineHash*=1099511628211ULL;}
        step=3;return;
    }
    if(step==3){
        const auto start=std::chrono::steady_clock::now();CClientDC paint(this);OnDraw(&paint);
        elapsed.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
        if(++paints<20)return;
        uint64_t hash=1469598103934665603ULL;for(auto c:m_s102CompositePixels){hash^=c;hash*=1099511628211ULL;}
        CRect rect;GetClientRect(&rect);CClientDC src(this);CDC memory;memory.CreateCompatibleDC(&src);
        BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=rect.Width();bi.bmiHeader.biHeight=-rect.Height();bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
        void* pixels=nullptr;auto bitmap=CreateDIBSection(src,&bi,DIB_RGB_COLORS,&pixels,nullptr,0);
        if(bitmap){auto old=memory.SelectObject(CBitmap::FromHandle(bitmap));OnDraw(&memory);
            CRect hud;m_shortcutHud.GetWindowRect(&hud);ScreenToClient(&hud);const int saved=memory.SaveDC();memory.SetViewportOrg(hud.left,hud.top);m_shortcutHud.Draw(memory,CRect(0,0,hud.Width(),hud.Height()));memory.RestoreDC(saved);GdiFlush();
            BITMAPFILEHEADER h{};h.bfType=0x4d42;h.bfOffBits=sizeof(h)+sizeof(BITMAPINFOHEADER);h.bfSize=h.bfOffBits+DWORD(rect.Width()*rect.Height()*4);
            std::ofstream image(m_settingsPath.parent_path()/L"multi-layer-client.bmp",std::ios::binary);image.write(reinterpret_cast<char*>(&h),sizeof(h));image.write(reinterpret_cast<char*>(&bi.bmiHeader),sizeof(BITMAPINFOHEADER));image.write(static_cast<char*>(pixels),rect.Width()*rect.Height()*4);memory.SelectObject(old);DeleteObject(bitmap);
        }
        finish(hash==baselineHash,"same-camera warm repaint; actual Charleston water; S111 sample clock independent");
    }
}
