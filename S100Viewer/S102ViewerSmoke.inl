#include "ViewerSourcePathsChecks.inl"
void CS100ViewerView::RunS102Smoke()
{
    const auto finish=[&](const char* result) {
        std::ofstream out(m_settingsPath.parent_path()/L"s102-viewer-smoke.txt",std::ios::app);
        out<<result<<'\n'; out.close();
        KillTimer(9);
        GetParentFrame()->PostMessage(WM_CLOSE);
    };
    const auto check=[&](bool ok,const char* message) {
        std::ofstream out(m_settingsPath.parent_path()/L"s102-viewer-smoke.txt",std::ios::app);
        out<<(ok?"PASS ":"FAIL ")<<message<<'\n'; out.close();
        if(!ok) finish("FAIL");
        return ok;
    };
    if(!m_s102SmokeStep) {
        m_s102SmokeDeadline=GetTickCount64()+60000;
        { std::ofstream out(m_settingsPath.parent_path()/L"s102-viewer-smoke.txt"); out<<"S100Viewer S-102 GUI regression\n"; }
        if(!check(ViewerSourcePathChecks(m_settingsPath.parent_path()),"Independent product roots, relative paths and legacy precedence")) return;
        if(wcsstr(GetCommandLineW(),L"--source-path-smoke")) {
            const auto fc=m_sources.s101Feature.u8string(),pc=m_sources.s101Portrayal.u8string();
            const auto base=m_sources.S101Catalogue().u8string(),update=m_sources.S101UpdateCatalogue().u8string();
            const auto permit=m_sources.s101Permit.u8string(),signature=m_sources.s101Signature.u8string();
            NxExchangeSceneOptions sources{}; sources.struct_size=sizeof(sources);
            sources.flags=NX_PROTECTED_OPEN_DEVELOPMENT_ALLOW_UNTRUSTED;
            sources.feature_catalogue_path=fc.c_str(); sources.portrayal_catalogue_path=pc.c_str();
            sources.base_catalogue_path=base.c_str();
            sources.update_catalogue_path=update.empty()?nullptr:update.c_str();
            sources.permit_path=permit.empty()?nullptr:permit.c_str();
            sources.permit_signature_path=signature.empty()?nullptr:signature.c_str();
            sources.credential_callback=&CredentialCallback; sources.credential_user_data=this;
            NxSoundingInfo sounding{sizeof(sounding)};
            const auto status=nxFindNearestExchangeSounding(m_context,&sources,128.96,35.05,1000000,&sounding);
            if(!check(status==NX_OK && std::isfinite(sounding.depth_meters),
                "S-101 sounding uses independently configured exchange and update directories")) return;
        }
        OnS102Alaska();
        if(!check(m_s102Enabled && m_s102Worker!=nullptr,"Alaska command enables the worker layer")) return;
        m_s102SmokeStep=1; return;
    }
    if(GetTickCount64()>m_s102SmokeDeadline) {
        std::ofstream out(m_settingsPath.parent_path()/L"s102-viewer-smoke.txt",std::ios::app);
        out<<"Timeout step="<<m_s102SmokeStep<<" status="<<std::string(CT2A(m_s102Status,CP_UTF8))<<'\n'; out.close();
        finish("FAIL timeout"); return;
    }
    if(m_s102SmokeStep>=6 && m_s102SmokeStep<=9) {
        if(m_s102DepthPending) return;
        if(m_s102SmokeStep==6) {
            if(!check(m_lastS102DepthStatus==NX_OK && std::abs(m_lastS102Depth.depth_meters-248.54)<1 &&
                m_depthSource==2 && m_s101DepthStatus.IsEmpty() && m_s102DepthStatus.Left(11)==L"S-102 grid:",
                "F selects only S-102 grid depth and ignores stale results after D")) return;
            OnToggleS102();
            QueueS102Depth(-133.793234121581,54.6044032261918);
            m_s102SmokeStep=7; return;
        }
        if(m_s102SmokeStep==7) {
            if(!check(!m_s102Enabled && m_lastS102DepthStatus==NX_OK &&
                std::abs(m_lastS102Depth.depth_meters-248.54)<.01,
                "S-102 depth query works with its overlay hidden and no displayed grids")) return;
            QueueS102Depth(-133.793234121581,54.6044032261918);
            QueueS102Depth(129,35);
            m_s102SmokeStep=8; return;
        }
        if(m_s102SmokeStep==8) {
            if(!check(m_lastS102DepthStatus==NX_ERROR_NOT_FOUND &&
                m_s102DepthStatus.Find(L"no local coverage")>=0,
                "Latest query wins and missing local depth is explicitly displayed")) return;
            QueueS102Depth(-133.793234121581,54.6044032261918);
            m_s102SmokeStep=9; return;
        }
        if(!check(m_lastS102DepthStatus==NX_OK,"Viewer depth query retries after NOT_FOUND")) return;
        OnToggleS102(); RedrawMap(); m_s102SmokeStep=10; return;
    }
    if(!m_s102Frame || m_s102Frame->request.epoch!=m_s102Epoch) return;
    if(m_s102SmokeStep==1) {
        if(!check(m_s102Frame->report.painted_pixels>0 && m_s102Frame->report.rendered_cells>0,
            "Actual NOAA cells produce visible pixels in the Viewer")) return;
        Invalidate(FALSE); UpdateWindow();
        if(!check(m_presentBits && m_presentWidth>200 && m_presentHeight>200,"Viewer presentation buffer is ready")) return;
        const int px=int(m_presentWidth/2),py=int(m_presentHeight/2);
        unsigned char colour[4]{};
        std::memcpy(colour,m_presentBits+(std::size_t(py)*m_presentWidth+px)*4,4);
        const auto prior=m_s102Frame.get();
        if(!check(nxPanChart(m_context,40,65)==NX_OK,"SDK pan accepts the new Mercator centre")) return;
        Invalidate(FALSE); UpdateWindow();
        if(!check(m_frameOffset==CPoint(40,65),"Cached World preview follows horizontal and vertical Mercator pan")) return;
        if(!check(prior==m_s102Frame.get() &&
            std::memcmp(colour,m_presentBits+((std::size_t(py+65)*m_presentWidth)+px+40)*4,3)==0,
            "Cached S-102 pixels move with the map before another worker result")) return;
        nxPanChart(m_context,-40,-65); Invalidate(FALSE); UpdateWindow();
        m_s102SmokeReference=m_s102Frame->pixels;
        OnDisplayColor();
        m_s102SmokeStep=2; return;
    }
    if(m_s102SmokeStep==2) {
        if(!check(m_s102Frame->pixels!=m_s102SmokeReference && m_s102Frame->request.settings.palette==m_palette,
            "Display Color updates S-102 asynchronously")) return;
        NxDepthPortrayalSettings depth{sizeof(NxDepthPortrayalSettings)};
        nxGetDepthPortrayalSettings(m_context,&depth);
        depth.four_shades=1; depth.shallow_contour_meters=75;
        depth.safety_contour_meters=137; depth.deep_contour_meters=200;
        if(!check(nxSetDepthPortrayalSettings(m_context,&depth)==NX_OK,"Depth settings accepted")) return;
        ResetS102Settings(); RedrawMap();
        m_s102SmokeStep=3; return;
    }
    if(m_s102SmokeStep==3) {
        if(!check(m_s102Frame->request.settings.four_shades==1 &&
            m_s102Frame->request.settings.safety_contour_meters==137,
            "S-102 follows the main depth portrayal settings")) return;
        nxSetRotationDegrees(m_context,30);
        RedrawMap(); m_s102SmokeStep=4; return;
    }
    if(m_s102SmokeStep==4) {
        if(std::abs(m_s102Frame->request.view.clockwise_rotation_degrees-30)>1e-8) return;
        Invalidate(FALSE); UpdateWindow();
        if(!check(m_s102Frame->report.painted_pixels>0,"Rotated S-102 layer is rendered")) return;
        nxPanChart(m_context,25,-35); Invalidate(FALSE); UpdateWindow();
        if(!check(m_frameOffset==CPoint(25,-35),"Rotated World preview follows screen-space pan")) return;
        nxPanChart(m_context,-25,35); Invalidate(FALSE); UpdateWindow();
        if(!check(nxZoomChart(m_context,1.25)==NX_OK,"SDK zoom updates the map")) return;
        RedrawMap(); m_s102SmokeStep=5; return;
    }
    if(m_s102SmokeStep==5) {
        if(std::abs(m_s102Frame->request.view.mercator_radians_per_pixel/
            m_s102Submitted.mercator_radians_per_pixel-1)>1e-7) return;
        Invalidate(FALSE); UpdateWindow();
        if(!check(m_s102Frame->report.painted_pixels>0,"S-102 worker follows the new zoom resolution")) return;
        if(!check(nxSetViewCenter(m_context,-133.793234121581,54.6044032261918)==NX_OK,
            "Depth click test moves to a reference NOAA grid point")) return;
        RedrawMap(); Invalidate(FALSE); UpdateWindow();
        CRect client; GetClientRect(&client);
        const CPoint cursor(client.Width()/2,client.Height()/2);
        const auto serial=m_depthQuerySerial;
        OnRButtonUp(0,cursor);
        if(!check(m_depthQuerySerial==serial,"Normal right-click does not query depth")) return;
        HandleDepthKey('F',0x4000,cursor); HandleDepthKey('F',0,CPoint(-1,-1));
        if(!check(m_depthQuerySerial==serial,"Key repeat and cursor outside map do not query")) return;
        HandleDepthKey('D',0,cursor);
        if(!check(m_depthSource==1 && !m_s102DepthPending && m_s102DepthStatus.IsEmpty() &&
            m_s101DepthStatus.Left(15)==L"S-101 Sounding:","D queries only S-101 Sounding")) return;
        HandleDepthKey('F',0,cursor);
        HandleDepthKey('D',0,cursor); // An outstanding F result must not overwrite D.
        HandleDepthKey('F',0,cursor);
        m_s102SmokeStep=6; return;
    }
    if(m_s102SmokeStep==10) {
        Invalidate(FALSE); UpdateWindow();
        // Capture the actual frame window, including the separate depth-result panel.
        CWnd* frame=GetParentFrame(); CRect rectangle; frame->GetWindowRect(&rectangle);
        CWindowDC windowDC(frame);
        BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=rectangle.Width(); info.bmiHeader.biHeight=-rectangle.Height();
        info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32; info.bmiHeader.biCompression=BI_RGB;
        void* bits=nullptr;
        HDC memory=CreateCompatibleDC(windowDC.GetSafeHdc());
        HBITMAP bitmap=CreateDIBSection(memory,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(!check(memory && bitmap && bits,"GUI screenshot DIB allocated")) {
            if(bitmap) DeleteObject(bitmap); if(memory) DeleteDC(memory); return;
        }
        HGDIOBJ old=SelectObject(memory,bitmap);
        BitBlt(memory,0,0,rectangle.Width(),rectangle.Height(),windowDC.GetSafeHdc(),0,0,SRCCOPY);
        BITMAPFILEHEADER file{}; file.bfType=0x4d42;
        file.bfOffBits=sizeof(file)+sizeof(BITMAPINFOHEADER);
        const DWORD bytes=DWORD(std::size_t(rectangle.Width())*rectangle.Height()*4);
        file.bfSize=file.bfOffBits+bytes;
        { std::ofstream bmp(m_settingsPath.parent_path()/L"s102-viewer-smoke.bmp",std::ios::binary);
          bmp.write(reinterpret_cast<const char*>(&file),sizeof(file));
          bmp.write(reinterpret_cast<const char*>(&info.bmiHeader),sizeof(BITMAPINFOHEADER));
          bmp.write(static_cast<const char*>(bits),bytes); }
        SelectObject(memory,old); DeleteObject(bitmap); DeleteDC(memory);
        // Fit targets a loaded ENC when available; it is not a globe command.
        if(!check(nxSetDisplayScale(m_context,1000000000.0)==NX_OK,"Explicit globe overview scale"))return;
        CRect viewport;GetClientRect(&viewport);QueueS102(viewport.Width(),viewport.Height(),viewport.Width(),viewport.Height());
        RedrawMap();Invalidate(FALSE);UpdateWindow();
        uint32_t globe=0;
        if(!check(nxIsGlobeActive(m_context,&globe)==NX_OK && globe &&
            m_s102Status==L"S-102 hidden in globe overview","Globe overview suppresses the planar S-102 overlay")) return;
        OnToggleS102();
        if(!check(!m_s102Enabled && m_s102Worker && !m_s102Frame,"S-102 hide retains the bounded worker cache and clears presentation")) return;
        auto* retained=m_s102Worker.get();
        OnToggleS102();
        if(!check(m_s102Enabled && m_s102Worker.get()==retained,"Re-enable uses the retained worker and layer cache")) return;
        OnToggleS102();
        CloseS102();
        if(!check(!m_s102Worker,"Explicit close releases the retained S102 worker")) return;
        finish("PASS");
    }
}
