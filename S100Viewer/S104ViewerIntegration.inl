void CS100ViewerView::OnS104Window(){ShowS104();}

void CS100ViewerView::ShowS104(bool toggle)
{
    if(m_s104Dialog && m_s104Dialog->IsWindowVisible() && toggle) {
        m_s104Dialog->ShowWindow(SW_HIDE);SetFocus();return;
    }
    if(!m_s104Dialog)m_s104Dialog=std::make_unique<CS104ViewerDialog>(this);
    if(!m_s104Dialog->Open()) {SetStatus(L"S-104 조회 창을 열 수 없습니다.");return;}
    
    m_s104Dialog->adjustment_.SetCheck(m_s104Adjust?BST_CHECKED:BST_UNCHECKED);
    m_s104Dialog->strict_.SetCheck(m_s104Strict?BST_CHECKED:BST_UNCHECKED);
    m_s104Dialog->map_.SetCheck(m_s104Map?BST_CHECKED:BST_UNCHECKED);
    m_s104Dialog->current_.SetCheck(m_s104CurrentTime?BST_CHECKED:BST_UNCHECKED);
    constexpr uint32_t hours[]{0,1,3,6,12,24,48,72,168};
    for(int i=0;i<_countof(hours);++i)if(hours[i]==m_s104RangeHours)m_s104Dialog->duration_.SetCurSel(i);
    if(!m_s104Worker)ReloadS104();
}
void CS100ViewerView::ReloadS104()
{
    ++m_s104Serial;++m_s104ForecastGeneration;m_s104Pending=false;m_s104Ready=false;
    if(m_s104Map){m_s104Map=false;if(m_s104Dialog)m_s104Dialog->map_.SetCheck(BST_UNCHECKED);ResetS102Settings();RedrawMap();}
    if(m_s104Dialog)m_s104Dialog->SetLoading(true);
    if(m_sources.s104Root.empty() || m_sources.s104Feature.empty()) {
        m_s104Status=L"S-104 경로가 설정되지 않았습니다.\r\nS100Viewer.settings의 [S104]에 S104_data_root와 S104_feature_catalogue를 지정하고 재실행하세요.";
        if(m_s104Dialog)m_s104Dialog->SetResult(m_s104Status);return;
    }
    try {
        if(!m_s104Worker) {
            wchar_t module[MAX_PATH]{};
            if(!GetModuleFileNameW(nullptr,module,_countof(module)))return;
            m_s104Worker=std::make_unique<S104ViewerLayer>(GetSafeHwnd(),fs::path(module).parent_path(),
                m_sources.S104Catalogue(),m_sources.s104Feature,m_s104AllowUnsigned,m_sources.S102Catalogue(),m_sources.projectionRoot,m_sources.GridSources("S104"),m_sources.GridSources("S102"));
        }
        m_s104Status=L"S-104 데이터셋과 유효 시각을 읽는 중입니다...";
        m_s104Pending=true;m_s104Worker->Submit({m_s104Serial,true});
    }catch(...) {m_s104Status=L"S-104 worker를 시작할 수 없습니다.";}
    if(m_s104Dialog)m_s104Dialog->SetResult(m_s104Status);
}
void CS100ViewerView::RebuildS104Times()
{
    const auto previous=m_s104Time?m_s104Time:m_savedS104Time;
    m_s104Times.clear();
    for(size_t i=0;i<m_s104Datasets.size();++i) {
        if(m_s104DatasetChoice && size_t(m_s104DatasetChoice-1)!=i)continue;
        const auto& times=m_s104Datasets[i].times;m_s104Times.insert(m_s104Times.end(),times.begin(),times.end());
    }
    std::sort(m_s104Times.begin(),m_s104Times.end());
    m_s104Times.erase(std::unique(m_s104Times.begin(),m_s104Times.end()),m_s104Times.end());
    auto found=std::lower_bound(m_s104Times.begin(),m_s104Times.end(),previous);
    const int selected=found!=m_s104Times.end() && *found==previous?int(found-m_s104Times.begin()):0;
    m_s104Time=m_s104Times.empty()?0:m_s104Times[size_t(selected)];
    if(m_s104Dialog)m_s104Dialog->SetTimes(m_s104Times,selected);
    if(m_s104CurrentTime)m_s104Time=(S104CurrentUtc()/60)*60;
}
void CS100ViewerView::QueueS104(double longitude,double latitude)
{
    if(!m_s104Ready || !m_s104Worker || m_s104Times.empty())return;
    m_s104Longitude=longitude;m_s104Latitude=latitude;m_s104HasPoint=true;
    S104ViewerLayer::Request request{};request.serial=++m_s104Serial;
    request.adjust=m_s104Adjust;request.strict=m_s104Strict;request.endTime=m_s104Time+int64_t(m_s104RangeHours)*3600;
    request.query={sizeof(NxS104Query),m_s104DatasetChoice?
        m_s104Datasets[size_t(m_s104DatasetChoice-1)].info.dataset_index:NX_S104_DATASET_AUTO,
        longitude,latitude,m_s104Time,0,0};
    m_s104Pending=true;m_s104LastStatus=NX_ERROR_NOT_READY;
    m_s104Status.Format(L"조회 중: 위도 %.6f / 경도 %.6f\r\n%s",latitude,longitude,S104Utc(m_s104Time).GetString());
    if(m_s104Dialog)m_s104Dialog->SetResult(m_s104Status);
    m_s104Worker->Submit(request);
}
void CS100ViewerView::QueryS104Point(CPoint point)
{
    ShowS104(false);
    if(!m_s104Ready) {SetStatus(L"S-104 자료 로딩을 완료한 뒤 G키를 눌러주세요.");return;}
    CRect client;GetClientRect(&client);double longitude=0,latitude=0;
    if(!m_context || !client.PtInRect(point) || nxScreenToGeo(m_context,point.x,point.y,&longitude,&latitude)!=NX_OK) {
        m_s104Status=L"현재 마우스 위치를 지도 좌표로 변환할 수 없습니다.";
        m_s104Dialog->SetResult(m_s104Status);return;
    }
    QueueS104(longitude,latitude);
}
LRESULT CS100ViewerView::OnS104Action(WPARAM action,LPARAM index)
{
    if(action==S104Reload){ReloadS104();return 0;}
    if(action==S104TimePolicyChanged) {
        const auto choice=uint32_t(index)&0xffu;constexpr uint32_t hours[]{0,1,3,6,12,24,48,72,168};
        if(choice>=_countof(hours))return 0;
        m_s104CurrentTime=(index&0x100)!=0;m_s104RangeHours=hours[choice];
        if(m_s104CurrentTime)m_s104Time=(S104CurrentUtc()/60)*60;
        else {m_s104Time=m_savedS104Time;RebuildS104Times();}
        if(m_s104Ready && m_s104HasPoint)QueueS104(m_s104Longitude,m_s104Latitude);
        if(m_s104Map){ResetS102Settings();RedrawMap();}
        return 0;
    }
    if(action==S104AdjustmentChanged) {
        const bool wasMap=m_s104Map;
        m_s104Adjust=(index&1)!=0;m_s104Strict=(index&2)!=0;m_s104Map=(index&4)!=0;
        if(m_s104Map && !m_s102Enabled)OnToggleS102();
        if(wasMap || m_s104Map){ResetS102Settings();RedrawMap();}
        if(m_s104Ready && m_s104HasPoint)QueueS104(m_s104Longitude,m_s104Latitude);
        return 0;
    }
    if(!m_s104Ready || m_s104Datasets.empty())return 0;
    if(action==S104DatasetChanged) {
        if(index<0 || size_t(index)>m_s104Datasets.size())return 0;
        m_s104DatasetChoice=int(index);RebuildS104Times();
        if(m_s104HasPoint)QueueS104(m_s104Longitude,m_s104Latitude);
        if(m_s104Map){ResetS102Settings();RedrawMap();}
    } else if(action==S104TimeChanged) {
        if(index<0 || size_t(index)>=m_s104Times.size())return 0;
        if(m_s104CurrentTime)return 0;
        m_s104Time=m_s104Times[size_t(index)];m_savedS104Time=m_s104Time;
        if(m_s104HasPoint)QueueS104(m_s104Longitude,m_s104Latitude);
        SaveViewerView();
        if(m_s104Map){ResetS102Settings();RedrawMap();}
    } else if(action==S104MoveToData && m_context) {
        const auto& info=m_s104Datasets[m_s104DatasetChoice?size_t(m_s104DatasetChoice-1):0].info;
        CRect client;GetClientRect(&client);InitializeViewerView(uint32_t(client.Width()),uint32_t(client.Height()));
        const double x=info.origin_longitude_degrees+double(info.columns/2)*info.spacing_longitude_degrees;
        const double y=info.origin_latitude_degrees+double(info.rows/2)*info.spacing_latitude_degrees;
        auto status=nxSetDisplayScale(m_context,200000);
        if(status==NX_OK)status=nxSetViewCenter(m_context,x,y);
        if(status!=NX_OK){SetStatus(Diagnostic(m_context,status));return 0;}
        RedrawMap();UpdateNavigation();ScheduleSceneReload(false,true);QueueS104(x,y);SetFocus();
    } else if(action==S104QueryCenter && m_context) {
        CRect client;GetClientRect(&client);double x=0,y=0;
        if(nxScreenToGeo(m_context,client.Width()*.5,client.Height()*.5,&x,&y)==NX_OK)QueueS104(x,y);
    }
    return 0;
}
LRESULT CS100ViewerView::OnS104Ready(WPARAM,LPARAM)
{
    if(!m_s104Worker)return 0;
    auto result=m_s104Worker->TakeResult();
    if(!result || result->request.serial!=m_s104Serial)return 0;
    m_s104Pending=false;m_s104LastStatus=result->status;
    if(result->request.load) {
        m_s104Ready=result->status==NX_OK;
        if(m_s104Ready) {
            m_s104Datasets=std::move(result->datasets);m_s104DatasetChoice=0;RebuildS104Times();
            std::vector<CString> names{L"자동 선택 (조회 위치 기준)"};
            for(const auto& dataset:m_s104Datasets)names.push_back(Wide(dataset.info.file_name));
            if(m_s104Dialog) {
                const auto selected=std::lower_bound(m_s104Times.begin(),m_s104Times.end(),m_s104Time);
                m_s104Dialog->Populate(names,m_s104Times,int(selected-m_s104Times.begin()));
            }
            m_s104Status.Format(L"조회 가능한 데이터셋: %zu개 / 로컬 읽기 불가: %u개\r\n유효 기간: %s\r\n         ~ %s\r\n선택 시각: %s\r\n\r\n‘자료 위치로 이동’을 누르거나 지도 위에서 G키로 조회하세요.\r\n시험 자료이며 현재 수위 또는 보정 수심이 아닙니다.",
                m_s104Datasets.size(),result->missing,S104Utc(m_s104Times.front()).GetString(),S104Utc(m_s104Times.back()).GetString(),S104Utc(m_s104Time).GetString());
        }
    } else {
        m_s104LastValue=result->value;
        if(result->status==NX_OK) {
            const auto& value=result->value;CString uncertainty;
            if(value.uncertainty_source==NX_S104_UNCERTAINTY_NONE)uncertainty=L"미상";
            else uncertainty.Format(L"±%.2f m (%s)",value.uncertainty_meters,value.uncertainty_source==NX_S104_UNCERTAINTY_POINT?L"지점별":L"데이터셋");
            const wchar_t* trend=value.trend==1?L"하강":value.trend==2?L"상승":value.trend==3?L"일정":L"미상";
            CString file,epoch;
            for(const auto& dataset:m_s104Datasets)if(dataset.info.dataset_index==value.dataset_index){file=Wide(dataset.info.file_name);epoch=Wide(dataset.info.vertical_datum_epoch);break;}
            m_s104Status.Format(L"수위: %+.2f m (원본 기준면 대비)\r\n추세: %s / 불확실성: %s\r\n유효 시각: %s\r\n조회: 위도 %.6f / 경도 %.6f\r\n표본까지 거리: %.2f m\r\n기준면: %d:%d / 수직 CS EPS3:%d\r\n기준면 epoch: %s\r\n자료: %s\r\n자료 종류 코드: %u / 처리 %.1f ms\r\n시험용 원본 수위이며 보정 수심·항해 안전 판정이 아닙니다.",
                value.water_level_meters,trend,uncertainty.GetString(),S104Utc(value.sampled_time_unix_seconds).GetString(),
                m_s104Latitude,m_s104Longitude,value.distance_meters,value.vertical_datum_reference,value.vertical_datum_code,
                value.vertical_cs_epsg,epoch.GetString(),file.GetString(),value.data_dynamicity,result->milliseconds);
            CString status;status.Format(L"S-104 수위 %+.2f m | %s | 3: 위치 조회 / F6: 조회 창",value.water_level_meters,S104Utc(value.sampled_time_unix_seconds).GetString());SetStatus(status);
        } else if(result->status==NX_ERROR_NOT_FOUND) {
            const auto reason=result->value.status==NX_S104_QUERY_OUTSIDE_COVERAGE?L"이 위치를 덮는 로컬 S-104 자료가 없습니다.":
                result->value.status==NX_S104_QUERY_OUTSIDE_TIME?L"선택한 시각이 자료의 유효 기간 밖입니다.":
                result->value.status==NX_S104_QUERY_TIME_NOT_SAMPLED?L"선택한 시각에 정확히 일치하는 표본이 없습니다.":L"가장 가까운 격자점이 육지 또는 결측값입니다.";
            m_s104Status.Format(L"%s\r\n조회: 위도 %.6f / 경도 %.6f\r\n%s\r\n임의의 다른 시각·먼 격자점으로 대체하지 않았습니다.",reason,m_s104Latitude,m_s104Longitude,S104Utc(m_s104Time).GetString());
            SetStatus(CString(L"S-104: ")+reason);
        }
    }
    if(result->status!=NX_OK && result->status!=NX_ERROR_NOT_FOUND) {
        m_s104Status.Format(L"S-104 처리 실패 (%d): %s\r\n설정 경로·파일과 DLL 배포 상태를 확인한 뒤 ‘자료 다시 읽기’를 누르세요.\r\n비보호 시험 자료: [S104.Source.<id>] trust_policy=unsigned_plaintext\r\n원래 지도 장면은 유지됩니다.",result->status,Wide(nxGetResultMessage(result->status)).GetString());
        SetStatus(L"S-104 처리 실패: 조회 창에서 원인을 확인하세요.");
    } else if(result->request.load && result->status==NX_ERROR_NOT_FOUND) {
        m_s104Status=L"카탈로그에서 조회 가능한 로컬 S-104 파일을 찾지 못했습니다. 경로와 파일을 확인하세요.";
    }
    if(!result->request.load && result->request.adjust) {
        m_s104AdjustmentStatus=result->depthStatus==NX_OK?result->adjustmentStatus:result->depthStatus;
        m_s104Adjustment=result->adjustment;CString calculation;
        if(result->depthStatus!=NX_OK) {
            calculation.Format(L"[수심 보정하지 않음] S-102 원본 수심 조회 실패 (%d)\r\n해당 위치에 S-102 유효 수심이 필요합니다.\r\n\r\n",result->depthStatus);
        } else if(result->adjustmentStatus==NX_OK) {
            const auto& v=result->adjustment;
            calculation.Format(L"[%s]\r\nS-102 원본 수심: %.2f m\r\n적용 수위 (위쪽 +): %+.2f m → 보정 수심: %.2f m\r\n불확실성: %s / 기준면 epoch: %s\r\nS-104 표본 %llu개, %s\r\n원본 S-101 수심 비교는 D키 / 지도에는 적용하지 않음\r\n\r\n",
                v.flags?L"참고 보정값 · 품질/epoch 미확인":L"수심 보정 계산 · 조회 전용",v.original_depth_meters,v.water_level_meters,v.adjusted_depth_meters,
                (v.flags&NX_S104_ADJUST_UNCERTAINTY_UNKNOWN)?L"미상":L"제공됨",
                (v.flags&NX_S104_ADJUST_EPOCH_UNCONFIRMED)?L"미확인":L"일치",v.sample_count,S104Utc(v.limiting_time_unix_seconds).GetString());
        } else {
            const wchar_t* reason=L"보정 API 처리 실패";
            switch(result->adjustment.status) {
            case NX_S104_ADJUST_NO_COVERAGE:reason=L"S-104 적용 영역 없음";break;
            case NX_S104_ADJUST_PARTIAL_COVERAGE:reason=L"수심 격자 영역 일부에 S-104가 없음";break;
            case NX_S104_ADJUST_OUTSIDE_TIME:reason=L"자료 시각 범위 밖";break;
            case NX_S104_ADJUST_MISSING_VALUE:reason=L"보정에 필요한 수위 표본이 결측";break;
            case NX_S104_ADJUST_UNKNOWN_DATUM:reason=L"기준면 미상";break;
            case NX_S104_ADJUST_DATUM_MISMATCH:reason=L"수심과 수위의 기준면이 다름";break;
            case NX_S104_ADJUST_VERTICAL_CS:reason=L"수직 좌표 부호/단위 확인 불가";break;
            case NX_S104_ADJUST_EPOCH_MISMATCH:reason=L"기준면 epoch가 다름";break;
            case NX_S104_ADJUST_EPOCH_UNKNOWN:reason=L"엄격 모드: 기준면 epoch 미확인";break;
            case NX_S104_ADJUST_UNCERTAINTY_MISSING:reason=L"엄격 모드: 불확실성 미상";break;
            case NX_S104_ADJUST_UNCERTAINTY_LIMIT:reason=L"불확실성 한도 초과";break;
            case NX_S104_ADJUST_OVERLAP:reason=L"S-104 자료 중첩: 데이터셋을 직접 선택하세요";break;
            case NX_S104_ADJUST_SAMPLE_LIMIT:reason=L"보정 표본 수 한도 초과";break;
            }
            calculation.Format(L"[수심 보정하지 않음] %s (%d)\r\nS-102 원본 수심: %.2f m / 보정 수심 미산출\r\n\r\n",reason,result->adjustmentStatus,result->depthCell.depth.depth_meters);
        }
        if(result->request.endTime!=result->request.query.time_unix_seconds)calculation+=L"기간 최소 수위: "+S104Utc(result->request.query.time_unix_seconds)+L" ~ "+S104Utc(result->request.endTime)+L"\r\n\r\n";
        m_s104Status=calculation+m_s104Status;
    }
    if(m_s104Dialog)m_s104Dialog->SetResult(m_s104Status);
    return 0;
}
void CS100ViewerView::CloseS104()
{
    if(m_s104Map){m_s104Map=false;ResetS102Settings();}
    ++m_s104Serial;
    if(m_s104Dialog && m_s104Dialog->GetSafeHwnd())m_s104Dialog->DestroyWindow();
    m_s104Dialog.reset();m_s104Worker.reset();m_s104Pending=false;m_s104Ready=false;
    m_s104Datasets.clear();m_s104Times.clear();
}
