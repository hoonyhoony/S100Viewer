#pragma once
#include "S102ViewerLayer.h"
#include "ViewerSettingsLayout.h"
#include <nexora_integration.h>
#include <nlohmann/json.hpp>
#include <atomic>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <cmath>

// Host adapter: the Catalogue handle is created/queried/closed only on this
// worker. It receives copied JSON and an immutable surface, never a live Context.
class ViewerNavigationIntegration {
public:
    struct Request {
        uint64_t serial=0, scene=0, epoch=0;
        int64_t time=0, selectedTime=0;
        std::string report;
        std::filesystem::path settings, directory;
        std::shared_ptr<S102ViewerSurface> surface;
    };
    struct Shape { std::vector<NxGeoPoint> points; uint32_t color=0x00e9a23bu; };
    struct Result {
        Request request;
        NxResult status=NX_ERROR_NOT_READY;
        std::string json, error;
        std::vector<std::string> rows;
        std::vector<Shape> shapes;
        size_t omittedShapes=0;
    };
    ViewerNavigationIntegration() { worker_=std::thread([this]{Run();}); }
    ~ViewerNavigationIntegration() {
        {std::lock_guard<std::mutex> lock(mutex_); stopping_=true; pending_=false;}
        ready_.notify_one(); if(worker_.joinable())worker_.join();
    }
    void Submit(Request request) {
        {std::lock_guard<std::mutex> lock(mutex_); serial_=request.serial;
         requested_=std::move(request); pending_=true; completed_.reset();}
        ready_.notify_one();
    }
    void Cancel() { std::lock_guard<std::mutex> lock(mutex_); ++serial_;pending_=false;completed_.reset();requested_={}; }
    std::unique_ptr<Result> Take() {std::lock_guard<std::mutex> lock(mutex_);return std::move(completed_);}

    static void Describe(Result& r) {
        const auto root=nlohmann::json::parse(r.json);
        r.rows.push_back("결합 범위: 현재 로드된 S-101 셀 / 전체 셀 항로검사 결과는 별도 유지");
        r.rows.push_back("평가 UTC="+std::to_string(r.request.time)+" / 안전 통과 판정 아님 / 자료 완전성 미확인");
        auto number=[](const nlohmann::json& j,const char* key) {
            auto v=j.find(key);if(v==j.end()||!v->is_number())return std::string("미확인");
            std::ostringstream out;out<<std::fixed<<std::setprecision(2)<<v->get<double>();return out.str();
        };
        auto shape=[&](const nlohmann::json& coords,bool closed,uint32_t color) {
            if(!coords.is_array()||coords.empty())return;
            if(r.shapes.size()>=128||coords.size()>20000){++r.omittedShapes;return;}
            Shape s;s.color=color;
            for(const auto& p:coords) {
                if(!p.is_array()||p.size()!=2||!p[0].is_number()||!p[1].is_number())return;
                const double x=p[0].get<double>(),y=p[1].get<double>();
                if(!std::isfinite(x)||!std::isfinite(y)||std::abs(x)>180||std::abs(y)>90)return;
                s.points.push_back({x,y});
            }
            if(closed && s.points.size()>1)s.points.push_back(s.points.front());
            r.shapes.push_back(std::move(s));
        };
        for(const auto& leg:root.at("legs")) {
            const auto& d=leg.at("depth");
            const auto state=d.value("state",std::string("unknown"));
            const std::map<std::string,std::string> names{{"not_collected","미수집: S-102/S-104 보정 표면 필요"},
                {"not_adjusted_or_incomplete","미적용/부분 범위/기준면·시각 확인 필요"},
                {"quality_unconfirmed","수치는 있으나 품질/epoch 미확인"},{"uncertainty_limit_exceeded","불확실성 상한 초과"},
                {"available","수치 근거 확보 (항해 안전 인증 아님)"}};
            const auto name=names.find(state);
            const auto prefix="구간 "+std::to_string(leg.at("leg_index").get<unsigned>()+1);
            r.rows.push_back(prefix+" 수심: "+(name==names.end()?state:name->second));
            r.rows.push_back("  원본 최소 "+number(d,"substituted_minimum_depth_meters")+" m / 수위 "+number(d,"minimum_water_height_meters")+
                " m / 보수적 보정 최소 "+number(d,"adjusted_minimum_depth_meters")+" m / 필요 "+number(d,"required_depth_meters")+" m");
            r.rows.push_back("  출처: "+d.value("depth_source",std::string("미수집"))+" / "+d.value("water_source",std::string("미수집"))+
                " / 불확실성 "+number(d,"uncertainty_sum_meters")+" m");
            const bool finding=d.contains("finding")&&!d["finding"].is_null();
            if(finding)r.rows.push_back("  추가 수심 문제: "+d["finding"].get<std::string>());
            if(finding||state!="available")for(const auto& p:leg.at("footprint"))shape(p.at("coordinates"),true,finding?0x00ff7040u:0x00909090u);
        }
        for(const auto& w:root.at("warning_contacts")) {
            r.rows.push_back("S-124 구간 "+std::to_string(w.at("leg_index").get<unsigned>()+1)+" / "+w.value("title",std::string())+
                " / "+w.value("assessment",std::string())+" / "+w.value("scoped_identity",std::string()));
            const auto& src=w.at("source");
            r.rows.push_back("  출처: "+src.value("source_id",std::string())+" / "+src.value("path",std::string())+" / 신뢰 미검증");
            for(const auto& p:w.at("contact")) {
                const auto type=p.value("type",std::string());
                if(type=="point")shape(nlohmann::json::array({p.at("coordinates")}),false,0x00e9a23bu);
                else if(p.contains("coordinates")&&!p["coordinates"].is_null())shape(p["coordinates"],type.find("area")!=std::string::npos,0x00e9a23bu);
            }
        }
        for(const auto& w:root.at("unassessed_warnings"))
            r.rows.push_back("S-124 미판정 (형상/자료 확인 필요): "+w.dump());
        r.rows.push_back("S-124 교차 "+std::to_string(root.at("warning_contacts").size())+" / 미판정 "+
            std::to_string(root.at("unassessed_warnings").size())+" / 경보 목록 완전성 미확인");
        if(r.omittedShapes)r.rows.push_back("지도 형상 표시 한도 초과 "+std::to_string(r.omittedShapes)+"건 (검사 결과는 유지)");
    }

    static NxResult NX_CALL Water(const NxWaterLevelGeometry* g,uint32_t kind,uint32_t has,double original,
        int32_t ref,int32_t datum,NxWaterLevelValue* out,void* user) {
        auto* s=static_cast<S102ViewerSurface*>(user);
        return s->query(s->handle,g,kind,has,original,ref,datum,"",out);
    }
    static void Evaluate(Result& r) {
        HMODULE dll=LoadLibraryExW((r.request.directory/L"NEXORA.Catalogue.dll").c_str(),nullptr,LOAD_WITH_ALTERED_SEARCH_PATH);
        if(!dll){r.error="NEXORA.Catalogue.dll 로드 실패";return;}
        struct Module {HMODULE h;~Module(){FreeLibrary(h);}} module{dll};
        const auto open=reinterpret_cast<decltype(&nxOpenDataCatalogue)>(GetProcAddress(dll,"nxOpenDataCatalogue"));
        const auto close=reinterpret_cast<decltype(&nxCloseDataCatalogue)>(GetProcAddress(dll,"nxCloseDataCatalogue"));
        const auto import=reinterpret_cast<decltype(&nxImportDataCatalogue)>(GetProcAddress(dll,"nxImportDataCatalogue"));
        const auto evaluate=reinterpret_cast<decltype(&nxEvaluateCombinedNavigation)>(GetProcAddress(dll,"nxEvaluateCombinedNavigation"));
        if(!open||!close||!import||!evaluate){r.status=NX_ERROR_ABI_MISMATCH;r.error="Catalogue API 버전 불일치";return;}
        NxDataCatalogue db=nullptr;NxDataCatalogueOptions opts{sizeof(opts),NX_CATALOGUE_VERSION};
        r.status=open(&opts,&db);if(r.status!=NX_OK)return;
        struct Db {NxDataCatalogue h;decltype(close) f;~Db(){f(h);}} cleanup{db,close};
        ViewerSettingsDocument settings;std::ifstream file(r.request.settings,std::ios::binary);
        if(!settings.Read(file)){r.status=NX_ERROR_DATA;r.error="S124 설정 문서 읽기 실패";return;}
        std::string aliases=settings.values["S124"]["sources"];std::istringstream list(aliases);std::string alias;
        size_t imports=0;
        while(std::getline(list,alias,',')) {
            alias=ViewerSettingsDocument::Trim(alias);if(alias.empty())continue;
            if(alias.size()>63||alias.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos){r.status=NX_ERROR_INVALID_ARGUMENT;return;}
            auto& group=settings.values["S124.Source."+alias];
            if(group["enabled"]=="false")continue;
            if(group["trust_policy"]!="unsigned_plaintext"){r.error="S124 "+alias+": unsigned_plaintext 명시 필요";r.status=NX_ERROR_UNSUPPORTED;return;}
            auto path=std::filesystem::u8path(group["data_path"]);
            if(path.empty()){r.error="S124 data_path 누락";r.status=NX_ERROR_INVALID_ARGUMENT;return;}
            if(path.is_relative())path=r.request.settings.parent_path()/path;
            const std::string p=path.u8string(),authority=group["authority"];
            if(authority.empty()){r.error="S124 authority 누락";r.status=NX_ERROR_INVALID_ARGUMENT;return;}
            NxCatalogueImportOptions imp{sizeof(imp),NX_CATALOGUE_S124_GML,NX_CATALOGUE_UNSIGNED_PLAINTEXT};
            if(group["allow_legacy"]=="true")imp.flags|=NX_CATALOGUE_ALLOW_S124_LEGACY;
            imp.source_id_utf8=alias.c_str();imp.authority_id_utf8=authority.c_str();imp.path_utf8=p.c_str();
            imp.observed_time_unix_seconds=r.request.time;
            r.status=import(db,&imp);if(r.status!=NX_OK){r.error="S124 가져오기 실패: "+alias+" ("+std::to_string(r.status)+")";return;}++imports;
        }
        const auto native=nlohmann::json::parse(r.request.report);
        const std::string token=native.at("scene_token").get<std::string>();
        NxNavigationIntegrationInput input{sizeof(input),NX_NAV_INTEGRATION_VERSION,NX_NAV_INTEGRATION_SUPPLEMENTARY,NX_NAV_INTEGRATION_INCLUDE_WARNINGS};
        input.request_id=r.request.serial;input.evaluation_time_unix_seconds=r.request.time;
        input.s101_navigation_json_utf8=r.request.report.c_str();input.s101_navigation_bytes=static_cast<uint32_t>(r.request.report.size()+1);
        input.expected_scene_token_utf8=token.c_str();
        NxWaterLevelPortrayalProvider provider{sizeof(provider)};
        if(r.request.surface) {
            const auto& s=*r.request.surface;const auto& info=s.info;
            provider.identity_low=info.identity_low;provider.identity_high=info.identity_high;
            provider.begin_time_unix_seconds=info.begin_time_unix_seconds;provider.end_time_unix_seconds=info.end_time_unix_seconds;
            provider.evaluate=&Water;provider.user_data=r.request.surface.get();
            input.water_provider=&provider;input.water_surface_info=&info;
        }
        uint32_t size=0;r.status=evaluate(db,&input,nullptr,0,&size);if(r.status!=NX_OK)return;
        if(size>64u*1024u*1024u){r.status=NX_ERROR_DATA;return;}
        std::vector<char> text(size);r.status=evaluate(db,&input,text.data(),size,&size);if(r.status!=NX_OK)return;
        r.json.assign(text.data());Describe(r);
        if(!imports)r.rows.push_back("S124 자료 미설정: [S124] sources / [S124.Source.별칭] 설정 필요");
    }
private:
    void Run() {
        for(;;) {
            auto r=std::make_unique<Result>();
            {std::unique_lock<std::mutex> lock(mutex_);ready_.wait(lock,[&]{return stopping_||pending_;});
             if(stopping_)return;r->request=std::move(requested_);pending_=false;}
            try{Evaluate(*r);}catch(const std::exception& e){r->status=NX_ERROR_DATA;r->error=e.what();}
            catch(...){r->status=NX_ERROR_DATA;r->error="결합 검사 실패";}
            {std::lock_guard<std::mutex> lock(mutex_);if(stopping_)return;
             if(r->request.serial==serial_)completed_=std::move(r);}
        }
    }
    std::thread worker_;std::mutex mutex_;std::condition_variable ready_;
    bool stopping_=false,pending_=false;uint64_t serial_=0;Request requested_;
    std::unique_ptr<Result> completed_;
};
