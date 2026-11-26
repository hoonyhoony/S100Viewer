#include "pch.h"
#include "S102ViewerLayer.h"
#include "ViewerHdf5Gate.h"
#include <chrono>
#include <functional>
#include <cmath>

S102ViewerLayer::S102ViewerLayer(HWND window,const std::filesystem::path& directory,
    const std::filesystem::path& catalogue,const std::filesystem::path& portrayal,
    const std::filesystem::path& projection,const std::filesystem::path& waterCatalogue,
    const std::filesystem::path& waterFeature,bool waterAllowUnsigned,const std::vector<ViewerGridSource>& sources,const std::vector<ViewerGridSource>& waterSources):sources_(sources),waterSources_(waterSources),window_(window),directory_(directory),
    catalogue_(catalogue),portrayal_(portrayal),projection_(projection),waterCatalogue_(waterCatalogue),
    waterFeature_(waterFeature),waterAllowUnsigned_(waterAllowUnsigned) {
    worker_=std::thread(&S102ViewerLayer::Run,this);
}
S102ViewerLayer::~S102ViewerLayer() {
    { std::lock_guard<std::mutex> lock(mutex_); stopping_=true; pending_=false; depthPending_=false; }
    condition_.notify_one(); if(worker_.joinable()) worker_.join();
}
void S102ViewerLayer::Submit(Request request) {
    { std::lock_guard<std::mutex> lock(mutex_); requested_=request; pending_=true; }
    condition_.notify_one();
}
void S102ViewerLayer::CancelRender() {
    std::lock_guard<std::mutex> lock(mutex_);++requested_.serial;pending_=false;completed_.reset();
}
void S102ViewerLayer::SubmitDepth(DepthRequest request) {
    { std::lock_guard<std::mutex> lock(mutex_); depthRequested_=request; depthPending_=true; }
    condition_.notify_one();
}
std::unique_ptr<S102ViewerLayer::Result> S102ViewerLayer::TakeResult() {
    std::lock_guard<std::mutex> lock(mutex_); return std::move(completed_);
}
std::unique_ptr<S102ViewerLayer::DepthResult> S102ViewerLayer::TakeDepthResult() {
    std::lock_guard<std::mutex> lock(mutex_); return std::move(depthCompleted_);
}
void S102ViewerLayer::Run() {
    const HRESULT apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    HMODULE module=nullptr; NxS102Layer layer=nullptr;
    decltype(&nxS102OpenLayer) openLayer=nullptr;
    decltype(&nxS102SetLayerProjectionDataPath) projectionData=nullptr;
    decltype(&nxS102SetLayerDepthPortrayal) configure=nullptr;
    decltype(&nxS102RenderLayer) render=nullptr;
    decltype(&nxS102RenderLayerPlanar) renderPlanar=nullptr;
    decltype(&nxS102RenderAdjustedLayer) renderAdjusted=nullptr;
    HMODULE waterModule=nullptr;NxS104Layer waterLayer=nullptr;
    decltype(&nxS104OpenCatalogue) waterOpen=nullptr;
    decltype(&nxS104CloseLayer) waterClose=nullptr;
    decltype(&nxS104AdjustDepthGrid) waterAdjust=nullptr;
    uint64_t waterGeneration=0;
    std::shared_ptr<S102ViewerSurface> cachedSurface;Request cachedRequest{};NxGeoBounds cachedBounds{};
    decltype(&nxS102QueryDepth) query=nullptr;
    decltype(&nxS102CloseLayer) closeLayer=nullptr;
    uint64_t configuredEpoch=0;
    NxResult initialization=NX_ERROR_NOT_READY; bool attempted=false;
    bool querying=false; Request request{}; DepthRequest depthRequest{};
    try {
        while(true) {
            {
                std::unique_lock<std::mutex> lock(mutex_);
                condition_.wait(lock,[&]{return stopping_||pending_||depthPending_;});
                if(stopping_) break;
                querying=depthPending_;
                if(querying) { depthRequest=depthRequested_; depthPending_=false; }
                else { request=requested_; pending_=false; }
            }
            const auto started=std::chrono::steady_clock::now();
            { std::lock_guard<std::mutex> gate(ViewerHdf5Gate());
            const double gateWait=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
            if(!attempted) {
                attempted=true;
                module=LoadLibraryExW((directory_/L"NEXORA.S102.dll").c_str(),nullptr,
                    LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
                if(module) {
                    openLayer=reinterpret_cast<decltype(openLayer)>(GetProcAddress(module,"nxS102OpenLayer"));
                    projectionData=reinterpret_cast<decltype(projectionData)>(GetProcAddress(module,"nxS102SetLayerProjectionDataPath"));
                    configure=reinterpret_cast<decltype(configure)>(GetProcAddress(module,"nxS102SetLayerDepthPortrayal"));
                    render=reinterpret_cast<decltype(render)>(GetProcAddress(module,"nxS102RenderLayer"));
                    renderPlanar=reinterpret_cast<decltype(renderPlanar)>(GetProcAddress(module,"nxS102RenderLayerPlanar"));
                    renderAdjusted=reinterpret_cast<decltype(renderAdjusted)>(GetProcAddress(module,"nxS102RenderAdjustedLayer"));
                    query=reinterpret_cast<decltype(query)>(GetProcAddress(module,"nxS102QueryDepth"));
                    closeLayer=reinterpret_cast<decltype(closeLayer)>(GetProcAddress(module,"nxS102CloseLayer"));
                }
                initialization=NX_ERROR_IO;
                if(openLayer&&projectionData&&configure&&render&&renderPlanar&&query&&closeLayer) {
                    const auto catalogue=catalogue_.u8string();
                    NxS102LayerOptions options{sizeof(options),64,512,0};
                    initialization=ViewerOpenS102(module,sources_,catalogue.c_str(),&options,&layer);
                    if(initialization==NX_OK) initialization=projectionData(layer,projection_.u8string().c_str());
                }
            }
            if(querying) {
                auto result=std::make_unique<DepthResult>(); result->request=depthRequest;
                result->status=initialization;
                if(result->status==NX_OK)
                    result->status=query(layer,depthRequest.longitude,depthRequest.latitude,&result->depth);
                result->gateWaitMilliseconds=gateWait;result->milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
                { std::lock_guard<std::mutex> lock(mutex_); if(stopping_) break; depthCompleted_=std::move(result); }
            } else {
                auto result=std::make_unique<Result>(); result->request=request; result->status=initialization;
                if(result->status==NX_OK && configuredEpoch!=request.epoch) {
                    result->status=configure(layer,portrayal_.u8string().c_str(),&request.settings);
                    if(result->status==NX_OK) configuredEpoch=request.epoch;
                }
                if(result->status==NX_OK) {
                    result->pixels.resize(std::size_t(request.view.stride)*request.view.height);
                    if(!request.adjustMap) {
                        if(request.view.projection_type!=0)
                            result->status=renderPlanar(layer,&request.view,result->pixels.data(),result->pixels.size(),&result->report);
                        else {
                            NxS102RenderView mercView{sizeof(mercView),request.view.width,request.view.height,request.view.stride,
                                request.view.center_longitude_degrees,request.view.center_latitude_degrees,
                                request.view.mercator_radians_per_pixel,request.view.clockwise_rotation_degrees};
                            result->status=render(layer,&mercView,result->pixels.data(),result->pixels.size(),&result->report);
                        }
                    } else {
                        if(!waterModule) {
                            waterModule=LoadLibraryExW((directory_/L"NEXORA.S104.dll").c_str(),nullptr,
                                LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
                            if(waterModule) {
                                waterOpen=reinterpret_cast<decltype(waterOpen)>(GetProcAddress(waterModule,"nxS104OpenCatalogue"));
                                waterClose=reinterpret_cast<decltype(waterClose)>(GetProcAddress(waterModule,"nxS104CloseLayer"));
                                waterAdjust=reinterpret_cast<decltype(waterAdjust)>(GetProcAddress(waterModule,"nxS104AdjustDepthGrid"));
                            }
                        }
                        if(waterLayer && waterGeneration!=request.forecastGeneration){waterClose(waterLayer);waterLayer=nullptr;}
                        if(!renderAdjusted || !waterOpen || !waterClose || !waterAdjust)result->status=NX_ERROR_IO;
                        else if(!waterLayer) {
                            const auto cat=waterCatalogue_.u8string(),fc=waterFeature_.u8string();
                            NxS104OpenOptions options{sizeof(options),waterAllowUnsigned_?NX_S104_OPEN_ALLOW_UNSIGNED_PLAINTEXT:0u,cat.c_str(),fc.c_str()};
                            result->status=ViewerOpenS104(waterModule,waterSources_,&options,&waterLayer);waterGeneration=request.forecastGeneration;
                        }
                        if(result->status==NX_OK) {
                            const auto getCount=reinterpret_cast<decltype(&nxS104GetDatasetCount)>(GetProcAddress(waterModule,"nxS104GetDatasetCount"));
                            const auto getInfo=reinterpret_cast<decltype(&nxS104GetDatasetInfo)>(GetProcAddress(waterModule,"nxS104GetDatasetInfo"));
                            const auto readField=reinterpret_cast<decltype(&nxS104ReadWaterLevelGrid)>(GetProcAddress(waterModule,"nxS104ReadWaterLevelGrid"));
                            const auto prepare=reinterpret_cast<decltype(&nxS102PrepareWaterLevelSurface)>(GetProcAddress(module,"nxS102PrepareWaterLevelSurface"));
                            const auto getSurface=reinterpret_cast<decltype(&nxS102GetWaterLevelSurfaceInfo)>(GetProcAddress(module,"nxS102GetWaterLevelSurfaceInfo"));
                            const auto renderSurface=reinterpret_cast<decltype(&nxS102RenderWaterLevelSurface)>(GetProcAddress(module,"nxS102RenderWaterLevelSurface"));
                            const auto renderSurfacePlanar=reinterpret_cast<decltype(&nxS102RenderWaterLevelSurfacePlanar)>(GetProcAddress(module,"nxS102RenderWaterLevelSurfacePlanar"));
                            if(!getCount||!getInfo||!readField||!prepare||!getSurface||!renderSurface||!renderSurfacePlanar)result->status=NX_ERROR_UNSUPPORTED;
                            else {
                                constexpr double rad=.01745329251994329577;
                                const auto& pv=request.view;
                                const NxS102RenderView v{sizeof(v),pv.width,pv.height,pv.stride,pv.center_longitude_degrees,pv.center_latitude_degrees,pv.mercator_radians_per_pixel,pv.clockwise_rotation_degrees};
                                NxGeoBounds bounds{sizeof(bounds)};
                                double displayScale=0.0;
                                if(pv.projection_type!=0) {
                                    const double halfMeters=std::hypot(double(pv.width),double(pv.height))*pv.projected_meters_per_pixel*.5;
                                    const double dLat=halfMeters/111132.0+0.5;
                                    const double dLon=(std::abs(pv.center_latitude_degrees)+dLat>=89.5)?180.0:(std::min)(180.0,dLat/(std::max)(0.05,std::cos(pv.center_latitude_degrees*rad)));
                                    bounds.west_longitude_degrees=(dLon>=180.0)?-180.0:(std::max)(-180.0,pv.center_longitude_degrees-dLon);
                                    bounds.east_longitude_degrees=(dLon>=180.0)?180.0:(std::min)(180.0,pv.center_longitude_degrees+dLon);
                                    bounds.south_latitude_degrees=(std::max)(-90.0,pv.center_latitude_degrees-dLat);
                                    bounds.north_latitude_degrees=(std::min)(90.0,pv.center_latitude_degrees+dLat);
                                    displayScale=(request.displayScaleDenominator>0.0)?request.displayScaleDenominator:(pv.projected_meters_per_pixel*96.0/.0254);
                                } else {
                                    const double half=std::hypot(double(v.width),double(v.height))*v.mercator_radians_per_pixel*.5;
                                    const double latitude=v.center_latitude_degrees*rad;
                                    const double centerNorth=std::asinh(std::tan(latitude))-.08181919084262149*std::atanh(.08181919084262149*std::sin(latitude));
                                    const auto inverse=[](double y){double phi=std::atan(std::sinh(y));for(unsigned i=0;i<12;++i)phi=2*std::atan(std::exp(y+.08181919084262149*std::atanh(.08181919084262149*std::sin(phi))))-1.5707963267948966;return phi;};
                                    bounds={sizeof(bounds),0,v.center_longitude_degrees-half/rad,inverse(centerNorth-half)/rad,v.center_longitude_degrees+half/rad,inverse(centerNorth+half)/rad};
                                    displayScale=v.mercator_radians_per_pixel*6378137*std::cos(latitude)*96/.0254;
                                }
                                const bool sameScale=(pv.projection_type!=0)?(cachedRequest.view.projected_meters_per_pixel==pv.projected_meters_per_pixel):(cachedRequest.view.mercator_radians_per_pixel==v.mercator_radians_per_pixel);
                                const bool reuse=cachedSurface && cachedRequest.forecastGeneration==request.forecastGeneration &&
                                    cachedRequest.waterTime==request.waterTime && cachedRequest.waterEndTime==request.waterEndTime &&
                                    cachedRequest.waterDataset==request.waterDataset && cachedRequest.strict==request.strict &&
                                    cachedRequest.view.projection_type==pv.projection_type && sameScale &&
                                    bounds.west_longitude_degrees>=cachedBounds.west_longitude_degrees && bounds.east_longitude_degrees<=cachedBounds.east_longitude_degrees &&
                                    bounds.south_latitude_degrees>=cachedBounds.south_latitude_degrees && bounds.north_latitude_degrees<=cachedBounds.north_latitude_degrees;
                                auto surface=reuse?cachedSurface:std::make_shared<S102ViewerSurface>();
                                if(!reuse) {
                                uint32_t count=0;result->status=getCount(waterLayer,&count);
                                std::vector<NxWaterLevelGrid> fields;std::vector<std::vector<NxWaterLevelSample>> storage;
                                fields.reserve(count);storage.reserve(count);
                                for(uint32_t i=0;result->status==NX_OK && i<count;++i) {
                                    if(request.waterDataset!=NX_S104_DATASET_AUTO && request.waterDataset!=i)continue;
                                    NxS104DatasetInfo info{sizeof(info)};result->status=getInfo(waterLayer,i,&info);if(result->status!=NX_OK)break;
                                    if(info.west_longitude_degrees>bounds.east_longitude_degrees || info.east_longitude_degrees<bounds.west_longitude_degrees ||
                                        info.south_latitude_degrees>bounds.north_latitude_degrees || info.north_latitude_degrees<bounds.south_latitude_degrees)continue;
                                    if(info.rows*info.columns>1000000){result->status=NX_ERROR_SCENE_LIMIT;break;}
                                    storage.emplace_back(size_t(info.rows*info.columns));NxWaterLevelGrid field{};field.info.struct_size=sizeof(field.info);
                                    result->status=readField(waterLayer,i,request.waterTime,request.waterEndTime,0,16000000,storage.back().data(),storage.back().size()*sizeof(NxWaterLevelSample),&field.info);
                                    field.samples=storage.back().data();field.sample_bytes=storage.back().size()*sizeof(NxWaterLevelSample);fields.push_back(field);
                                }
                                surface->module=LoadLibraryExW((directory_/L"NEXORA.S102.dll").c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
                                surface->close=reinterpret_cast<decltype(surface->close)>(GetProcAddress(module,"nxS102CloseWaterLevelSurface"));
                                surface->query=reinterpret_cast<decltype(surface->query)>(GetProcAddress(module,"nxS102QueryWaterLevelSurface"));
                                if(!surface->module||!surface->close||!surface->query)result->status=NX_ERROR_IO;
                                struct Cancel {S102ViewerLayer* owner;uint64_t serial;};Cancel stop{this,request.serial};
                                NxS102WaterLevelSurfaceOptions options{sizeof(options),request.strict?3u:0u,1024,0,
                                    [](void* user)->uint32_t {auto& state=*static_cast<Cancel*>(user);std::lock_guard<std::mutex> lock(state.owner->mutex_);return state.owner->stopping_||state.owner->requested_.serial!=state.serial;},&stop,nullptr,displayScale};
                                if(result->status==NX_OK)result->status=prepare(layer,&bounds,fields.data(),uint32_t(fields.size()),&options,&surface->handle);
                                if(result->status==NX_OK)result->status=getSurface(surface->handle,&surface->info);
                                if(result->status==NX_OK){cachedSurface=surface;cachedRequest=request;cachedBounds=bounds;}
                                }
                                if(result->status==NX_OK) {
                                    result->lines.resize(size_t(v.width)*v.height*4);result->quality.resize(size_t(v.width)*v.height);
                                    result->status=(pv.projection_type!=0)
                                        ?renderSurfacePlanar(surface->handle,&pv,portrayal_.u8string().c_str(),&request.settings,
                                            result->pixels.data(),result->pixels.size(),result->lines.data(),result->lines.size(),result->quality.data(),result->quality.size()*2)
                                        :renderSurface(surface->handle,&v,portrayal_.u8string().c_str(),&request.settings,
                                            result->pixels.data(),result->pixels.size(),result->lines.data(),result->lines.size(),result->quality.data(),result->quality.size()*2);
                                }
                                if(result->status==NX_OK) {
                                    const auto& info=surface->info;result->surface=surface;
                                    result->report.rendered_cells=info.depth_source_count;result->report.vertical_datum_reference=info.vertical_datum_reference;result->report.vertical_datum_code=info.vertical_datum_code;
                                    for(size_t i=3;i<result->pixels.size();i+=4)result->report.painted_pixels+=result->pixels[i]!=0;
                                    const auto narrow=[](uint64_t n){return uint32_t((std::min)(n,uint64_t(UINT32_MAX)));};
                                    result->adjustment.point_count=narrow(info.native_points);result->adjustment.applied_count=narrow(info.adjusted_points);
                                    result->adjustment.rejected_count=narrow(info.unprocessed_points);result->adjustment.unconfirmed_count=narrow(info.unconfirmed_points);
                                    for(size_t i=0;i<15;++i)result->rejectionCounts[i]=narrow(info.status_counts[i]);
                                }
                            }
                        }
                    }
                }
                result->gateWaitMilliseconds=gateWait;result->milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
                { std::lock_guard<std::mutex> lock(mutex_); if(stopping_) break; completed_=std::move(result); }
            }
            } // release shared HDF5 gate before posting to the UI
            PostMessageW(window_,WM_S102_READY,0,0);
        }
    } catch(...) {
        try {
            std::lock_guard<std::mutex> lock(mutex_);
            if(querying) {
                auto result=std::make_unique<DepthResult>(); result->status=NX_ERROR_INTERNAL;
                result->request=depthRequested_; depthCompleted_=std::move(result);
            } else {
                auto result=std::make_unique<Result>(); result->status=NX_ERROR_INTERNAL;
                result->request=requested_; completed_=std::move(result);
            }
            PostMessageW(window_,WM_S102_READY,0,0);
        } catch(...) {}
    }
    {std::lock_guard<std::mutex> gate(ViewerHdf5Gate());
        if(waterLayer&&waterClose)waterClose(waterLayer);
        if(waterModule)FreeLibrary(waterModule);
        if(layer&&closeLayer) closeLayer(layer);
        if(module) FreeLibrary(module);}
    if(SUCCEEDED(apartment)) CoUninitialize();
}