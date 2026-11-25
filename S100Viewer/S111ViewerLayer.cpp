#include "pch.h"
#include "S111ViewerLayer.h"
#include "ViewerHdf5Gate.h"
#include <set>
#include <chrono>
S111ViewerLayer::S111ViewerLayer(HWND w,const std::filesystem::path& d,const std::filesystem::path& r,const std::filesystem::path& f,uint32_t flags,const std::vector<ViewerGridSource>& sources):sources_(sources),window_(w),directory_(d),root_(r),fc_(f),flags_(flags){thread_=std::thread(&S111ViewerLayer::Run,this);}
S111ViewerLayer::~S111ViewerLayer(){{std::lock_guard<std::mutex> l(mutex_);stop_=true;}condition_.notify_one();if(thread_.joinable())thread_.join();}
void S111ViewerLayer::Submit(Request r){{std::lock_guard<std::mutex> l(mutex_);next_=std::move(r);pending_=true;}condition_.notify_one();}
std::unique_ptr<S111ViewerLayer::Result>S111ViewerLayer::TakeResult(){std::lock_guard<std::mutex> l(mutex_);return std::move(result_);}
void S111ViewerLayer::Run(){const auto co=CoInitializeEx(nullptr,COINIT_MULTITHREADED);HMODULE dll=nullptr;NxS111Layer layer=nullptr;
 decltype(&nxS111Open) open=nullptr;decltype(&nxS111Close) close=nullptr;decltype(&nxS111GetDatasetCount) count=nullptr;decltype(&nxS111GetDatasetInfo) info=nullptr;decltype(&nxS111GetTime) time=nullptr;decltype(&nxS111QueryCurrents) query=nullptr;
 for(;;){Request request;{std::unique_lock<std::mutex> l(mutex_);condition_.wait(l,[&]{return stop_||pending_;});if(stop_)break;request=std::move(next_);pending_=false;}
 auto r=std::make_unique<Result>();r->request=request;
 const auto started=std::chrono::steady_clock::now();
 try{std::lock_guard<std::mutex> gate(ViewerHdf5Gate());r->gateWaitMilliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();if(!dll){dll=LoadLibraryExW((directory_/L"NEXORA.S111.dll").c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
 if(dll){open=reinterpret_cast<decltype(open)>(GetProcAddress(dll,"nxS111Open"));close=reinterpret_cast<decltype(close)>(GetProcAddress(dll,"nxS111Close"));count=reinterpret_cast<decltype(count)>(GetProcAddress(dll,"nxS111GetDatasetCount"));info=reinterpret_cast<decltype(info)>(GetProcAddress(dll,"nxS111GetDatasetInfo"));time=reinterpret_cast<decltype(time)>(GetProcAddress(dll,"nxS111GetTime"));query=reinterpret_cast<decltype(query)>(GetProcAddress(dll,"nxS111QueryCurrents"));}}
 r->status=NX_ERROR_IO;if(open&&close&&count&&info&&time&&query){if(request.load){auto root=root_.u8string(),fc=fc_.u8string();NxS111OpenOptions o{sizeof(o),flags_,root.c_str(),fc.c_str()};if(layer){close(layer);layer=nullptr;}r->status=ViewerOpenS111(dll,sources_,&o,&layer);uint32_t n=0;if(r->status==0)r->status=count(layer,&n);
 std::set<int64_t> times;for(uint32_t i=0;i<n&&r->status==0;++i){NxS111DatasetInfo m{sizeof(m)};r->status=info(layer,i,&m);if(r->status)break;r->datasets.push_back(m);for(uint32_t t=0;t<m.time_count;++t){int64_t utc=0;r->status=time(layer,i,t,&utc);if(r->status)break;times.insert(utc);}}
 r->times.assign(times.begin(),times.end());
 // A data-derived initial navigation target; never invent a non-fill value.
 for(auto& m:r->datasets){if(r->hasFocus||r->status)break;std::vector<NxS111Query> q;for(uint64_t y=0;y<m.rows;y+=(std::max)(uint64_t(1),m.rows/8))for(uint64_t x=0;x<m.columns;x+=(std::max)(uint64_t(1),m.columns/8)){NxS111Query p{};p.struct_size=sizeof(p);p.dataset_index=m.dataset_index;p.point={sizeof(NxQPointQueryV1),1,1,0,m.origin_longitude+double(x)*m.spacing_longitude,m.origin_latitude+double(y)*m.spacing_latitude,m.first_time_unix_seconds,1,1,0,0,0};q.push_back(p);}
 std::vector<NxS111Current> v(q.size());for(auto& p:v)p.struct_size=sizeof(p);r->status=query(layer,q.data(),uint32_t(q.size()),v.data());for(auto& p:v)if(p.speed.flags&&p.direction.flags){r->focusX=p.meta.sampled_longitude_degrees;r->focusY=p.meta.sampled_latitude_degrees;r->hasFocus=true;break;}}
 }else if(layer&&!request.queries.empty()){r->values.resize(request.queries.size());for(auto& v:r->values)v.struct_size=sizeof(v);r->status=query(layer,request.queries.data(),uint32_t(request.queries.size()),r->values.data());}}
 }catch(...){r->status=NX_ERROR_INTERNAL;}
 r->milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
 {std::lock_guard<std::mutex> l(mutex_);if(stop_)break;if(pending_&&next_.serial>request.serial)continue;result_=std::move(r);}PostMessageW(window_,WM_S111_READY,0,0);
 }
 {std::lock_guard<std::mutex> gate(ViewerHdf5Gate());if(layer&&close)close(layer);if(dll)FreeLibrary(dll);}if(SUCCEEDED(co))CoUninitialize();
}
