#include "pch.h"
#include "S101ViewerRenderWorker.h"
#include <chrono>
#include <cmath>
#include <algorithm>
#include <cstring>
namespace {
constexpr double rad=.01745329251994329577;
double North(double lat){const double p=lat*rad,e=.08181919084262149;return std::asinh(std::tan(p))-e*std::atanh(e*std::sin(p));}
}
S101ViewerRenderWorker::S101ViewerRenderWorker(HWND window, HWND gpuHwnd)
    : window_(window), gpu_hwnd_(gpuHwnd) {
    worker_ = std::thread(&S101ViewerRenderWorker::Run, this);
}
S101ViewerRenderWorker::~S101ViewerRenderWorker() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        ++epoch_;
    }
    ready_.notify_one();
    if (worker_.joinable()) worker_.join();
}
void S101ViewerRenderWorker::SetGpuHwnd(HWND gpuHwnd) {
    std::lock_guard<std::mutex> lock(mutex_);
    gpu_hwnd_ = gpuHwnd;
}
void S101ViewerRenderWorker::Submit(Request request) {
    auto next = std::make_shared<Request>(std::move(request));
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pending_ = std::move(next);
        last_rendered_gpu_serial_ = 0;
        last_rendered_gpu_epoch_ = 0;
        approved_gpu_serial_ = 0;
        approved_gpu_epoch_ = 0;
    }
    ready_.notify_one();
}
void S101ViewerRenderWorker::Cancel() {
    std::lock_guard<std::mutex> lock(mutex_);
    ++epoch_;
    pending_.reset();
    completed_.reset();
    last_rendered_gpu_serial_ = 0;
    last_rendered_gpu_epoch_ = 0;
    approved_gpu_serial_ = 0;
    approved_gpu_epoch_ = 0;
    ready_.notify_one();
}
void S101ViewerRenderWorker::ApproveGpuPresent(uint64_t serial) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (serial == last_rendered_gpu_serial_ && epoch_ == last_rendered_gpu_epoch_) {
            approved_gpu_serial_ = serial;
            approved_gpu_epoch_ = epoch_;
            ready_.notify_one();
        }
    }
}
std::shared_ptr<const S101ViewerRenderWorker::Result> S101ViewerRenderWorker::Take() {
    std::lock_guard<std::mutex> lock(mutex_);
    auto result = std::move(completed_);
    return result;
}
void S101ViewerRenderWorker::Run() {
    NxFrameRenderer renderer = nullptr;
    const auto initialization = nxCreateFrameRenderer(&renderer);
    NxGpuPresenter presenter = nullptr;
    HWND presenterHwnd = nullptr;
    uint32_t presenterW = 0, presenterH = 0;
    std::shared_ptr<const Result> base;
    for (;;) {
        std::shared_ptr<Request> request;
        HWND targetGpuHwnd = nullptr;
        uint64_t epoch = 0;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            ready_.wait(lock, [&] { return stopping_ || pending_; });
            if (stopping_) break;
            request = std::move(pending_);
            targetGpuHwnd = gpu_hwnd_;
            epoch = epoch_;
        }
        std::shared_ptr<Result> result;
        bool gpuRendered = false;
        try {
            result = std::make_shared<Result>();
            result->request = *request;
            result->status = initialization;
            const auto started = std::chrono::steady_clock::now();
            const auto& r = *request;
            const auto& camera = r.snapshot->info;

            if (r.gpu_requested && targetGpuHwnd != nullptr) {
                if (!presenter || presenterHwnd != targetGpuHwnd) {
                    if (presenter) {
                        nxDestroyGpuPresenter(presenter);
                        presenter = nullptr;
                    }
                    NxGpuPresenterDesc desc{ sizeof(desc), targetGpuHwnd, r.width, r.height, 0, 0 };
                    if (nxCreateGpuPresenter(&desc, &presenter) == NX_OK) {
                        presenterHwnd = targetGpuHwnd;
                        presenterW = r.width;
                        presenterH = r.height;
                    }
                }
                if (presenter) {
                    if (presenterW != r.width || presenterH != r.height) {
                        if (nxResizeGpuPresenter(presenter, r.width, r.height) == NX_OK) {
                            presenterW = r.width;
                            presenterH = r.height;
                        }
                    }
                    NxFrameRenderOptions options{ sizeof(options), camera.viewport_width, camera.viewport_height, r.width, r.height, 0, 0, r.width, r.height, 0 };
                    NxGpuPresentReport report{ sizeof(report) };
                    NxResult renderRes = nxRenderSnapshotToGpu(presenter, r.snapshot->handle, &options, &report);
                    if (renderRes == NX_OK && report.fallback_reason == NX_GPU_FALLBACK_NONE) {
                        result->gpu_ready = true;
                        result->gpu_presented = false;
                        result->gpu_report = report;
                        result->status = NX_OK;
                        result->milliseconds = report.render_ms;
                        gpuRendered = true;
                    }
                }
            }

            if (!gpuRendered) {
                bool superseded = false;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (stopping_ || epoch != epoch_ || pending_) superseded = true;
                }
                if (superseded) {
                    result->status = NX_ERROR_NOT_READY;
                } else {
                const uint32_t stride = r.width * 4;
                result->pixels.resize(size_t(stride) * r.height);
                NxFrameRenderOptions options{ sizeof(options), camera.viewport_width, camera.viewport_height, r.width, r.height, 0, 0, r.width, r.height, 0 };
                bool reuse = false;
                int dx = 0, dy = 0;
                if (!r.force_full && base && base->status == NX_OK && !base->gpu_presented && base->request.width == r.width && base->request.height == r.height) {
                    const auto& old = base->request.snapshot->info;
                    if (old.scene_revision == camera.scene_revision && old.viewport_width == camera.viewport_width && old.viewport_height == camera.viewport_height &&
                        old.mercator_radians_per_pixel == camera.mercator_radians_per_pixel && old.clockwise_rotation_degrees == camera.clockwise_rotation_degrees) {
                        const double x = (old.center_longitude_degrees - camera.center_longitude_degrees) * rad / camera.mercator_radians_per_pixel;
                        const double y = -(North(old.center_latitude_degrees) - North(camera.center_latitude_degrees)) / camera.mercator_radians_per_pixel;
                        const double a = camera.clockwise_rotation_degrees * rad, c = std::cos(a), s = std::sin(a), px = c * x - s * y, py = s * x + c * y;
                        if (std::isfinite(px) && std::isfinite(py) && std::abs(px) < r.width && std::abs(py) < r.height) {
                            dx = int(std::lround(px));
                            dy = int(std::lround(py));
                            reuse = std::abs(px - dx) < 1e-4 && std::abs(py - dy) < 1e-4 && camera.clockwise_rotation_degrees == 0;
                        }
                    }
                }
                const auto render = [&](uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
                    options.patch_x = x;
                    options.patch_y = y;
                    options.patch_width = width;
                    options.patch_height = height;
                    const size_t at = size_t(y) * stride + size_t(x) * 4;
                    return nxRenderSnapshot(renderer, r.snapshot->handle, &options, stride, result->pixels.data() + at, result->pixels.size() - at);
                };
                if (result->status == NX_OK && reuse) {
                    const int sourceX = dx > 0 ? 0 : -dx, sourceY = dy > 0 ? 0 : -dy, targetX = dx > 0 ? dx : 0, targetY = dy > 0 ? dy : 0;
                    const uint32_t width = r.width - uint32_t(std::abs(dx)), height = r.height - uint32_t(std::abs(dy));
                    for (uint32_t row = 0; row < height; ++row)
                        std::memcpy(result->pixels.data() + size_t(targetY + row) * stride + size_t(targetX) * 4, base->pixels.data() + size_t(sourceY + row) * stride + size_t(sourceX) * 4, size_t(width) * 4);
                    if (dx) result->status = render(dx > 0 ? 0 : r.width - uint32_t(-dx), 0, uint32_t(std::abs(dx)), r.height);
                    if (result->status == NX_OK && dy) result->status = render(uint32_t(targetX), dy > 0 ? 0 : r.height - uint32_t(-dy), width, uint32_t(std::abs(dy)));
                    result->patch = true;
                } else if (result->status == NX_OK) {
                    result->status = render(0, 0, r.width, r.height);
                }
                result->milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
                }
            }
        } catch (...) {
            if (result) result->status = NX_ERROR_OUT_OF_MEMORY;
        }
        bool notify = false;
        const uint64_t serial = request->serial;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) break;
            if (epoch == epoch_ && result) {
                if (result->status == NX_OK && !result->gpu_ready) base = result;
                if (result->gpu_ready) {
                    last_rendered_gpu_serial_ = serial;
                    last_rendered_gpu_epoch_ = epoch;
                    approved_gpu_serial_ = 0;
                    approved_gpu_epoch_ = 0;
                }
                completed_ = result;
                notify = true;
            }
        }
        if (notify) PostMessageW(window_, WM_S101_FRAME_READY, 0, 0);

        if (gpuRendered && result && result->status == NX_OK) {
            bool shouldPresent = false;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                ready_.wait(lock, [&] {
                    return stopping_ || pending_ ||
                        (approved_gpu_serial_ == serial && approved_gpu_epoch_ == epoch && epoch == epoch_);
                });
                if (stopping_) break;
                if (epoch == epoch_ && !pending_ && approved_gpu_serial_ == serial && approved_gpu_epoch_ == epoch) {
                    shouldPresent = true;
                }
                last_rendered_gpu_serial_ = 0;
                last_rendered_gpu_epoch_ = 0;
                approved_gpu_serial_ = 0;
                approved_gpu_epoch_ = 0;
            }
            if (shouldPresent && presenter) {
                NxGpuPresentOptions presentOptions{ sizeof(presentOptions), 1, 0 };
                NxResult presRes = nxPresentGpuFrame(presenter, &presentOptions);
                auto presented = std::make_shared<Result>(*result);
                presented->gpu_ready = false;
                presented->gpu_presented = presRes == NX_OK;
                presented->status = presRes;
                bool publish = false;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (!stopping_ && epoch == epoch_ && !pending_) {
                        completed_ = std::move(presented);
                        publish = true;
                    }
                }
                // The UI revalidates the snapshot again, including the camera.
                if (publish) PostMessageW(window_, WM_S101_FRAME_READY, 0, 0);
            }
        }
    }
    base.reset();
    if (presenter) {
        nxDestroyGpuPresenter(presenter);
        presenter = nullptr;
    }
    if (renderer) {
        nxDestroyFrameRenderer(renderer);
        renderer = nullptr;
    }
}
