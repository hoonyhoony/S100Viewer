void CS100ViewerView::RunAlaskaSmoke()
{
    const auto log=m_settingsPath.parent_path()/L"alaska-viewer-smoke.txt";
    const auto finish=[&](const char* text) {
        std::ofstream output(log,std::ios::app); output<<text<<'\n'; output.close();
        KillTimer(10); GetParentFrame()->PostMessage(WM_CLOSE);
    };
    const auto check=[&](bool value,const char* text) {
        std::ofstream output(log,std::ios::app); output<<(value?"PASS ":"FAIL ")<<text<<'\n'; output.close();
        if(!value) finish("FAIL"); return value;
    };
    const auto capture=[&](const wchar_t* name) {
        Invalidate(FALSE); UpdateWindow();
        CWnd* frame=GetParentFrame(); CRect rectangle; frame->GetWindowRect(&rectangle);
        CWindowDC windowDC(frame); BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth=rectangle.Width();
        info.bmiHeader.biHeight=-rectangle.Height(); info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
        void* bits=nullptr; HDC memory=CreateCompatibleDC(windowDC.GetSafeHdc());
        HBITMAP bitmap=CreateDIBSection(memory,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(!memory || !bitmap || !bits) { if(bitmap) DeleteObject(bitmap); if(memory) DeleteDC(memory); return false; }
        const auto old=SelectObject(memory,bitmap);
        BitBlt(memory,0,0,rectangle.Width(),rectangle.Height(),windowDC.GetSafeHdc(),0,0,SRCCOPY);
        BITMAPFILEHEADER header{}; header.bfType=0x4d42; header.bfOffBits=sizeof(header)+sizeof(info.bmiHeader);
        const DWORD bytes=DWORD(std::size_t(rectangle.Width())*rectangle.Height()*4); header.bfSize=header.bfOffBits+bytes;
        std::ofstream output(m_settingsPath.parent_path()/name,std::ios::binary);
        output.write(reinterpret_cast<const char*>(&header),sizeof(header));
        output.write(reinterpret_cast<const char*>(&info.bmiHeader),sizeof(info.bmiHeader));
        output.write(static_cast<const char*>(bits),bytes); const bool good=output.good();
        SelectObject(memory,old); DeleteObject(bitmap); DeleteDC(memory); return good;
    };
    if(!m_alaskaSmokeStep) {
        std::ofstream output(log); output<<"Alaska S101 configured-source auto-loading\n"; output.close();
        m_alaskaSmokeDeadline=GetTickCount64()+60000;
        if(!check(m_context && (m_sources.UsesRegistry() || !m_s101Protected) && !m_sources.s101Root.empty(),"Configured S101 source(s) active")) return;
        NxGeoBounds alaska{sizeof(alaska),0,-166,60,-164,63},other{sizeof(other),0,126,35,129,38},world{sizeof(world),0,-180,-80,180,80};
        if(!check(IsChartLoadingView(alaska) && IsChartLoadingView(other) && !IsChartLoadingView(world),
            "Auto-loading accepts different countries and still rejects wide world overview")) return;
        m_alaskaSmokeStep=1;
        ScheduleSceneReload(false,true); return;
    }
    if(GetTickCount64()>m_alaskaSmokeDeadline) {
        std::ofstream output(log,std::ios::app); output<<"Timeout status="<<std::string(CT2A(m_status,CP_UTF8))<<'\n'; output.close();
        finish("FAIL timeout"); return;
    }
    if(m_alaskaSmokeStep==3) {
        if(!m_s102Frame) return;
        Invalidate(FALSE); UpdateWindow();
        if(!check(m_s102CompositionStatus.Find(L"pixels displayed")>=0,
            "Actual converted S101 and NOAA S102 compose in verified coverage")) return;
        uint64_t changed=0;
        if(m_s102SmokeReference.size()==std::size_t(m_presentWidth)*m_presentHeight*4)
            for(std::size_t p=0;p<m_s102SmokeReference.size();p+=4)
                changed+=std::memcmp(m_s102SmokeReference.data()+p,m_presentBits+p,4)!=0;
        if(!check(changed>1000,"F8 visibly changes chart pixels with the actual NOAA grid")) return;
        const auto hits=m_s102CompositeHits,misses=m_s102CompositeMisses;
        const std::vector<unsigned char> same(m_presentBits,m_presentBits+std::size_t(m_presentWidth)*m_presentHeight*4);
        const auto repaintStarted=std::chrono::steady_clock::now();
        Invalidate(FALSE); UpdateWindow(); Invalidate(FALSE); UpdateWindow();
        check(true,("COMPOSITE_REPAINT two_paints_ms="+std::to_string(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-repaintStarted).count())).c_str());
        if(!check(m_s102CompositeHits>=hits+2 && m_s102CompositeMisses==misses &&
            std::memcmp(same.data(),m_presentBits,same.size())==0,"Unchanged repaints reuse identical composition pixels")) return;
        const auto beforeDirty=m_s102CompositeMisses;
        m_frameDirty=true; Invalidate(FALSE); UpdateWindow();
        if(!check(m_s102CompositeMisses>beforeDirty,"Dirty S101 base invalidates cached composition")) return;
        if(!check(capture(L"alaska-composition-visible.bmp"),"Visible grid and preserved coastline captured")) return;
        finish("PASS"); return;
    }
    if(!m_sceneLoaded || m_scenePreparation || m_sceneReloadTimer) return;
    if(m_alaskaSmokeStep==2 && m_traceSceneId<=m_alaskaSmokeScene) return;
    uint32_t size=0; nxGetSceneInfo(m_context,nullptr,0,&size); std::vector<char> info((std::max)(size,1u));
    if(!check(nxGetSceneInfo(m_context,info.data(),uint32_t(info.size()),&size)==NX_OK,"Auto scene exposes committed diagnostics")) return;
    { std::ofstream output(m_settingsPath.parent_path()/(m_alaskaSmokeStep==1?L"alaska-saved-scene.json":L"alaska-southeast-scene.json")); output<<info.data(); }
    const auto expected=m_sources.UsesRegistry() && m_alaskaSmokeStep==1 && m_savedLongitude>0?"101KR":"101US";
    if(!check(std::string(info.data()).find(expected)!=std::string::npos,"Expected country cells committed automatically without R")) return;
    if(m_alaskaSmokeStep==1) {
        if(!check(capture(L"alaska-saved-view.bmp"),"Saved Alaska viewport rendered")) return;
        m_alaskaSmokeScene=m_traceSceneId;
        OnS102Alaska(); if(m_s102Enabled) OnToggleS102(); // Inspect S101 on its own.
        m_alaskaSmokeStep=2; m_alaskaSmokeDeadline=GetTickCount64()+60000; return;
    }
    if(!check(std::abs(m_loadedSceneScale-120000)<1 && capture(L"alaska-southeast.bmp"),
        "Alaska command schedules and renders new S101 cells with S102 hidden")) return;
    m_s102SmokeReference.assign(m_presentBits,m_presentBits+std::size_t(m_presentWidth)*m_presentHeight*4);
    OnToggleS102(); RedrawMap(); m_alaskaSmokeStep=3; m_alaskaSmokeDeadline=GetTickCount64()+60000;
}