#pragma once
#include <windows.h>
#include "ViewerGridSources.h"
#include <nexora_s111.h>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
constexpr UINT WM_S111_READY=WM_APP+111;
class S111ViewerLayer {
public:
 struct Request{uint64_t serial=0;bool load=false,point=false;uint32_t projectionType=0;std::vector<NxS111Query> queries;};
 struct Result{Request request;NxResult status=NX_ERROR_NOT_READY;std::vector<NxS111DatasetInfo> datasets;std::vector<int64_t> times;std::vector<NxS111Current> values;double focusX=0,focusY=0;bool hasFocus=false;double milliseconds=0,gateWaitMilliseconds=0;};
 S111ViewerLayer(HWND,const std::filesystem::path&,const std::filesystem::path&,const std::filesystem::path&,uint32_t,const std::vector<ViewerGridSource>& sources={});
 ~S111ViewerLayer();void Submit(Request);std::unique_ptr<Result> TakeResult();
private:
 std::vector<ViewerGridSource> sources_;
 void Run();HWND window_;std::filesystem::path directory_,root_,fc_;uint32_t flags_;
 std::thread thread_;std::mutex mutex_;std::condition_variable condition_;bool stop_=false,pending_=false;Request next_;std::unique_ptr<Result> result_;
};
