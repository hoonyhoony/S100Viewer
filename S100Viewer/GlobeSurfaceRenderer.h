#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

// Offline NASA Blue Marble Globe renderer (surface texture, atmosphere rim,
// fixed-seed starfield, terminator lighting). Applied strictly to Globe Overview.
class GlobeSurfaceRenderer
{
public:
    struct CameraParams
    {
        double centerLonDeg = 0.0;
        double centerLatDeg = 0.0;
        double rotationDeg = 0.0;
        double displayScale = 0.0;
        uint32_t width = 0;
        uint32_t height = 0;
    };

    struct Status
    {
        bool attempted = false;
        bool loaded = false;
        bool fallbackLogged = false;
        std::wstring assetPath;
        std::wstring failureReason;
        double decodeMilliseconds = 0.0;
        uint32_t textureWidth = 0;
        uint32_t textureHeight = 0;
    };

    static GlobeSurfaceRenderer& Instance();

    // Ensures the offline JPEG texture is decoded once and cached in memory.
    // Never performs network I/O. Returns false if missing or corrupted.
    bool EnsureLoaded(const std::filesystem::path& exeDirectory, std::wstring& outLogMessageOnce);

    // Composites starfield, atmospheric rim, Blue Marble surface, and lighting
    // onto an existing BGRA buffer rendered by NEXORA (preserving SHP coastlines).
    // Returns false if texture is unavailable (caller keeps existing buffer).
    bool Composite(uint8_t* bgraPixels, uint32_t width, uint32_t height, uint32_t stride,
                   const CameraParams& cam, double& outCompositeMs);

    Status GetStatus() const;

    // Resets cached state (used for isolated missing/corrupt asset verification).
    void ResetForTest();

private:
    GlobeSurfaceRenderer();
    ~GlobeSurfaceRenderer() = default;
    GlobeSurfaceRenderer(const GlobeSurfaceRenderer&) = delete;
    GlobeSurfaceRenderer& operator=(const GlobeSurfaceRenderer&) = delete;

    struct Star
    {
        double nx = 0.0; // [0, 1)
        double ny = 0.0; // [0, 1)
        uint8_t r = 255;
        uint8_t g = 255;
        uint8_t b = 255;
        uint8_t size = 1; // 1 = single px, 2 = soft cross
    };

    void InitStars();
    bool DecodeJpegWithWic(const std::filesystem::path& path, std::wstring& outError);

    mutable std::mutex mutex_;
    bool attempted_ = false;
    bool loaded_ = false;
    bool fallbackLogged_ = false;
    std::wstring assetPath_;
    std::wstring failureReason_;
    double decodeMilliseconds_ = 0.0;

    uint32_t texWidth_ = 0;
    uint32_t texHeight_ = 0;
    std::vector<uint8_t> texBgra_; // immutable after loaded_ == true
    std::vector<Star> stars_;      // fixed-seed stars
};
