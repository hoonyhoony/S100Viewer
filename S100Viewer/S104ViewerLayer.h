#pragma once
#include <windows.h>
#include "ViewerGridSources.h"
#include <nexora_s104.h>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

constexpr UINT WM_S104_READY=WM_APP+104;
struct S104ViewerDataset {
    NxS104DatasetInfo info{sizeof(NxS104DatasetInfo)};
    std::vector<int64_t> times;
};
class S104ViewerLayer {
public:
    struct Request {uint64_t serial=0;bool load=false;NxS104Query query{sizeof(NxS104Query)};bool adjust=false,strict=false;int64_t endTime=0;};
    struct Result {
        Request request;NxResult status=NX_ERROR_NOT_READY;
        std::vector<S104ViewerDataset> datasets;uint32_t missing=0;
        NxS104WaterLevel value{sizeof(NxS104WaterLevel)};
        NxResult depthStatus=NX_ERROR_NOT_READY,adjustmentStatus=NX_ERROR_NOT_READY;
        NxS102DepthCell depthCell{sizeof(NxS102DepthCell)};
        NxS104DepthAdjustment adjustment{sizeof(NxS104DepthAdjustment)};
        double milliseconds=0;
    };
    S104ViewerLayer(HWND window,const std::filesystem::path& directory,
        const std::filesystem::path& catalogue,const std::filesystem::path& fc,bool allowUnsigned,
        const std::filesystem::path& s102Catalogue,const std::filesystem::path& projection,const std::vector<ViewerGridSource>& sources={},const std::vector<ViewerGridSource>& depthSources={});
    ~S104ViewerLayer();
    void Submit(Request request);
    std::unique_ptr<Result> TakeResult();
private:
    void Run();
    std::vector<ViewerGridSource> sources_,depthSources_;
    HWND window_;std::filesystem::path directory_,catalogue_,fc_,s102Catalogue_,projection_;bool allowUnsigned_;
    std::thread worker_;std::mutex mutex_;std::condition_variable condition_;
    bool stopping_=false,pending_=false;Request requested_;
    std::unique_ptr<Result> completed_;
};
