#include "pch.h"
#include "S104ViewerLayer.h"
#include "ViewerHdf5Gate.h"
#include <chrono>

S104ViewerLayer::S104ViewerLayer(HWND window,const std::filesystem::path& directory,
    const std::filesystem::path& catalogue,const std::filesystem::path& fc,bool allowUnsigned,
    const std::filesystem::path& s102Catalogue,const std::filesystem::path& projection,const std::vector<ViewerGridSource>& sources,const std::vector<ViewerGridSource>& depthSources):sources_(sources),depthSources_(depthSources),
    window_(window),directory_(directory),catalogue_(catalogue),fc_(fc),s102Catalogue_(s102Catalogue),projection_(projection),allowUnsigned_(allowUnsigned) {
    worker_=std::thread(&S104ViewerLayer::Run,this);
}
S104ViewerLayer::~S104ViewerLayer() {
    {std::lock_guard<std::mutex> lock(mutex_);stopping_=true;pending_=false;}
    condition_.notify_one();if(worker_.joinable())worker_.join();
}
void S104ViewerLayer::Submit(Request request) {
    {std::lock_guard<std::mutex> lock(mutex_);requested_=request;pending_=true;}
    condition_.notify_one();
}
std::unique_ptr<S104ViewerLayer::Result> S104ViewerLayer::TakeResult() {
    std::lock_guard<std::mutex> lock(mutex_);return std::move(completed_);
}
void S104ViewerLayer::Run() {
    const HRESULT apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    HMODULE module=nullptr;NxS104Layer layer=nullptr;
    decltype(&nxS104OpenCatalogue) open=nullptr;
    decltype(&nxS104CloseLayer) close=nullptr;
    decltype(&nxS104GetDatasetCount) count=nullptr;
    decltype(&nxS104GetDatasetInfo) info=nullptr;
    decltype(&nxS104GetTime) time=nullptr;
    decltype(&nxS104QueryWaterLevel) query=nullptr;
    decltype(&nxS104AdjustDepth) adjust=nullptr;
    HMODULE module102=nullptr;NxS102Layer layer102=nullptr;
    decltype(&nxS102OpenLayer) open102=nullptr;
    decltype(&nxS102CloseLayer) close102=nullptr;
    decltype(&nxS102SetLayerProjectionDataPath) projection102=nullptr;
    decltype(&nxS102QueryDepthCell) query102=nullptr;
    for(;;) {
        Request request;
        {std::unique_lock<std::mutex> lock(mutex_);condition_.wait(lock,[&]{return stopping_||pending_;});
            if(stopping_)break;request=requested_;pending_=false;}
        auto result=std::make_unique<Result>();result->request=request;
        const auto start=std::chrono::steady_clock::now();
        try {
            std::lock_guard<std::mutex> gate(ViewerHdf5Gate());
            if(!module) {
                module=LoadLibraryExW((directory_/L"NEXORA.S104.dll").c_str(),nullptr,
                    LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
                if(module) {
                    open=reinterpret_cast<decltype(open)>(GetProcAddress(module,"nxS104OpenCatalogue"));
                    close=reinterpret_cast<decltype(close)>(GetProcAddress(module,"nxS104CloseLayer"));
                    count=reinterpret_cast<decltype(count)>(GetProcAddress(module,"nxS104GetDatasetCount"));
                    info=reinterpret_cast<decltype(info)>(GetProcAddress(module,"nxS104GetDatasetInfo"));
                    time=reinterpret_cast<decltype(time)>(GetProcAddress(module,"nxS104GetTime"));
                    query=reinterpret_cast<decltype(query)>(GetProcAddress(module,"nxS104QueryWaterLevel"));
                    adjust=reinterpret_cast<decltype(adjust)>(GetProcAddress(module,"nxS104AdjustDepth"));
                }
            }
            result->status=NX_ERROR_IO;
            if(open&&close&&count&&info&&time&&query) {
                if(request.load) {
                    if(layer102&&close102){close102(layer102);layer102=nullptr;}
                    const auto cat=catalogue_.u8string(),fc=fc_.u8string();
                    NxS104OpenOptions options{sizeof(options),allowUnsigned_?NX_S104_OPEN_ALLOW_UNSIGNED_PLAINTEXT:0u,cat.c_str(),fc.c_str()};
                    NxS104Layer next=nullptr;result->status=ViewerOpenS104(module,sources_,&options,&next);
                    std::unique_ptr<NxS104LayerImpl,decltype(close)> cleanup(next,close);
                    if(result->status==NX_OK) {
                        uint32_t total=0;result->status=count(next,&total);
                        if(result->status==NX_OK && total>4096)result->status=NX_ERROR_SCENE_LIMIT;
                        for(uint32_t i=0;i<total && result->status==NX_OK;++i) {
                            {std::lock_guard<std::mutex> lock(mutex_);if(stopping_){result->status=NX_ERROR_NOT_READY;break;}}
                            S104ViewerDataset dataset;const auto status=info(next,i,&dataset.info);
                            if(status==NX_ERROR_IO){++result->missing;continue;}
                            if(status!=NX_OK){result->status=status;break;}
                            if(dataset.info.time_count>10000){result->status=NX_ERROR_DATA;break;}
                            for(uint32_t j=0;j<dataset.info.time_count;++j) {
                                int64_t utc=0;result->status=time(next,i,j,&utc);if(result->status!=NX_OK)break;
                                dataset.times.push_back(utc);
                            }
                            if(result->status==NX_OK)result->datasets.push_back(std::move(dataset));
                        }
                        if(result->status==NX_OK && result->datasets.empty())result->status=NX_ERROR_NOT_FOUND;
                        if(result->status==NX_OK) {if(layer)close(layer);layer=cleanup.release();}
                    }
                } else {
                    result->status=layer?query(layer,&request.query,&result->value):NX_ERROR_NOT_READY;
                    if(request.adjust) {
                        if(!module102) {
                            module102=LoadLibraryExW((directory_/L"NEXORA.S102.dll").c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
                            if(module102) {
                                open102=reinterpret_cast<decltype(open102)>(GetProcAddress(module102,"nxS102OpenLayer"));
                                close102=reinterpret_cast<decltype(close102)>(GetProcAddress(module102,"nxS102CloseLayer"));
                                projection102=reinterpret_cast<decltype(projection102)>(GetProcAddress(module102,"nxS102SetLayerProjectionDataPath"));
                                query102=reinterpret_cast<decltype(query102)>(GetProcAddress(module102,"nxS102QueryDepthCell"));
                            }
                        }
                        result->depthStatus=NX_ERROR_ABI_MISMATCH;
                        if(open102&&close102&&projection102&&query102&&adjust) {
                            result->depthStatus=NX_OK;
                            if(!layer102) {
                                NxS102LayerOptions options102{sizeof(options102),64,512,0};
                                result->depthStatus=ViewerOpenS102(module102,depthSources_,s102Catalogue_.u8string().c_str(),&options102,&layer102);
                                if(result->depthStatus==NX_OK)result->depthStatus=projection102(layer102,projection_.u8string().c_str());
                                if(result->depthStatus!=NX_OK && layer102){close102(layer102);layer102=nullptr;}
                            }
                            if(result->depthStatus==NX_OK)result->depthStatus=query102(layer102,request.query.longitude_degrees,request.query.latitude_degrees,&result->depthCell);
                            if(result->depthStatus==NX_OK) {
                                NxS104DepthAdjustmentOptions options{sizeof(options),request.strict?3u:0u,request.query.dataset_index,10000,
                                    request.query.time_unix_seconds,request.endTime,0};
                                result->adjustmentStatus=adjust(layer,&result->depthCell,&options,&result->adjustment);
                            }
                        }
                    }
                }
            }
        }catch(const std::bad_alloc&){result->status=NX_ERROR_OUT_OF_MEMORY;}
         catch(...){result->status=NX_ERROR_INTERNAL;}
        result->milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        {std::lock_guard<std::mutex> lock(mutex_);if(stopping_)break;completed_=std::move(result);}
        PostMessageW(window_,WM_S104_READY,0,0);
    }
    {std::lock_guard<std::mutex> gate(ViewerHdf5Gate());if(layer102&&close102)close102(layer102);if(module102)FreeLibrary(module102);
        if(layer&&close)close(layer);if(module)FreeLibrary(module);}
    if(SUCCEEDED(apartment))CoUninitialize();
}
