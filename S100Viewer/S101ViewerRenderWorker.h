#pragma once
#include <nexora_render.h>
#include <memory>
#include <mutex>
#include <thread>
#include <condition_variable>
#include <vector>
#include <windows.h>
constexpr UINT WM_S101_FRAME_READY=WM_APP+114;
constexpr UINT WM_S101_GPU_PRESENTED=WM_APP+115;
struct ViewerRenderSnapshot {
    NxRenderSnapshot handle=nullptr;NxRenderSnapshotInfo info{sizeof(info)};
    ~ViewerRenderSnapshot(){nxReleaseRenderSnapshot(handle);}
};
class S101ViewerRenderWorker {
public:
    struct Request {
        std::shared_ptr<ViewerRenderSnapshot> snapshot;
        uint64_t serial=0;
        uint32_t width=0,height=0;
        bool force_full=false;
        bool gpu_requested=false;
    };
    struct Result {
        Request request;
        NxResult status=NX_ERROR_NOT_READY;
        std::vector<unsigned char> pixels;
        double milliseconds=0;
        bool patch=false;
        bool gpu_ready=false;
        bool gpu_presented=false;
        NxGpuPresentReport gpu_report{sizeof(gpu_report)};
    };
    explicit S101ViewerRenderWorker(HWND window, HWND gpuHwnd = nullptr);
    ~S101ViewerRenderWorker();
    void SetGpuHwnd(HWND gpuHwnd);
    void Submit(Request request);
    void Cancel();
    void ApproveGpuPresent(uint64_t serial);
    std::shared_ptr<const Result> Take();
private:
    void Run();
    HWND window_;
    HWND gpu_hwnd_ = nullptr;
    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable ready_;
    bool stopping_=false;
    uint64_t epoch_=0;
    std::shared_ptr<Request> pending_;
    std::shared_ptr<const Result> completed_;
    uint64_t last_rendered_gpu_serial_ = 0;
    uint64_t last_rendered_gpu_epoch_ = 0;
    uint64_t approved_gpu_serial_ = 0;
    uint64_t approved_gpu_epoch_ = 0;
};
