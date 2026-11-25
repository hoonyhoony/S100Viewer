#pragma once
#include "S102ViewerLayer.h"
#include <atomic>
#include <chrono>

// 호스트가 provider의 불변 표면을 보유한다. worker는 Context를 호출하지 않는다.
class ViewerWaterLevelPreparation {
public:
    struct Job {
        NxWaterLevelPreparation handle=nullptr;
        std::shared_ptr<S102ViewerSurface> surface;
        uint64_t scene=0,epoch=0;
        NxResult status=NX_ERROR_NOT_READY;
        NxWaterLevelPortrayalReport report{sizeof(report)};
        NxWaterLevelPreparationInfo info{sizeof(info)};
        double elapsed=0;
        ~Job(){if(handle)nxReleaseWaterLevelPreparation(handle);}
    };
    ViewerWaterLevelPreparation():thread_([this]{Run();}){}
    ~ViewerWaterLevelPreparation(){
        {std::lock_guard<std::mutex> lock(mutex_);stopping_=true;if(active_)nxCancelWaterLevelPreparation(active_->handle);pending_.reset();}
        ready_.notify_one();if(thread_.joinable())thread_.join();
    }
    void Submit(std::shared_ptr<Job> job) {
        {std::lock_guard<std::mutex> lock(mutex_);if(active_)nxCancelWaterLevelPreparation(active_->handle);pending_=std::move(job);completed_.reset();}
        ready_.notify_one();
    }
    void Cancel() {
        std::lock_guard<std::mutex> lock(mutex_);
        if(active_)nxCancelWaterLevelPreparation(active_->handle);
        if(pending_)nxCancelWaterLevelPreparation(pending_->handle);
        pending_.reset();completed_.reset();
    }
    std::shared_ptr<Job> Take(){std::lock_guard<std::mutex> lock(mutex_);return std::move(completed_);}
private:
    void Run() {
        for(;;){std::shared_ptr<Job> job;
            {std::unique_lock<std::mutex> lock(mutex_);ready_.wait(lock,[&]{return stopping_||pending_;});if(stopping_)return;job=std::move(pending_);active_=job;}
            const auto started=std::chrono::steady_clock::now();
            const auto& info=job->surface->info;
            NxWaterLevelPortrayalProvider provider{sizeof(provider),0,info.identity_low,info.identity_high,
                info.begin_time_unix_seconds,info.end_time_unix_seconds,
                [](const NxWaterLevelGeometry* geometry,uint32_t kind,uint32_t original,double value,int32_t reference,int32_t datum,NxWaterLevelValue* out,void* user)->NxResult {
                    auto& source=*static_cast<S102ViewerSurface*>(user);
                    return source.query(source.handle,geometry,kind,original,value,reference,datum,"",out);
                },job->surface.get()};
            job->status=nxPrepareWaterLevelPortrayal(job->handle,&provider,&job->report);
            nxGetWaterLevelPreparationInfo(job->handle,&job->info);
            job->elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
            {std::lock_guard<std::mutex> lock(mutex_);active_.reset();if(stopping_)return;if(!pending_)completed_=std::move(job);}
        }
    }
    std::mutex mutex_;std::condition_variable ready_;bool stopping_=false;
    std::shared_ptr<Job> active_,pending_,completed_;std::thread thread_;
};
