// Repeatable MFC message tests. Posted WM_MOUSEMOVE queue time is coarse OS
// message time, not a physical mouse-to-photon latency or FPS measurement.
void CS100ViewerView::RunAsyncDragSmoke() {
    m_renderBackend = "bgra";
    if (m_mapGpuHwnd) ::ShowWindow(m_mapGpuHwnd, SW_HIDE);
    std::ofstream out(m_settingsPath.parent_path()/L"async-drag-smoke.txt");
    const auto pump=[](){MSG m{};while(PeekMessage(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessage(&m);}};
    const auto wait=[&](auto condition,unsigned milliseconds=15000){const auto end=GetTickCount64()+milliseconds;while(GetTickCount64()<end){pump();if(condition())return true;Sleep(5);}return false;};
    const auto settled=[&]{return !m_scenePreparation&&!m_frameDirty&&!m_asyncRequestValid&&!m_zoomAnimating;};
    const auto fail=[&](const char* message){out<<"FAIL "<<message<<std::endl;GetParentFrame()->PostMessage(WM_CLOSE);};
    const auto stats=[&](const char* name,std::vector<double> values){if(values.empty())return;std::sort(values.begin(),values.end());size_t jank=0;for(auto x:values)if(x>33)++jank;
        out<<name<<" count="<<values.size()<<" p50="<<values[values.size()/2]<<" p95="<<values[(values.size()*95+99)/100-1]<<" max="<<values.back()<<" over33="<<jank<<std::endl;};
    std::vector<double> allDispatch,standardDispatch;
    const auto dispatch=[&](auto action,std::vector<double>& section){const auto t=std::chrono::steady_clock::now();action();pump();double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();section.push_back(ms);allDispatch.push_back(ms);};
    uint64_t unexpectedZoomFlash=0;
    const auto precise=[&](){if(!wait(settled))return false;std::vector<unsigned char> expected(FramePixels().size());auto result=nxRenderChartOverscan(m_context,m_viewWidth,m_viewHeight,m_renderedWidth,m_renderedHeight,m_renderedWidth*4,expected.data(),expected.size());
        return result==NX_OK&&(!AsyncFrameEnabled()||expected==FramePixels());};
    out<<"mode="<<(AsyncFrameEnabled()?"async":"sync")<<" source=Charleston_plaintext configuration="
#ifdef _DEBUG
        <<"Debug"
#else
        <<"Release"
#endif
        <<std::endl;
    CRect client;GetClientRect(&client);out<<"viewport="<<client.Width()<<"x"<<client.Height()<<" canvas="<<m_renderedWidth<<"x"<<m_renderedHeight<<" move_interval_ms=15"<<std::endl;
    m_asyncInputJank=m_asyncPublishJank=0;m_asyncMaximumInputMs=m_asyncMaximumPublishMs=0;m_zoomFlashCount=m_zoomPreviewPresents=0;m_uiSamples.clear();
    const auto uploadBefore=m_canvasUploads,bytesBefore=m_canvasUploadBytes;
    const auto acceptedBefore=m_asyncAccepted;
    const auto drag=[&](const char* name,CPoint delta,unsigned moves,bool standard=false){GetClientRect(&client);CPoint point(client.Width()/2,client.Height()/2);std::vector<double> sample;
        dispatch([&]{OnLButtonDown(MK_LBUTTON,point);},sample);
        unsigned loadingMoves=0;const auto framesBefore=m_asyncAccepted;
        for(unsigned i=0;i<moves;++i){if(m_scenePreparation)++loadingMoves;point+=delta;dispatch([&]{OnMouseMove(MK_LBUTTON,point);},sample);if(standard)standardDispatch.push_back(sample.back());Sleep(15);}
        const auto framesDuring=m_asyncAccepted-framesBefore;
        dispatch([&]{OnLButtonUp(0,point);},sample);stats(name,sample);
        out<<"during_drag loading_moves="<<loadingMoves<<" accepted_frames="<<framesDuring<<std::endl;
        return wait(settled);};
    // Same sequence as preserved Gemini binary; timing now includes zoom and
    // the formerly unmeasured post-zoom drag as separately named sections.
    std::vector<double> zoom;
    for(short delta:{120,120,-120,120,-120,-120}){dispatch([&]{OnMouseWheel(0,delta,CPoint(client.Width()/2,client.Height()/2));},zoom);Sleep(25);}
    stats("zoom_sequence",zoom);if(!wait(settled)){fail("Zoom did not settle");return;}
    out<<"zoom_flash="<<m_zoomFlashCount<<" zoom_previews="<<m_zoomPreviewPresents<<std::endl;
    unexpectedZoomFlash+=m_zoomFlashCount;const auto postZoomFlash=m_zoomFlashCount;
    OnMouseWheel(0,120,CPoint(client.Width()/2,client.Height()/2));pump();
    if(!drag("post_zoom_drag",CPoint(20,15),32)){fail("Post-zoom drag did not settle");return;}
    unexpectedZoomFlash+=m_zoomFlashCount-postZoomFlash;
    for(auto delta:{CPoint(35,0),CPoint(-35,0),CPoint(0,30),CPoint(0,-30),CPoint(28,28),CPoint(-28,-28)}){
        const auto name=std::string("drag_")+std::to_string(delta.x)+"_"+std::to_string(delta.y);
        if(!drag(name.c_str(),delta,32,true)){fail("Directional drag did not settle");return;}}
    stats("standard_192_dispatch",standardDispatch);
    if(!precise()){fail("Final directional frame differs from synchronous reference");return;}
    // Exercise the actual queued-message coalescing branch, unlike direct calls.
    GetClientRect(&client);CPoint point(client.Width()/2,client.Height()/2);OnLButtonDown(MK_LBUTTON,point);
    auto burstStart=std::chrono::steady_clock::now();
    for(unsigned i=0;i<32;++i){point+=CPoint(4,3);PostMessage(WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(point.x,point.y));}
    pump();out<<"posted_burst_total_ms="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-burstStart).count()<<std::endl;
    if(m_lastPoint!=point){fail("Posted input lost the final camera position");return;}OnLButtonUp(0,point);if(!precise()){fail("Posted burst final frame differs");return;}
    // Real preparation is explicitly begun while the next drag starts. Count
    // active-loading moves and commits, never infer loading from the test name.
    if(nxSetViewCenter(m_context,-79.95,32.55)!=NX_OK||nxSetDisplayScale(m_context,200000)!=NX_OK){fail("Loading setup camera failed");return;}
    RedrawMap();if(!wait(settled)){fail("Loading setup frame did not settle");return;}
    const auto begin=std::chrono::steady_clock::now();auto load=BeginExchangeScenePreparation(true);
    out<<"loading_begin result="<<load<<" active="<<(m_scenePreparation!=nullptr)<<" elapsed="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count()<<std::endl;
    if(load!=NX_OK||!m_scenePreparation){fail("No active real preparation for loading drag");return;}
    if(!drag("loading_drag",CPoint(12,0),64)||!precise()){fail("Loading drag final frame differs");return;}
    {uint32_t required=0;if(nxGetSceneInfo(m_context,nullptr,0,&required)==NX_ERROR_BUFFER_TOO_SMALL){std::vector<char> info(required);if(nxGetSceneInfo(m_context,info.data(),required,&required)==NX_OK){std::ofstream scene(m_settingsPath.parent_path()/L"loading-scene.json");scene<<info.data();}}}
    out<<"loading_cycle first_progressive_ms="<<m_progressFirstPaintMs<<" worker_ms="<<m_sceneWorkerMs<<" commit_ms="<<m_sceneCommitMs<<std::endl;
    // Rotation/zoom and resize use the same source snapshot contracts.
    if(nxSetRotationDegrees(m_context,37)!=NX_OK){fail("Rotation setup failed");return;}RedrawMap();if(!wait(settled)){fail("Rotation did not settle");return;}
    const auto rotatedFlash=m_zoomFlashCount;std::vector<double> rotated;
    for(short delta:{120,-120}){dispatch([&]{OnMouseWheel(0,delta,CPoint(client.Width()/2,client.Height()/2));},rotated);Sleep(25);}stats("rotated_zoom",rotated);
    if(!precise()){fail("Rotated zoom precise frame differs");return;}
    unexpectedZoomFlash+=m_zoomFlashCount-rotatedFlash;
    if(nxSetRotationDegrees(m_context,0)!=NX_OK){fail("Rotation reset failed");return;}RedrawMap();if(!wait(settled)){fail("Rotation reset did not settle");return;}
    CRect window;GetParentFrame()->GetWindowRect(&window);
    GetParentFrame()->SetWindowPos(nullptr,0,0,window.Width()-180,window.Height()-90,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    if(!precise()){fail("Resize precise frame differs");return;}GetClientRect(&client);out<<"resized_viewport="<<client.Width()<<"x"<<client.Height()<<std::endl;
    GetParentFrame()->SetWindowPos(nullptr,0,0,window.Width(),window.Height(),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    if(!precise()){fail("Restored size precise frame differs");return;}
    if(AsyncFrameEnabled()&&(!m_asyncFront||FramePixels().data()!=m_asyncFront->pixels.data())){fail("UI frame does not alias immutable worker result");return;}
    // Repeated zoom-preview presentations of one base revision must upload the
    // canvas at most once, rather than memcpy the entire canvas every paint.
    const auto finalZoomFlash=m_zoomFlashCount;const auto initialUploads=m_canvasUploads;
    OnMouseWheel(0,120,CPoint(client.Width()/2,client.Height()/2));
    for(unsigned i=0;i<8;++i){Invalidate(FALSE);UpdateWindow();}
    const auto repeatedUploads=m_canvasUploads-initialUploads;
    out<<"repeated_preview_uploads="<<repeatedUploads<<" presentations=8"<<std::endl;
    if(AsyncFrameEnabled()&&repeatedUploads>1){fail("Canvas re-uploaded unchanged frame repeatedly");return;}
    if(!precise()){fail("Last zoom precise frame differs");return;}
    stats("all_input_dispatch",allDispatch);
    for(const auto& entry:m_uiSamples){std::string name;for(auto character:entry.first)name.push_back(static_cast<char>(character));stats(name.c_str(),entry.second.milliseconds);
        out<<"phase_summary name="<<name<<" calls="<<entry.second.calls<<" over33="<<entry.second.jank<<" max="<<entry.second.maximum<<std::endl;}
    out<<"summary zoom_flash="<<m_zoomFlashCount<<" zoom_previews="<<m_zoomPreviewPresents<<" accepted="<<m_asyncAccepted-acceptedBefore<<" discarded="<<m_asyncDiscarded
        <<" canvas_uploads="<<m_canvasUploads-uploadBefore<<" canvas_upload_bytes="<<m_canvasUploadBytes-bytesBefore<<" immutable_front="<<(m_asyncFront!=nullptr)<<std::endl;
    unexpectedZoomFlash+=m_zoomFlashCount-finalZoomFlash;
    out<<"zoom_only_background_fallbacks="<<unexpectedZoomFlash<<" total_background_fallbacks_including_rotation_resize="<<m_zoomFlashCount<<std::endl;
    if(AsyncFrameEnabled()&&unexpectedZoomFlash){fail("Unexpected background flash in supported planar zoom cases");return;}
    // Preserve an actual client image for visual inspection (separate from
    // continuous flash evidence provided by branch metrics and zoom sequence).
    GetClientRect(&client);CClientDC screen(this);CDC memory;memory.CreateCompatibleDC(&screen);CBitmap bitmap;bitmap.CreateCompatibleBitmap(&screen,client.Width(),client.Height());auto old=memory.SelectObject(&bitmap);
    memory.BitBlt(0,0,client.Width(),client.Height(),&screen,0,0,SRCCOPY);BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=client.Width();bi.bmiHeader.biHeight=-client.Height();bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;
    std::vector<unsigned char> image(size_t(client.Width())*client.Height()*4);memory.SelectObject(old);
    GetDIBits(screen.GetSafeHdc(),HBITMAP(bitmap.GetSafeHandle()),0,client.Height(),image.data(),&bi,DIB_RGB_COLORS);
    BITMAPFILEHEADER file{};file.bfType=0x4d42;file.bfOffBits=sizeof(file)+sizeof(BITMAPINFOHEADER);file.bfSize=DWORD(file.bfOffBits+image.size());std::ofstream capture(m_settingsPath.parent_path()/L"interaction-client.bmp",std::ios::binary);
    capture.write(reinterpret_cast<const char*>(&file),sizeof(file));capture.write(reinterpret_cast<const char*>(&bi.bmiHeader),sizeof(bi.bmiHeader));capture.write(reinterpret_cast<const char*>(image.data()),image.size());capture.close();
    GetClientRect(&client);OnLButtonDown(MK_LBUTTON,CPoint(client.Width()/2,client.Height()/2));OnMouseMove(MK_LBUTTON,CPoint(client.Width()/2+900,client.Height()/2));QueueAsyncFrame(client.Width(),client.Height());
    out<<"PASS immutable frame, bounded uploads, measured zoom/post-zoom/loading/queued drags, rotation/resize, final BGRA and close queued"<<std::endl;GetParentFrame()->PostMessage(WM_CLOSE);
}


void CS100ViewerView::RunGpuPresentationSmoke() {
    const bool releaseZoom = wcsstr(GetCommandLineW(), L"--release-zoom-smoke") != nullptr;
    const auto logPath = m_settingsPath.parent_path() /
        (releaseZoom ? L"release-zoom-smoke.txt" : L"gpu-presentation-smoke.txt");
    const auto log = [&](const std::string& msg) {
        std::ofstream out(logPath, std::ios::app);
        out << msg << std::endl;
        out.flush();
    };
    const auto finish = [&](const std::string& text) {
        log(text);
        KillTimer(12);
        GetParentFrame()->PostMessage(WM_CLOSE);
    };

    // Shared smoke state across steps
    static uint64_t s_targetSerialA = 0;
    static uint64_t s_discardedBeforeA = 0;
    static uint64_t s_stepDeadline = 0;
    static double s_anchorLon = 0.0, s_anchorLat = 0.0;
    static double s_reversalScaleBefore = 0.0;
    static double s_reversalInflectionScale = 0.0;
    static ULONGLONG s_idleStart = 0;
    static uint64_t s_idlePresentsBefore = 0;
    static uint64_t s_idleAcceptedBefore = 0;

    const auto saveCapture = [&](const wchar_t* filename) {
        CRect cl; GetClientRect(&cl);
        CClientDC screen(this); CDC memory; memory.CreateCompatibleDC(&screen);
        CBitmap bitmap; bitmap.CreateCompatibleBitmap(&screen, cl.Width(), cl.Height());
        auto old = memory.SelectObject(&bitmap);
        memory.BitBlt(0, 0, cl.Width(), cl.Height(), &screen, 0, 0, SRCCOPY);
        BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = cl.Width(); bi.bmiHeader.biHeight = -cl.Height();
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
        std::vector<unsigned char> img(size_t(cl.Width()) * cl.Height() * 4);
        memory.SelectObject(old);
        GetDIBits(screen.GetSafeHdc(), HBITMAP(bitmap.GetSafeHandle()), 0, cl.Height(), img.data(), &bi, DIB_RGB_COLORS);
        BITMAPFILEHEADER fh{}; fh.bfType = 0x4d42; fh.bfOffBits = sizeof(fh) + sizeof(BITMAPINFOHEADER);
        fh.bfSize = DWORD(fh.bfOffBits + img.size());
        std::ofstream cap(m_settingsPath.parent_path() / filename, std::ios::binary);
        cap.write(reinterpret_cast<const char*>(&fh), sizeof(fh));
        cap.write(reinterpret_cast<const char*>(&bi.bmiHeader), sizeof(bi.bmiHeader));
        cap.write(reinterpret_cast<const char*>(img.data()), img.size());
    };

    if (m_gpuSmokeStep == 0) {
        {
            std::ofstream out(logPath);
            out << "=== NEXORA Phase 4 GPU Presentation Smoke (S100Viewer) ===" << std::endl;
        }
        s_targetSerialA = 0;
        s_discardedBeforeA = 0;
        s_stepDeadline = 0;
        m_gpuSmokeDeadline = GetTickCount64() + 30000;
        m_gpuSmokeStep = 1;
        log("Step 0: Waiting for initial scene to settle...");
        return;
    }

    if (GetTickCount64() > m_gpuSmokeDeadline) {
        finish("FAIL: Timeout exceeded");
        return;
    }

    const bool settled = !m_scenePreparation && !m_frameDirty && !m_asyncRequestValid && !m_zoomAnimating && m_sceneReloadTimer == 0;

    if (m_gpuSmokeStep == 1) {
        if (!settled || m_renderedWidth == 0) return; // Wait for initial frame
        log("Step 0: Initial scene settled.");
        if (releaseZoom) {
            if (m_renderBackend != "bgra" || !m_sceneLoaded) {
                finish("FAIL: BGRA and a loaded US chart are required");
                return;
            }
            m_gpuSmokeStep = 20;
            log("[PASS] US chart loaded with Release settings");
            return;
        }
        log("Step 1: Setting m_renderBackend = gpu and queueing async frame...");
        m_renderBackend = "gpu";
        nxSetViewCenter(m_context, -79.92, 32.52);
        nxSetDisplayScale(m_context, 80000.0);
        m_frameDirty = true;
        CRect client; GetClientRect(&client);
        QueueAsyncFrame(client.Width(), client.Height());
        m_gpuSmokeStep = 2;
        return;
    }

    if (m_gpuSmokeStep == 20) {
        if (m_zoomAnimating) return;
        uint32_t globe = 0;
        if (nxIsGlobeActive(m_context, &globe) == NX_OK && globe) {
            if (!m_frameGlobeActive || m_frameDirty) return;
            log("[PASS] Wheel zoom reached a rendered globe frame");
            const bool strWasInitialized = m_strAdapter.IsInitialized();
            const auto layoutBefore = m_layoutGeneration;
            OnDualFuel();
            if (m_displayModeState != ViewerDisplayMode::S101_Only ||
                m_strAdapter.IsInitialized() != strWasInitialized || m_layoutGeneration != layoutBefore) {
                finish("FAIL: Dual Fuel changed the layout in globe mode");
                return;
            }
            log("[PASS] Dual Fuel blocked in globe mode before STR initialization");
            nxSetViewCenter(m_context, -79.92, 32.52);
            nxSetDisplayScale(m_context, 80000.0);
            m_gpuSmokeStep = 21;
            RedrawMap();
            return;
        }
        CRect rect;
        GetClientRect(&rect);
        CPoint cursor = rect.CenterPoint();
        ClientToScreen(&cursor);
        double before = 0.0;
        nxGetDisplayScale(m_context, &before);
        log("Zoom-out at 1:" + std::to_string(before));
        OnMouseWheel(0, -360, cursor);
        log("Wheel dispatch returned");
        return;
    }

    if (m_gpuSmokeStep == 21) {
        if (settled && !m_frameGlobeActive && HasActiveFrame())
            finish("ALL_PASS: Returned from globe to planar BGRA");
        return;
    }

    if (m_gpuSmokeStep == 2) {
        if (!settled) return;
        if (!m_asyncFront || !m_asyncFront->gpu_presented) {
            finish("FAIL: GPU frame was not presented directly (m_asyncFront->gpu_presented == false)");
            return;
        }
        if (!m_mapGpuHwnd || !::IsWindowVisible(m_mapGpuHwnd)) {
            finish("FAIL: m_mapGpuHwnd is not visible when GPU presentation active");
            return;
        }
        log("[PASS] Test 1: S-101 GPU presentation presented directly on m_mapGpuHwnd (render_ms=" +
            std::to_string(m_asyncFront->gpu_report.render_ms) + ")");
        log("Step 2: Rotating 15 degrees to verify fallback...");
        nxSetRotationDegrees(m_context, 15.0);
        RedrawMap();
        m_gpuSmokeStep = 3;
        return;
    }

    if (m_gpuSmokeStep == 3) {
        if (!settled) return;
        if (m_asyncFront && m_asyncFront->gpu_presented) {
            finish("FAIL: Rotation did not fallback to BGRA");
            return;
        }
        if (m_mapGpuHwnd && ::IsWindowVisible(m_mapGpuHwnd)) {
            finish("FAIL: m_mapGpuHwnd remained visible during rotation fallback");
            return;
        }
        log("[PASS] Test 2: Non-zero rotation safely fell back to standard BGRA presentation");
        log("Step 3: Restoring rotation to 0 to verify recovery...");
        nxSetRotationDegrees(m_context, 0.0);
        RedrawMap();
        m_gpuSmokeStep = 4;
        return;
    }

    if (m_gpuSmokeStep == 4) {
        if (!settled) return;
        if (!m_asyncFront || !m_asyncFront->gpu_presented) {
            finish("FAIL: GPU presentation failed to recover when rotation restored to 0");
            return;
        }
        if (!m_mapGpuHwnd || !::IsWindowVisible(m_mapGpuHwnd)) {
            finish("FAIL: m_mapGpuHwnd not visible after recovery");
            return;
        }
        log("[PASS] Test 3: Seamless recovery to GPU presentation on rotation=0");

        // Case 1: Horizontal Drag (Same Latitude 32.52, Longitude -79.92 -> -79.88)
        log("Step 4: Testing horizontal camera change (same latitude, longitude only) before UI approval...");
        CRect client; GetClientRect(&client);
        nxSetViewCenter(m_context, -79.92, 32.52);
        m_frameDirty = true;
        QueueAsyncFrame(client.Width(), client.Height());
        s_targetSerialA = m_asyncSerial;
        s_discardedBeforeA = m_asyncDiscarded;

        // Immediately move horizontally to B=(-79.88, 32.52) while Frame A is in worker
        nxSetViewCenter(m_context, -79.88, 32.52);
        m_frameDirty = true;
        m_gpuSmokeStep = 5;
        s_stepDeadline = GetTickCount64() + 5000;
        return;
    }

    if (m_gpuSmokeStep == 5) {
        if (m_asyncDiscarded > s_discardedBeforeA) {
            if (m_asyncFront && m_asyncFront->request.serial == s_targetSerialA) {
                finish("FAIL: Stale Frame A1 was presented despite horizontal camera change");
                return;
            }
            log("[PASS] Test 4a: Stale Frame A1 rejected in UI on horizontal camera change (same latitude) before approval");
            log("Step 5: Queueing Frame B1 for updated horizontal Context...");
            CRect client; GetClientRect(&client);
            QueueAsyncFrame(client.Width(), client.Height());
            m_gpuSmokeStep = 6;
            return;
        }
        if (GetTickCount64() > s_stepDeadline) {
            finish("FAIL: Stale Frame A1 was not discarded after horizontal camera change");
            return;
        }
        return;
    }

    if (m_gpuSmokeStep == 6) {
        if (!settled) return;
        if (!m_asyncFront || !m_asyncFront->gpu_presented || m_asyncFront->request.serial <= s_targetSerialA) {
            finish("FAIL: Frame B1 was not presented on GPU after horizontal rejection");
            return;
        }
        log("[PASS] Test 4b: Frame B1 successfully approved and presented on GPU for horizontal Context");

        // Case 2: Diagonal Drag (Both Longitude & Latitude change: -79.92,32.52 -> -79.88,32.48)
        log("Step 6: Testing diagonal camera change before UI approval...");
        CRect client; GetClientRect(&client);
        nxSetViewCenter(m_context, -79.92, 32.52);
        m_frameDirty = true;
        QueueAsyncFrame(client.Width(), client.Height());
        s_targetSerialA = m_asyncSerial;
        s_discardedBeforeA = m_asyncDiscarded;

        // Immediately move diagonally while Frame A2 is in worker
        nxSetViewCenter(m_context, -79.88, 32.48);
        m_frameDirty = true;
        m_gpuSmokeStep = 7;
        s_stepDeadline = GetTickCount64() + 5000;
        return;
    }

    if (m_gpuSmokeStep == 7) {
        if (m_asyncDiscarded > s_discardedBeforeA) {
            if (m_asyncFront && m_asyncFront->request.serial == s_targetSerialA) {
                finish("FAIL: Stale Frame A2 was presented on diagonal change");
                return;
            }
            log("[PASS] Test 5a: Stale Frame A2 rejected in UI on diagonal camera change before approval");
            log("Step 7: Queueing Frame B2 for diagonal Context...");
            CRect client; GetClientRect(&client);
            QueueAsyncFrame(client.Width(), client.Height());
            m_gpuSmokeStep = 8;
            return;
        }
        if (GetTickCount64() > s_stepDeadline) {
            finish("FAIL: Stale Frame A2 was not discarded after diagonal camera change");
            return;
        }
        return;
    }

    if (m_gpuSmokeStep == 8) {
        if (!settled) return;
        if (!m_asyncFront || !m_asyncFront->gpu_presented || m_asyncFront->request.serial <= s_targetSerialA) {
            finish("FAIL: Frame B2 was not presented on GPU after diagonal rejection");
            return;
        }
        log("[PASS] Test 5b: Frame B2 successfully approved and presented on GPU for diagonal Context");

        // Case 3: Transition from GPU planar chart to Globe mode
        log("Step 8: Zooming out repeatedly to trigger Globe mode transition...");
        for (int i = 0; i < 25; ++i) {
            nxZoomChart(m_context, 0.8);
        }
        RedrawMap();
        m_gpuSmokeStep = 9;
        s_stepDeadline = GetTickCount64() + 10000;
        return;
    }

    if (m_gpuSmokeStep == 9) {
        if (!settled) return;
        uint32_t globe = 0;
        if (nxIsGlobeActive(m_context, &globe) != NX_OK || globe == 0) return;
        if (m_lastFrameWasGpu) {
            finish("FAIL: m_lastFrameWasGpu is true while globe active");
            return;
        }
        if (m_mapGpuHwnd && ::IsWindowVisible(m_mapGpuHwnd)) {
            finish("FAIL: m_mapGpuHwnd is visible while globe active");
            return;
        }
        if (!m_frameGlobeActive) {
            finish("FAIL: m_frameGlobeActive is false during globe mode");
            return;
        }
        log("[PASS] Test 6: Globe transition cleanly hid GPU child window and presented CPU globe image");

        // Case 4: Pan while in Globe mode
        log("Step 9: Testing pan within Globe mode...");
        nxPanChart(m_context, 100, -50);
        RedrawMap();
        m_gpuSmokeStep = 10;
        s_stepDeadline = GetTickCount64() + 5000;
        return;
    }

    if (m_gpuSmokeStep == 10) {
        if (!settled) return;
        uint32_t globe = 0;
        if (nxIsGlobeActive(m_context, &globe) != NX_OK || globe == 0 ||
            m_lastFrameWasGpu || (m_mapGpuHwnd && ::IsWindowVisible(m_mapGpuHwnd))) {
            finish("FAIL: Globe state corrupted during globe pan");
            return;
        }
        log("[PASS] Test 7: Globe pan cleanly maintained CPU globe presentation");

        // Case 5: Zoom in to recover planar GPU presentation
        log("Step 10: Setting planar scale and view to recover GPU presentation...");
        nxSetViewCenter(m_context, -79.92, 32.52);
        nxSetDisplayScale(m_context, 80000.0);
        RedrawMap();
        m_gpuSmokeStep = 11;
        s_stepDeadline = GetTickCount64() + 15000;
        return;
    }

    if (m_gpuSmokeStep == 11) {
        if (!settled) return;
        uint32_t globe = 0;
        if (nxIsGlobeActive(m_context, &globe) != NX_OK || globe != 0) return;
        if (!m_asyncFront || !m_asyncFront->gpu_presented) {
            finish("FAIL: Planar recovery failed to present GPU frame (m_asyncFront->gpu_presented == false)");
            return;
        }
        if (!m_mapGpuHwnd || !::IsWindowVisible(m_mapGpuHwnd)) {
            finish("FAIL: m_mapGpuHwnd is not visible after planar recovery");
            return;
        }
        log("[PASS] Test 8: Seamless planar recovery from globe to direct GPU presentation");
        log("Step 11: Testing edge anchor zoom at (5, 300)...");
        CRect client; GetClientRect(&client);
        nxSetViewCenter(m_context, -79.92, 32.52);
        nxSetDisplayScale(m_context, 80000.0);
        m_frameDirty = true;
        RedrawMap();
        m_gpuSmokeStep = 12;
        s_stepDeadline = GetTickCount64() + 15000;
        return;
    }

    if (m_gpuSmokeStep == 12) {
        if (!settled) return;
        CRect client; GetClientRect(&client);
        if (nxScreenToGeo(m_context, 5.0, 300.0, &s_anchorLon, &s_anchorLat) != NX_OK) {
            finish("FAIL: nxScreenToGeo failed at (5, 300) setup");
            return;
        }
        saveCapture(L"smooth-zoom-gpu-step1-initial.bmp");
        CPoint screenPt(5, 300);
        ClientToScreen(&screenPt);
        OnMouseWheel(0, 120, screenPt); // Zoom in around (5, 300)
        m_gpuSmokeStep = 13;
        s_stepDeadline = GetTickCount64() + 15000;
        return;
    }

    if (m_gpuSmokeStep == 13) {
        if (!settled) return;
        if (!m_asyncFront || !m_asyncFront->gpu_presented) {
            finish("FAIL: GPU presentation lost after edge anchor zoom");
            return;
        }
        saveCapture(L"smooth-zoom-gpu-step2-intermediate.bmp");
        double projX = 0.0, projY = 0.0;
        const auto status = nxGeoToScreen(m_context, s_anchorLon, s_anchorLat, &projX, &projY);
        if (status != NX_OK) {
            finish("FAIL: nxGeoToScreen failed for anchor after zoom (error=" + std::to_string(status) + ")");
            return;
        }
        const double diffX = std::abs(projX - 5.0);
        const double diffY = std::abs(projY - 300.0);
        if (diffX > 1.0 || diffY > 1.0) {
            finish("FAIL: Anchor position drifted: diffX=" + std::to_string(diffX) + ", diffY=" + std::to_string(diffY));
            return;
        }
        log("[PASS] Test 9a: Edge anchor (5, 300) remained invariant within 1 pixel (diffX=" +
            std::to_string(diffX) + ", diffY=" + std::to_string(diffY) + ")");

        log("Step 13: Testing fast direction reversal (rapid in, then immediate out)...");
        CRect client; GetClientRect(&client);
        CPoint center(client.Width() / 2, client.Height() / 2);
        CPoint screenCenter = center;
        ClientToScreen(&screenCenter);
        OnMouseWheel(0, 120, screenCenter);
        OnMouseWheel(0, 120, screenCenter);
        OnMouseWheel(0, 120, screenCenter);
        nxGetDisplayScale(m_context, &s_reversalScaleBefore);
        m_gpuSmokeStep = 14;
        s_stepDeadline = GetTickCount64() + 15000;
        return;
    }

    if (m_gpuSmokeStep == 14) {
        if (!m_zoomAnimating) return;
        double currentAnimScale = 0.0;
        nxGetDisplayScale(m_context, &currentAnimScale);
        s_reversalInflectionScale = currentAnimScale;
        CRect client; GetClientRect(&client);
        CPoint center(client.Width() / 2, client.Height() / 2);
        CPoint screenCenter = center;
        ClientToScreen(&screenCenter);
        OnMouseWheel(0, -120, screenCenter);
        if (m_zoomTargetScale <= currentAnimScale) {
            finish("FAIL: Direction reversal failed to set target scale in opposite direction (target=" +
                std::to_string(m_zoomTargetScale) + ", cur=" + std::to_string(currentAnimScale) + ")");
            return;
        }
        saveCapture(L"smooth-zoom-gpu-step3-reversed.bmp");
        log("[PASS] Test 9b: Fast direction reversal immediately recalculated target towards zoom-out (target=" +
            std::to_string(m_zoomTargetScale) + " > current=" + std::to_string(currentAnimScale) + ")");
        m_gpuSmokeStep = 15;
        s_stepDeadline = GetTickCount64() + 15000;
        return;
    }

    if (m_gpuSmokeStep == 15) {
        if (!settled) return;
        if (!m_asyncFront || !m_asyncFront->gpu_presented) {
            finish("FAIL: GPU presentation lost after direction reversal");
            return;
        }
        double finalScale = 0.0;
        nxGetDisplayScale(m_context, &finalScale);
        if (finalScale <= s_reversalInflectionScale) {
            finish("FAIL: Final settled scale did not zoom out relative to inflection point (final=" +
                std::to_string(finalScale) + " <= inflection=" + std::to_string(s_reversalInflectionScale) + ")");
            return;
        }
        saveCapture(L"smooth-zoom-gpu-step4-final.bmp");
        log("[PASS] Test 9c: Direction reversal completed, final scale zoomed out cleanly (final=" +
            std::to_string(finalScale) + " > inflection=" + std::to_string(s_reversalInflectionScale) + ")");

        log("Step 16: Testing 5-second idle convergence (verifying 0 unnecessary requests/presents)...");
        s_idleStart = GetTickCount64();
        s_idlePresentsBefore = m_zoomPreviewPresents;
        s_idleAcceptedBefore = m_asyncAccepted;
        m_gpuSmokeStep = 16;
        s_stepDeadline = GetTickCount64() + 15000;
        return;
    }

    if (m_gpuSmokeStep == 16) {
        if (m_zoomAnimating || m_asyncRequestValid || m_scenePreparation || m_sceneReloadTimer != 0) {
            finish("FAIL: Activity detected during idle period");
            return;
        }
        if (GetTickCount64() - s_idleStart < 5000) {
            return;
        }
        const uint64_t presentsDuringIdle = m_zoomPreviewPresents - s_idlePresentsBefore;
        const uint64_t acceptedDuringIdle = m_asyncAccepted - s_idleAcceptedBefore;
        if (presentsDuringIdle != 0 || acceptedDuringIdle != 0) {
            finish("FAIL: Spurious presents or frames during idle (presents=" + std::to_string(presentsDuringIdle) +
                ", accepted=" + std::to_string(acceptedDuringIdle) + ")");
            return;
        }
        log("[PASS] Test 9d: 5-second idle convergence confirmed (0 spurious requests/presents over 5000ms)");
        finish("ALL_PASS");
        return;
    }
}


// In-process regression: exercises the real STR child subclass and capture,
// camera changes, preview/layout interaction and actual async frame acceptance.
void CS100ViewerView::RunWipeInteractionSmoke() {
    std::ofstream out(m_settingsPath.parent_path()/L"wipe-interaction-smoke.txt");
    const auto pump=[](){MSG msg{};while(PeekMessage(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessage(&msg);}};
    const auto wait=[&](auto predicate,unsigned ms=30000){auto end=GetTickCount64()+ms;while(GetTickCount64()<end){pump();if(predicate())return true;Sleep(5);}return false;};
    const auto close=[&](){GetParentFrame()->PostMessage(WM_CLOSE);};
    const auto check=[&](bool ok,const char* text){out<<(ok?"PASS ":"FAIL ")<<text<<std::endl;return ok;};
    if(!check(m_context!=nullptr,"context")){close();return;}
    if(!wait([&]{return !m_initialViewPending&&!m_scenePreparation;})){check(false,"initial scene settle");close();return;}
    if (auto* main = DYNAMIC_DOWNCAST(CMainFrame, GetParentFrame())) {
        main->ShowWindow(SW_SHOWNORMAL);
        for (int width : {1100, 1700, 1100}) {
            main->SetWindowPos(nullptr, 50, 50, width, 800, SWP_NOZORDER | SWP_NOACTIVATE);
            main->RecalcLayout();
            main->SendMessageToDescendants(WM_IDLEUPDATECMDUI, TRUE);
            pump();
            if (!check(main->AreMapCommandsExpanded(), "Ribbon commands visible and Dual Fuel unchecked after resize")) {
                close();
                return;
            }
        }
    }
    StopZoomAnimation();m_renderBackend="auto";
    nxSetViewCenter(m_context, m_hasSavedView ? m_savedLongitude : 129.04, m_hasSavedView ? m_savedLatitude : 35.10);
    nxSetDisplayScale(m_context, m_hasSavedView ? m_savedScale : 150000);
    CRect client;GetClientRect(&client);const int w=client.Width(),h=client.Height();
    RedrawMap();
    CString error;
    if(!check(EnsureStrAdapter(error),"STR adapter initialized")){out<<"STR initialization failed; see Viewer diagnostic"<<std::endl;close();return;}
    m_displayModeState=ViewerDisplayMode::DualFuel;UpdatePaneLayout();SyncCameraToS57();
    const auto hudAboveMaps=[&]() {
        return m_shortcutHud.IsWindowVisible() &&
            ::GetWindow(m_shortcutHud.GetSafeHwnd(),GW_HWNDPREV)==nullptr &&
            m_shortcutHud.SendMessage(WM_NCHITTEST,0,0)==HTTRANSPARENT;
    };
    if(!check(hudAboveMaps(),"shortcut HUD above live STR in Dual Fuel")){close();return;}
    const auto synced=[&](){double a=0,b=0,x=0,y=0;
        nxScreenToGeo(m_context,w*.5,h*.5,&a,&b);
        const bool got=m_strAdapter.GetCenter(x,y); out.precision(15); out<<"camera nx=("<<a<<","<<b<<") str=("<<x<<","<<y<<")"<<std::endl; double px=0,py=0; const bool projected=nxGeoToScreen(m_context,x,y,&px,&py)==NX_OK; const double error=std::hypot(px-w*.5,py-h*.5); out<<"camera_center_error_px="<<error<<std::endl; return got&&projected&&error<=1.0;};
    const auto precise=[&](){Invalidate(FALSE);UpdateWindow();return wait([&]{uint32_t current=0;
        return m_asyncFront&&!m_frameDirty&&!m_asyncRequestValid&&
        nxIsRenderSnapshotCurrent(m_context,m_asyncFront->request.snapshot->handle,NX_RENDER_SNAPSHOT_CHECK_CAMERA,&current)==NX_OK&&current;});};
    if(!check(precise(),"initial full camera frame")){close();return;}
    const auto checkHorizontalScale = [&]() {
        const int y = h / 2;
        const int left = w / 4, right = w * 3 / 4;
        double lon = 0.0, lat = 0.0;
        int leftX = 0, leftY = 0, rightX = 0, rightY = 0;
        if (nxScreenToGeo(m_context, left, y, &lon, &lat) != NX_OK ||
            !m_strAdapter.GetDevicePoint(lon, lat, leftX, leftY) ||
            nxScreenToGeo(m_context, right, y, &lon, &lat) != NX_OK ||
            !m_strAdapter.GetDevicePoint(lon, lat, rightX, rightY)) return false;
        const int error = (rightX - leftX) - (right - left);
        out << "horizontal_scale_error_px=" << error << std::endl;
        return std::abs(error) <= 2;
    };
    if (!check(checkHorizontalScale(), "projected longitude spans agree at initial scale")) { close(); return; }
    for(double rotation:{0.0,30.0,90.0,180.0,270.0,0.0}) {
        nxSetRotationDegrees(m_context,rotation);m_currentRotationDegrees=rotation;
        SyncCameraToS57();RedrawMap();
        if(!check(precise(),"rotation precise frame")){close();return;}
        for(bool right:{false,true}) {
            CPoint start(right?w*3/4:w/4,h/2),end(start.x+(right?-45:45),start.y+24);
            double lon=0,lat=0;nxScreenToGeo(m_context,start.x,start.y,&lon,&lat);
            if(right){POINT p{start.x,start.y};::MapWindowPoints(m_hWnd,m_strAdapter.GetViewHwnd(),&p,1);
                ::SendMessage(m_strAdapter.GetViewHwnd(),WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(p.x,p.y));}
            else OnLButtonDown(MK_LBUTTON,start);
            if(!check(m_dragging&&GetCapture()==this&&m_lastPoint==start,"host capture and full-client child input")){close();return;}
            OnMouseMove(MK_LBUTTON,end);
            double px=0,py=0;auto result=nxGeoToScreen(m_context,lon,lat,&px,&py);
            const double drift=std::hypot(px-end.x,py-end.y);
            out<<"rotation="<<rotation<<" right="<<right<<" anchor_drift_px="<<drift<<std::endl;
            if(!check(result==NX_OK&&drift<=1.0&&synced(),"rotated pan anchor and STR camera")){close();return;}
            // Repeated status/paint layout must not snap a preview back to origin.
            RECT before{},after{};if(m_mapGpuHwnd)::GetWindowRect(m_mapGpuHwnd,&before);
            UpdatePaneLayout();if(m_mapGpuHwnd)::GetWindowRect(m_mapGpuHwnd,&after);
            if(!check(EqualRect(&before,&after)!=FALSE,"layout does not reset preview")){close();return;}
            if(m_lastFrameWasGpu){HRGN clip=CreateRectRgn(0,0,0,0);::GetWindowRgn(m_mapGpuHwnd,clip);RECT bounds{};GetRgnBox(clip,&bounds);DeleteObject(clip);
                POINT origin{0,0};::MapWindowPoints(m_mapGpuHwnd,m_hWnd,&origin,1);
                if(!check(bounds.right+origin.x<=w/2,"GPU wipe seam remains fixed during pan")){close();return;}}
            OnLButtonUp(0,end);
            if(!check(synced()&&precise(),"release and asynchronous frame handoff")){close();return;}
        }
    }
    // S57-only still uses the common live camera, including wheel animation ticks.
    m_displayModeState=ViewerDisplayMode::S57_Only;UpdatePaneLayout();
    if(!check(hudAboveMaps(),"shortcut HUD above live STR in S57-only")){close();return;}
    const bool guide=m_showShortcutGuide;
    OnKeyDown(VK_F1,1,0);
    if(!check(m_showShortcutGuide!=guide&&hudAboveMaps(),"F1 compact HUD in S57-only")){close();return;}
    OnKeyDown(VK_F1,1,0);
    if(!check(m_showShortcutGuide==guide&&hudAboveMaps(),"F1 expanded HUD in S57-only")){close();return;}
    OnLButtonDown(MK_LBUTTON,CPoint(w/2,h/2));OnMouseMove(MK_LBUTTON,CPoint(w/2+60,h/2-30));OnLButtonUp(0,CPoint(w/2+60,h/2-30));
    if(!check(synced(),"S57-only pan synchronizes live camera")){close();return;}
    double oldScale=0;nxGetDisplayScale(m_context,&oldScale);
    CPoint wheel(w*3/4,h/2);ClientToScreen(&wheel);
    ::SendMessage(m_strAdapter.GetViewHwnd(),WM_MOUSEWHEEL,MAKEWPARAM(0,120),MAKELPARAM(wheel.x,wheel.y));
    if(!check(wait([&]{return !m_zoomAnimating;},5000),"S57-only wheel animation completes")){close();return;}
    double scale=0;nxGetDisplayScale(m_context,&scale);
    if(!check(scale < oldScale && synced() && checkHorizontalScale(), "S57-only wheel applies converted scale and center")) { close(); return; }
    OnDisplayMode();OnDisplayColor();
    if(!check(m_strAdapter.GetDisplayMode()==static_cast<int>(m_displayMode)&&
        m_strAdapter.GetDisplayColor()==(m_palette==1?3:(m_palette==2?4:0)),"STR display settings readback")){close();return;}
    m_displayModeState=ViewerDisplayMode::DualFuel;UpdatePaneLayout();RedrawMap();
    if(!check(precise(),"GPU recovery after S57-only")){close();return;}
    // A stale legacy completion must not re-enable the GPU after a mode switch.
    m_lastFrameWasGpu=false;UpdatePaneLayout();OnAsyncGpuPresented(1,0);
    if(!check(!m_lastFrameWasGpu,"legacy/stale present cannot revive GPU child")){close();return;}
    if(auto* main=DYNAMIC_DOWNCAST(CMainFrame,GetParentFrame())) {
        for(int width:{1100,1700}) {
            main->SetWindowPos(nullptr,50,50,width,800,SWP_NOZORDER|SWP_NOACTIVATE);
            pump();main->RecalcLayout();pump();
            for (auto expected : {ViewerDisplayMode::S57_Only, ViewerDisplayMode::S101_Only, ViewerDisplayMode::DualFuel}) {
                main->SendMessage(WM_COMMAND, ID_BUTTON_FUNC_DUALFUEL);
                main->SendMessageToDescendants(WM_IDLEUPDATECMDUI, TRUE);
                pump();
                if (!check(m_displayModeState == expected && main->AreMapCommandsExpanded() && hudAboveMaps(),
                    "Ribbon commands remain visible and Dual Fuel stays unchecked after transition")) {
                    close();
                    return;
                }
            }
        }
    }
    OnLButtonDown(MK_LBUTTON,CPoint(100,100));OnCancelMode();
    if(!check(!m_dragging && GetCapture()!=this,"capture cancellation ends drag")){close();return;}
    out<<"ALL_PASS"<<std::endl;close();
}
