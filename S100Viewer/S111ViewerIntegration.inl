static CString S111Utc(int64_t utc){ULARGE_INTEGER value{};value.QuadPart=uint64_t(utc+11644473600LL)*10000000;FILETIME ft{value.LowPart,value.HighPart};SYSTEMTIME st{};FileTimeToSystemTime(&ft,&st);CString text;text.Format(L"%04u-%02u-%02u %02u:%02u UTC",st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute);return text;}
void CS100ViewerView::OnS111Toggle(){m_s111Enabled=!m_s111Enabled;m_s111Signature.clear();m_s111QueryCameraKey.clear();m_s111ArrowView.clear();m_s111PointPending=false;++m_s111Serial;
 if(!m_s111Enabled){m_s111Values.clear();SetStatus(L"S-111 표시 꺼짐");Invalidate(FALSE);return;}
 try{if(!m_s111Worker){if(m_sources.s111Root.empty()||m_sources.s111Feature.empty()){m_s111Enabled=false;SetStatus(L"[S111] 데이터 및 FC 경로를 지정하세요.");return;}wchar_t module[MAX_PATH]{};GetModuleFileNameW(nullptr,module,_countof(module));m_s111Worker=std::make_unique<S111ViewerLayer>(GetSafeHwnd(),fs::path(module).parent_path(),m_sources.s111Root,m_sources.s111Feature,m_s111Flags,m_sources.GridSources("S111"));S111ViewerLayer::Request r;r.serial=++m_s111Serial;r.load=true;m_s111Worker->Submit(std::move(r));m_s111Status=L"S-111 데이터 읽는 중";}
 }catch(...){m_s111Enabled=false;SetStatus(L"S-111 worker를 시작할 수 없습니다.");return;}
 RedrawMap();}
void CS100ViewerView::OnS111Previous(){if(m_s111Times.empty())return;if(m_s111TimeIndex>0)--m_s111TimeIndex;++m_s111Serial;m_s111PointPending=false;m_s111Values.clear();m_s111ArrowSegments.clear();m_s111Drawn=0;m_s111Signature.clear();m_s111QueryCameraKey.clear();m_s111ArrowView.clear();Invalidate(FALSE);}
void CS100ViewerView::OnS111Next(){if(m_s111TimeIndex+1<m_s111Times.size())++m_s111TimeIndex;++m_s111Serial;m_s111PointPending=false;m_s111Values.clear();m_s111ArrowSegments.clear();m_s111Drawn=0;m_s111Signature.clear();m_s111QueryCameraKey.clear();m_s111ArrowView.clear();Invalidate(FALSE);}
void CS100ViewerView::OnS111Move(){if(!m_s111HasFocus){if(!m_s111Enabled)OnS111Toggle();SetStatus(L"S-111 로딩 후 자료 위치 버튼을 다시 누르세요.");return;}nxSetDisplayScale(m_context,2500000);nxSetViewCenter(m_context,m_s111FocusX,m_s111FocusY);++m_s111Serial;m_s111PointPending=false;m_s111Values.clear();m_s111ArrowSegments.clear();m_s111Drawn=0;m_s111Signature.clear();m_s111QueryCameraKey.clear();m_s111ArrowView.clear();RedrawMap();}
void CS100ViewerView::QueueS111(const CRect& rect,bool point,CPoint cursor){if(!m_s111Enabled||!m_s111Worker||m_s111Times.empty()||(!point&&m_s111PointPending))return;uint32_t globe=0;if(nxIsGlobeActive(m_context,&globe)!=NX_OK||globe)return;
 NxPlanarCameraInfo cam{sizeof(cam)};if(nxGetPlanarCamera(m_context,&cam)!=NX_OK)return;
 std::vector<double> cameraKey;
 if(!point){
  cameraKey={double(cam.projection_type),cam.center_longitude_degrees,cam.center_latitude_degrees,cam.projected_center_x,cam.projected_center_y,cam.ground_meters_per_pixel,cam.clockwise_rotation_degrees,double(rect.Width()),double(rect.Height()),double(m_s111TimeIndex)};
  if(cameraKey==m_s111QueryCameraKey)return;
 }
 std::vector<NxS111Query> queries;std::vector<double> signature;signature.push_back(double(cam.projection_type));signature.push_back(double(m_s111TimeIndex));signature.push_back(rect.Width());signature.push_back(rect.Height());signature.push_back(point?1:0);
 auto add=[&](double x,double y){double lon=0,lat=0;if(nxCameraScreenToGeo(m_context,x,y,&lon,&lat)!=NX_OK)return;NxS111Query q{};q.struct_size=sizeof(q);q.dataset_index=NX_S111_DATASET_AUTO;q.point={sizeof(NxQPointQueryV1),1,1,0,lon,lat,m_s111Times[m_s111TimeIndex],1,1,0,0,0};queries.push_back(q);signature.push_back(lon);signature.push_back(lat);};
 if(point)add(cursor.x,cursor.y);else {int step=(std::max)(64,int(std::sqrt(double(rect.Width())*rect.Height()/1024)));for(int y=step/2;y<rect.Height();y+=step)for(int x=step/2;x<rect.Width();x+=step)add(x,y);}
 if(queries.empty()||(!point&&signature==m_s111Signature))return;if(!point)m_s111QueryCameraKey=std::move(cameraKey);m_s111Signature=std::move(signature);S111ViewerLayer::Request r;r.serial=++m_s111Serial;r.point=point;r.projectionType=cam.projection_type;m_s111PointPending=point;r.queries=std::move(queries);m_s111Worker->Submit(std::move(r));}
LRESULT CS100ViewerView::OnS111Ready(WPARAM,LPARAM){if(!m_s111Worker)return 0;auto r=m_s111Worker->TakeResult();if(!r||(r->request.serial!=m_s111Serial&&!r->request.load))return 0;if(r->request.point)m_s111PointPending=false;m_s111MaximumGateWait=(std::max)(m_s111MaximumGateWait,r->gateWaitMilliseconds);m_s111MaximumWork=(std::max)(m_s111MaximumWork,r->milliseconds-r->gateWaitMilliseconds);{CString perf;perf.Format(L"layer_work product=S111 serial=%llu total=%.2f gate_wait=%.2f work=%.2f ms points=%u",r->request.serial,r->milliseconds,r->gateWaitMilliseconds,r->milliseconds-r->gateWaitMilliseconds,unsigned(r->values.size()));TraceViewer(perf);}
 if(r->status!=NX_OK){if(r->request.load){m_s111Worker.reset();m_s111Enabled=false;m_s111Times.clear();m_s111Values.clear();m_s111HasFocus=false;}m_s111Status.Format(L"S-111 오류 %d",r->status);SetStatus(m_s111Status);Invalidate(FALSE);return 0;}
 if(r->request.load){m_s111Times=std::move(r->times);m_s111TimeIndex=0;m_s111HasFocus=r->hasFocus;m_s111FocusX=r->focusX;m_s111FocusY=r->focusY;m_s111Status.Format(L"S-111 %u개 파일 / %u개 시각 · 진단 표시",unsigned(r->datasets.size()),unsigned(m_s111Times.size()));SetStatus(m_s111Status);m_s111Signature.clear();m_s111QueryCameraKey.clear();m_s111ArrowView.clear();}
 else if(r->request.point&&!r->values.empty()){auto& v=r->values.front();if(v.speed.flags&&v.direction.flags)m_s111Status.Format(L"S-111 %.3f m/s / %.1f° TO · %s",v.speed.value,v.direction.value,S111Utc(v.meta.time.sample_begin_time_unix_seconds).GetString());else m_s111Status.Format(L"S-111 조회 상태 %u (0=유효, 1=해역 밖, 2=시각 밖, 3=결측, 4=시각 미일치)",v.meta.status);SetStatus(m_s111Status);m_s111Signature.clear();m_s111QueryCameraKey.clear();m_s111ArrowView.clear();}
 else {NxPlanarCameraInfo cam{sizeof(cam)};if(nxGetPlanarCamera(m_context,&cam)==NX_OK&&cam.projection_type!=r->request.projectionType)return 0;m_s111Values=std::move(r->values);++m_s111ValuesRevision;}Invalidate(FALSE);return 0;}
// 하단 바와 겹치지 않도록 기존보다 10 DIP 높이고 본문 줄 높이를 공유한다.
CRect CS100ViewerView::ViewerCurrentPanelRect(const CRect& rect) const {
 const int dpi=GetDpiForWindow(GetSafeHwnd()),bottom=rect.bottom-MulDiv(25,dpi,96);
 return CRect(rect.left+MulDiv(12,dpi,96),bottom-ViewerProductHeight(),(std::min)(rect.right-8,rect.left+MulDiv(690,dpi,96)),bottom);
}
void CS100ViewerView::DrawS111(CDC* dc,const CRect& rect) {
 UiScope phase{*this,L"s111_draw"};if(!m_s111Enabled)return;QueueS111(rect);
 uint32_t globe=0;nxIsGlobeActive(m_context,&globe);
 if(!globe && !m_s111Times.empty()) {
  NxPlanarCameraInfo cam{sizeof(cam)};
  if(nxGetPlanarCamera(m_context,&cam)==NX_OK) {
   const std::vector<double> key={double(cam.projection_type),cam.center_longitude_degrees,cam.center_latitude_degrees,cam.projected_center_x,cam.projected_center_y,cam.ground_meters_per_pixel,cam.clockwise_rotation_degrees,double(rect.Width()),double(rect.Height()),double(m_s111TimeIndex)};
   if(key!=m_s111ArrowView || m_s111ArrowRevision!=m_s111ValuesRevision) {
    UiScope project{*this,L"s111_project"};++m_s111ProjectionBuilds;m_s111ArrowSegments.clear();
    std::set<std::pair<int,int>> drawn;m_s111Drawn=0;
    for(const auto& v:m_s111Values) {
     if(!v.speed.flags||!v.direction.flags||v.meta.time.sample_begin_time_unix_seconds!=m_s111Times[m_s111TimeIndex])continue;
     double x=0,y=0;if(nxCameraGeoToScreen(m_context,v.meta.sampled_longitude_degrees,v.meta.sampled_latitude_degrees,&x,&y)!=NX_OK)continue;
     CPoint p(int(std::lround(x)),int(std::lround(y)));if(!drawn.insert({p.x/16,p.y/16}).second)continue;
     double convergence=0.0;
     if(cam.projection_type==NX_PROJECTION_POLAR_NORTH)convergence=-v.meta.sampled_longitude_degrees;
     else if(cam.projection_type==NX_PROJECTION_POLAR_SOUTH)convergence=+v.meta.sampled_longitude_degrees;
     const double angle=(v.direction.value+cam.clockwise_rotation_degrees+convergence)*3.141592653589793/180.0,len=12.0+(std::min)(18.0,v.speed.value*10.0);
     CPoint tip(p.x+int(std::lround(std::sin(angle)*len)),p.y-int(std::lround(std::cos(angle)*len)));
     m_s111ArrowSegments.push_back(p);m_s111ArrowSegments.push_back(tip);
     for(double a:{angle-2.6,angle+2.6}){m_s111ArrowSegments.push_back(tip);m_s111ArrowSegments.emplace_back(tip.x+int(std::lround(std::sin(a)*7.0)),tip.y-int(std::lround(std::cos(a)*7.0)));}
     ++m_s111Drawn;
    }
    m_s111ArrowView=key;m_s111ArrowRevision=m_s111ValuesRevision;
   }
   CPen pen(PS_SOLID,2,RGB(0,80,190));auto* old=dc->SelectObject(&pen);
   for(size_t i=0;i+1<m_s111ArrowSegments.size();i+=2){dc->MoveTo(m_s111ArrowSegments[i]);dc->LineTo(m_s111ArrowSegments[i+1]);}
   dc->SelectObject(old);
  }
 }
 CString caption=L"S-111 currents | diagnostic / not PC-S98";
 if(!m_s111Times.empty())caption+=L" | "+S111Utc(m_s111Times[m_s111TimeIndex]);
 CRect box=ViewerCurrentPanelRect(rect);dc->FillSolidRect(box,RGB(240,247,255));
 auto color=dc->SetTextColor(RGB(15,48,90));auto bk=dc->SetBkMode(TRANSPARENT);
 box.DeflateRect(8,4);box.bottom=box.top+ViewerUiRow();
 dc->DrawText(caption,box,DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
 box.OffsetRect(0,ViewerUiRow());dc->DrawText(m_s111Status,box,DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
 dc->SetTextColor(color);dc->SetBkMode(bk);
}
