void CS100ViewerView::RunS104Smoke()
{
    static std::vector<ViewerGridSource> savedGridSources;
    static bool running=false;if(running)return;
    struct Guard {bool& value;Guard(bool& v):value(v){value=true;}~Guard(){value=false;}} guard(running);

    const auto path=m_settingsPath.parent_path()/L"s104-viewer-smoke.txt";
    static uint64_t rawMapHash=0;static NxS102PlanarRenderView rawMapView{};
    const auto frameHash=[&](){uint64_t hash=1469598103934665603ULL;
        if(m_s102Frame)for(auto value:m_s102Frame->pixels){hash^=value;hash*=1099511628211ULL;}return hash;};
    const auto finish=[&](const char* text){std::ofstream out(path,std::ios::app);out<<text<<'\n';out.close();KillTimer(11);GetParentFrame()->PostMessage(WM_CLOSE);};
    const auto check=[&](bool ok,const char* text){std::ofstream out(path,std::ios::app);out<<(ok?"PASS ":"FAIL ")<<text<<'\n';out.close();if(!ok)finish("FAIL");return ok;};
    if(!m_s104SmokeStep) {
        {std::ofstream out(path);out<<"S104 Viewer public-API integration regression\n";}
        m_s104SmokeDeadline=GetTickCount64()+90000;
        const auto keys=::LoadAccelerators(AfxGetResourceHandle(),MAKEINTRESOURCE(IDR_MAINFRAME));
        MSG message{};message.hwnd=GetSafeHwnd();message.message=WM_KEYDOWN;message.wParam=VK_F6;message.lParam=1;
        if(!check(keys && AfxGetApp()->PreTranslateMessage(&message) && m_s104Dialog && m_s104Dialog->IsWindowVisible(),
            "App pretranslation handles F6 before Ribbon key tips and opens S104"))return;
        message.lParam=(LPARAM(1)<<30)|1;
        if(!check(AfxGetApp()->PreTranslateMessage(&message) && m_s104Dialog->IsWindowVisible(),
            "Held F6 repeat is consumed without toggling the dialog"))return;
        message.message=WM_KEYUP;message.lParam=(LPARAM(3)<<30)|1;
        if(!check(AfxGetApp()->PreTranslateMessage(&message),"F6 key-up is consumed before Ribbon/menu handling"))return;
        message.hwnd=m_s104Dialog->times_.GetSafeHwnd();message.message=WM_SYSKEYDOWN;message.lParam=1;
        if(!check(AfxGetApp()->PreTranslateMessage(&message) && !m_s104Dialog->IsWindowVisible(),
            "System F6 from a modeless child toggles S104 through the same command"))return;
        message.message=WM_SYSKEYUP;message.lParam=(LPARAM(3)<<30)|1;
        if(!check(AfxGetApp()->PreTranslateMessage(&message),"System F6 key-up cannot activate Ribbon key tips"))return;
        message.hwnd=GetSafeHwnd();message.message=WM_SYSKEYDOWN;message.lParam=1;
        if(!check(AfxGetApp()->PreTranslateMessage(&message) && m_s104Dialog->IsWindowVisible(),
            "Subsequent F6 reopens the same S104 dialog"))return;
        message.message=WM_SYSKEYUP;message.lParam=(LPARAM(3)<<30)|1;
        AfxGetApp()->PreTranslateMessage(&message);
        m_s104SmokeStep=1;return;
    }
    if(GetTickCount64()>m_s104SmokeDeadline){
        std::ofstream out(path,std::ios::app);out<<"TIMEOUT step="<<m_s104SmokeStep<<" pending="<<m_s104Pending
            <<" epoch="<<m_s102Epoch<<" serial="<<m_s102Serial<<" frame="<<bool(m_s102Frame)<<" request_valid="<<m_s102RequestValid
            <<" frame_epoch="<<(m_s102Frame?m_s102Frame->request.epoch:0)<<" frame_serial="<<(m_s102Frame?m_s102Frame->request.serial:0)<<" water_time="<<m_s104Time;
        const int size=WideCharToMultiByte(CP_UTF8,0,m_s102Status.GetString(),m_s102Status.GetLength(),nullptr,0,nullptr,nullptr);
        std::string status(size,'\0');if(size)WideCharToMultiByte(CP_UTF8,0,m_s102Status.GetString(),m_s102Status.GetLength(),status.data(),size,nullptr,nullptr);
        out<<" status="<<status<<"\n";out.close();finish("FAIL timeout");return;
    }
    if(m_s104Pending)return;
    if(m_s104SmokeStep==1) {
        if(!check(m_s104Ready && m_s104Datasets.size()==4 && m_s104Times.size()==180 &&
            m_s104Dialog && m_s104Dialog->IsWindowVisible(),"Actual four datasets and 180 UTC times populate modeless dialog"))return;
        if(!check(m_savedS104Time && m_s104Time==m_savedS104Time,"Saved valid UTC selection restored from settings"))return;
        if(wcsstr(GetCommandLineW(),L"--s104-time-probe")) {
            int choice=-1;for(size_t i=0;i<m_s104Datasets.size();++i)
                if(Wide(m_s104Datasets[i].info.file_name)==L"104US004SC1BO_20251217T12Z.h5")choice=int(i)+1;
            if(!check(choice>0,"Reported BO dataset exists in the actual dialog"))return;
            m_s104Dialog->datasets_.SetCurSel(choice);
            m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46101,CBN_SELCHANGE),LPARAM(m_s104Dialog->datasets_.GetSafeHwnd()));
            m_s104Dialog->times_.SetCurSel(0);
            m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46102,CBN_SELCHANGE),LPARAM(m_s104Dialog->times_.GetSafeHwnd()));
            m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46105,BN_CLICKED),LPARAM(m_s104Dialog->GetDlgItem(46105)->GetSafeHwnd()));
            m_s104SmokeStep=30;return;
        }
        OnS104Action(S104MoveToData,0);m_s104SmokeStep=2;return;
    }
    if(m_s104SmokeStep==2) {
        if(!check(m_s104LastStatus==NX_OK && m_s104LastValue.dataset_index==0 &&
            m_s104LastValue.uncertainty_source==NX_S104_UNCERTAINTY_NONE && std::isnan(m_s104LastValue.uncertainty_meters),
            "Data-location action moves map and queries raw level with unknown uncertainty"))return;
        m_s104SmokeSave=true;m_s104Dialog->times_.SetCurSel(0);
        m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46102,CBN_SELCHANGE),LPARAM(m_s104Dialog->times_.GetSafeHwnd()));
        m_s104SmokeSave=false;
        std::ifstream input(m_settingsPath);std::string contents((std::istreambuf_iterator<char>(input)),{});
        if(!check(contents.find("S104_time_unix_seconds="+std::to_string(m_s104Times.front()))!=std::string::npos,
            "Time change persists Unix UTC seconds without rewriting configured source paths"))return;
        {std::istringstream saved(contents);std::string row,section;unsigned times=0;bool correct=true;
            while(std::getline(saved,row)){row=Trim(row);if(row.empty())continue;
                if(row.front()=='#'){correct=false;continue;}
                if(row.front()=='['&&row.back()==']'){section=row.substr(1,row.size()-2);continue;}
                const auto split=row.find('=');if(split==std::string::npos)continue;
                const auto key=Trim(row.substr(0,split));
                if(key.compare(0,5,"S104_")==0){correct=correct&&section=="S104";if(key=="S104_time_unix_seconds")++times;}
            }
            if(!check(correct&&times==1,"S104 settings and saved UTC remain exclusively in [S104], without comments or duplicate time"))return;}
        m_s104SmokeStep=3;return;
    }
    if(m_s104SmokeStep==3) {
        if(!check(m_s104LastStatus==NX_OK && m_s104LastValue.sampled_time_unix_seconds==m_s104Times.front(),"Time selection re-queries last coordinate"))return;
        CRect client;GetClientRect(&client);const CPoint point(client.Width()/2,client.Height()/2);
        const auto serial=m_s104Serial;HandleDepthKey('G',0x4000,point);
        if(!check(m_s104Serial==serial,"G autorepeat does not enqueue duplicate jobs"))return;
        m_depthSource=1;m_s101DepthStatus=L"S101 independent result";
        HandleDepthKey('G',0,point);m_s104SmokeStep=4;return;
    }
    if(m_s104SmokeStep==4) {
        if(!check(m_s104LastStatus==NX_OK && m_depthSource==1 && m_s101DepthStatus==L"S101 independent result",
            "G maps screen coordinate and preserves D/F result channel"))return;
        QueueS104(129,35);m_s104SmokeStep=5;return;
    }
    if(m_s104SmokeStep==5) {
        if(!check(m_s104LastStatus==NX_ERROR_NOT_FOUND && m_s104LastValue.status==NX_S104_QUERY_OUTSIDE_COVERAGE &&
            m_s104Status.Find(L"로컬 S-104")>=0,"Outside coverage is explicit and does not display stale water level"))return;
        const auto& info=m_s104Datasets[2].info;QueueS104(info.origin_longitude_degrees,info.origin_latitude_degrees);m_s104SmokeStep=6;return;
    }
    if(m_s104SmokeStep==6) {
        if(!check(m_s104LastStatus==NX_ERROR_NOT_FOUND && m_s104LastValue.status==NX_S104_QUERY_NO_DATA,
            "Land/fill sample is distinguished from outside coverage"))return;
        const auto& info=m_s104Datasets[0].info;QueueS104(129,35);QueueS104(info.origin_longitude_degrees,info.origin_latitude_degrees);
        QueueS102Depth(-133.793234121581,54.6044032261918);m_s104SmokeStep=7;return;
    }
    if(m_s104SmokeStep==7) {
        if(m_s102DepthPending)return;
        if(!check(m_s104LastStatus==NX_OK && std::abs(m_s104LastValue.water_level_meters-1.090000033378601)<1e-8 &&
            m_lastS102DepthStatus==NX_OK && std::abs(m_lastS102Depth.depth_meters-248.54)<.01,
            "Latest S104 request wins; S102 and S104 workers share serialized HDF5 access"))return;
        if(!check(m_s104Status.Find(L"수위:")>=0 && m_s104Status.Find(L"미상")>=0,
            "Korean water-level/trend/uncertainty result is populated"))return;
        // Capture the actual modeless dialog for visual QA.
        auto* window=m_s104Dialog.get();window->Invalidate();window->UpdateWindow();
        CRect rect;window->GetWindowRect(&rect);CWindowDC source(window);HDC memory=CreateCompatibleDC(source);
        BITMAPINFO bitmap{};bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bitmap.bmiHeader.biWidth=rect.Width();
        bitmap.bmiHeader.biHeight=-rect.Height();bitmap.bmiHeader.biPlanes=1;bitmap.bmiHeader.biBitCount=32;
        void* pixels=nullptr;HBITMAP dib=CreateDIBSection(memory,&bitmap,DIB_RGB_COLORS,&pixels,nullptr,0);
        if(!check(memory && dib && pixels,"Dialog capture allocated"))return;
        HGDIOBJ old=SelectObject(memory,dib);BitBlt(memory,0,0,rect.Width(),rect.Height(),source,0,0,SRCCOPY);
        BITMAPFILEHEADER header{};header.bfType=0x4d42;header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER);
        const auto bytes=std::streamsize(rect.Width())*rect.Height()*4;header.bfSize=header.bfOffBits+DWORD(bytes);
        {std::ofstream out(m_settingsPath.parent_path()/L"s104-dialog.bmp",std::ios::binary);
            out.write(reinterpret_cast<const char*>(&header),sizeof(header));out.write(reinterpret_cast<const char*>(&bitmap.bmiHeader),sizeof(bitmap.bmiHeader));out.write(static_cast<const char*>(pixels),bytes);}
        SelectObject(memory,old);DeleteObject(dib);DeleteDC(memory);
        m_s104Dialog->ShowWindow(SW_HIDE);ShowS104(false);
        if(!check(m_s104Dialog->IsWindowVisible(),"Hidden query dialog reopens without discarding loaded metadata"))return;
        ReloadS104();m_s104SmokeStep=8;return;
    }
    if(m_s104SmokeStep==8) {
        if(!check(m_s104Ready && m_s104Datasets.size()==4,"Forecast reload recreates owner-thread layer and UTC choices"))return;
        m_s104SmokeRoot=m_sources.s104Root;savedGridSources=m_sources.gridSources["S104"];CloseS104();m_sources.s104Root=m_settingsPath.parent_path()/L"missing-s104-root";
        for(auto& source:m_sources.gridSources["S104"])source.path=(m_sources.s104Root/L"CATALOG.XML").u8string();
        ShowS104(false);m_s104SmokeStep=9;return;
    }
    if(m_s104SmokeStep==9) {
        if(!check(!m_s104Ready && m_s104LastStatus==NX_ERROR_IO && m_context,
            "Missing catalogue reports IO without closing the map"))return;
        CloseS104();m_sources.s104Root=m_s104SmokeRoot;m_sources.gridSources["S104"]=savedGridSources;ShowS104(false);m_s104SmokeStep=10;return;
    }
    if(m_s104SmokeStep==10) {
        if(!check(m_s104Ready,"S104 opens again after configuration failure"))return;
        const auto& info=m_s104Datasets[0].info;QueueS104(info.origin_longitude_degrees,info.origin_latitude_degrees);CloseS104();
        if(!check(!m_s104Worker && !m_s104Dialog,"Close joins outstanding work and destroys dialog safely"))return;
        if(wcsstr(GetCommandLineW(),L"--s104-adjustment-smoke")) {
            ShowS104(false);m_s104SmokeStep=11;return;
        }
        finish("PASS");
    }
    if(m_s104SmokeStep==11) {
        if(!check(m_s104Ready && !m_s104Adjust && m_s104Dialog->adjustment_.GetCheck()==BST_UNCHECKED,
            "Numerical WLA is off by default"))return;
        m_s104Dialog->adjustment_.SetCheck(BST_CHECKED);
        m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46130,BN_CLICKED));
        QueueS104(-79.95,32.55);m_s104SmokeStep=12;return;
    }
    if(m_s104SmokeStep==12) {
        if(!check(m_s104AdjustmentStatus==NX_OK && std::abs(m_s104Adjustment.original_depth_meters-12.319999694824219)<1e-8 &&
            std::abs(m_s104Adjustment.water_level_meters-1.0099999904632568)<1e-8 &&
            std::abs(m_s104Adjustment.adjusted_depth_meters-13.329999685287476)<1e-8 &&
            m_s104Adjustment.flags==3 && m_s104Status.Find(L"참고 보정값")>=0,
            "Actual S102 12.32m plus S104 1.01m displays nominal 13.33m with explicit unknown quality/epoch"))return;
        CString controlText;m_s104Dialog->GetDlgItem(46120)->GetWindowText(controlText);
        if(!check(controlText.Find(L"13.33")>=0 && controlText.Find(L"참고 보정값")>=0,
            "Actual dialog edit control contains computed depth and quality notice"))return;
        // Capture the actual modeless dialog for visual QA.
        auto* window=m_s104Dialog.get();window->Invalidate();window->UpdateWindow();
        CRect rect;window->GetWindowRect(&rect);CWindowDC source(window);HDC memory=CreateCompatibleDC(source);
        BITMAPINFO bitmap{};bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bitmap.bmiHeader.biWidth=rect.Width();
        bitmap.bmiHeader.biHeight=-rect.Height();bitmap.bmiHeader.biPlanes=1;bitmap.bmiHeader.biBitCount=32;
        void* pixels=nullptr;HBITMAP dib=CreateDIBSection(memory,&bitmap,DIB_RGB_COLORS,&pixels,nullptr,0);
        if(!check(memory && dib && pixels,"Dialog capture allocated"))return;
        HGDIOBJ old=SelectObject(memory,dib);BitBlt(memory,0,0,rect.Width(),rect.Height(),source,0,0,SRCCOPY);
        BITMAPFILEHEADER header{};header.bfType=0x4d42;header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER);
        const auto bytes=std::streamsize(rect.Width())*rect.Height()*4;header.bfSize=header.bfOffBits+DWORD(bytes);
        {std::ofstream out(m_settingsPath.parent_path()/L"s104-adjustment.bmp",std::ios::binary);
            out.write(reinterpret_cast<const char*>(&header),sizeof(header));out.write(reinterpret_cast<const char*>(&bitmap.bmiHeader),sizeof(bitmap.bmiHeader));out.write(static_cast<const char*>(pixels),bytes);}
        SelectObject(memory,old);DeleteObject(dib);DeleteDC(memory);
        m_s104Dialog->strict_.SetCheck(BST_CHECKED);
        m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46131,BN_CLICKED));
        m_s104SmokeStep=13;return;
    }
    if(m_s104SmokeStep==13) {
        if(!check(m_s104AdjustmentStatus==NX_ERROR_NOT_FOUND && m_s104Adjustment.status==NX_S104_ADJUST_EPOCH_UNKNOWN &&
            std::isnan(m_s104Adjustment.adjusted_depth_meters) && m_s104Status.Find(L"보정하지 않음")>=0,
            "Strict Viewer mode rejects unconfirmed epoch and clears adjusted value"))return;
        m_s104Dialog->strict_.SetCheck(BST_UNCHECKED);
        m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46131,BN_CLICKED));
        m_s104SmokeStep=14;return;
    }
    if(m_s104SmokeStep==14) {
        if(!check(m_s104AdjustmentStatus==NX_OK,"Nominal calculation retries after strict refusal"))return;
        m_s104Dialog->adjustment_.SetCheck(BST_UNCHECKED);
        m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46130,BN_CLICKED));
        m_s104SmokeStep=15;return;
    }
    if(m_s104SmokeStep==15) {
        if(!check(!m_s104Adjust && m_s104LastStatus==NX_OK && m_s104Status.Find(L"보정 수심:")<0,
            "Disabling WLA returns to unchanged raw S104 query channel"))return;
        m_s104Adjust=true;QueueS104(-79.95,32.55);CloseS104();
        if(!check(!m_s104Worker && !m_s104Dialog,"Close safely cleans up both S102/S104 handles during adjustment"))return;
        if(wcsstr(GetCommandLineW(),L"--s104-map-smoke")) {
            m_s104Adjust=false;ShowS104(false);m_s104SmokeDeadline=GetTickCount64()+90000;
            m_s104SmokeStep=16;return;
        }
        finish("PASS");
    }
    if(m_s104SmokeStep==16) {
        if(!m_s104Ready)return;
        NxDepthPortrayalSettings settings{sizeof(settings)};
        nxGetDepthPortrayalSettings(m_context,&settings);settings.four_shades=0;
        settings.safety_contour_meters=13;settings.shallow_contour_meters=5;settings.deep_contour_meters=30;
        if(!check(nxSetDepthPortrayalSettings(m_context,&settings)==NX_OK,"Map test uses explicit 13m colour threshold"))return;
        nxSetDisplayScale(m_context,5000);nxSetViewCenter(m_context,-79.95,32.55);
        if(!m_s102Enabled)OnToggleS102();ResetS102Settings();RedrawMap();ScheduleSceneReload(false,true);
        m_s104SmokeStep=17;return;
    }
    if(m_s104SmokeStep==17) {
        if(!m_s102Frame || m_s102Frame->request.epoch!=m_s102Epoch || m_s102Frame->request.serial!=m_s102Serial)return;
        if(!check(!m_s104Map && !m_s102Frame->request.adjustMap && m_s102Frame->report.painted_pixels>0,
            "Map adjustment is off by default and raw S102 frame is available"))return;
        rawMapHash=frameHash();rawMapView=m_s102Frame->request.view;m_s104Dialog->map_.SetCheck(BST_CHECKED);
        m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46132,BN_CLICKED));
        m_s104SmokeDeadline=GetTickCount64()+90000;m_s104SmokeStep=18;return;
    }
    if(m_s104SmokeStep==18) {
        if(!m_s102Frame || m_s102Frame->request.epoch!=m_s102Epoch || m_s102Frame->request.serial!=m_s102Serial)return;
        if(!check(m_s104Map && m_s102Frame->request.adjustMap && m_s102Frame->adjustment.applied_count>0 &&
            m_s102Frame->adjustment.unconfirmed_count>0 && (std::memcmp(&rawMapView,&m_s102Frame->request.view,sizeof(rawMapView))!=0 || frameHash()!=rawMapHash) && m_s102Status.Find(L"등심선")>=0,
            "Real S104 changes Viewer PC colour frame with explicit unconfirmed quality and original-contour notice"))return;
        // Capture the actual modeless dialog for visual QA.
        auto* window=m_s104Dialog.get();window->Invalidate();window->UpdateWindow();
        CRect rect;window->GetWindowRect(&rect);CWindowDC source(window);HDC memory=CreateCompatibleDC(source);
        BITMAPINFO bitmap{};bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bitmap.bmiHeader.biWidth=rect.Width();
        bitmap.bmiHeader.biHeight=-rect.Height();bitmap.bmiHeader.biPlanes=1;bitmap.bmiHeader.biBitCount=32;
        void* pixels=nullptr;HBITMAP dib=CreateDIBSection(memory,&bitmap,DIB_RGB_COLORS,&pixels,nullptr,0);
        if(!check(memory && dib && pixels,"Dialog capture allocated"))return;
        HGDIOBJ old=SelectObject(memory,dib);BitBlt(memory,0,0,rect.Width(),rect.Height(),source,0,0,SRCCOPY);
        BITMAPFILEHEADER header{};header.bfType=0x4d42;header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER);
        const auto bytes=std::streamsize(rect.Width())*rect.Height()*4;header.bfSize=header.bfOffBits+DWORD(bytes);
        {std::ofstream out(m_settingsPath.parent_path()/L"s104-map-dialog.bmp",std::ios::binary);
            out.write(reinterpret_cast<const char*>(&header),sizeof(header));out.write(reinterpret_cast<const char*>(&bitmap.bmiHeader),sizeof(bitmap.bmiHeader));out.write(static_cast<const char*>(pixels),bytes);}
        SelectObject(memory,old);DeleteObject(dib);DeleteDC(memory);

        {std::ofstream out(path,std::ios::app);CStringA text(CW2A(m_s102CompositionStatus,CP_UTF8));out<<"COMPOSITION "<<text.GetString()<<"\n";}
        if(m_presentBits && m_presentWidth>0 && m_presentHeight>0) {
            const int width=m_presentWidth,height=m_presentHeight;const auto bytes=std::streamsize(width)*height*4;
            BITMAPFILEHEADER h{};h.bfType=0x4d42;h.bfOffBits=sizeof(h)+sizeof(BITMAPINFOHEADER);h.bfSize=h.bfOffBits+DWORD(bytes);
            BITMAPINFOHEADER info{};info.biSize=sizeof(info);info.biWidth=width;info.biHeight=-height;info.biPlanes=1;info.biBitCount=32;
            std::ofstream out(m_settingsPath.parent_path()/L"s104-map-view.bmp",std::ios::binary);
            out.write(reinterpret_cast<const char*>(&h),sizeof(h));out.write(reinterpret_cast<const char*>(&info),sizeof(info));out.write(reinterpret_cast<const char*>(m_presentBits),bytes);
        }
        m_s104Dialog->strict_.SetCheck(BST_CHECKED);
        m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46131,BN_CLICKED));m_s104SmokeDeadline=GetTickCount64()+90000;m_s104SmokeStep=19;return;
    }
    if(m_s104SmokeStep==19) {
        if(!m_s102Frame || m_s102Frame->request.epoch!=m_s102Epoch || m_s102Frame->request.serial!=m_s102Serial)return;
        if(!check(m_s102Frame->request.strict && m_s102Frame->adjustment.applied_count==0 && m_s102Frame->adjustment.rejected_count>0 &&
            (std::memcmp(&rawMapView,&m_s102Frame->request.view,sizeof(rawMapView))!=0 || frameHash()==rawMapHash),
            "Strict map rejects unconfirmed samples; unchanged camera reproduces original PC colours"))return;
        m_s104Dialog->times_.SetCurSel(1);m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46102,CBN_SELCHANGE),LPARAM(m_s104Dialog->times_.GetSafeHwnd()));
        m_s104Dialog->times_.SetCurSel(2);m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46102,CBN_SELCHANGE),LPARAM(m_s104Dialog->times_.GetSafeHwnd()));
        m_s104SmokeDeadline=GetTickCount64()+90000;m_s104SmokeStep=20;return;
    }
    if(m_s104SmokeStep==20) {
        if(!m_s102Frame || m_s102Frame->request.epoch!=m_s102Epoch || m_s102Frame->request.serial!=m_s102Serial)return;
        if(!check(m_s102Frame->request.waterTime==m_s104Times[2] && m_s102Frame->request.serial==m_s102Serial,
            "Rapid time changes publish only latest selected-time map frame"))return;
        rawMapHash=frameHash();rawMapView=m_s102Frame->request.view;
        m_s104Dialog->map_.SetCheck(BST_UNCHECKED);m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46132,BN_CLICKED));
        m_s104SmokeDeadline=GetTickCount64()+90000;m_s104SmokeStep=21;return;
    }
    if(m_s104SmokeStep==21) {
        if(!m_s102Frame || m_s102Frame->request.epoch!=m_s102Epoch || m_s102Frame->request.serial!=m_s102Serial)return;
        {std::ofstream out(path,std::ios::app);out<<"FRAME_RESTORE camera_equal="<<(std::memcmp(&rawMapView,&m_s102Frame->request.view,sizeof(rawMapView))==0)
            <<" raw_size="<<rawMapView.width<<"x"<<rawMapView.height<<" current_size="<<m_s102Frame->request.view.width<<"x"<<m_s102Frame->request.view.height<<"\n";}
        if(!check(!m_s104Map && !m_s102Frame->request.adjustMap && m_s102Frame->adjustment.point_count==0 &&
            (std::memcmp(&rawMapView,&m_s102Frame->request.view,sizeof(rawMapView))!=0 || frameHash()==rawMapHash),
            "Disabling map adjustment restores raw rendering; matching camera is bitwise identical"))return;
        m_s104Dialog->map_.SetCheck(BST_CHECKED);m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46132,BN_CLICKED));
        CloseS102();CloseS104();
        if(!check(!m_s102Worker && !m_s104Worker,"Closing during adjusted render releases owner-thread S102 and S104 handles"))return;
        finish("PASS");
    }

    if(m_s104SmokeStep==30) {
        if(!check(m_s104LastStatus==NX_OK && m_s104LastValue.dataset_index==m_s104Datasets[size_t(m_s104DatasetChoice-1)].info.dataset_index &&
            std::abs(m_s104Latitude-32.55)<1e-7 && std::abs(m_s104Longitude+79.95)<1e-7,
            "Select BO and Move to data queries the reported location"))return;
        m_s104Dialog->adjustment_.SetCheck(BST_CHECKED);
        m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46130,BN_CLICKED),LPARAM(m_s104Dialog->adjustment_.GetSafeHwnd()));
        m_s104SmokeStep=31;return;
    }
    if(m_s104SmokeStep==31) {
        CString text;m_s104Dialog->GetDlgItem(46120)->GetWindowText(text);
        if(!check(m_s104AdjustmentStatus==NX_OK && m_s104Time==1765976400 &&
            std::abs(m_s104Adjustment.adjusted_depth_meters-13.33)<.005 && text.Find(L"13.33")>=0 && text.Find(L"+1.01")>=0,
            "13Z actual edit control shows original 12.32m plus 1.01m = 13.33m"))return;
        {const int bytes=WideCharToMultiByte(CP_UTF8,0,text.GetString(),text.GetLength(),nullptr,0,nullptr,nullptr);
            std::string utf8(bytes,'\0');WideCharToMultiByte(CP_UTF8,0,text.GetString(),text.GetLength(),utf8.data(),bytes,nullptr,nullptr);
            std::ofstream out(m_settingsPath.parent_path()/L"s104-time-13Z.txt",std::ios::binary);out<<utf8;}
        m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46104,BN_CLICKED),LPARAM(m_s104Dialog->GetDlgItem(46104)->GetSafeHwnd()));
        m_s104SmokeStep=32;return;
    }
    if(m_s104SmokeStep==32) {
        CString text;m_s104Dialog->GetDlgItem(46120)->GetWindowText(text);
        if(!check(m_s104AdjustmentStatus==NX_OK && m_s104Time==1765980000 &&
            std::abs(m_s104Adjustment.original_depth_meters-12.32)<.005 &&
            std::abs(m_s104Adjustment.water_level_meters-.65)<.005 && std::abs(m_s104Adjustment.adjusted_depth_meters-12.97)<.005 &&
            text.Find(L"12.97")>=0 && text.Find(L"+0.65")>=0 && text.Find(L"14:00:00")>=0 && text.Find(L"13.33")<0,
            "Next button updates actual edit control to 14Z: 12.32m + 0.65m = 12.97m; old result gone"))return;
        {const int bytes=WideCharToMultiByte(CP_UTF8,0,text.GetString(),text.GetLength(),nullptr,0,nullptr,nullptr);
            std::string utf8(bytes,'\0');WideCharToMultiByte(CP_UTF8,0,text.GetString(),text.GetLength(),utf8.data(),bytes,nullptr,nullptr);
            std::ofstream out(m_settingsPath.parent_path()/L"s104-time-14Z.txt",std::ios::binary);out<<utf8;}
        // Capture the actual modeless dialog for visual QA.
        auto* window=m_s104Dialog.get();window->Invalidate();window->UpdateWindow();
        CRect rect;window->GetWindowRect(&rect);CWindowDC source(window);HDC memory=CreateCompatibleDC(source);
        BITMAPINFO bitmap{};bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bitmap.bmiHeader.biWidth=rect.Width();
        bitmap.bmiHeader.biHeight=-rect.Height();bitmap.bmiHeader.biPlanes=1;bitmap.bmiHeader.biBitCount=32;
        void* pixels=nullptr;HBITMAP dib=CreateDIBSection(memory,&bitmap,DIB_RGB_COLORS,&pixels,nullptr,0);
        if(!check(memory && dib && pixels,"Dialog capture allocated"))return;
        HGDIOBJ old=SelectObject(memory,dib);BitBlt(memory,0,0,rect.Width(),rect.Height(),source,0,0,SRCCOPY);
        BITMAPFILEHEADER header{};header.bfType=0x4d42;header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER);
        const auto bytes=std::streamsize(rect.Width())*rect.Height()*4;header.bfSize=header.bfOffBits+DWORD(bytes);
        {std::ofstream out(m_settingsPath.parent_path()/L"s104-time-14Z.bmp",std::ios::binary);
            out.write(reinterpret_cast<const char*>(&header),sizeof(header));out.write(reinterpret_cast<const char*>(&bitmap.bmiHeader),sizeof(bitmap.bmiHeader));out.write(static_cast<const char*>(pixels),bytes);}
        SelectObject(memory,old);DeleteObject(dib);DeleteDC(memory);

        if(wcsstr(GetCommandLineW(),L"--s104-coherent-smoke")) {
            m_s104Dialog->map_.SetCheck(BST_CHECKED);m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46132,BN_CLICKED));
            m_s104SmokeDeadline=GetTickCount64()+120000;m_s104SmokeStep=60;return;
        }
        if(wcsstr(GetCommandLineW(),L"--s104-time-policy-smoke")) {
            m_s104Dialog->duration_.SetCurSel(2);
            m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46134,CBN_SELCHANGE),LPARAM(m_s104Dialog->duration_.GetSafeHwnd()));
            m_s104Dialog->map_.SetCheck(BST_CHECKED);m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46132,BN_CLICKED));
            m_s104SmokeDeadline=GetTickCount64()+90000;m_s104SmokeStep=40;return;
        }
        finish("PASS");return;
    }
    if(m_s104SmokeStep==40) {
        if(!m_s102Frame || m_s102Frame->request.epoch!=m_s102Epoch || m_s102Frame->request.serial!=m_s102Serial)return;
        if(!check(m_s104RangeHours==3 && m_s104AdjustmentStatus==NX_OK &&
            m_s104Adjustment.end_time_unix_seconds-m_s104Adjustment.begin_time_unix_seconds==10800 &&
            m_s104Adjustment.sample_count>=4 && m_s102Frame->request.waterEndTime-m_s102Frame->request.waterTime==10800 &&
            m_s102Frame->adjustment.applied_count>0,"Actual duration control sends range-minimum policy to query and map worker"))return;
        m_s104Dialog->current_.SetCheck(BST_CHECKED);m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46133,BN_CLICKED));
        m_s104SmokeDeadline=GetTickCount64()+90000;m_s104SmokeStep=41;return;
    }
    if(m_s104SmokeStep==41) {
        if(!m_s102Frame || m_s102Frame->request.epoch!=m_s102Epoch || m_s102Frame->request.serial!=m_s102Serial)return;
        if(!check(m_s104CurrentTime && !m_s104Dialog->times_.IsWindowEnabled() &&
            std::abs(double(m_s104Time-S104CurrentUtc()))<65 && m_s104AdjustmentStatus==NX_ERROR_NOT_FOUND &&
            m_s104Adjustment.status==NX_S104_ADJUST_OUTSIDE_TIME && m_s102Frame->adjustment.applied_count==0,
            "Current UTC disables manual time; expired forecast does not extrapolate or paint adjusted values"))return;
        SaveViewerView();
        {std::ifstream in(m_settingsPath,std::ios::binary);std::string text((std::istreambuf_iterator<char>(in)),{});
            if(!check(text.find("S104_time_unix_seconds=1765980000")!=std::string::npos,"Saving current-UTC mode preserves the last manual UTC selection"))return;}
        m_s104Dialog->current_.SetCheck(BST_UNCHECKED);m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46133,BN_CLICKED));
        m_s104Dialog->duration_.SetCurSel(0);
        m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46134,CBN_SELCHANGE),LPARAM(m_s104Dialog->duration_.GetSafeHwnd()));
        m_s104SmokeDeadline=GetTickCount64()+90000;m_s104SmokeStep=42;return;
    }
    if(m_s104SmokeStep==42) {
        if(!m_s102Frame || m_s102Frame->request.epoch!=m_s102Epoch || m_s102Frame->request.serial!=m_s102Serial)return;
        if(!check(!m_s104CurrentTime && m_s104RangeHours==0 && m_s104Dialog->times_.IsWindowEnabled() &&
            m_s104Time==1765980000 && m_s104AdjustmentStatus==NX_OK &&
            std::abs(m_s104Adjustment.adjusted_depth_meters-12.97)<.005 && m_s102Frame->adjustment.applied_count>0 &&
            m_s102Frame->request.waterEndTime==m_s102Frame->request.waterTime,
            "Manual time restores last selection and instantaneous corrected result after current/range policies"))return;
        CloseS102();CloseS104();finish("PASS");return;
    }

    if(m_s104SmokeStep==60) {
        if(!m_s102Frame || !m_s102Frame->surface || m_scenePreparation || !m_sceneLoaded ||
            m_s102Frame->request.epoch!=m_s102Epoch || m_s102Frame->request.serial!=m_s102Serial)return;
        Invalidate(FALSE);UpdateWindow();
        NxWaterLevelFeatureValue value{sizeof(value)};const auto status=nxGetWaterLevelFeatureValue(m_context,0,&value);
        if(status==NX_ERROR_NOT_READY)return;
        if(!check(status==NX_OK && m_s102Frame->surface->info.adjusted_points>0 &&
            m_s102CompositionStatus.Find(L"WLA:")>=0 && !m_s102Frame->lines.empty() && !m_s102Frame->quality.empty(),
            "Actual Viewer posts one coherent surface with official PC values, ESC lines and spatial status"))return;
        const auto text=WaterLevelDepthText(-79.95,32.55);
        if(!check(text.Find(L"12.97")>=0 && text.Find(L"0.65")>=0 && text.Find(L"14:00:00")>=0,
            "Viewer location query reports original/substituted depth, WLA depth, water source and UTC"))return;
        {std::ofstream out(path,std::ios::app);out<<"COHERENT native_points="<<m_s102Frame->surface->info.native_points
            <<" adjusted="<<m_s102Frame->surface->info.adjusted_points<<" source_count="<<m_s102Frame->surface->info.depth_source_count<<"\n";}
        if(m_presentBits && m_presentWidth>0 && m_presentHeight>0) {
            const auto bytes=std::streamsize(m_presentWidth)*m_presentHeight*4;
            BITMAPFILEHEADER h{};h.bfType=0x4d42;h.bfOffBits=sizeof(h)+sizeof(BITMAPINFOHEADER);h.bfSize=h.bfOffBits+DWORD(bytes);
            BITMAPINFOHEADER info{};info.biSize=sizeof(info);info.biWidth=m_presentWidth;info.biHeight=-LONG(m_presentHeight);info.biPlanes=1;info.biBitCount=32;
            std::ofstream out(m_settingsPath.parent_path()/L"s104-coherent-view.bmp",std::ios::binary);
            out.write(reinterpret_cast<const char*>(&h),sizeof(h));out.write(reinterpret_cast<const char*>(&info),sizeof(info));out.write(reinterpret_cast<const char*>(m_presentBits),bytes);
        }
        m_s104Dialog->map_.SetCheck(BST_UNCHECKED);m_s104Dialog->SendMessage(WM_COMMAND,MAKEWPARAM(46132,BN_CLICKED));
        m_s104SmokeStep=61;return;
    }
    if(m_s104SmokeStep==61) {
        NxWaterLevelFeatureValue value{sizeof(value)};
        if(!check(!m_s104Map && nxGetWaterLevelFeatureValue(m_context,0,&value)==NX_ERROR_NOT_READY,
            "Disabling WLA clears derived PC scene and restores original source scene"))return;
        CloseS102();CloseS104();finish("PASS");return;
    }

}
