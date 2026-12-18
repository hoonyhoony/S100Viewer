#pragma once

#include <windows.h>
#include <ceva.h>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

constexpr UINT WM_CEVA_S57_READY = WM_APP + 120;

// CEVA SDK S-57 runtime adapter (BGRA offscreen + async install/render worker).
class CevaS57Adapter
{
public:
    CevaS57Adapter() = default;
    ~CevaS57Adapter() { Shutdown(); }

    CevaS57Adapter(const CevaS57Adapter&) = delete;
    CevaS57Adapter& operator=(const CevaS57Adapter&) = delete;

    bool Initialize(const std::filesystem::path& chartDir,
                    const std::filesystem::path& storeDir,
                    HWND notifyHwnd,
                    std::wstring& outErrorMessage);
    void Shutdown();

    bool IsInitialized() const noexcept { return m_initialized.load(); }

    bool SetCenter(double longitude, double latitude);
    bool GetCenter(double& outLongitude, double& outLatitude) const;

    bool SetScale(int scale);
    int GetScale() const;

    bool SetRotate(double rotateDegrees);
    double GetRotate() const;

    bool SetDisplayMode(int mode);
    int GetDisplayMode() const;

    bool SetDisplayColor(int color);
    int GetDisplayColor() const;

    void SetDepthSettings(bool twoShades, double shallowMeters, double safetyDepthMeters,
                          double safetyContourMeters, double deepMeters);

    void RequestRender(uint32_t width, uint32_t height);
    bool DrawToDC(CDC* pDC, int dstX, int dstY, int srcX, int srcY, int copyW, int copyH) const;

    void GetInstallProgress(uint32_t& outInstalled, uint32_t& outTotal, bool& outDone) const;

    bool GetDevicePoint(double longitude, double latitude, int& outX, int& outY) const;
    bool GetWorldPoint(int x, int y, double& outLongitude, double& outLatitude) const;

private:
    struct RenderState
    {
        double centerLon = 128.0;
        double centerLat = 36.0;
        int scale = 250000;
        double rotationDeg = 0.0;
        int displayMode = 0;  // S-100 viewer mode: 0=Base, 1=Standard, 2=All
        int displayColor = 0; // S-100 viewer palette: 0=Day, 1=Dusk, 2=Night
        bool twoShades = false;
        double shallowMeters = 5.0;
        double safetyDepthMeters = 10.0;
        double safetyContourMeters = 10.0;
        double deepMeters = 30.0;
        uint32_t width = 0;
        uint32_t height = 0;
        uint64_t dataRevision = 0;

        bool operator==(const RenderState& o) const noexcept
        {
            return centerLon == o.centerLon && centerLat == o.centerLat &&
                   scale == o.scale && rotationDeg == o.rotationDeg &&
                   displayMode == o.displayMode && displayColor == o.displayColor &&
                   twoShades == o.twoShades && shallowMeters == o.shallowMeters &&
                   safetyDepthMeters == o.safetyDepthMeters &&
                   safetyContourMeters == o.safetyContourMeters &&
                   deepMeters == o.deepMeters &&
                   width == o.width && height == o.height &&
                   dataRevision == o.dataRevision;
        }
        bool operator!=(const RenderState& o) const noexcept { return !(*this == o); }
    };

    void WorkerLoop();
    void InstallChartsIfNeeded();

    std::atomic<bool> m_initialized{ false };
    HWND m_notifyHwnd = nullptr;
    std::filesystem::path m_chartDir;
    std::filesystem::path m_storeDir;

    CevaContext m_context = nullptr;

    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    bool m_stopping = false;
    bool m_renderDirty = false;
    uint64_t m_generation = 0;

    RenderState m_desired{};
    RenderState m_rendered{};
    bool m_hasRendered = false;

    uint32_t m_frameWidth = 0;
    uint32_t m_frameHeight = 0;
    std::vector<uint8_t> m_framePixels;

    std::atomic<uint32_t> m_installDoneCount{ 0 };
    std::atomic<uint32_t> m_installTotalCount{ 0 };
    std::atomic<bool> m_installFinished{ false };

    std::thread m_workerThread;
    std::thread m_installThread;
};
