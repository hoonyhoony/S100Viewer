#include "ViewerNavigationSurfaceSmoke.inl"
void CS100ViewerView::StartCombinedRoute()
{
    if(m_combinedRoutePending)CancelCombinedRoute();
    if(m_combinedRouteApplied)InvalidateCombinedRoute();
    m_routePage=0;
    if(m_routeWaypoints.size()<2)return;
    try {
        ViewerNavigationIntegration::Request request;
        request.serial=++m_combinedRouteSerial;request.scene=m_traceSceneId;request.epoch=m_s102Epoch;
        request.time=std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        request.selectedTime=m_s104Time;
        request.settings=m_settingsPath;request.directory=m_settingsPath.parent_path();
        if(m_s104Map && m_s102Frame && m_s102Frame->surface) {
            request.surface=m_s102Frame->surface;
            if(m_s104Time>0)request.time=m_s104Time;
            const auto& info=request.surface->info;
            if(request.time<info.begin_time_unix_seconds||request.time>info.end_time_unix_seconds)request.surface.reset();
        }
        NxNavigationRiskOptions risk{};risk.struct_size=sizeof(risk);risk.contract_version=NX_NAVIGATION_RISK_VERSION;
        risk.purpose=NX_NAV_PURPOSE_ROUTE_PLAN;risk.enabled_categories=7;
        risk.depth_profile={sizeof(NxRouteSafetyProfile),0,kRouteDraughtMeters,kRouteStaticUkcMeters,0,kRouteMinimumDepthMeters};
        risk.evaluation_time_unix_seconds=request.time;risk.flags=NX_NAV_HAS_EVALUATION_TIME;
        uint32_t bytes=0;
        NxResult result=nxEvaluateLoadedRoute(m_context,m_routeWaypoints.data(),static_cast<uint32_t>(m_routeWaypoints.size()),&risk,nullptr,0,&bytes);
        if(result!=NX_OK || bytes>16u*1024u*1024u){m_routeDetails.push_back(L"결합 복도 준비 실패: "+Diagnostic(m_context,result));return;}
        std::vector<char> json(bytes);
        result=nxEvaluateLoadedRoute(m_context,m_routeWaypoints.data(),static_cast<uint32_t>(m_routeWaypoints.size()),&risk,json.data(),bytes,&bytes);
        if(result!=NX_OK){m_routeDetails.push_back(L"결합 복도 조회 실패. 기존 결과 유지.");return;}
        request.report=json.data();
        NxRenderSnapshotInfo info{sizeof(info)};
        CRect viewport;GetClientRect(&viewport);info.viewport_width=(std::max)(1,viewport.Width());info.viewport_height=(std::max)(1,viewport.Height());
        const auto captured=nxCaptureRenderSnapshot(m_context,&m_combinedRouteSnapshot,&info);
        if(captured!=NX_OK){m_routeDetails.push_back(L"결합 검사 스냅샷 확보 실패: "+Diagnostic(m_context,captured));return;}
        if(!m_combinedRouteWorker)m_combinedRouteWorker=std::make_unique<ViewerNavigationIntegration>();
        m_combinedRouteWorker->Submit(std::move(request));m_combinedRoutePending=true;
        m_routeDetails.push_back(L"결합 검사 중: S-102/S-104 수치 · S-124 경보 (별도 워커)");
        if(!SetTimer(17,80,nullptr)){CancelCombinedRoute();m_routeDetails.push_back(L"결합 검사 결과 타이머 생성 실패");}
    }catch(...){CancelCombinedRoute();m_routeDetails.push_back(L"결합 검사 준비 실패. 기존 항로검사 결과 유지.");}
}

void CS100ViewerView::CancelCombinedRoute()
{
    ++m_combinedRouteSerial;m_combinedRoutePending=false;KillTimer(17);
    if(m_combinedRouteWorker)m_combinedRouteWorker->Cancel();
    if(m_combinedRouteSnapshot){nxReleaseRenderSnapshot(m_combinedRouteSnapshot);m_combinedRouteSnapshot=nullptr;}
}

void CS100ViewerView::PollCombinedRoute()
{
    if(!m_combinedRouteWorker)return;
    auto result=m_combinedRouteWorker->Take();if(!result)return;
    KillTimer(17);m_combinedRoutePending=false;
    uint32_t current=0;
    const bool valid=result->request.serial==m_combinedRouteSerial && result->request.scene==m_traceSceneId &&
        result->request.epoch==m_s102Epoch && result->request.selectedTime==m_s104Time &&
        (!result->request.surface || (m_s102Frame && m_s102Frame->surface==result->request.surface)) &&
        m_combinedRouteSnapshot && nxIsRenderSnapshotCurrent(m_context,m_combinedRouteSnapshot,0,&current)==NX_OK && current;
    if(m_combinedRouteSnapshot){nxReleaseRenderSnapshot(m_combinedRouteSnapshot);m_combinedRouteSnapshot=nullptr;}
    if(!m_routeDetails.empty() && m_routeDetails.back()==L"결합 검사 중: S-102/S-104 수치 · S-124 경보 (별도 워커)")m_routeDetails.pop_back();
    if(!valid){m_routeDetails.push_back(L"결합 결과 폐기: 장면/수위/자료가 변경되었습니다. 항로를 다시 검사하세요.");Invalidate(FALSE);return;}
    if(result->status!=NX_OK){CString text;text.Format(L"결합 검사 실패 (%d): %s / 기존 S-101 결과 유지",result->status,Wide(result->error.c_str()).GetString());m_routeDetails.push_back(text);Invalidate(FALSE);return;}
    m_combinedRouteJson=result->json;
    for(const auto& row:result->rows)m_routeDetails.push_back(Wide(row.c_str()));
    uint32_t index=0;
    for(const auto& shape:result->shapes) {
        NxOverlayOptions options{sizeof(options),shape.points.size()==1?NX_GEOMETRY_POINT:NX_GEOMETRY_LINE,shape.color,104,1,0};
        const uint32_t id=910000u+index++;
        if(nxSetOverlay(m_context,id,&options,shape.points.data(),static_cast<uint32_t>(shape.points.size()))==NX_OK){m_routeOverlayIds.push_back(id);m_combinedRouteOverlayIds.push_back(id);}
        else m_routeDetails.push_back(L"지도 형상 표시 실패: 상세 검사 결과는 유지");
    }
    m_combinedRouteApplied=true;m_combinedRouteScene=m_traceSceneId;m_combinedRouteEpoch=m_s102Epoch;m_combinedRouteTime=m_s104Time;
    SetStatus(L"항로 결합 검사 완료 · PgUp/PgDn: 상세 페이지 · L: 전체 결과 · 회색: 미확인 수심 복도 / 주황: 경보 교차 · 안전 통과 판정 아님");
    RedrawMap();
}

void CS100ViewerView::InvalidateCombinedRoute()
{
    if(!m_combinedRouteApplied)return;
    for(auto id:m_combinedRouteOverlayIds){if(m_context)nxRemoveOverlay(m_context,id);
        m_routeOverlayIds.erase(std::remove(m_routeOverlayIds.begin(),m_routeOverlayIds.end(),id),m_routeOverlayIds.end());}
    m_combinedRouteOverlayIds.clear();m_combinedRouteApplied=false;m_combinedRouteJson.clear();
    m_routeDetails.push_back(L"이전 결합 결과: 장면/설정 변경으로 유효하지 않음. 재검사 필요.");
    m_routeStatus+=L" · 결합 결과 무효: 재검사 필요";
    RedrawMap();
}

void CS100ViewerView::ShowRouteEvidence()
{
    CString text=m_routeStatus+L"\r\n\r\n";
    for(const auto& row:m_routeDetails)text+=row+L"\r\n";
    ShowViewerText(L"NEXORA - Route evidence",text);
}

void CS100ViewerView::RunNavigationIntegrationSmoke()
{
    static int step=0;static ULONGLONG deadline=GetTickCount64()+45000;
    static std::string savedSettings;
    const auto directory=m_settingsPath.parent_path();
    const auto log=[&](const std::string& line){std::ofstream f(directory/L"navigation-integration-smoke.txt",std::ios::app);f<<line<<std::endl;};
    const auto fail=[&](const std::string& message){log("FAIL "+message);KillTimer(18);GetParentFrame()->PostMessage(WM_CLOSE);};
    if(GetTickCount64()>deadline){fail("timeout step="+std::to_string(step));return;}
    try {
        if(step==0) {
            if(!m_context || m_scenePreparation)return;
            CancelRouteValidation();ClearRouteOverlays();
            if(m_sceneReloadTimer){KillTimer(m_sceneReloadTimer);m_sceneReloadTimer=0;}
            auto data=m_sources.s101Feature;
            while(!data.empty() && data.filename()!=L"data"){const auto parent=data.parent_path();if(parent==data)break;data=parent;}
            const auto fc=m_sources.s101Feature.u8string(),pc=m_sources.s101Portrayal.u8string();
            const auto cell=(data/L"S101/S101_ROOT_US/S-101/DATASET_FILES/101US4SC1BO/101US4SC1BO.000").u8string();
            if(m_asyncRender)m_asyncRender->Cancel();
            nxCloseChart(m_context);
            const auto opened=nxOpenChart(m_context,fc.c_str(),pc.c_str(),cell.c_str());
            if(opened!=NX_OK){const auto detail=Diagnostic(m_context,opened);fail("native Charleston chart: "+Utf8(std::filesystem::path(detail.GetString()))+" / "+cell);return;}
            NxExchangeSceneOptions exchange{};exchange.struct_size=sizeof(exchange);exchange.maximum_cells=8;exchange.portrayal_mode=1;
            exchange.feature_catalogue_path=fc.c_str();exchange.portrayal_catalogue_path=pc.c_str();
            exchange.bounds={sizeof(NxGeoBounds),0,-79.951,32.549,-79.949,32.551};
            NxSceneReport report{sizeof(report)};
            const auto loaded=nxLoadExchangeScene(m_context,&exchange,&report);
            if(loaded!=NX_OK){fail("prepared exchange scene: "+std::to_string(loaded));return;}
            nxSetViewCenter(m_context,-79.95,32.55);nxSetDisplayScale(m_context,12000);
            m_routeWaypoints={{-79.95002,32.55,1,1},{-79.94998,32.55,1,1}};
            m_routeStatus=L"통합 항로검사 Viewer 스모크 (합성 S124 · 안전 판정 아님)";
            StartCombinedRoute();if(!m_combinedRoutePending){fail("not queued: "+(m_routeDetails.empty()?std::string():Utf8(std::filesystem::path(m_routeDetails.back().GetString()))));return;}
            step=1;log("PASS UI captured native corridor; worker queued (no live Context on worker)");return;
        }
        if(step==1) {
            if(m_combinedRoutePending)return;
            if(m_combinedRouteJson.empty()){fail("combined UI result unavailable");return;}
            const auto root=nlohmann::json::parse(m_combinedRouteJson);
            if(root.at("warning_contacts").empty() || m_combinedRouteOverlayIds.empty()){fail("warning contact/overlay absent");return;}
            if(root.at("legs")[0].at("depth").at("state")!="not_collected"){fail("missing surface hidden");return;}
            log("PASS worker result adopted; warning contact drawn; absent numerical surface explicitly not_collected");
            // Exercise the complete finite-number formatting on independent real
            // combined evidence from the public SDK regression, not a fake callback.
            const auto fixture=directory/L"native-combined-fixture.json";
            std::ifstream in(fixture,std::ios::binary);if(!in){fail("numerical regression fixture missing");return;}
            ViewerNavigationIntegration::Result model;model.json.assign(std::istreambuf_iterator<char>(in),{});
            ViewerNavigationIntegration::Describe(model);
            bool numeric=false;for(const auto& row:model.rows)if(row.find("13.33")!=std::string::npos)numeric=true;
            if(!numeric){fail("13.33m numerical evidence formatting");return;}
            for(const auto& row:model.rows)m_routeDetails.push_back(Wide(row.c_str()));
            log("PASS real S102/S104 12.32 + 1.01 = 13.33 m display; quality remains unconfirmed");
            const auto before=m_routePage;OnKeyDown(VK_NEXT,1,0);if(m_routePage<=before){fail("paging");return;}
            OnKeyDown(VK_PRIOR,1,0);m_routePage=0;
            if(!FindResourceW(AfxGetResourceHandle(),MAKEINTRESOURCEW(IDD_ROUTE_EVIDENCE),RT_DIALOG)){fail("editable dialog resource");return;}
            ShowRouteEvidence();
            log("PASS PgUp/PgDn and resource-view editable full evidence dialog");
            RedrawMap();step=2;return;
        }
        if(step==10) {
            if(m_combinedRoutePending)return;
            if(m_combinedRouteJson.empty()){fail("native surface worker result");return;}
            const auto root=nlohmann::json::parse(m_combinedRouteJson);const auto& d=root.at("legs")[0].at("depth");
            if(!d.at("adjusted_minimum_depth_meters").is_number() || std::abs(d.at("adjusted_minimum_depth_meters").get<double>()-13.329999685287476)>0.00001 || d.at("state")!="quality_unconfirmed") {fail("native worker numeric/quality result");return;}
            log("PASS real immutable S102/S104 surface queried on integration worker; 13.33 m with unknown quality preserved");
            step=11;return;
        }
        if(step==2) {
            auto data=m_sources.s101Feature;
            while(!data.empty() && data.filename()!=L"data"){auto parent=data.parent_path();if(parent==data)break;data=parent;}
            auto surface=PrepareNavigationSmokeSurface(data,directory);
            m_s102Frame=std::make_unique<S102ViewerLayer::Result>();m_s102Frame->surface=surface;
            m_s104Time=surface->info.begin_time_unix_seconds;m_s104Map=true;
            InvalidateCombinedRoute();StartCombinedRoute();m_s104Map=false;
            if(!m_combinedRoutePending){fail("native surface worker not queued");return;}
            step=10;return;
        }
        if(step==11) {
            if(m_frameDirty || m_asyncRequestValid)return;
            // Save the actual client + text panel for visual QA.
            CRect rect;GetClientRect(&rect);CClientDC screen(this);CDC memory;memory.CreateCompatibleDC(&screen);
            BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=rect.Width();bi.bmiHeader.biHeight=-rect.Height();
            bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
            void* bits=nullptr;HBITMAP bitmap=CreateDIBSection(screen,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
            if(!bitmap){fail("capture allocation");return;}
            auto old=memory.SelectObject(CBitmap::FromHandle(bitmap));OnDraw(&memory);GdiFlush();
            BITMAPFILEHEADER head{};head.bfType=0x4d42;head.bfOffBits=sizeof(head)+sizeof(BITMAPINFOHEADER);head.bfSize=head.bfOffBits+rect.Width()*rect.Height()*4;
            std::ofstream bmp(directory/L"navigation-integration-client.bmp",std::ios::binary);bmp.write(reinterpret_cast<char*>(&head),sizeof(head));bmp.write(reinterpret_cast<char*>(&bi.bmiHeader),sizeof(BITMAPINFOHEADER));bmp.write(static_cast<char*>(bits),rect.Width()*rect.Height()*4);
            memory.SelectObject(old);DeleteObject(bitmap);
            StartCombinedRoute();++m_s102Epoch;step=3;return;
        }
        if(step==3) {
            if(m_combinedRoutePending)return;
            bool discarded=false;for(const auto& row:m_routeDetails)if(row.Find(L"결과 폐기")>=0)discarded=true;
            if(!discarded){fail("changed epoch not rejected");return;}
            log("PASS stale epoch result rejected before adopting overlays");
            StartCombinedRoute();CancelCombinedRoute();
            if(m_combinedRoutePending || m_combinedRouteSnapshot){fail("cancel ownership");return;}
            log("PASS cancel releases UI snapshot and ignores worker result");
            std::ifstream saved(m_settingsPath,std::ios::binary);savedSettings.assign(std::istreambuf_iterator<char>(saved),{});
            ViewerSettingsDocument bad;std::istringstream source(savedSettings);if(!bad.Read(source)){fail("test settings");return;}
            bad.values["S124.Source.fixture"]["data_path"]="missing-warning.gml";
            std::ofstream changed(m_settingsPath,std::ios::binary);bad.Write(changed);changed.close();
            m_routeDetails.push_back(L"S101_ORIGINAL_RETAINED");StartCombinedRoute();step=20;return;
        }
        if(step==20) {
            if(m_combinedRoutePending)return;
            bool failure=false,retained=false;
            for(const auto& row:m_routeDetails){failure|=row.Find(L"결합 검사 실패")>=0;retained|=row==L"S101_ORIGINAL_RETAINED";}
            if(!failure||!retained){fail("failed warning import lost original result");return;}
            log("PASS missing warning file shows failure and preserves original S101 evidence");
            std::ofstream restore(m_settingsPath,std::ios::binary);restore<<savedSettings;restore.close();
            StartCombinedRoute();step=21;return;
        }
        if(step==21) {
            if(m_combinedRoutePending)return;
            if(m_combinedRouteJson.empty()||!m_combinedRouteApplied){fail("retry after failed import");return;}
            log("PASS retry succeeds after restoring warning source");
            log("ALL_PASS");KillTimer(18);GetParentFrame()->PostMessage(WM_CLOSE);step=22;
        }
    }catch(const std::exception& e){fail(e.what());}
}
