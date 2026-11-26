CString CS100ViewerView::WaterLevelDepthText(double longitude,double latitude) const {
    if(!m_s104Map || !m_s102Frame || !m_s102Frame->surface)return L"";
    const auto surface=m_s102Frame->surface;const auto& info=surface->info;
    NxGeoPoint point{longitude,latitude};uint32_t parts[]{0,1};
    NxWaterLevelGeometry geometry{sizeof(geometry),1,1,1,&point,parts};NxWaterLevelValue value{sizeof(value)};
    const auto code=surface->query(surface->handle,&geometry,0,0,0,info.vertical_datum_reference,info.vertical_datum_code,"",&value);
    CString text;
    if(code==NX_OK && (value.flags&2u))text.Format(L" | WLA 원본 %.2f → %.2f m (수위 %+.2f) | %s | %s%s",
        value.substituted_value,value.adjusted_value,value.water_level_meters,Wide(value.water_source).GetString(),
        S104Utc(value.begin_time_unix_seconds).GetString(),(value.flags&24u)?L" | 품질/epoch 미확인":L"");
    else if(code==NX_OK)text.Format(L" | WLA 미적용: %s",S104AdjustmentReason(value.status));
    else text.Format(L" | WLA 조회 실패 (%d)",code);
    return text;
}

bool CS100ViewerView::EnsureS102Worker()
{
    if(m_s102Worker) return true;
    if(m_sources.s102Root.empty() || m_sources.projectionRoot.empty()) return false;
    wchar_t module[MAX_PATH]{};
    if(!GetModuleFileNameW(nullptr,module,_countof(module))) return false;
    try {
        m_s102Worker=std::make_unique<S102ViewerLayer>(GetSafeHwnd(),
            std::filesystem::path(module).parent_path(),m_sources.S102Catalogue(),
            m_sources.s102Portrayal,m_sources.projectionRoot,m_sources.S104Catalogue(),
            m_sources.s104Feature,m_s104AllowUnsigned,m_sources.GridSources("S102"),m_sources.GridSources("S104"));
        return true;
    } catch(...) { return false; }
}
void CS100ViewerView::QueueS102Depth(double longitude,double latitude)
{
    m_depthSource=2; m_s101DepthStatus.Empty();
    ++m_depthQuerySerial; m_depthLongitude=longitude; m_depthLatitude=latitude;
    m_depthPanelVisible=true; m_lastS102DepthStatus=NX_ERROR_NOT_READY;
    m_lastS102Depth={sizeof(NxS102DepthInfo)};
    m_s102DepthPending=EnsureS102Worker();
    if(!m_s102DepthPending) { m_s102DepthStatus=L"S-102 grid: not configured / worker unavailable"; return; }
    m_s102DepthStatus=L"S-102 grid: querying...";
    m_s102Worker->SubmitDepth({m_depthQuerySerial,longitude,latitude});
}
void CS100ViewerView::DrawDepthPanel(CDC* dc,const CRect& viewport)
{
    if(!m_depthPanelVisible || viewport.Width()<260 || viewport.Height()<110) return;
    const int rowHeight=ViewerUiRow(),routeHeight=ViewerRouteHeight(viewport);
    const int top=viewport.top+10+(routeHeight?routeHeight+8:0)+(m_s102Enabled?ViewerProductHeight()+8:0);
    CRect panel(viewport.left+10,top,ViewerPanelRight(viewport),top+ViewerProductHeight());
    dc->FillSolidRect(panel,RGB(20,38,55));
    const int oldBk=dc->SetBkMode(TRANSPARENT);
    const auto oldColour=dc->SetTextColor(RGB(235,243,250));
    CRect line=panel; line.DeflateRect(8,4); line.bottom=line.top+rowHeight;
    CString header; header.Format(L"%s | LAT %.6f LON %.6f | 1: S-101 / 2: S-102",m_depthSource==1?L"S-101 Sounding":L"S-102 grid",m_depthLatitude,m_depthLongitude);
    dc->DrawText(header,line,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    line.OffsetRect(0,rowHeight); dc->DrawText(m_depthSource==1?m_s101DepthStatus:m_s102DepthStatus,line,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    dc->SetTextColor(oldColour); dc->SetBkMode(oldBk);
}

void CS100ViewerView::ResetS102Settings()
{
    CancelWaterLevelPreparation();
    if(m_context)nxClearWaterLevelPortrayal(m_context);
    InvalidateCombinedRoute();
    ++m_s102Epoch;
    if(m_s102Worker)m_s102Worker->CancelRender();
    m_s102CompositeValid=false;
    m_s102RequestValid=false;
    m_s102Frame.reset();
    if(m_s102Enabled) m_s102Status=L"S-102 preparing (test data)";
}

void CS100ViewerView::OnToggleS102()
{
    if(!m_context) return;
    m_s102Enabled=!m_s102Enabled;
    ResetS102Settings();
    if(m_s102Enabled) {
        if(!EnsureS102Worker()) { m_s102Enabled=false; m_s102Status=L"S-102 worker creation failed"; }
        SetStatus(L"S-102 test layer enabled / Alaska: sample area / F5: toggle");
    } else {
        // Hide presentation, retain the bounded worker/layer grid cache.
        ++m_depthQuerySerial;
        if(m_s102DepthPending) m_s102DepthStatus=L"S-102 grid: query cancelled";
        m_s102DepthPending=false;
        SetStatus(L"S-102 layer disabled");
    }
    SetFocus();
    Invalidate(FALSE);
}

void CS100ViewerView::CloseS102()
{
    CancelWaterLevelPreparation();
    ++m_depthQuerySerial;
    if(m_s102DepthPending) m_s102DepthStatus=L"S-102 grid: query cancelled";
    m_s102DepthPending=false;
    m_s102CompositeValid=false; m_s102CompositePixels.clear();
    m_s102Worker.reset();
    m_s102Frame.reset();
    m_s102RequestValid=false;

}

void CS100ViewerView::OnS102Alaska()
{
    if(!m_context) return;
    CRect rect; GetClientRect(&rect);
    if(rect.Width()<=0 || rect.Height()<=0) return;
    InitializeViewerView(uint32_t(rect.Width()),uint32_t(rect.Height()));
    if(m_sceneReloadTimer) { KillTimer(m_sceneReloadTimer); m_sceneReloadTimer=0; }
    if(m_scenePollTimer) { KillTimer(m_scenePollTimer); m_scenePollTimer=0; }
    if(m_scenePreparation) {
        nxCancelExchangeScenePreparation(m_context,m_scenePreparation);
        m_scenePreparation=nullptr;
    }
    m_sceneScheduledAt=0;
    m_sceneFirstPaintPending=false; m_progressFirstPaintPending=false;
    m_preparationHadProgressiveCommit=false;
    if(m_progressRenderTimer) { KillTimer(m_progressRenderTimer); m_progressRenderTimer=0; }
    CancelRouteValidation(); ClearRouteOverlays(); m_routeEditing=false;
    NxResult result=nxSetDisplayScale(m_context,120000.0);
    if(result==NX_OK) result=nxSetViewCenter(m_context,-133.45,54.8);
    if(result!=NX_OK) { SetStatus(Diagnostic(m_context,result)); return; }
    if(!m_s102Enabled) OnToggleS102();
    else ResetS102Settings();
    SetStatus(L"NOAA Alaska S-102 test data / F5: layer toggle / K: Korea");
    UpdateNavigation(); RedrawMap(); ScheduleSceneReload(false,true); SetFocus();
}

void CS100ViewerView::OnUpdateS102(CCmdUI* command)
{
    command->Enable(m_context!=nullptr);
    command->SetCheck(command->m_nID==ID_BUTTON_FUNC_S102 && m_s102Enabled?1:0);
}

void CS100ViewerView::QueueS102(uint32_t viewportWidth,uint32_t viewportHeight,
    uint32_t canvasWidth,uint32_t canvasHeight)
{
    if(!m_s102Enabled || !m_s102Worker || !m_context) return;
    uint32_t globe=0;
    if(nxIsGlobeActive(m_context,&globe)!=NX_OK || globe) {
        m_s102Status=L"S-102 hidden in globe overview"; m_s102RequestValid=false; return;
    }
    S102ViewerLayer::Request request{};
    auto& view=request.view;
        // S-101's 1.5x canvas need not force the same costly S-102 grid request.
    // Preserve full viewport resolution with a bounded drag margin.
    view.width=(std::min)(canvasWidth,viewportWidth+256);
    view.height=(std::min)(canvasHeight,viewportHeight+256);
    view.stride=view.width*4;
    NxPlanarCameraInfo cam{sizeof(cam)};
    if(nxGetPlanarCamera(m_context,&cam)!=NX_OK) return;
    view.projection_type=cam.projection_type;
    if(cam.projection_type!=0) {
        view.center_longitude_degrees=cam.center_longitude_degrees;
        view.center_latitude_degrees=cam.center_latitude_degrees;
        view.projected_center_x=cam.projected_center_x;
        view.projected_center_y=cam.projected_center_y;
        view.projected_meters_per_pixel=cam.ground_meters_per_pixel*cam.scale_factor_k;
        view.clockwise_rotation_degrees=cam.clockwise_rotation_degrees;
    } else {
        NxGeoBounds bounds{sizeof(NxGeoBounds)};
        if(nxGetViewBounds(m_context,&bounds)!=NX_OK ||
            nxScreenToGeo(m_context,viewportWidth*.5,viewportHeight*.5,
                &view.center_longitude_degrees,&view.center_latitude_degrees)!=NX_OK ||
            nxGetRotationDegrees(m_context,&view.clockwise_rotation_degrees)!=NX_OK) return;
        constexpr double radians=3.14159265358979323846/180.0;
        const double angle=view.clockwise_rotation_degrees*radians;
        const double span=std::abs(std::cos(angle))*viewportWidth+std::abs(std::sin(angle))*viewportHeight;
        if(span<=0) return;
        view.mercator_radians_per_pixel=(bounds.east_longitude_degrees-bounds.west_longitude_degrees)*radians/span;
    }
    if(m_s102RequestValid && std::memcmp(&view,&m_s102Submitted,sizeof(view))==0) return;
    NxDepthPortrayalSettings settings{sizeof(NxDepthPortrayalSettings)};
    if(nxGetDepthPortrayalSettings(m_context,&settings)!=NX_OK) return;
    request.settings={sizeof(NxS102DepthPortrayalSettings),settings.four_shades,m_palette,0,
        settings.shallow_contour_meters,settings.safety_contour_meters,settings.deep_contour_meters};
    request.epoch=m_s102Epoch; request.serial=++m_s102Serial;
    nxGetDisplayScale(m_context,&request.displayScaleDenominator);
    request.adjustMap=m_s104Map && m_s104Ready;request.strict=m_s104Strict;
    request.waterTime=m_s104Time;request.waterEndTime=m_s104Time+int64_t(m_s104RangeHours)*3600;request.forecastGeneration=m_s104ForecastGeneration;
    request.waterDataset=m_s104DatasetChoice?m_s104Datasets[size_t(m_s104DatasetChoice-1)].info.dataset_index:NX_S104_DATASET_AUTO;
    m_s102Submitted=view; m_s102RequestValid=true;
    m_s102Worker->Submit(request);
}

LRESULT CS100ViewerView::OnS102Ready(WPARAM,LPARAM)
{
    if(!m_s102Worker) return 0;
    auto depth=m_s102Worker->TakeDepthResult();
    if(depth && depth->request.serial==m_depthQuerySerial && m_depthSource==2) {
        m_s102DepthPending=false; m_lastS102DepthStatus=depth->status;
        if(depth->status==NX_OK) {
            m_lastS102Depth=depth->depth;
            CString uncertainty;
            if(depth->depth.flags&NX_S102_DEPTH_HAS_UNCERTAINTY)
                uncertainty.Format(L"%.2f m",depth->depth.uncertainty_meters);
            else uncertainty=L"not available";
            m_s102DepthStatus.Format(L"S-102 grid: %.2f m | uncertainty %s | %.2f m to grid | %s | datum %d:%d%s",
                depth->depth.depth_meters,uncertainty.GetString(),depth->depth.distance_meters,
                Wide(depth->depth.dataset_filename).GetString(),depth->depth.vertical_datum_reference,
                depth->depth.vertical_datum_code,
                (depth->depth.flags&NX_S102_DEPTH_NOT_FOR_NAVIGATION)?L" | TEST / NOT FOR NAVIGATION":L"");
        } else if(depth->status==NX_ERROR_NOT_FOUND) {
            m_s102DepthStatus=L"S-102 grid: no local coverage or valid depth (missing data)";
        } else {
            m_s102DepthStatus.Format(L"S-102 grid: query failed (%d) - %s",depth->status,
                Wide(nxGetResultMessage(depth->status)).GetString());
        }
        m_s102DepthStatus+=WaterLevelDepthText(depth->request.longitude,depth->request.latitude);
        SetStatus(m_s102DepthStatus);
        Invalidate(FALSE);
    }
    if(!m_s102Enabled) return 0;
    auto result=m_s102Worker->TakeResult();
    if(!result || result->request.epoch!=m_s102Epoch || result->request.serial!=m_s102Serial) return 0;
    m_s102MaximumGateWait=(std::max)(m_s102MaximumGateWait,result->gateWaitMilliseconds);
    if(result->status==NX_OK) {
        m_s102Status.Format(L"S-102 TEST - NOT FOR NAVIGATION | %u cells | cache %llu/%llu | datum %d:%d | %.0f ms",
            result->report.rendered_cells,result->report.cache_hits,result->report.cache_misses,
            result->report.vertical_datum_reference,result->report.vertical_datum_code,result->milliseconds);
        if(result->request.adjustMap) {
            CString wla;wla.Format(L" | S104 색상 시험 %s | 적용 %u / 미적용 %u / 품질미확인 %u | 등심선/객체 보정 · 항로 원본",
                S104Utc(result->request.waterTime).GetString(),result->adjustment.applied_count,
                result->adjustment.rejected_count,result->adjustment.unconfirmed_count);
            m_s102Status+=wla;
        }
        m_s102Frame=std::move(result);
    } else {
        m_s102Status.Format(L"S-102 unavailable: result %d%s",result->status,
            result->report.datum_conflict?L" (vertical datum mismatch)":L" (check DLL, catalogue and PC paths)");
        m_s102Frame.reset();
    }
    {CString perf;perf.Format(L"layer_work product=S102 serial=%llu total=%.2f gate_wait=%.2f work=%.2f ms wla=%u",m_s102Serial,m_s102Frame?m_s102Frame->milliseconds:0,m_s102Frame?m_s102Frame->gateWaitMilliseconds:0,m_s102Frame?m_s102Frame->milliseconds-m_s102Frame->gateWaitMilliseconds:0,m_s104Map?1u:0u);TraceViewer(perf);}
    TraceViewer(m_s102Status);
    Invalidate(FALSE);
    return 0;
}

void CS100ViewerView::BlendS102(uint32_t width,uint32_t height)
{
    UiScope uiPhase{*this,L"s102_wla_composition"};
    if(!m_s102Enabled || !m_s102Frame || !m_presentBits || !m_context) return;
    uint32_t globe=0;
    if(nxIsGlobeActive(m_context,&globe)!=NX_OK || globe) return;
    if(!m_s102Frame->report.painted_pixels) {
        m_s102CompositionStatus=L"S-102: no local valid grid coverage";
        return;
    }
    const auto& old=m_s102Frame->request.view;
    NxPlanarCameraInfo cam{sizeof(cam)};
    if(nxGetPlanarCamera(m_context,&cam)!=NX_OK) return;
    if(old.projection_type!=cam.projection_type) return;
    double longitude=cam.center_longitude_degrees,latitude=cam.center_latitude_degrees,rotation=cam.clockwise_rotation_degrees;
    double rpp=0,mpp=0;
    NxGeoBounds bounds{sizeof(NxGeoBounds)};
    constexpr double radians=3.14159265358979323846/180.0;
    const double angle=rotation*radians,c=std::cos(angle),s=std::sin(angle);
    if(cam.projection_type!=0) {
        mpp=cam.ground_meters_per_pixel*cam.scale_factor_k;
        if(mpp<=0 || !std::isfinite(mpp) || std::abs(rotation-old.clockwise_rotation_degrees)>1e-8 ||
            std::abs(mpp/old.projected_meters_per_pixel-1)>1e-7) return;
    } else {
        if(nxGetViewBounds(m_context,&bounds)!=NX_OK ||
            nxScreenToGeo(m_context,width*.5,height*.5,&longitude,&latitude)!=NX_OK ||
            nxGetRotationDegrees(m_context,&rotation)!=NX_OK) return;
        rpp=(bounds.east_longitude_degrees-bounds.west_longitude_degrees)*radians/
            (std::abs(c)*width+std::abs(s)*height);
        if(std::abs(rotation-old.clockwise_rotation_degrees)>1e-8 ||
            std::abs(rpp/old.mercator_radians_per_pixel-1)>1e-7) return;
    }
    const auto northing=[](double degrees) {
        constexpr double rad=3.14159265358979323846/180.0;
        constexpr double e=.08181919084262149;
        const double phi=degrees*rad;
        return std::asinh(std::tan(phi))-e*std::atanh(e*std::sin(phi));
    };
    const double x=(cam.projection_type!=0)
        ?((old.projected_center_x-cam.projected_center_x)/mpp)
        :((old.center_longitude_degrees-longitude)*radians/rpp);
    const double y=(cam.projection_type!=0)
        ?(-(old.projected_center_y-cam.projected_center_y)/mpp)
        :(-(northing(old.center_latitude_degrees)-northing(latitude))/rpp);
    const double ox=(double(width)-old.width)*.5+c*x-s*y;
    const double oy=(double(height)-old.height)*.5+s*x+c*y;
    if(!std::isfinite(ox) || !std::isfinite(oy) || std::abs(ox)>1e7 || std::abs(oy)>1e7) return;
    const int left=int(std::lround(ox)),top=int(std::lround(oy));
    const int x0=(std::max)(0,left),y0=(std::max)(0,top);
    const int x1=(std::min)(int(width),left+int(old.width));
    const int y1=(std::min)(int(height),top+int(old.height));
    if(x0>=x1 || y0>=y1) return;
    if(m_dragging && AsyncFrameEnabled()) {
        // Present only an already coherent composite of this same source/time
        // generation. Never run PC/Lua or a vector composition in a drag paint.
        const bool sameScale=(cam.projection_type!=0)
            ?(std::abs(m_s102CompositeView.projected_meters_per_pixel/mpp-1)<1e-7)
            :(std::abs(m_s102CompositeView.mercator_radians_per_pixel/rpp-1)<1e-7);
        if(m_s102CompositeValid && !m_scenePreparation && m_s102CachedScene==m_traceSceneId &&
            m_s102CachedEpoch==m_s102Frame->request.epoch && m_s102CachedSerial==m_s102Frame->request.serial &&
            m_s102CompositeView.projection_type==cam.projection_type && sameScale &&
            m_s102CompositePixels.size()==size_t(m_s102CompositeView.width)*m_s102CompositeView.height*4 &&
            std::abs(m_s102CompositeView.clockwise_rotation_degrees-rotation)<1e-8) {
            const auto& cv=m_s102CompositeView;
            const double dx=(cam.projection_type!=0)
                ?((cv.projected_center_x-cam.projected_center_x)/mpp)
                :((cv.center_longitude_degrees-longitude)*radians/rpp);
            const double dy=(cam.projection_type!=0)
                ?(-(cv.projected_center_y-cam.projected_center_y)/mpp)
                :(-(northing(cv.center_latitude_degrees)-northing(latitude))/rpp);
            const int left=int(std::lround((double(width)-cv.width)*.5+c*dx-s*dy));
            const int top=int(std::lround((double(height)-cv.height)*.5+s*dx+c*dy));
            const int ax=(std::max)(0,left),ay=(std::max)(0,top),bx=(std::min)(int(width),left+int(cv.width)),by=(std::min)(int(height),top+int(cv.height));
            for(int row=ay;row<by;++row)if(ax<bx)std::memcpy(m_presentBits+(size_t(row)*width+ax)*4,m_s102CompositePixels.data()+(size_t(row-top)*cv.width+size_t(ax-left))*4,size_t(bx-ax)*4);
            m_s102CompositionStatus=m_s102CompositeStatus+L" | 이동 미리보기";
        }else m_s102CompositionStatus=L"S-102/WLA: 이동 중 원본 S-101 미리보기 · 결합 갱신 대기";
        return;
    }
    // 준비/새 원본 프레임이 미확정인 페인트에서 구 장면의 PC를 반복 생성하지 않는다.
    // 다음 승인 프레임 또는 자료 완료 통지가 다시 그리기를 요청한다.
    if(AsyncFrameEnabled() && (m_scenePreparation || m_frameDirty || m_asyncRequestValid)) {
        ++m_s102CompositionDeferred;
        m_s102CompositionStatus=L"S-102/WLA: waiting for a settled source frame";
        return;
    }
    NxS102PlanarRenderView current{};
    current.struct_size=sizeof(current);
    current.projection_type=cam.projection_type;
    current.width=width; current.height=height; current.stride=width*4;
    current.center_longitude_degrees=longitude; current.center_latitude_degrees=latitude;
    current.mercator_radians_per_pixel=rpp;
    current.projected_center_x=(cam.projection_type!=0)?cam.projected_center_x:0.0;
    current.projected_center_y=(cam.projection_type!=0)?cam.projected_center_y:0.0;
    current.projected_meters_per_pixel=mpp;
    current.clockwise_rotation_degrees=rotation;
    const auto bytes=std::size_t(width)*height*4;
    if(m_sceneLoaded && !m_scenePreparation && !m_frameDirty && m_s102CompositeValid &&
        m_s102CachedBaseRevision==m_s102BaseRevision && m_s102CachedScene==m_traceSceneId &&
        m_s102CachedEpoch==m_s102Frame->request.epoch && m_s102CachedSerial==m_s102Frame->request.serial &&
        std::memcmp(&current,&m_s102CompositeView,sizeof(current))==0 && m_s102CompositePixels.size()==bytes) {
        std::memcpy(m_presentBits,m_s102CompositePixels.data(),bytes);
        m_s102CompositionStatus=m_s102CompositeStatus; ++m_s102CompositeHits;
        return;
    }
    m_s102CompositionStatus.Empty();
    if(m_sceneLoaded || m_scenePreparation) {
        // Raster and chart must describe the same current Mercator camera.
        // The SDK preserves S101 land, coastlines, hazards and safety objects.
        std::vector<unsigned char> aligned(std::size_t(width)*height*4,0);
        for(int row=y0;row<y1;++row)
            std::memcpy(aligned.data()+(std::size_t(row)*width+x0)*4,
                m_s102Frame->pixels.data()+std::size_t(row-top)*old.stride+std::size_t(x0-left)*4,
                std::size_t((std::max)(0,x1-x0))*4);
        NxBathymetryFrame frame{}; frame.struct_size=sizeof(frame);
        frame.flags=NX_BATHYMETRY_EVALUATION_ONLY|NX_BATHYMETRY_CLIP_UNVERIFIED;
        // A shifted/dirty drag preview is not an exact render of this camera.
        // Let the SDK render its own base in that case.
        if(!m_frameDirty && !m_dragging && !m_scenePreparation &&
            bounds.west_longitude_degrees==m_frameBounds.west_longitude_degrees &&
            bounds.east_longitude_degrees==m_frameBounds.east_longitude_degrees &&
            bounds.south_latitude_degrees==m_frameBounds.south_latitude_degrees &&
            bounds.north_latitude_degrees==m_frameBounds.north_latitude_degrees)
            frame.flags|=NX_BATHYMETRY_USE_RENDERED_BASE;
        frame.width=width;frame.height=height;
        frame.stride=width*4;frame.pixels=aligned.data();frame.buffer_size=aligned.size();
        frame.center_longitude_degrees=longitude;frame.center_latitude_degrees=latitude;
        frame.mercator_radians_per_pixel=rpp;frame.clockwise_rotation_degrees=rotation;
        frame.vertical_datum_reference=m_s102Frame->report.vertical_datum_reference;
        frame.vertical_datum_code=m_s102Frame->report.vertical_datum_code;
        NxBathymetryCompositionReport report{sizeof(report)};
        ++m_s102CompositeMisses;
        NxResult status=NX_ERROR_NOT_READY;
        if(cam.projection_type!=0) {
            NxBathymetryPlanarFrame pframe{}; pframe.struct_size=sizeof(pframe);
            pframe.flags=NX_BATHYMETRY_EVALUATION_ONLY|NX_BATHYMETRY_CLIP_UNVERIFIED;
            pframe.projection_type=cam.projection_type;
            pframe.width=width; pframe.height=height; pframe.stride=width*4;
            pframe.pixels=aligned.data(); pframe.buffer_size=aligned.size();
            pframe.center_longitude_degrees=cam.center_longitude_degrees;
            pframe.center_latitude_degrees=cam.center_latitude_degrees;
            pframe.projected_center_x=cam.projected_center_x;
            pframe.projected_center_y=cam.projected_center_y;
            pframe.projected_meters_per_pixel=mpp;
            pframe.clockwise_rotation_degrees=cam.clockwise_rotation_degrees;
            pframe.vertical_datum_reference=m_s102Frame->report.vertical_datum_reference;
            pframe.vertical_datum_code=m_s102Frame->report.vertical_datum_code;
            if(m_s104Map && m_s102Frame->surface) {
                const auto surface=m_s102Frame->surface;
                NxWaterLevelPortrayalReport values{sizeof(values)};
                if(!EnsureWaterLevelPortrayal(surface,values)) {
                    m_s102CompositionStatus=m_wlaFailed?L"WLA: preparation failed; original chart retained (F2 details)":L"WLA: preparing corrected chart in background";
                    return;
                }
                std::vector<uint8_t> edge(bytes,0);std::vector<uint16_t> quality(size_t(width)*height,0);
                for(int row=y0;row<y1;++row) {
                    std::memcpy(edge.data()+(size_t(row)*width+x0)*4,m_s102Frame->lines.data()+(size_t(row-top)*old.width+x0-left)*4,size_t(x1-x0)*4);
                    std::memcpy(quality.data()+size_t(row)*width+x0,m_s102Frame->quality.data()+size_t(row-top)*old.width+x0-left,size_t(x1-x0)*2);
                }
                NxWaterLevelPlanarFrame combined{sizeof(combined),0,surface->info.identity_low,surface->info.identity_high,pframe,
                    edge.data(),edge.size(),quality.data(),quality.size()*2,m_s102Frame->request.settings.palette,m_s102Frame->request.settings.four_shades,
                    m_s102Frame->request.settings.shallow_contour_meters,m_s102Frame->request.settings.safety_contour_meters,m_s102Frame->request.settings.deep_contour_meters};
                status=MeasureUi(L"wla_raster",[&]{return nxRenderChartWithWaterLevelPlanar(m_context,&combined,width*4,m_presentBits,uint64_t(width)*height*4,&report);});
                if(status==NX_OK)m_s102CompositionStatus.Format(L"WLA: 수심/등심선/객체 같은 시각 | 속성 적용 %u / 미적용 %u / 품질미확인 %u | 항로 원본",
                    values.adjusted_count,values.unprocessed_count,values.unconfirmed_count);
            } else {
                status=nxRenderChartWithBathymetryPlanar(m_context,&pframe,width*4,m_presentBits,uint64_t(width)*height*4,&report);
            }
        } else if(m_s104Map && m_s102Frame->surface) {
            const auto surface=m_s102Frame->surface;
            NxWaterLevelPortrayalReport values{sizeof(values)};
            if(!EnsureWaterLevelPortrayal(surface,values)) {
                m_s102CompositionStatus=m_wlaFailed?L"WLA: preparation failed; original chart retained (F2 details)":L"WLA: preparing corrected chart in background";
                return;
            }
            status=NX_OK;
            if(status==NX_OK) {
                std::vector<uint8_t> edge(bytes,0);std::vector<uint16_t> quality(size_t(width)*height,0);
                for(int row=y0;row<y1;++row) {
                    std::memcpy(edge.data()+(size_t(row)*width+x0)*4,m_s102Frame->lines.data()+(size_t(row-top)*old.width+x0-left)*4,size_t(x1-x0)*4);
                    std::memcpy(quality.data()+size_t(row)*width+x0,m_s102Frame->quality.data()+size_t(row-top)*old.width+x0-left,size_t(x1-x0)*2);
                }
                NxWaterLevelFrame combined{sizeof(combined),0,surface->info.identity_low,surface->info.identity_high,frame,
                    edge.data(),edge.size(),quality.data(),quality.size()*2,m_s102Frame->request.settings.palette,m_s102Frame->request.settings.four_shades,
                    m_s102Frame->request.settings.shallow_contour_meters,m_s102Frame->request.settings.safety_contour_meters,m_s102Frame->request.settings.deep_contour_meters};
                status=MeasureUi(L"wla_raster",[&]{return nxRenderChartWithWaterLevel(m_context,&combined,width*4,m_presentBits,uint64_t(width)*height*4,&report);});
                if(status==NX_OK)m_s102CompositionStatus.Format(L"WLA: 수심/등심선/객체 같은 시각 | 속성 적용 %u / 미적용 %u / 품질미확인 %u | 항로 원본",
                    values.adjusted_count,values.unprocessed_count,values.unconfirmed_count);
            }
        } else status=nxRenderChartWithBathymetry(m_context,&frame,width*4,m_presentBits,uint64_t(width)*height*4,&report);
        if(status==NX_OK && !(m_s104Map && m_s102Frame->surface)) {
            const auto held=report.unknown_datum_pixels+report.incompatible_datum_pixels;
            m_s102CompositionStatus.Format(L"S-102 TEST: %llu pixels displayed, %llu unverified held | S101 warnings retained / ESC not applied",
                report.valid_pixels-held,held);
        }
        else if(status!=NX_OK && report.unknown_datum_pixels) m_s102CompositionStatus=L"S-102 held: S-101 SoundingDatum is missing over grid coverage";
        else if(status!=NX_OK && report.incompatible_datum_pixels) m_s102CompositionStatus=L"S-102 held: incompatible or ambiguous vertical datums";
        else if(status!=NX_OK)m_s102CompositionStatus=L"S-102 held: waiting for a matching, settled S-101 scene";
        m_s102CompositeValid=status==NX_OK && !m_scenePreparation && !m_frameDirty;
        if(m_s102CompositeValid) {
            m_s102CompositePixels.assign(m_presentBits,m_presentBits+bytes);
            m_s102CompositeView=current; m_s102CompositeStatus=m_s102CompositionStatus;
            m_s102CachedBaseRevision=m_s102BaseRevision; m_s102CachedScene=m_traceSceneId;
            m_s102CachedEpoch=m_s102Frame->request.epoch; m_s102CachedSerial=m_s102Frame->request.serial;
        }
        return; // On error the SDK leaves the S101 presentation untouched.
    }
    m_s102CompositionStatus=L"S-102 standalone TEST: no S-101 chart; not for navigation";
    for(int row=y0;row<y1;++row) for(int col=x0;col<x1;++col) {
        const auto* source=m_s102Frame->pixels.data()+std::size_t(row-top)*old.stride+std::size_t(col-left)*4;
        if(!source[3]) continue;
        auto* target=m_presentBits+(std::size_t(row)*width+col)*4;
        const unsigned alpha=source[3];
        for(int channel=0;channel<3;++channel)
            target[channel]=static_cast<unsigned char>((source[channel]*alpha+target[channel]*(255-alpha)+127)/255);
        target[3]=255;
    }
}

void CS100ViewerView::DrawS102Panel(CDC* dc,const CRect& viewport)
{
    if(!m_s102Enabled) return;
    const int rowHeight=ViewerUiRow(),routeHeight=ViewerRouteHeight(viewport);
    const int top=viewport.top+10+(routeHeight?routeHeight+8:0);
    CRect panel(viewport.left+10,top,ViewerPanelRight(viewport),top+ViewerProductHeight());
    dc->FillSolidRect(panel,RGB(20,38,55));
    const int oldBk=dc->SetBkMode(TRANSPARENT);
    const auto oldColour=dc->SetTextColor(RGB(235,243,250));
    panel.DeflateRect(8,2);
    const CString label=m_s102CompositionStatus.IsEmpty()?m_s102Status:(m_s102CompositionStatus+L" | "+m_s102Status);
    CRect firstLine=panel;firstLine.bottom=firstLine.top+rowHeight;
    dc->DrawText(label,firstLine,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    CRect secondLine=panel;secondLine.top=firstLine.bottom;
    CString legend;
    if(m_s102Frame) {
        const auto& settings=m_s102Frame->request.settings;
        const double whiteFrom=settings.four_shades?settings.deep_contour_meters:settings.safety_contour_meters;
        legend.Format(L"%u shades | Safety contour %.1f m | %s: depth >= %.1f m | Grid depths %.1f - %.1f m",
            settings.four_shades?4u:2u,settings.safety_contour_meters,settings.palette==0?L"White/pale":L"Deep-water colour",whiteFrom,
            m_s102Frame->report.minimum_depth,m_s102Frame->report.maximum_depth);
    } else legend=L"S-102 colours use the current Shades and contour settings.";
    if(m_s104Map) {
        CString badge;
        if(m_s102Frame && m_s102Frame->request.adjustMap)badge.Format(
            L"WLA 보정(시험) · 수심/등심선/객체 | %s | 적용 %u / 원본 %u / 품질미확인 %u",
            S104Utc(m_s102Frame->request.waterTime).GetString(),m_s102Frame->adjustment.applied_count,
            m_s102Frame->adjustment.rejected_count,m_s102Frame->adjustment.unconfirmed_count);
        else badge=L"S104 수심색 계산 대기/실패 · 원본 표시 | 항로: 원본";
        if(m_s102Frame && m_s102Frame->request.adjustMap && m_s102Frame->request.waterEndTime!=m_s102Frame->request.waterTime)badge+=L" ~ "+S104Utc(m_s102Frame->request.waterEndTime)+L" 최소 수위";
        if(m_s102Frame && m_s102Frame->request.adjustMap) {
            const auto& counts=m_s102Frame->rejectionCounts;
            const auto most=std::max_element(counts.begin()+1,counts.end());
            if(*most) {CString reason;reason.Format(L" | 주 미적용: %s (%u점)",S104AdjustmentReason(uint32_t(most-counts.begin())),*most);badge+=reason;}
        }
        legend=badge;
    }
    dc->DrawText(legend,secondLine,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    dc->SetTextColor(oldColour); dc->SetBkMode(oldBk);
}

void CS100ViewerView::CancelWaterLevelPreparation() {
    if(m_wlaJob)nxCancelWaterLevelPreparation(m_wlaJob->handle);
    if(m_wlaWorker)m_wlaWorker->Cancel();m_wlaJob.reset();m_wlaCommitted=false;m_wlaFailed=false;if(::IsWindow(GetSafeHwnd()))KillTimer(21);
}
bool CS100ViewerView::EnsureWaterLevelPortrayal(const std::shared_ptr<S102ViewerSurface>& surface,NxWaterLevelPortrayalReport& out) {
    const auto& info=surface->info;
    if(m_wlaFailed && m_wlaScene==m_traceSceneId && m_wlaEpoch==m_s102Epoch && m_wlaLow==info.identity_low && m_wlaHigh==info.identity_high)return false;
    if(m_wlaCommitted && m_wlaScene==m_traceSceneId && m_wlaEpoch==m_s102Epoch &&
       m_wlaLow==info.identity_low && m_wlaHigh==info.identity_high){out=m_wlaReport;return true;}
    if(m_wlaJob && m_wlaJob->scene==m_traceSceneId && m_wlaJob->epoch==m_s102Epoch &&
       m_wlaJob->surface->info.identity_low==info.identity_low && m_wlaJob->surface->info.identity_high==info.identity_high)return false;
    CancelWaterLevelPreparation();
    if(!m_wlaWorker)m_wlaWorker=std::make_unique<ViewerWaterLevelPreparation>();
    auto job=std::make_shared<ViewerWaterLevelPreparation::Job>();job->surface=surface;job->scene=m_traceSceneId;job->epoch=m_s102Epoch;
    const auto started=std::chrono::steady_clock::now();
    const auto result=MeasureUi(L"wla_capture",[&]{return nxCaptureWaterLevelPreparation(m_context,&job->handle);});
    m_wlaMaxCaptureMs=(std::max)(m_wlaMaxCaptureMs,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count());
    if(result!=NX_OK)return false;
    m_wlaJob=job;m_wlaWorker->Submit(job);SetTimer(21,20,nullptr);return false;
}
void CS100ViewerView::PollWaterLevelPreparation() {
    if(!m_wlaWorker||!m_wlaJob){KillTimer(21);return;}
    auto done=m_wlaWorker->Take();if(!done)return;
    if(done!=m_wlaJob)return;
    KillTimer(21);
    const bool matches=m_context && m_s104Map && m_s102Frame && m_s102Frame->surface &&
        done->scene==m_traceSceneId && done->epoch==m_s102Epoch &&
        done->surface->info.identity_low==m_s102Frame->surface->info.identity_low && done->surface->info.identity_high==m_s102Frame->surface->info.identity_high;
    NxResult result=done->status;const auto started=std::chrono::steady_clock::now();
    if(matches && result==NX_OK)result=MeasureUi(L"wla_commit",[&]{return nxCommitWaterLevelPreparation(m_context,done->handle,&done->report);});
    else if(!matches)result=NX_ERROR_BUSY;
    const double commit=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    m_wlaMaxCommitMs=(std::max)(m_wlaMaxCommitMs,commit);m_wlaMaxWorkMs=(std::max)(m_wlaMaxWorkMs,done->elapsed);
    m_wlaLastInfo=done->info;
    if(result!=NX_OK && result!=NX_ERROR_BUSY && result!=NX_ERROR_NOT_READY){m_wlaFailed=true;m_wlaScene=done->scene;m_wlaEpoch=done->epoch;m_wlaLow=done->surface->info.identity_low;m_wlaHigh=done->surface->info.identity_high;}
    if(result==NX_OK) {
        m_wlaCommitted=true;m_wlaScene=done->scene;m_wlaEpoch=done->epoch;
        m_wlaLow=done->surface->info.identity_low;m_wlaHigh=done->surface->info.identity_high;m_wlaReport=done->report;
        m_s102CompositeValid=false;
    }
    CString line;line.Format(L"wla_async result=%d worker=%.2f commit=%.2f ms model=%.2f evaluate=%.2f lua_compile=%.2f assembly=%.2f workers=%u cache=%u inputs=%u",
        result,done->elapsed,commit,done->info.model_ms,done->info.evaluation_ms,done->info.portrayal_ms,done->info.assembly_ms,done->info.worker_count,done->info.cache_hit,done->info.reused_cell_inputs);
    TraceViewer(line);SetStatus(line);m_wlaJob.reset();Invalidate(FALSE);
}
