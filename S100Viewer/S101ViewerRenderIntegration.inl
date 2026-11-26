// UI only. Completed buffers are immutable; worker owns all D2D resources.
static bool AsyncFrameEnabled(){static const bool enabled=[] {char value[8]{};return !(GetEnvironmentVariableA("NEXORA_DISABLE_ASYNC_FRAME",value,sizeof(value)) && value[0]=='1');}();return enabled;}
void CS100ViewerView::RecordUiPhase(const wchar_t* name,double milliseconds) noexcept {
    if(!ViewerTraceEnabled())return;
    try{auto& sample=m_uiSamples[name];++sample.calls;sample.maximum=(std::max)(sample.maximum,milliseconds);if(milliseconds>33)++sample.jank;
        if(sample.milliseconds.size()<4096)sample.milliseconds.push_back(milliseconds);
        if(milliseconds>33){CString text;text.Format(L"ui_phase name=%s elapsed=%.2f ms gesture=%llu scene=%llu dragging=%u loading=%u",name,milliseconds,m_traceGestureId,m_traceSceneId,m_dragging?1u:0u,m_scenePreparation?1u:0u);TraceViewer(text);}
    }catch(...){/* Diagnostics must not break input or exception cleanup. */}
}
bool CS100ViewerView::QueueAsyncFrame(uint32_t width,uint32_t height) {
    if(!AsyncFrameEnabled() || !m_context)return false;
    const auto started=std::chrono::steady_clock::now();
    auto snapshot=std::make_shared<ViewerRenderSnapshot>();snapshot->info.viewport_width=width;snapshot->info.viewport_height=height;
    const auto result=MeasureUi(L"snapshot_capture",[&]{return nxCaptureRenderSnapshot(m_context,&snapshot->handle,&snapshot->info);});
    if(result!=NX_OK)return false;
    const bool requestGpu=GpuPresentationRequested();
    if(requestGpu)EnsureGpuChildWindow();
    bool nominal = false;
    if (requestGpu) {
        nominal = true;
    } else if (m_forceNominalRender || (m_scenePreparation && m_preparationHadProgressiveCommit)) {
        nominal = true;
    } else if (m_expandFrameDue) {
        nominal = false;
    } else if (!m_dragging && !HasActiveFrame()) {
        nominal = true;
    } else {
        nominal = (m_renderedWidth <= width || m_renderedHeight <= height) && !m_dragging && !HasActiveFrame();
    }
    const uint32_t canvasW=nominal?width:(std::min)(4096u,width+width/2),canvasH=nominal?height:(std::min)(4096u,height+height/2);
    const auto& current=snapshot->info;const auto& previous=m_asyncSubmitted;
    if(m_asyncRequestValid && m_asyncSubmittedFull==!m_dragging && m_asyncSubmittedGpu==requestGpu &&
        m_asyncSubmittedCanvasW==canvasW && m_asyncSubmittedCanvasH==canvasH &&
        previous.scene_revision==current.scene_revision && previous.viewport_width==width && previous.viewport_height==height &&
        previous.center_longitude_degrees==current.center_longitude_degrees && previous.center_latitude_degrees==current.center_latitude_degrees &&
        previous.mercator_radians_per_pixel==current.mercator_radians_per_pixel && previous.clockwise_rotation_degrees==current.clockwise_rotation_degrees)return true;
    if(!m_frameDirty && !m_expandFrameDue && HasActiveFrame() &&
        m_lastFrameWasGpu==requestGpu &&
        m_renderedWidth==canvasW && m_renderedHeight==canvasH &&
        m_viewWidth==width && m_viewHeight==height &&
        std::abs(m_frameRotation-current.clockwise_rotation_degrees)<1e-8 &&
        m_asyncFront && m_asyncFront->request.snapshot &&
        m_asyncFront->request.snapshot->info.scene_revision==current.scene_revision &&
        std::abs(m_asyncFront->request.snapshot->info.center_longitude_degrees-current.center_longitude_degrees)<1e-8 &&
        std::abs(m_asyncFront->request.snapshot->info.center_latitude_degrees-current.center_latitude_degrees)<1e-8 &&
        std::abs(m_asyncFront->request.snapshot->info.mercator_radians_per_pixel-current.mercator_radians_per_pixel)<1e-12)return true;
    if(!m_asyncRender)m_asyncRender=std::make_unique<S101ViewerRenderWorker>(GetSafeHwnd(),m_mapGpuHwnd);
    else if(m_mapGpuHwnd)m_asyncRender->SetGpuHwnd(m_mapGpuHwnd);
    m_asyncSubmitted=current;m_asyncRequestValid=true;m_asyncSubmittedFull=!m_dragging;
    m_asyncSubmittedGpu=requestGpu;m_asyncSubmittedCanvasW=canvasW;m_asyncSubmittedCanvasH=canvasH;
    m_asyncRender->Submit({std::move(snapshot),++m_asyncSerial,canvasW,canvasH,!m_dragging,requestGpu});
    if(ViewerTraceEnabled()) {CString line;line.Format(L"async_frame queued serial=%llu scene=%llu capture=%.2f ms canvas=%ux%u gpu=%u",m_asyncSerial,current.scene_revision,
        std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count(),canvasW,canvasH,requestGpu?1u:0u);TraceViewer(line);}
    return true;
}
LRESULT CS100ViewerView::OnAsyncFrameReady(WPARAM,LPARAM) {
    if(!m_asyncRender)return 0;auto result=m_asyncRender->Take();if(!result)return 0;
    const auto started=std::chrono::steady_clock::now();
    // Ready is not presented. Keep the current front until Present succeeds.
    if(result->request.serial==m_asyncSerial && !result->gpu_ready)m_asyncRequestValid=false;
    uint32_t current=0;const auto& info=result->request.snapshot->info;CRect client;GetClientRect(&client);
    const bool isGpu = result->gpu_ready || result->gpu_presented;
    const uint32_t checkFlags = isGpu ? NX_RENDER_SNAPSHOT_CHECK_CAMERA : 0;
    CRect activeS101Rect; uint32_t expectedW = 0, expectedH = 0;
    GetActiveS101Viewport(activeS101Rect, expectedW, expectedH);
    bool accepted=m_context && result->status==NX_OK && (m_displayModeState != ViewerDisplayMode::S57_Only) &&
        (expectedW > 0 && expectedH > 0) && (info.viewport_width == expectedW) && (info.viewport_height == expectedH) &&
        MeasureUi(L"snapshot_check",[&]{return nxIsRenderSnapshotCurrent(m_context,result->request.snapshot->handle,checkFlags,&current);})==NX_OK && current;
    const bool isPolar = IsPolarProjectionActive();
    uint32_t currentGlobe = 0;
    const bool globeActive = m_context && nxIsGlobeActive(m_context, &currentGlobe) == NX_OK && currentGlobe != 0;
    NxGeoBounds bounds{sizeof(bounds)}; double rotation = 0;
    if (accepted && (isPolar || globeActive)) {
        accepted = false; // Polar/Globe never adopt Mercator async frames
    } else if (accepted) {
        accepted = nxGetViewBounds(m_context, &bounds) == NX_OK && nxGetRotationDegrees(m_context, &rotation) == NX_OK &&
            std::abs(rotation - info.clockwise_rotation_degrees) < 1e-8 &&
            std::abs((bounds.east_longitude_degrees - bounds.west_longitude_degrees) / (info.bounds.east_longitude_degrees - info.bounds.west_longitude_degrees) - 1) < 1e-7;
    }
    if (accepted && isGpu) {
        if (std::abs(bounds.west_longitude_degrees - info.bounds.west_longitude_degrees) > 1e-7 ||
            std::abs(bounds.south_latitude_degrees - info.bounds.south_latitude_degrees) > 1e-7) {
            accepted = false;
        }
    }
    if (accepted && result->gpu_ready) {
        m_asyncRender->ApproveGpuPresent(result->request.serial);
        return 0;
    }
    if(accepted) {
        auto adopted = std::make_shared<S101ViewerRenderWorker::Result>(*result);
        {UiScope phase{*this,L"front_adopt"};m_asyncFront=adopted;} // No pixel copy; released old CPU metadata is measured here.
        // Save center coordinate for exact geo-to-screen projection offset
        m_frameCenterLon = info.center_longitude_degrees;
        m_frameCenterLat = info.center_latitude_degrees;
        m_lastFrameWasGpu = adopted->gpu_presented;
        UpdatePaneLayout();
        m_renderedWidth=result->request.width;m_renderedHeight=result->request.height;
        m_viewWidth=info.viewport_width;m_viewHeight=info.viewport_height;m_frameBounds=info.bounds;m_frameRotation=info.clockwise_rotation_degrees;
        m_frameGlobeActive=false;m_frameOffset=CPoint(0,0);m_frameDirty=false;m_forceNominalRender=false;m_expandFrameDue=false;
        m_lastExposedFrameRenderAt=GetTickCount64();m_lastRenderMilliseconds=result->milliseconds;++m_s102BaseRevision;
        ++m_asyncAccepted;
        if(!m_dragging && !adopted->gpu_presented && !GpuPresentationRequested() &&
            result->request.width==info.viewport_width && !m_scenePreparation && !m_expandFrameTimer)
            m_expandFrameTimer=SetTimer(kExpandFrameTimer,kExpandFrameDelayMilliseconds,nullptr);
        if(m_progressFirstPaintPending){m_progressFirstPaintPending=false;m_progressFirstPaintMs=GetTickCount64()-m_sceneFlowStartedAt;}
        if(m_scenePreparation && m_preparationHadProgressiveCommit){m_lastProgressRenderAt=GetTickCount64();if(m_progressRenderTimer){KillTimer(m_progressRenderTimer);m_progressRenderTimer=0;}}
        if(m_sceneFirstPaintPending){m_sceneFirstPaintPending=false;CString line;line.Format(L"[NEXORA latency] wait=%llu begin=%llu worker=%llu commit=%llu cancel=%llu first_progressive_paint=%llu final_paint=%.0f end_to_end=%llu ms async_frame=1 gpu=%u\n",
            m_sceneWaitMs,m_sceneBeginMs,m_sceneWorkerMs,m_sceneCommitMs,m_sceneCancelMs,m_progressFirstPaintMs,result->milliseconds,GetTickCount64()-m_sceneFlowStartedAt,adopted->gpu_presented?1u:0u);OutputDebugStringW(line);}
        UpdateNavigation();Invalidate(FALSE);if(!m_dragging)UpdateWindow();
    }else {
        ++m_asyncDiscarded;
        if (result->request.serial == m_asyncSerial) {
            m_asyncRequestValid = false;
            if (result->request.gpu_requested && result->status != NX_OK) {
                m_gpuPresentFailed = true; // use BGRA until a new backend session
                m_frameDirty = true;
            }
        }
        Invalidate(FALSE);
    }
    const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    RecordUiPhase(L"publish",elapsed);
    m_asyncMaximumPublishMs=(std::max)(m_asyncMaximumPublishMs,elapsed);if(elapsed>33)++m_asyncPublishJank;
    if(ViewerTraceEnabled()){CString line;line.Format(L"async_frame ready serial=%llu accepted=%u result=%d patch=%u worker=%.2f ms publish=%.2f ms gpu=%u",result->request.serial,accepted,result->status,result->patch,result->milliseconds,elapsed,(result->gpu_ready||result->gpu_presented)?1u:0u);TraceViewer(line);}
    return 0;
}
