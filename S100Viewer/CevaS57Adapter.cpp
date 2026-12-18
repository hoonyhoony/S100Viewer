#include "pch.h"
#include "CevaS57Adapter.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>

namespace
{
constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg2Rad = kPi / 180.0;
constexpr double kRad2Deg = 180.0 / kPi;
constexpr double kWgs84RadiusMeters = 6378137.0;
constexpr double kMetersPerInch = 0.0254;
constexpr double kDpi = 96.0;

std::string WideToUtf8(const std::wstring& w)
{
    if (w.empty()) return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& s)
{
    if (s.empty()) return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

uint32_t MapDisplayCategory(int viewerMode) noexcept
{
    switch (viewerMode) {
    case 0:  return CEVA_DISPLAY_BASE;
    case 1:  return CEVA_DISPLAY_STANDARD;
    default: return CEVA_DISPLAY_ALL;
    }
}

uint32_t MapColorScheme(int viewerPalette) noexcept
{
    switch (viewerPalette) {
    case 1:  return CEVA_COLOR_DUSK;
    case 2:  return CEVA_COLOR_NIGHT;
    default: return CEVA_COLOR_DAY_BRIGHT;
    }
}

double NormalizeRotation360(double deg) noexcept
{
    if (!std::isfinite(deg)) return 0.0;
    double r = std::fmod(deg, 360.0);
    if (r < 0.0) r += 360.0;
    if (std::abs(r - 360.0) < 1e-9 || std::abs(r) < 1e-9) r = 0.0;
    return r;
}

double MercatorY(double latDeg) noexcept
{
    const double clamped = std::clamp(latDeg, -85.05112878, 85.05112878);
    return std::log(std::tan(kPi * 0.25 + clamped * kDeg2Rad * 0.5));
}

double InverseMercatorLatDeg(double mercY) noexcept
{
    return (2.0 * std::atan(std::exp(mercY)) - kPi * 0.5) * kRad2Deg;
}
} // namespace

bool CevaS57Adapter::Initialize(const std::filesystem::path& chartDir,
                                const std::filesystem::path& storeDir,
                                HWND notifyHwnd,
                                std::wstring& outErrorMessage)
{
    Shutdown();

    std::error_code ec;
    if (!std::filesystem::exists(chartDir, ec)) {
        outErrorMessage = L"S-57 Chart 디렉터리를 찾을 수 없습니다: " + chartDir.wstring();
        return false;
    }

    std::filesystem::create_directories(storeDir, ec);

    CevaContextOptions opts{ sizeof(CevaContextOptions), CEVA_ABI_VERSION, CEVA_CONTEXT_CACHE_FIRST_FRAME };
    CevaResult rc = cevaCreateContext(&opts, &m_context);
    if (rc != CEVA_OK || !m_context) {
        outErrorMessage = L"CEVA 컨텍스트 생성 실패 (code=" + std::to_wstring(static_cast<int>(rc)) + L")";
        Shutdown();
        return false;
    }

    CevaStoreOptions sopt{ sizeof(CevaStoreOptions), CEVA_ABI_VERSION, 5000u, 0u };
    const std::string storeUtf8 = WideToUtf8(storeDir.wstring());
    rc = cevaOpenStore(m_context, storeUtf8.c_str(), &sopt);
    if (rc != CEVA_OK) {
        char msgBuf[512]{};
        uint32_t req = 0;
        cevaGetLastErrorMessage(m_context, msgBuf, sizeof(msgBuf), &req);
        outErrorMessage = L"CEVA 스토어 열기 실패: " + Utf8ToWide(msgBuf);
        Shutdown();
        return false;
    }

    m_chartDir = chartDir;
    m_storeDir = storeDir;
    m_notifyHwnd = notifyHwnd;
    m_stopping = false;
    m_renderDirty = false;
    m_hasRendered = false;
    m_installDoneCount.store(0);
    m_installTotalCount.store(0);
    m_installFinished.store(false);
    m_initialized.store(true);

    m_workerThread = std::thread(&CevaS57Adapter::WorkerLoop, this);
    m_installThread = std::thread(&CevaS57Adapter::InstallChartsIfNeeded, this);
    return true;
}

void CevaS57Adapter::Shutdown()
{
    m_initialized.store(false);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stopping = true;
        m_renderDirty = false;
        ++m_generation;
        if (m_context) {
            cevaCancelScenePreparation(m_context, m_generation);
        }
    }
    m_cv.notify_all();

    if (m_installThread.joinable()) m_installThread.join();
    if (m_workerThread.joinable()) m_workerThread.join();

    if (m_context) {
        cevaCloseStore(m_context);
        cevaDestroyContext(m_context);
        m_context = nullptr;
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    m_framePixels.clear();
    m_frameWidth = 0;
    m_frameHeight = 0;
    m_hasRendered = false;
    m_notifyHwnd = nullptr;
}

void CevaS57Adapter::InstallChartsIfNeeded()
{
    // Group S-57 files by cell stem (handling flat directories with multiple cells).
    struct CellFiles {
        std::string stem;
        std::vector<std::filesystem::path> files;
    };
    std::vector<CellFiles> cells;
    std::map<std::string, size_t> stemToIndex;

    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(m_chartDir, std::filesystem::directory_options::skip_permission_denied, ec), end;
         it != end && !m_stopping; it.increment(ec))
    {
        if (ec) continue;
        if (!it->is_regular_file(ec)) continue;
        const auto& p = it->path();
        std::string ext = p.extension().string();
        if (!(ext.size() == 4 && ext[0] == '.' &&
              std::isdigit(static_cast<unsigned char>(ext[1])) &&
              std::isdigit(static_cast<unsigned char>(ext[2])) &&
              std::isdigit(static_cast<unsigned char>(ext[3])))) {
            continue;
        }
        std::string stem = p.stem().string();
        std::string upperStem = stem;
        for (char& c : upperStem) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (upperStem == "CATALOG") continue;

        auto found = stemToIndex.find(upperStem);
        if (found == stemToIndex.end()) {
            stemToIndex[upperStem] = cells.size();
            cells.push_back({ stem, { p } });
        } else {
            cells[found->second].files.push_back(p);
        }
    }

    m_installTotalCount.store(static_cast<uint32_t>(cells.size()));
    const std::filesystem::path stageRoot = m_storeDir / L"_stage";
    uint32_t newlyInstalled = 0;

    for (size_t i = 0; i < cells.size(); ++i) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_stopping || !m_context) break;
        }
        const auto& cell = cells[i];

        CevaCellMetadata meta{ sizeof(CevaCellMetadata), CEVA_ABI_VERSION };
        if (cevaGetCellMetadata(m_context, cell.stem.c_str(), &meta) != CEVA_OK) {
            std::filesystem::remove_all(stageRoot, ec);
            std::filesystem::create_directories(stageRoot, ec);
            for (const auto& f : cell.files) {
                std::filesystem::copy_file(f, stageRoot / f.filename(),
                    std::filesystem::copy_options::overwrite_existing, ec);
            }
            const std::string inputUtf8 = WideToUtf8(stageRoot.wstring());
            CevaInstallRequest ireq{ sizeof(CevaInstallRequest), CEVA_ABI_VERSION, inputUtf8.c_str(), 1u };
            CevaInstallReport irep{ sizeof(CevaInstallReport), CEVA_ABI_VERSION };
            if (cevaInstallExchangeSet(m_context, &ireq, &irep) == CEVA_OK) {
                ++newlyInstalled;
                if (newlyInstalled % 12u == 0u) {
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        ++m_desired.dataRevision;
                        m_renderDirty = true;
                    }
                    m_cv.notify_one();
                }
            }
        }
        m_installDoneCount.store(static_cast<uint32_t>(i + 1));
    }
    std::filesystem::remove_all(stageRoot, ec);

    m_installFinished.store(true);
    if (newlyInstalled > 0) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            ++m_desired.dataRevision;
            m_renderDirty = true;
        }
        m_cv.notify_one();
    }
}

void CevaS57Adapter::WorkerLoop()
{
    for (;;) {
        RenderState target{};
        uint64_t gen = 0;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_cv.wait(lock, [&]() { return m_stopping || m_renderDirty; });
            if (m_stopping) break;
            m_renderDirty = false;
            target = m_desired;
            if (target.width == 0 || target.height == 0) continue;
            if (m_hasRendered && target == m_rendered) continue;
            gen = ++m_generation;
        }

        if (!m_context) continue;

        CevaEcdisStyleSettings style{ sizeof(CevaEcdisStyleSettings), CEVA_ABI_VERSION, 0u, 0u, target.rotationDeg, 0u, 0u };
        cevaSetEcdisStyle(m_context, &style);

        CevaDepthShadingSettings shading{
            sizeof(CevaDepthShadingSettings), CEVA_ABI_VERSION,
            target.twoShades ? 1u : 0u, 0u,
            target.shallowMeters, target.deepMeters
        };
        cevaSetDepthShading(m_context, &shading);

        CevaSceneRequest sreq{};
        sreq.structSize = sizeof(CevaSceneRequest);
        sreq.structVersion = CEVA_ABI_VERSION;
        sreq.requestGeneration = gen;
        sreq.viewport.structSize = sizeof(CevaViewport);
        sreq.viewport.structVersion = CEVA_ABI_VERSION;
        sreq.viewport.centerLatDeg = target.centerLat;
        sreq.viewport.centerLonDeg = target.centerLon;
        sreq.viewport.scaleDenominator = static_cast<double>((std::max)(1000, target.scale));
        sreq.viewport.widthPx = target.width;
        sreq.viewport.heightPx = target.height;
        sreq.viewport.dpi = kDpi;
        sreq.display.structSize = sizeof(CevaDisplaySettings);
        sreq.display.structVersion = CEVA_ABI_VERSION;
        sreq.display.safetyDepthMeters = target.safetyDepthMeters;
        sreq.display.safetyContourMeters = target.safetyContourMeters;
        sreq.display.colorScheme = MapColorScheme(target.displayColor);
        sreq.display.displayCategory = MapDisplayCategory(target.displayMode);

        CevaPreparedScene prep = nullptr;
        if (cevaPrepareScene(m_context, &sreq, &prep) != CEVA_OK || !prep) continue;

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_stopping || gen != m_generation) {
                cevaReleasePreparedScene(prep);
                continue;
            }
        }

        if (cevaCommitScene(m_context, prep) != CEVA_OK) {
            cevaReleasePreparedScene(prep);
            continue;
        }

        const uint32_t stride = target.width * 4u;
        std::vector<uint8_t> pixels(static_cast<size_t>(stride) * target.height, 0);
        CevaRenderTargetBgra rt{
            sizeof(CevaRenderTargetBgra), CEVA_ABI_VERSION,
            pixels.data(), target.width, target.height, stride, pixels.size()
        };

        if (cevaRenderBgra(m_context, &rt) != CEVA_OK) continue;

        HWND notify = nullptr;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_stopping) break;
            m_framePixels.swap(pixels);
            m_frameWidth = target.width;
            m_frameHeight = target.height;
            m_rendered = target;
            m_hasRendered = true;
            notify = m_notifyHwnd;
        }
        if (notify && ::IsWindow(notify)) {
            ::PostMessageW(notify, WM_CEVA_S57_READY, 0, 0);
        }
    }
}

bool CevaS57Adapter::SetCenter(double longitude, double latitude)
{
    if (!m_initialized.load() || !std::isfinite(longitude) || !std::isfinite(latitude)) return false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_desired.centerLon = longitude;
        m_desired.centerLat = std::clamp(latitude, -85.0, 85.0);
        m_renderDirty = true;
    }
    m_cv.notify_one();
    return true;
}

bool CevaS57Adapter::GetCenter(double& outLongitude, double& outLatitude) const
{
    if (!m_initialized.load()) return false;
    std::lock_guard<std::mutex> lock(m_mutex);
    outLongitude = m_desired.centerLon;
    outLatitude = m_desired.centerLat;
    return true;
}

bool CevaS57Adapter::SetScale(int scale)
{
    if (!m_initialized.load() || scale <= 0) return false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_desired.scale = std::clamp(scale, 1000, 100000000);
        m_renderDirty = true;
    }
    m_cv.notify_one();
    return true;
}

int CevaS57Adapter::GetScale() const
{
    if (!m_initialized.load()) return 0;
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_desired.scale;
}

bool CevaS57Adapter::SetRotate(double rotateDegrees)
{
    if (!m_initialized.load() || !std::isfinite(rotateDegrees)) return false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_desired.rotationDeg = NormalizeRotation360(rotateDegrees);
        m_renderDirty = true;
    }
    m_cv.notify_one();
    return true;
}

double CevaS57Adapter::GetRotate() const
{
    if (!m_initialized.load()) return 0.0;
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_desired.rotationDeg;
}

bool CevaS57Adapter::SetDisplayMode(int mode)
{
    if (!m_initialized.load()) return false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_desired.displayMode = mode;
        m_renderDirty = true;
    }
    m_cv.notify_one();
    return true;
}

int CevaS57Adapter::GetDisplayMode() const
{
    if (!m_initialized.load()) return 0;
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_desired.displayMode;
}

bool CevaS57Adapter::SetDisplayColor(int color)
{
    if (!m_initialized.load()) return false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_desired.displayColor = color;
        m_renderDirty = true;
    }
    m_cv.notify_one();
    return true;
}

int CevaS57Adapter::GetDisplayColor() const
{
    if (!m_initialized.load()) return 0;
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_desired.displayColor;
}

void CevaS57Adapter::SetDepthSettings(bool twoShades, double shallowMeters, double safetyDepthMeters,
                                      double safetyContourMeters, double deepMeters)
{
    if (!m_initialized.load()) return;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_desired.twoShades = twoShades;
        m_desired.shallowMeters = shallowMeters;
        m_desired.safetyDepthMeters = safetyDepthMeters;
        m_desired.safetyContourMeters = safetyContourMeters;
        m_desired.deepMeters = deepMeters;
        m_renderDirty = true;
    }
    m_cv.notify_one();
}

void CevaS57Adapter::RequestRender(uint32_t width, uint32_t height)
{
    if (!m_initialized.load() || width == 0 || height == 0) return;
    bool wake = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_desired.width != width || m_desired.height != height || !m_hasRendered || m_desired != m_rendered) {
            m_desired.width = width;
            m_desired.height = height;
            m_renderDirty = true;
            wake = true;
        }
    }
    if (wake) m_cv.notify_one();
}

bool CevaS57Adapter::DrawToDC(CDC* pDC, int dstX, int dstY, int srcX, int srcY, int copyW, int copyH) const
{
    if (!pDC || copyW <= 0 || copyH <= 0) return false;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_hasRendered || m_framePixels.empty() || m_frameWidth == 0 || m_frameHeight == 0) return false;

    const int validSrcX = std::clamp(srcX, 0, static_cast<int>(m_frameWidth));
    const int validSrcY = std::clamp(srcY, 0, static_cast<int>(m_frameHeight));
    const int validW = (std::min)(copyW, static_cast<int>(m_frameWidth) - validSrcX);
    const int validH = (std::min)(copyH, static_cast<int>(m_frameHeight) - validSrcY);
    if (validW <= 0 || validH <= 0) return false;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = static_cast<LONG>(m_frameWidth);
    bmi.bmiHeader.biHeight = -static_cast<LONG>(m_frameHeight);
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    const int dibSrcY = static_cast<int>(m_frameHeight) - validSrcY - validH;
    ::SetDIBitsToDevice(
        pDC->GetSafeHdc(),
        dstX, dstY, validW, validH,
        validSrcX, dibSrcY,
        0, m_frameHeight,
        m_framePixels.data(),
        &bmi,
        DIB_RGB_COLORS);
    return true;
}

void CevaS57Adapter::GetInstallProgress(uint32_t& outInstalled, uint32_t& outTotal, bool& outDone) const
{
    outInstalled = m_installDoneCount.load();
    outTotal = m_installTotalCount.load();
    outDone = m_installFinished.load();
}

bool CevaS57Adapter::GetDevicePoint(double longitude, double latitude, int& outX, int& outY) const
{
    if (!m_initialized.load()) return false;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_desired.width == 0 || m_desired.height == 0) return false;

    const double radPerPx = (static_cast<double>(m_desired.scale) * kMetersPerInch / kDpi) /
                            (kWgs84RadiusMeters * std::cos(m_desired.centerLat * kDeg2Rad));
    if (!(radPerPx > 0.0) || !std::isfinite(radPerPx)) return false;

    const double dx = (longitude - m_desired.centerLon) * kDeg2Rad / radPerPx;
    const double dy = -(MercatorY(latitude) - MercatorY(m_desired.centerLat)) / radPerPx;
    const double a = m_desired.rotationDeg * kDeg2Rad;
    const double c = std::cos(a), s = std::sin(a);
    const double rx = c * dx - s * dy;
    const double ry = s * dx + c * dy;

    outX = static_cast<int>(std::lround(static_cast<double>(m_desired.width) * 0.5 + rx));
    outY = static_cast<int>(std::lround(static_cast<double>(m_desired.height) * 0.5 + ry));
    return true;
}

bool CevaS57Adapter::GetWorldPoint(int x, int y, double& outLongitude, double& outLatitude) const
{
    if (!m_initialized.load()) return false;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_desired.width == 0 || m_desired.height == 0) return false;

    const double radPerPx = (static_cast<double>(m_desired.scale) * kMetersPerInch / kDpi) /
                            (kWgs84RadiusMeters * std::cos(m_desired.centerLat * kDeg2Rad));
    if (!(radPerPx > 0.0) || !std::isfinite(radPerPx)) return false;

    const double rx = static_cast<double>(x) - static_cast<double>(m_desired.width) * 0.5;
    const double ry = static_cast<double>(y) - static_cast<double>(m_desired.height) * 0.5;
    const double a = m_desired.rotationDeg * kDeg2Rad;
    const double c = std::cos(a), s = std::sin(a);
    const double dx = c * rx + s * ry;
    const double dy = -s * rx + c * ry;

    outLongitude = m_desired.centerLon + dx * radPerPx * kRad2Deg;
    outLatitude = InverseMercatorLatDeg(MercatorY(m_desired.centerLat) - dy * radPerPx);
    return true;
}
