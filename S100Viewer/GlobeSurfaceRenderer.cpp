#include "pch.h"
#include "GlobeSurfaceRenderer.h"

#include <wincodec.h>
#pragma comment(lib, "windowscodecs.lib")

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

namespace
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg2Rad = kPi / 180.0;
constexpr uint32_t kExpectedTexWidth = 5400;
constexpr uint32_t kExpectedTexHeight = 2700;
constexpr wchar_t kAssetRelativePath[] = L"assets\\world.200407.3x5400x2700.jpg";

// Must match nexora::globe::MeridionalMetersPerRadian and RadiusPixels exactly.
inline double MeridionalMetersPerRadian(double latRad)
{
    constexpr double a = 6378137.0;
    constexpr double e2 = 0.0066943799901413165;
    const double s = std::sin(latRad);
    return a * (1.0 - e2) / std::pow(1.0 - e2 * s * s, 1.5);
}

inline double ComputeGlobeRadiusPixels(double centerLatDeg, double displayScale, uint32_t width, uint32_t height)
{
    if (!width || !height || !std::isfinite(displayScale) || displayScale <= 0.0) return 0.0;
    constexpr double metersPerPixelPerScale = 0.0254 / 96.0;
    const double mpp = displayScale * metersPerPixelPerScale;
    if (mpp <= 0.0) return 0.0;
    const double radius = MeridionalMetersPerRadian(centerLatDeg * kDeg2Rad) / mpp;
    const double minSide = static_cast<double>((std::min)(width, height));
    return std::clamp(radius, 0.22 * minSide, 1.20 * minSide);
}

inline uint32_t MixHash(uint32_t v)
{
    v ^= v >> 16;
    v *= 0x7feb352du;
    v ^= v >> 15;
    v *= 0x846ca68bu;
    v ^= v >> 16;
    return v;
}

inline double SmoothStep(double edge0, double edge1, double x)
{
    const double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

inline uint8_t ClampByte(double v)
{
    return static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(v)), 0, 255));
}

struct ComInitGuard
{
    HRESULT hr = E_FAIL;
    ComInitGuard() : hr(::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)) {}
    ~ComInitGuard() { if (SUCCEEDED(hr)) ::CoUninitialize(); }
};

template <typename T>
struct ComPtr
{
    T* ptr = nullptr;
    ~ComPtr() { if (ptr) ptr->Release(); }
    T** operator&() { return &ptr; }
    T* operator->() const { return ptr; }
    explicit operator bool() const { return ptr != nullptr; }
};
} // namespace

GlobeSurfaceRenderer& GlobeSurfaceRenderer::Instance()
{
    static GlobeSurfaceRenderer instance;
    return instance;
}

GlobeSurfaceRenderer::GlobeSurfaceRenderer()
{
    InitStars();
}

void GlobeSurfaceRenderer::InitStars()
{
    stars_.clear();
    constexpr uint32_t kStarCount = 340;
    stars_.reserve(kStarCount);
    for (uint32_t i = 0; i < kStarCount; ++i) {
        const uint32_t h1 = MixHash(i * 11u + 101u);
        const uint32_t h2 = MixHash(i * 17u + 313u);
        const uint32_t h3 = MixHash(i * 23u + 709u);
        Star s;
        s.nx = static_cast<double>(h1 & 0xFFFFu) / 65536.0;
        s.ny = static_cast<double>(h2 & 0xFFFFu) / 65536.0;
        const uint32_t base = 75u + (h3 % 145u); // subtle dim-to-medium stars
        const uint32_t tint = (h3 >> 16) % 3u;
        if (tint == 0) {
            s.r = ClampByte(base * 0.88);
            s.g = ClampByte(base * 0.94);
            s.b = ClampByte(base * 1.05);
        } else if (tint == 1) {
            s.r = ClampByte(base * 1.03);
            s.g = ClampByte(base * 0.98);
            s.b = ClampByte(base * 0.88);
        } else {
            s.r = static_cast<uint8_t>(base);
            s.g = static_cast<uint8_t>(base);
            s.b = static_cast<uint8_t>(base);
        }
        s.size = ((h3 & 0x1Fu) == 0u) ? 2 : 1;
        stars_.push_back(s);
    }
}

void GlobeSurfaceRenderer::ResetForTest()
{
    std::lock_guard<std::mutex> lock(mutex_);
    attempted_ = false;
    loaded_ = false;
    fallbackLogged_ = false;
    assetPath_.clear();
    failureReason_.clear();
    decodeMilliseconds_ = 0.0;
    texWidth_ = 0;
    texHeight_ = 0;
    texBgra_.clear();
    texBgra_.shrink_to_fit();
}

GlobeSurfaceRenderer::Status GlobeSurfaceRenderer::GetStatus() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return Status{
        attempted_,
        loaded_,
        fallbackLogged_,
        assetPath_,
        failureReason_,
        decodeMilliseconds_,
        texWidth_,
        texHeight_
    };
}

bool GlobeSurfaceRenderer::DecodeJpegWithWic(const std::filesystem::path& path, std::wstring& outError)
{
    ComInitGuard com;
    if (FAILED(com.hr) && com.hr != RPC_E_CHANGED_MODE) {
        outError = L"COM initialization failed for WIC JPEG decoder.";
        return false;
    }

    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = ::CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&factory));
    if (FAILED(hr) || !factory) {
        outError = L"Failed to create IWICImagingFactory.";
        return false;
    }

    ComPtr<IWICBitmapDecoder> decoder;
    hr = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                            WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr) || !decoder) {
        outError = L"Failed to open or decode JPEG file (missing or corrupted header).";
        return false;
    }

    ComPtr<IWICBitmapFrameDecode> frame;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr) || !frame) {
        outError = L"Failed to read JPEG frame 0 (corrupted image stream).";
        return false;
    }

    UINT w = 0, h = 0;
    hr = frame->GetSize(&w, &h);
    if (FAILED(hr) || w == 0 || h == 0) {
        outError = L"Invalid JPEG dimensions.";
        return false;
    }
    if (w != kExpectedTexWidth || h != kExpectedTexHeight) {
        outError = L"Unexpected Blue Marble dimensions: " + std::to_wstring(w) + L"x" + std::to_wstring(h) +
                   L" (expected 5400x2700).";
        return false;
    }

    ComPtr<IWICFormatConverter> converter;
    hr = factory->CreateFormatConverter(&converter);
    if (FAILED(hr) || !converter) {
        outError = L"Failed to create WIC format converter.";
        return false;
    }

    hr = converter->Initialize(frame.ptr, GUID_WICPixelFormat32bppBGRA,
                               WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) {
        outError = L"Failed to convert JPEG to 32bpp BGRA.";
        return false;
    }

    const uint64_t totalBytes = static_cast<uint64_t>(w) * h * 4ull;
    std::vector<uint8_t> buffer(static_cast<size_t>(totalBytes));
    hr = converter->CopyPixels(nullptr, w * 4u, static_cast<UINT>(totalBytes), buffer.data());
    if (FAILED(hr)) {
        outError = L"Corrupted JPEG pixel stream during CopyPixels.";
        return false;
    }

    texWidth_ = w;
    texHeight_ = h;
    texBgra_.swap(buffer);
    return true;
}

bool GlobeSurfaceRenderer::EnsureLoaded(const std::filesystem::path& exeDirectory, std::wstring& outLogMessageOnce)
{
    outLogMessageOnce.clear();
    std::lock_guard<std::mutex> lock(mutex_);
    if (loaded_) return true;
    if (attempted_) return false;

    attempted_ = true;
    const std::filesystem::path candidate = exeDirectory / kAssetRelativePath;
    assetPath_ = candidate.wstring();

    std::error_code ec;
    if (!std::filesystem::exists(candidate, ec) || !std::filesystem::is_regular_file(candidate, ec)) {
        failureReason_ = L"Missing offline Blue Marble asset: " + assetPath_ +
                         L" (falling back to local NEXORA Globe background).";
        if (!fallbackLogged_) {
            fallbackLogged_ = true;
            outLogMessageOnce = failureReason_;
        }
        return false;
    }

    const auto t0 = std::chrono::steady_clock::now();
    std::wstring err;
    if (!DecodeJpegWithWic(candidate, err)) {
        failureReason_ = L"Corrupted or invalid Blue Marble asset (" + assetPath_ + L"): " + err +
                         L" (falling back to local NEXORA Globe background).";
        if (!fallbackLogged_) {
            fallbackLogged_ = true;
            outLogMessageOnce = failureReason_;
        }
        return false;
    }
    decodeMilliseconds_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    loaded_ = true;
    return true;
}

bool GlobeSurfaceRenderer::Composite(uint8_t* bgraPixels, uint32_t width, uint32_t height, uint32_t stride,
                                     const CameraParams& cam, double& outCompositeMs)
{
    outCompositeMs = 0.0;
    if (!bgraPixels || width == 0 || height == 0 || stride < width * 4u) return false;
    if (!loaded_ || texBgra_.empty() || texWidth_ == 0 || texHeight_ == 0) return false;

    const double radius = ComputeGlobeRadiusPixels(cam.centerLatDeg, cam.displayScale, width, height);
    if (!(radius > 1.0) || !std::isfinite(radius)) return false;

    const auto t0 = std::chrono::steady_clock::now();

    const double cx = static_cast<double>(width) * 0.5;
    const double cy = static_cast<double>(height) * 0.5;

    // Exact match to nexora::globe::MakeCamera basis
    const double cLon = cam.centerLonDeg * kDeg2Rad;
    const double cLat = cam.centerLatDeg * kDeg2Rad;
    const double rotRad = cam.rotationDeg * kDeg2Rad;
    const double sinLon = std::sin(cLon), cosLon = std::cos(cLon);
    const double sinLat = std::sin(cLat), cosLat = std::cos(cLat);
    const double cr = std::cos(rotRad), sr = std::sin(rotRad);

    const double beX = -sinLon, beY = cosLon, beZ = 0.0;
    const double bnX = -sinLat * cosLon, bnY = -sinLat * sinLon, bnZ = cosLat;

    const double eastX = cr * beX + sr * bnX;
    const double eastY = cr * beY + sr * bnY;
    const double eastZ = cr * beZ + sr * bnZ;

    const double northX = -sr * beX + cr * bnX;
    const double northY = -sr * beY + cr * bnY;
    const double northZ = -sr * beZ + cr * bnZ;

    const double fwdX = cosLat * cosLon;
    const double fwdY = cosLat * sinLon;
    const double fwdZ = sinLat;

    // Atmosphere thickness proportional to globe radius (never clipped by map bounds)
    const double atmoThicknessPx = std::clamp(radius * 0.055, 4.0, 26.0);
    const double outerRadius = radius + atmoThicknessPx;
    const double invRadius = 1.0 / radius;
    const double outerR2 = outerRadius * outerRadius;

    // View-space soft key light from upper-left
    constexpr double kInvLightLen = 1.0 / 0.996644369873226; // sqrt(0.55^2 + 0.42^2 + 0.72^2)
    constexpr double kLx = -0.55 * kInvLightLen;
    constexpr double kLy = 0.42 * kInvLightLen;
    constexpr double kLz = 0.72 * kInvLightLen;

    const uint32_t texW = texWidth_;
    const uint32_t texH = texHeight_;
    const uint8_t* tex = texBgra_.data();
    constexpr double kInvTwoPi = 1.0 / (2.0 * kPi);
    constexpr double kInvPi = 1.0 / kPi;

    // 1. Fill deep navy-black space background
    const auto renderRows = [&](uint32_t yBegin, uint32_t yEnd) {
        for (uint32_t y = yBegin; y < yEnd; ++y) {
            uint8_t* row = bgraPixels + static_cast<size_t>(y) * stride;
            const double vFrac = static_cast<double>(y) / static_cast<double>(height);
            const uint8_t spaceB = ClampByte(16.0 + 6.0 * (1.0 - vFrac));
            const uint8_t spaceG = ClampByte(9.0 + 4.0 * (1.0 - vFrac));
            const uint8_t spaceR = ClampByte(5.0 + 3.0 * (1.0 - vFrac));

            const double dy = static_cast<double>(y) + 0.5 - cy;
            const double dy2 = dy * dy;
            const bool rowIntersectsOuter = (dy2 <= outerR2);

            if (!rowIntersectsOuter) {
                for (uint32_t x = 0; x < width; ++x) {
                    uint8_t* p = row + static_cast<size_t>(x) * 4u;
                    p[0] = spaceB; p[1] = spaceG; p[2] = spaceR; p[3] = 255;
                }
                continue;
            }

            const double halfChord = std::sqrt((std::max)(0.0, outerR2 - dy2));
            const int xStart = (std::max)(0, static_cast<int>(std::floor(cx - halfChord)));
            const int xEnd = (std::min)(static_cast<int>(width), static_cast<int>(std::ceil(cx + halfChord)) + 1);

            for (int x = 0; x < xStart; ++x) {
                uint8_t* p = row + static_cast<size_t>(x) * 4u;
                p[0] = spaceB; p[1] = spaceG; p[2] = spaceR; p[3] = 255;
            }
            for (int x = xEnd; x < static_cast<int>(width); ++x) {
                uint8_t* p = row + static_cast<size_t>(x) * 4u;
                p[0] = spaceB; p[1] = spaceG; p[2] = spaceR; p[3] = 255;
            }

            for (int x = xStart; x < xEnd; ++x) {
                uint8_t* p = row + static_cast<size_t>(x) * 4u;
                const double dx = static_cast<double>(x) + 0.5 - cx;
                const double distPx = std::sqrt(dx * dx + dy2);

                if (distPx > outerRadius) {
                    p[0] = spaceB; p[1] = spaceG; p[2] = spaceR; p[3] = 255;
                    continue;
                }

                if (distPx > radius) {
                    // Outer atmospheric halo
                    const double t = (distPx - radius) / atmoThicknessPx; // 0 at limb .. 1 at outer edge
                    const double glow = std::exp(-t * 3.8) * (1.0 - t) * 0.85;
                    const double dirBias = 0.72 + 0.28 * std::clamp((-dx * invRadius * 0.55 + (-dy * invRadius) * 0.42), -1.0, 1.0);
                    const double a = std::clamp(glow * dirBias, 0.0, 1.0);
                    p[0] = ClampByte(spaceB + (245.0 - spaceB) * a);
                    p[1] = ClampByte(spaceG + (165.0 - spaceG) * a);
                    p[2] = ClampByte(spaceR + (72.0 - spaceR) * a);
                    p[3] = 255;
                    continue;
                }

                // Inside Earth disc
                const double nx = dx * invRadius;
                const double ny = -dy * invRadius;
                const double r2 = nx * nx + ny * ny;
                const double nz = std::sqrt((std::max)(0.0, 1.0 - r2));

                // 3D unit vector on Earth
                const double px = eastX * nx + northX * ny + fwdX * nz;
                const double py = eastY * nx + northY * ny + fwdY * nz;
                const double pz = eastZ * nx + northZ * ny + fwdZ * nz;

                const double lon = std::atan2(py, px);
                const double lat = std::asin(std::clamp(pz, -1.0, 1.0));

                // Equirectangular UV with seamless dateline wrap & polar clamp
                double u = (lon + kPi) * kInvTwoPi * static_cast<double>(texW) - 0.5;
                u = std::fmod(u, static_cast<double>(texW));
                if (u < 0.0) u += static_cast<double>(texW);
                const double v = std::clamp((kPi * 0.5 - lat) * kInvPi * static_cast<double>(texH) - 0.5,
                                            0.0, static_cast<double>(texH - 1u));

                const uint32_t x0 = static_cast<uint32_t>(u) % texW;
                const uint32_t x1 = (x0 + 1u) % texW;
                const uint32_t y0 = static_cast<uint32_t>(v);
                const uint32_t y1 = (std::min)(y0 + 1u, texH - 1u);
                const double fx = u - std::floor(u);
                const double fy = v - std::floor(v);

                const uint8_t* c00 = tex + (static_cast<size_t>(y0) * texW + x0) * 4u;
                const uint8_t* c10 = tex + (static_cast<size_t>(y0) * texW + x1) * 4u;
                const uint8_t* c01 = tex + (static_cast<size_t>(y1) * texW + x0) * 4u;
                const uint8_t* c11 = tex + (static_cast<size_t>(y1) * texW + x1) * 4u;

                const double w00 = (1.0 - fx) * (1.0 - fy);
                const double w10 = fx * (1.0 - fy);
                const double w01 = (1.0 - fx) * fy;
                const double w11 = fx * fy;

                double texB = c00[0] * w00 + c10[0] * w10 + c01[0] * w01 + c11[0] * w11;
                double texG = c00[1] * w00 + c10[1] * w10 + c01[1] * w01 + c11[1] * w11;
                double texR = c00[2] * w00 + c10[2] * w10 + c01[2] * w01 + c11[2] * w11;

                // Soft terminator lighting: dark side stays readable (>= 0.28)
                const double ndotl = nx * kLx + ny * kLy + nz * kLz;
                const double light = 0.28 + 0.77 * SmoothStep(-0.38, 0.58, ndotl);
                texB *= light;
                texG *= light;
                texR *= light;

                // Inner Fresnel atmospheric scatter near the limb
                const double rim = std::pow(1.0 - nz, 2.8) * 0.42;
                texB = texB * (1.0 - rim) + 235.0 * rim;
                texG = texG * (1.0 - rim) + 165.0 * rim;
                texR = texR * (1.0 - rim) + 78.0 * rim;

                // Preserve subtle SHP coastline border rendered by NEXORA (BGR={54, 87, 59})
                // so coastlines remain crisp and readable even on the shaded hemisphere.
                if (p[0] == 54 && p[1] == 87 && p[2] == 59) {
                    const double coastAlpha = 0.34;
                    texB = texB * (1.0 - coastAlpha) + 185.0 * coastAlpha;
                    texG = texG * (1.0 - coastAlpha) + 205.0 * coastAlpha;
                    texR = texR * (1.0 - coastAlpha) + 165.0 * coastAlpha;
                }

                // Anti-aliased outer limb blend against inner edge of atmosphere
                const double edgeDist = radius - distPx;
                if (edgeDist < 1.2) {
                    const double aa = std::clamp(edgeDist / 1.2, 0.0, 1.0);
                    const double atmoB = spaceB + (245.0 - spaceB) * 0.85;
                    const double atmoG = spaceG + (165.0 - spaceG) * 0.85;
                    const double atmoR = spaceR + (72.0 - spaceR) * 0.85;
                    texB = atmoB * (1.0 - aa) + texB * aa;
                    texG = atmoG * (1.0 - aa) + texG * aa;
                    texR = atmoR * (1.0 - aa) + texR * aa;
                }

                p[0] = ClampByte(texB);
                p[1] = ClampByte(texG);
                p[2] = ClampByte(texR);
                p[3] = 255;
            }
        }
    };

    const unsigned int hwThreads = std::thread::hardware_concurrency();
    const unsigned int workerCount = (height >= 240 && hwThreads > 1) ? (std::min)(8u, hwThreads) : 1u;
    if (workerCount <= 1u) {
        renderRows(0, height);
    } else {
        std::vector<std::thread> threads;
        threads.reserve(workerCount - 1u);
        const uint32_t chunk = (height + workerCount - 1u) / workerCount;
        for (unsigned int t = 1; t < workerCount; ++t) {
            const uint32_t y0 = t * chunk;
            const uint32_t y1 = (std::min)(height, y0 + chunk);
            if (y0 < y1) {
                threads.emplace_back([&, y0, y1]() { renderRows(y0, y1); });
            }
        }
        renderRows(0, (std::min)(height, chunk));
        for (auto& th : threads) th.join();
    }

    // 2. Draw fixed-seed stars strictly outside the Earth disc + inner halo
    const double starMinR2 = (radius + 2.0) * (radius + 2.0);
    for (const auto& s : stars_) {
        const int sx = static_cast<int>(s.nx * static_cast<double>(width));
        const int sy = static_cast<int>(s.ny * static_cast<double>(height));
        if (sx < 0 || sy < 0 || sx >= static_cast<int>(width) || sy >= static_cast<int>(height)) continue;
        const double dx = static_cast<double>(sx) + 0.5 - cx;
        const double dy = static_cast<double>(sy) + 0.5 - cy;
        if (dx * dx + dy * dy <= starMinR2) continue;

        auto blendStar = [&](int px, int py, double weight) {
            if (px < 0 || py < 0 || px >= static_cast<int>(width) || py >= static_cast<int>(height)) return;
            uint8_t* p = bgraPixels + static_cast<size_t>(py) * stride + static_cast<size_t>(px) * 4u;
            p[0] = (std::max)(p[0], ClampByte(s.b * weight));
            p[1] = (std::max)(p[1], ClampByte(s.g * weight));
            p[2] = (std::max)(p[2], ClampByte(s.r * weight));
        };
        blendStar(sx, sy, 1.0);
        if (s.size > 1) {
            blendStar(sx - 1, sy, 0.45);
            blendStar(sx + 1, sy, 0.45);
            blendStar(sx, sy - 1, 0.45);
            blendStar(sx, sy + 1, 0.45);
        }
    }

    outCompositeMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return true;
}
