#pragma once
#include <windows.h>
#include "ViewerGridSources.h"
#include <nexora_s102.h>
#include <nexora_s104.h>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include <array>

constexpr UINT WM_S102_READY = WM_APP + 102;

struct S102ViewerSurface {
    HMODULE module=nullptr;
    NxS102WaterLevelSurface handle=nullptr;
    decltype(&nxS102CloseWaterLevelSurface) close=nullptr;
    decltype(&nxS102QueryWaterLevelSurface) query=nullptr;
    NxS102WaterLevelSurfaceInfo info{sizeof(NxS102WaterLevelSurfaceInfo)};
    ~S102ViewerSurface(){if(handle&&close)close(handle);if(module)FreeLibrary(module);}
};

// The layer handle and DLL live exclusively on this worker's thread.
class S102ViewerLayer {
public:
    struct Request {
        uint64_t serial=0,epoch=0;
        bool adjustMap=false,strict=false;
        int64_t waterTime=0,waterEndTime=0;uint32_t waterDataset=NX_S104_DATASET_AUTO;
        uint64_t forecastGeneration=0;
        double displayScaleDenominator=0.0;
        NxS102PlanarRenderView view{sizeof(NxS102PlanarRenderView)};
        NxS102DepthPortrayalSettings settings{sizeof(NxS102DepthPortrayalSettings)};
    };
    struct Result {
        Request request;
        NxResult status=NX_ERROR_NOT_READY;
        NxS102LayerReport report{sizeof(NxS102LayerReport)};
        std::vector<unsigned char> pixels;
        NxS102DepthAdjustmentReport adjustment{sizeof(NxS102DepthAdjustmentReport)};
        double milliseconds=0,gateWaitMilliseconds=0;
        std::array<uint32_t,15> rejectionCounts{};
        std::shared_ptr<S102ViewerSurface> surface;
        std::vector<unsigned char> lines;
        std::vector<uint16_t> quality;
    };
    struct DepthRequest { uint64_t serial=0; double longitude=0,latitude=0; };
    struct DepthResult {
        DepthRequest request;
        NxResult status=NX_ERROR_NOT_READY;
        NxS102DepthInfo depth{sizeof(NxS102DepthInfo)};
        double milliseconds=0,gateWaitMilliseconds=0;
    };
    void SubmitDepth(DepthRequest request);
    std::unique_ptr<DepthResult> TakeDepthResult();
    S102ViewerLayer(HWND window,const std::filesystem::path& executableDirectory,
        const std::filesystem::path& catalogue, const std::filesystem::path& portrayal,
        const std::filesystem::path& projection,const std::filesystem::path& waterCatalogue,
        const std::filesystem::path& waterFeature,bool waterAllowUnsigned,const std::vector<ViewerGridSource>& sources={},const std::vector<ViewerGridSource>& waterSources={});
    ~S102ViewerLayer();
    S102ViewerLayer(const S102ViewerLayer&)=delete;
    S102ViewerLayer& operator=(const S102ViewerLayer&)=delete;
    void Submit(Request request);
    void CancelRender();
    std::unique_ptr<Result> TakeResult();
private:
    void Run();
    std::vector<ViewerGridSource> sources_,waterSources_;
    HWND window_;
    std::filesystem::path directory_,catalogue_,portrayal_,projection_,waterCatalogue_,waterFeature_;
    bool waterAllowUnsigned_=false;
    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable condition_;
    bool stopping_=false,pending_=false,depthPending_=false;
    Request requested_;
    DepthRequest depthRequested_;
    std::unique_ptr<DepthResult> depthCompleted_;
    std::unique_ptr<Result> completed_;
};
