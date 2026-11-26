#include "pch.h"
#include "../../NEXORA/NEXORA/NEXORA.S100Core/S100GlobeScale.h"
#include <commctrl.h>
#pragma comment(lib, "comctl32.lib")
#include <set>
#include "framework.h"
#include "S100Viewer.h"
#include "MainFrm.h"
#include "S100ViewerDoc.h"
#include "S100ViewerView.h"
#include "CMainSetting.h"
#include "ViewerSettingsLayout.h"

#include <array>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <limits>
#include <string>
#include <sstream>
static bool AsyncFrameEnabled();
#include <psapi.h>
#include <wincrypt.h>

#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "advapi32.lib")

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

namespace {
static std::string ComputeFileSha256(const std::wstring& path) {
    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return "FILE_OPEN_ERROR";
    HCRYPTPROV hProv = 0;
    HCRYPTHASH hHash = 0;
    std::string result = "HASH_ERROR";
    if (CryptAcquireContextW(&hProv, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) {
        if (CryptCreateHash(hProv, CALG_SHA_256, 0, 0, &hHash)) {
            std::vector<BYTE> buffer(65536);
            DWORD bytesRead = 0;
            bool ok = true;
            while (ReadFile(hFile, buffer.data(), static_cast<DWORD>(buffer.size()), &bytesRead, nullptr) && bytesRead > 0) {
                if (!CryptHashData(hHash, buffer.data(), bytesRead, 0)) { ok = false; break; }
            }
            if (ok) {
                BYTE hash[32] = {0};
                DWORD hashLen = sizeof(hash);
                if (CryptGetHashParam(hHash, HP_HASHVAL, hash, &hashLen, 0)) {
                    std::ostringstream oss;
                    for (DWORD i = 0; i < hashLen; ++i) {
                        oss << std::hex << std::setw(2) << std::setfill('0') << std::uppercase << static_cast<int>(hash[i]);
                    }
                    result = oss.str();
                }
            }
            CryptDestroyHash(hHash);
        }
        CryptReleaseContext(hProv, 0);
    }
    CloseHandle(hFile);
    return result;
}
namespace fs = std::filesystem;
constexpr UINT_PTR kSceneReloadTimer = 1;
constexpr UINT kSceneReloadDelayMilliseconds = 500;
constexpr UINT kReleasedDragReloadDelayMilliseconds = 75;
constexpr UINT_PTR kScenePollTimer = 2;
constexpr UINT kScenePollIntervalMilliseconds = 50;
constexpr UINT_PTR kDragRefreshTimer = 3;
constexpr UINT kDragRefreshDelayMilliseconds = 85;
constexpr UINT_PTR kExpandFrameTimer = 4;
constexpr UINT kExpandFrameDelayMilliseconds = 120;
constexpr UINT_PTR kExposedFrameTimer = 5;
constexpr UINT_PTR kProgressRenderTimer = 6;
constexpr UINT_PTR kRoutePollTimer = 7;
constexpr UINT_PTR kDragBenchmarkTimer = 8;
constexpr UINT_PTR kZoomAnimTimer = 13;
constexpr UINT kZoomAnimIntervalMilliseconds = 16;
constexpr UINT kRoutePollIntervalMilliseconds = 75;
constexpr uint32_t kRouteLineOverlay = 0x50000000u;
constexpr uint32_t kRoutePointOverlay = 0x50001000u;
constexpr uint32_t kRouteIssueOverlay = 0x50010000u;
constexpr double kRouteXtdMeters = 20.0;
constexpr double kRouteDraughtMeters = 4.0;
constexpr double kRouteStaticUkcMeters = 1.0;
constexpr double kRouteMinimumDepthMeters = 5.0;
constexpr UINT kProgressRenderIntervalMilliseconds = 250;
constexpr UINT kExposedFrameMinimumIntervalMilliseconds = 50;

ULONGLONG ProcessCpuTime100ns()
{
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) return 0;
    ULARGE_INTEGER kernelTime{}, userTime{};
    kernelTime.LowPart = kernel.dwLowDateTime;
    kernelTime.HighPart = kernel.dwHighDateTime;
    userTime.LowPart = user.dwLowDateTime;
    userTime.HighPart = user.dwHighDateTime;
    return kernelTime.QuadPart + userTime.QuadPart;
}
bool ViewerTraceEnabled()
{
    static const bool enabled = [] {
        wchar_t value[2]{};
        const DWORD length = GetEnvironmentVariableW(L"NEXORA_VIEWER_TRACE", value, 2);
        if (length != 0) return length == 1 && value[0] == L'1';
#ifdef _DEBUG
        return true;
#else
        return false;
#endif
    }();
    return enabled;
}

void TraceViewer(const CString& message)
{
    if (!ViewerTraceEnabled()) return;
    CString line(L"[NEXORA viewer] ");
    line += message;
    line += L"\n";
    OutputDebugStringW(line);
}

std::string Trim(std::string value)
{
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
}

std::string Utf8(const fs::path& path) { return path.u8string(); }

CString Wide(const std::string& text)
{
    if (text.empty()) return {};
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (!count) return L"(UTF-8 conversion failed)";
    CString result;
    auto* buffer = result.GetBuffer(count);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), buffer, count);
    result.ReleaseBuffer(count);
    return result;
}

CString Diagnostic(NxContext context, NxResult result)
{
    CString text = Wide(nxGetResultMessage(result));
    uint32_t required = 0;
    if (context && nxGetLastError(context, nullptr, 0, &required) == NX_ERROR_BUFFER_TOO_SMALL && required > 1) {
        std::vector<char> detail(required);
        if (nxGetLastError(context, detail.data(), required, &required) == NX_OK) {
            text += L": ";
            text += Wide(detail.data());
        }
    }
    return text;
}

bool ParseHex16(const std::string& text, std::array<unsigned char, 16>& value)
{
    if (text.size() != 32) return false;
    const auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };
    for (size_t i = 0; i != value.size(); ++i) {
        const int high = hex(text[i * 2]), low = hex(text[i * 2 + 1]);
        if (high < 0 || low < 0) return false;
        value[i] = static_cast<unsigned char>((high << 4) | low);
    }
    return true;
}

bool IsChartLoadingView(const NxGeoBounds& view)
{
    // Loading is driven by the configured exchange set, not a country box.
    // Preserve the existing wide-overview guard to avoid opening a world scene.
    const auto width=view.east_longitude_degrees-view.west_longitude_degrees;
    return std::isfinite(width) && std::isfinite(view.south_latitude_degrees) &&
        std::isfinite(view.north_latitude_degrees) &&
        view.west_longitude_degrees>=-180 && view.east_longitude_degrees<=180 &&
        view.south_latitude_degrees>=-90 && view.north_latitude_degrees<=90 &&
        view.south_latitude_degrees<view.north_latitude_degrees && width>0 && width<=35;
}
bool ParseScaleDenominator(const CString& text, double& value)
{
    CString digits;
    for (int index = 0; index < text.GetLength(); ++index) {
        if (iswdigit(text[index])) digits.AppendChar(text[index]);
    }
    if (digits.IsEmpty()) return false;
    wchar_t* end = nullptr;
    const double parsed = wcstod(digits, &end);
    if (!end || *end != L'\0' || !std::isfinite(parsed) || parsed < 1.0 || parsed > 1000000000.0) return false;
    value = parsed;
    return true;
}

bool ParseSavedNumber(const std::string& text, double& value)
{
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    return parsed.ec == std::errc() && parsed.ptr == text.data() + text.size() && std::isfinite(value);
}

bool ReadSceneStatistic(const std::string& json, const char* group, const char* field, uint64_t& value)
{
    const std::string groupMarker = std::string("\"") + group + "\":{";
    const auto groupBegin = json.find(groupMarker);
    if (groupBegin == std::string::npos) return false;
    const auto groupEnd = json.find('}', groupBegin + groupMarker.size());
    if (groupEnd == std::string::npos) return false;
    const std::string fieldMarker = std::string("\"") + field + "\":";
    const auto fieldBegin = json.find(fieldMarker, groupBegin + groupMarker.size());
    if (fieldBegin == std::string::npos || fieldBegin >= groupEnd) return false;
    const char* first = json.data() + fieldBegin + fieldMarker.size();
    const auto parsed = std::from_chars(first, json.data() + groupEnd, value);
    return parsed.ec == std::errc();
}

bool ReadSceneNumber(const std::string& json, const char* field, uint64_t& value)
{
    const std::string marker = std::string("\"") + field + "\":";
    const auto position = json.find(marker);
    if (position == std::string::npos) return false;
    const char* first = json.data() + position + marker.size();
    const auto parsed = std::from_chars(first, json.data() + json.size(), value);
    return parsed.ec == std::errc();
}
}

IMPLEMENT_DYNCREATE(CS100ViewerView, CView)

BEGIN_MESSAGE_MAP(CS100ViewerView, CView)
    ON_WM_DESTROY()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
    ON_WM_MOUSEWHEEL()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONUP()
    ON_WM_RBUTTONUP()
    ON_WM_MOUSEMOVE()
    ON_WM_CAPTURECHANGED()
    ON_WM_CANCELMODE()
    ON_WM_KEYDOWN()
    ON_WM_TIMER()
    ON_COMMAND(ID_BUTTON_FUNC_S111, &CS100ViewerView::OnS111Toggle)
    ON_COMMAND(ID_BUTTON_FUNC_S111_PREVIOUS, &CS100ViewerView::OnS111Previous)
    ON_COMMAND(ID_BUTTON_FUNC_S111_NEXT, &CS100ViewerView::OnS111Next)
    ON_COMMAND(ID_BUTTON_FUNC_S111_MOVE, &CS100ViewerView::OnS111Move)
    ON_MESSAGE(WM_S111_READY, &CS100ViewerView::OnS111Ready)
    ON_COMMAND(ID_BUTTON_FUNC_S104, &CS100ViewerView::OnS104Window)
    ON_MESSAGE(WM_S104_READY, &CS100ViewerView::OnS104Ready)
    ON_MESSAGE(WM_S104_ACTION, &CS100ViewerView::OnS104Action)
    ON_MESSAGE(WM_S101_FRAME_READY, &CS100ViewerView::OnAsyncFrameReady)
    ON_MESSAGE(WM_S101_GPU_PRESENTED, &CS100ViewerView::OnAsyncGpuPresented)
    ON_MESSAGE(WM_S102_READY, &CS100ViewerView::OnS102Ready)
    ON_COMMAND(ID_BUTTON_FUNC_S102, &CS100ViewerView::OnToggleS102)
    ON_COMMAND(ID_BUTTON_FUNC_S102_ALASKA, &CS100ViewerView::OnS102Alaska)
    ON_UPDATE_COMMAND_UI(ID_BUTTON_FUNC_S102, &CS100ViewerView::OnUpdateS102)
    ON_UPDATE_COMMAND_UI(ID_BUTTON_FUNC_S102_ALASKA, &CS100ViewerView::OnUpdateS102)
    ON_COMMAND(ID_MAP_KOREA, &CS100ViewerView::OnShowKorea)
    ON_COMMAND(ID_MAP_LOAD_SCENE, &CS100ViewerView::OnLoadScene)
    ON_COMMAND(ID_MAP_FIT, &CS100ViewerView::OnFitMap)
    ON_COMMAND(ID_BUTTON_FUNC_DISPLAY_MODE, &CS100ViewerView::OnDisplayMode)
    ON_COMMAND(ID_BUTTON_FUNC_DISPLAY_COLOR, &CS100ViewerView::OnDisplayColor)
    ON_COMMAND(ID_BUTTON_FUNC_MAIN_SETTING, &CS100ViewerView::OnMainSetting)
    ON_UPDATE_COMMAND_UI(ID_BUTTON_FUNC_MAIN_SETTING, &CS100ViewerView::OnUpdateMainSetting)
    ON_COMMAND(ID_BUTTON_FUNC_ROUTE_CHECK, &CS100ViewerView::OnRouteCheck)
    ON_UPDATE_COMMAND_UI(ID_BUTTON_FUNC_ROUTE_CHECK, &CS100ViewerView::OnUpdateRouteCheck)
        ON_COMMAND(ID_BUTTON_FUNC_DUALFUEL, &CS100ViewerView::OnDualFuel)

    ON_COMMAND(ID_BUTTON_FUNC_ROTATE, &CS100ViewerView::OnDisplayRotate)
    ON_UPDATE_COMMAND_UI(ID_BUTTON_FUNC_ROTATE, &CS100ViewerView::OnUpdateDisplayRotate)
    ON_COMMAND(ID_BUTTON_FUNC_GLOBE_OVERVIEW, &CS100ViewerView::OnGlobeOverview)
    ON_UPDATE_COMMAND_UI(ID_BUTTON_FUNC_GLOBE_OVERVIEW, &CS100ViewerView::OnUpdateGlobeOverview)
    ON_COMMAND(ID_BUTTON_FUNC_OPEN_CHART_HERE, &CS100ViewerView::OnOpenChartHere)
    ON_UPDATE_COMMAND_UI(ID_BUTTON_FUNC_OPEN_CHART_HERE, &CS100ViewerView::OnUpdateOpenChartHere)
    ON_COMMAND(ID_BUTTON_FUNC_CLOSE_GLOBE, &CS100ViewerView::OnCloseGlobe)
    ON_UPDATE_COMMAND_UI(ID_BUTTON_FUNC_CLOSE_GLOBE, &CS100ViewerView::OnUpdateCloseGlobe)
    ON_MESSAGE(WM_USER + 777, &CS100ViewerView::OnStrCameraChanged)
    ON_COMMAND(ID_COMBO_INFO_SCALE, &CS100ViewerView::OnScaleSelection)
END_MESSAGE_MAP()

CS100ViewerView::CS100ViewerView() noexcept = default;

CS100ViewerView::~CS100ViewerView()
{
    if(m_wlaJob)nxCancelWaterLevelPreparation(m_wlaJob->handle);m_wlaWorker.reset();m_wlaJob.reset();
    m_asyncRender.reset();
    m_s111Worker.reset();
    CloseS104();
    CloseS102();
    if (m_context) {
        CancelRouteValidation();
        nxCloseChart(m_context);
        nxDestroyContext(m_context);
    }
}

BOOL CS100ViewerView::PreCreateWindow(CREATESTRUCT& cs)
{
    return CView::PreCreateWindow(cs);
}

static CString CompactViewerActivity(const CString& text);
void CS100ViewerView::SetStatus(const CString& status)
{
    if(m_status!=status) {
        SYSTEMTIME time{};GetLocalTime(&time);CString line;
        line.Format(L"%02u:%02u:%02u  %s",time.wHour,time.wMinute,time.wSecond,status.GetString());
        m_activityLog.push_back(line);if(m_activityLog.size()>160)m_activityLog.pop_front();
        OutputDebugStringW((L"[NEXORA status] "+status+L"\n").GetString());
    }
    m_status=status;
    if(auto* frame=DYNAMIC_DOWNCAST(CMainFrame,GetParentFrame()))frame->SetStatusText(CompactViewerActivity(status));
    RefreshViewerChrome();
    UpdatePaneLayout();
}

bool CS100ViewerView::LoadViewerSettings()
{
    wchar_t module[MAX_PATH]{};
    if (!GetModuleFileNameW(nullptr, module, _countof(module))) return false;
    const fs::path settingsPath = fs::path(module).parent_path() / L"S100Viewer.settings";
    m_settingsPath = settingsPath;
    m_preparedCacheDirectory = settingsPath.parent_path() / L"NEXORA.PreparedCache";
    if (!fs::exists(settingsPath)) {
        const fs::path projectRoot = settingsPath.parent_path().parent_path().parent_path();
        const fs::path nexoraRoot = projectRoot.parent_path() / L"NEXORA";
        std::ofstream out(settingsPath, std::ios::binary);
        if (!out) return false;
        const auto data=nexoraRoot/L"NEXORA/data";
#ifdef _DEBUG
        const char* trust="development";
#else
        const char* trust="trusted";
#endif
        out << "[MAIN]\nworld_shp=" << Utf8(nexoraRoot/L"Reference/World/World_Countries_Generalized.shp") << '\n'
            << "prepared_cache_enabled=true\nprepared_cache_maximum_mebibytes=2048\nprepared_cache_directory=NEXORA.PreparedCache\n"
            << "\n[PROJ]\nprojection_data_root=" << Utf8(data/L"proj") << '\n'
            << "\n[S101]\npart15_trust_root=\nS101_feature_catalogue=" << Utf8(data/L"FC/101_Feature_Catalogue/S-101/CATALOGUES/101_Feature_Catalogue_2.0.0.xml") << '\n'
            << "S101_portrayal_catalogue=" << Utf8(data/L"PC/101_Portrayal_Catalogue/S-101/CATALOGUES/101_Portrayal_Catalogue_2.0.0/PortrayalCatalog/portrayal_catalogue.xml") << '\n'
            << "sources=korea,usa\n\n[S101.Source.korea]\nenabled=true\n"
            << "catalogue=" << Utf8(data/L"S101/S101_ROOT_KOREA/CATALOG.XML") << '\n'
            << "update_catalogue=" << Utf8(data/L"S101/S101_ROOT_KOREA_UPDATE/CATALOG.XML") << '\n'
            << "permit=" << Utf8(data/L"PERMIT.XML") << '\n'
            << "permit_signature=\ncredentials=" << Utf8(data/L"NEXORA.Part15.settings") << '\n'
            << "trust_policy=" << trust << "\n\n[S101.Source.usa]\nenabled=true\n"
            << "catalogue=" << Utf8(data/L"S101/S101_ROOT_US/CATALOG.XML") << '\n'
            << "update_catalogue=\npermit=\npermit_signature=\ncredentials=\ntrust_policy=unsigned_plaintext\n"
            << "\n[S102]\nsources=noaa\nS102_portrayal_catalogue=" << Utf8(data/L"PC/102_Portrayal_Catalogue/S-102/CATALOGUES/102_Portrayal_Catalogue_3.0.0/PortrayalCatalog/portrayal_catalogue.xml") << '\n'
            << "\n[S102.Source.noaa]\nenabled=true\nformat=exchange_set\ncatalogue=" << Utf8(data/L"S102/NOAA/ed3.0.0/_CATALOG/CATALOG.XML") << "\ntrust_policy=unsigned_plaintext\n"
            << "\n[S104]\nsources=noaa\nS104_feature_catalogue=" << Utf8(data/L"FC/104_Feature_Catalogue/S-104/CATALOGUES/104_Feature Catalogue_2.0.0.xml") << '\n'
            << "\n[S104.Source.noaa]\nenabled=true\nformat=exchange_set\ncatalogue=" << Utf8(data/L"S104/NOAA/ed2.0.0/_CATALOG/CATALOG.XML") << "\ntrust_policy=unsigned_plaintext\n"
            << "\n[S111]\nsources=\nS111_feature_catalogue=" << Utf8(data/L"FC/111_Feature_Catalogue/S-111/CATALOGUES/111_Feature_Catalogue_2.0.0.xml") << '\n'
            << "\n[S124]\nsources=\n\n[Viewer]\nrender_backend=auto\n";
    }

    std::ifstream input(settingsPath, std::ios::binary);
    if (!input) return false;
    ViewerSettingsDocument document;
    if (!document.Read(input)) return false;
    const auto applyS104=[&](const std::string& key,const std::string& value) {
        if(key=="S104_data_root" || key=="S104_feature_catalogue")return m_sources.Set(key,value,settingsPath.parent_path());
        if(key=="S104_allow_unsigned_plaintext") {
            if(value!="true" && value!="false")return false;
            m_s104AllowUnsigned=value=="true";return true;
        }
        if(key=="S104_time_unix_seconds") {
            int64_t time=0;const auto parsed=std::from_chars(value.data(),value.data()+value.size(),time);
            if(parsed.ec!=std::errc{} || parsed.ptr!=value.data()+value.size() || time<0 || time>253402300799LL)return false;
            m_savedS104Time=time;return true;
        }
        return false;
    };
    bool hasLatitude = false, hasLongitude = false, hasScale = false;
    bool hasDepthMode = false, hasSafetyDepth = false, hasShallow = false;
    bool hasSafetyContour = false, hasDeep = false;
    for (const auto& group : document.values) {
      for (const auto& entry : group.second) {
        if(group.first=="S124" || group.first.compare(0,12,"S124.Source.")==0)continue;
        const auto& key = entry.first;
        const auto& value = entry.second;
        if((ViewerSourcePaths::IsGridProduct(group.first)&&key=="sources") || (ViewerSettingsDocument::IsSource(group.first)&&group.first.substr(0,4)!="S101")) {
            if(!m_sources.SetGridSection(group.first,key,value,settingsPath.parent_path()))return false;continue;
        }
        if (ViewerSettingsDocument::IsSource(group.first) || (group.first == "S101" && key == "sources")) {
            if (!m_sources.SetSection(group.first, key, value, settingsPath.parent_path())) return false;
            continue;
        }
        if(key=="S101_protected") {
            if(value=="true") m_s101Protected=true;
            else if(value=="false") m_s101Protected=false;
            else return false;
        }
        else if(key=="S104_data_root" || key=="S104_feature_catalogue" || key=="S104_allow_unsigned_plaintext" || key=="S104_time_unix_seconds") {
            if(!applyS104(key,value))return false;
        }
        else if(key=="S111_allow_unsigned_plaintext"||key=="S111_allow_legacy_1_0") {
            if(value!="true"&&value!="false")return false;
            const uint32_t bit=key=="S111_allow_unsigned_plaintext"?1u:2u;
            if(value=="true")m_s111Flags|=bit;else m_s111Flags&=~bit;
        }
        else if (m_sources.Set(key,value,settingsPath.parent_path())) {}
        else if (key == "dll_path") {
            const fs::path p = fs::u8path(value);
            m_s57DllPath = p.is_relative() ? (settingsPath.parent_path() / p) : p;
        }
        else if (key == "enc_data_root") {
            const fs::path p = fs::u8path(value);
            m_s57EncDataDir = p.is_relative() ? (settingsPath.parent_path() / p) : p;
        }
        else if (key == "program_data_root") {
            const fs::path p = fs::u8path(value);
            m_s57ProgramDataDir = p.is_relative() ? (settingsPath.parent_path() / p) : p;
        }
        else if (key == "render_backend") {
            if (value == "bgra" || value == "gpu" || value == "auto") {
                m_renderBackend = value;
            } else return false;
        }
        else if (key == "world_shp") m_worldShp = fs::u8path(value);
        else if (key == "prepared_cache_enabled") {
            if (value == "true" || value == "1") m_preparedCacheEnabled = true;
            else if (value == "false" || value == "0") m_preparedCacheEnabled = false;
            else return false;
        }
        else if (key == "prepared_cache_maximum_mebibytes") {
            uint32_t maximum = 0;
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), maximum);
            if (parsed.ec != std::errc() || parsed.ptr != value.data() + value.size() || maximum < 1 || maximum > 4096) return false;
            m_preparedCacheMaximumMebibytes = maximum;
        }
        else if (key == "prepared_cache_directory") {
            if (value.empty()) return false;
            const auto directory = fs::u8path(value);
            m_preparedCacheDirectory = directory.is_absolute() ? directory : settingsPath.parent_path() / directory;
        }
        else if (key == "view_center_latitude") hasLatitude = ParseSavedNumber(value, m_savedLatitude);
        else if (key == "view_center_longitude") hasLongitude = ParseSavedNumber(value, m_savedLongitude);
        else if (key == "view_scale") hasScale = ParseSavedNumber(value, m_savedScale);
        else if (key == "depth_four_shades") {
            hasDepthMode = value == "true" || value == "false" || value == "0" || value == "1";
            if (hasDepthMode) m_savedDepthSettings.four_shades = (value == "true" || value == "1") ? 1u : 0u;
        }
        else if (key == "depth_safety_depth_meters")
            hasSafetyDepth = ParseSavedNumber(value, m_savedDepthSettings.safety_depth_meters);
        else if (key == "depth_shallow_contour_meters")
            hasShallow = ParseSavedNumber(value, m_savedDepthSettings.shallow_contour_meters);
        else if (key == "depth_safety_contour_meters")
            hasSafetyContour = ParseSavedNumber(value, m_savedDepthSettings.safety_contour_meters);
        else if (key == "depth_deep_contour_meters")
            hasDeep = ParseSavedNumber(value, m_savedDepthSettings.deep_contour_meters);
        else return false;
    }
    }
    m_hasSavedView = hasLatitude && hasLongitude && hasScale &&
        m_savedLatitude >= -90.0 && m_savedLatitude <= 90.0 &&
        m_savedLongitude >= -180.0 && m_savedLongitude <= 180.0 &&
        m_savedScale >= 1.0 && m_savedScale <= 1000000000.0;
    const auto validDepth = [](double meters) {
        return std::isfinite(meters) && meters >= 0.0 && meters <= 12000.0;
    };
    m_hasSavedDepthSettings = hasDepthMode && hasSafetyDepth && hasShallow &&
        hasSafetyContour && hasDeep &&
        validDepth(m_savedDepthSettings.safety_depth_meters) &&
        validDepth(m_savedDepthSettings.shallow_contour_meters) &&
        validDepth(m_savedDepthSettings.safety_contour_meters) &&
        validDepth(m_savedDepthSettings.deep_contour_meters) &&
        (!m_savedDepthSettings.four_shades ||
            (m_savedDepthSettings.shallow_contour_meters <= m_savedDepthSettings.safety_contour_meters &&
             m_savedDepthSettings.safety_contour_meters <= m_savedDepthSettings.deep_contour_meters));
    m_sources.ResolveLegacyDefaults();
    if(!m_sources.FinalizeSources())return false;
    if(!m_sources.FinalizeGridSources(m_s104AllowUnsigned,m_s111Flags))return false;
    if(!m_worldShp.empty() && !m_worldShp.is_absolute()) m_worldShp=settingsPath.parent_path()/m_worldShp;
    char envBackend[16]{};
    if (GetEnvironmentVariableA("NEXORA_RENDER_BACKEND", envBackend, sizeof(envBackend))) {
        std::string eb = envBackend;
        for (auto& c : eb) c = (char)tolower(c);
        if (eb == "gpu" || eb == "bgra" || eb == "auto") m_renderBackend = eb;
    }
    if (wcsstr(GetCommandLineW(), L"--gpu-presentation") || wcsstr(GetCommandLineW(), L"--render-backend=gpu")) {
        m_renderBackend = "gpu";
    }
    return !m_worldShp.empty() && fs::exists(m_worldShp);
}

bool CS100ViewerView::SaveViewerView()
{
    if (wcsstr(GetCommandLineW(), L"--s111-viewer-smoke")) return true;
    if ((wcsstr(GetCommandLineW(), L"--s104-viewer-smoke") && !m_s104SmokeSave) || (wcsstr(GetCommandLineW(), L"--globe-viewmode-smoke") && !m_globeSmokeAllowSave) || wcsstr(GetCommandLineW(), L"--s102-viewer-smoke") || wcsstr(GetCommandLineW(), L"--alaska-viewer-smoke") || wcsstr(GetCommandLineW(), L"--polar-drag-smoke") || wcsstr(GetCommandLineW(), L"--polar-auto-smoke") || wcsstr(GetCommandLineW(), L"--polar-s102-smoke") || wcsstr(GetCommandLineW(), L"--polar-s104-smoke") || wcsstr(GetCommandLineW(), L"--polar-s111-smoke")) return true;
    if (!m_context || m_settingsPath.empty()) return false;
    NxDepthPortrayalSettings depth{ sizeof(NxDepthPortrayalSettings) };
    if (nxGetDepthPortrayalSettings(m_context, &depth) != NX_OK) return false;
    double saveLat = 0.0, saveLon = 0.0, saveScale = 0.0;
    bool saveView = false;
    if (m_globeOverviewMode && m_preGlobeCamera.valid) {
        saveLat = m_preGlobeCamera.center_latitude_degrees;
        saveLon = m_preGlobeCamera.center_longitude_degrees;
        saveScale = m_preGlobeCamera.display_scale;
        saveView = std::isfinite(saveLat) && std::isfinite(saveLon) && std::isfinite(saveScale) && saveScale > 0.0;
    } else {
        NxPlanarCameraInfo camera{sizeof(camera)};
        double scale = 0.0;
        saveView = nxGetPlanarCamera(m_context, &camera) == NX_OK &&
            nxGetDisplayScale(m_context, &scale) == NX_OK &&
            std::isfinite(camera.center_latitude_degrees) &&
            std::isfinite(camera.center_longitude_degrees) && std::isfinite(scale);
        if (saveView) {
            saveLat = camera.center_latitude_degrees;
            saveLon = camera.center_longitude_degrees;
            saveScale = scale;
        }
    }

    std::ifstream input(m_settingsPath, std::ios::binary);
    if (!input) return false;
    ViewerSettingsDocument document;
    if (!document.Read(input)) return false;
    input.close();
    auto& viewer = document.values["Viewer"];
    // Runtime command-line/environment overrides must not replace the saved preference.
    if (!viewer.count("render_backend")) viewer["render_backend"] = "auto";
    const auto number = [](double value) {
        std::ostringstream text;
        text << std::setprecision(17) << value;
        return text.str();
    };
    if (saveView) {
        viewer["view_center_latitude"] = number(saveLat);
        viewer["view_center_longitude"] = number(saveLon);
        viewer["view_scale"] = number(saveScale);
    }
    viewer["depth_four_shades"] = depth.four_shades ? "true" : "false";
    viewer["depth_safety_depth_meters"] = number(depth.safety_depth_meters);
    viewer["depth_shallow_contour_meters"] = number(depth.shallow_contour_meters);
    viewer["depth_safety_contour_meters"] = number(depth.safety_contour_meters);
    viewer["depth_deep_contour_meters"] = number(depth.deep_contour_meters);
    const auto s104Time = m_s104Time ? m_s104Time : m_savedS104Time;
    if (s104Time) document.values["S104"]["S104_time_unix_seconds"] = std::to_string(s104Time);
    const fs::path temporary = m_settingsPath.wstring() + L".tmp";
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output) return false;
    document.Write(output);
    output.close();
    if (!output || !MoveFileExW(temporary.c_str(), m_settingsPath.c_str(),
        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        return false;
    }
    return true;
}

void CS100ViewerView::InitializeViewerView(uint32_t width, uint32_t height)
{
    if (!m_initialViewPending || !m_context) return;
    m_initialViewPending = false;
    // The SDK needs a first render to establish its viewport dimensions.
    std::vector<unsigned char> scratch(static_cast<size_t>(width) * height * 4);
    if (nxRenderChart(m_context, width, height, width * 4, scratch.data(), scratch.size()) != NX_OK) return;
    double initialScale = 0.0;
    (void)nxGetDisplayScale(m_context, &initialScale);
    if (m_hasSavedView) {
        // Restoring a center via artificial longitude/latitude bounds fails
        // near the date line or a pole. Use the saved camera directly.
        if (std::abs(m_savedLatitude) > 85.0) {
            const uint32_t polar = m_savedLatitude > 0.0 ? NX_PROJECTION_POLAR_NORTH : NX_PROJECTION_POLAR_SOUTH;
            if (nxSetPlanarProjection(m_context, polar) != NX_OK) return;
        }
        if (nxSetViewCenter(m_context, m_savedLongitude, m_savedLatitude) != NX_OK ||
            nxSetDisplayScale(m_context, m_savedScale) != NX_OK) return;
        (void)EvaluateAutoPlanarProjection(true);
    } else {
        const NxGeoBounds korea{sizeof(korea), 0, 120.0, 31.0, 134.0, 40.0};
        if (nxSetViewBounds(m_context, &korea) != NX_OK) return;
    }
    ScheduleSceneReload(false, true);
}

bool CS100ViewerView::OpenWorldMap()
{
    NxContextOptions options{};
    options.struct_size = sizeof(options);
    options.abi_version = NX_ABI_VERSION;
    NxResult result = nxCreateContext(&options, &m_context);
    if (result != NX_OK) { SetStatus(Wide(nxGetResultMessage(result))); return false; }
    result = nxOpenBackgroundMap(m_context);
    if(result==NX_OK)result=RegisterS101Sources();
    if (result == NX_OK && m_hasSavedDepthSettings)
        result = nxSetDepthPortrayalSettings(m_context, &m_savedDepthSettings);
    if (result == NX_OK) result = nxSetDisplayMode(m_context, m_displayMode);
    const std::string world = Utf8(m_worldShp);
    if (result == NX_OK) result = nxSetWorldBackground(m_context, world.c_str());
    if (result == NX_OK) {
        const uint32_t initialPolicy = wcsstr(GetCommandLineW(), L"--globe-continuity-only")
            ? NX_VIEW_MODE_AUTO_GLOBE : NX_VIEW_MODE_EXPLICIT_PLANAR;
        result = nxSetViewModePolicy(m_context, initialPolicy);
    }
    if (result == NX_OK && m_preparedCacheEnabled) {
        const std::string directory = Utf8(m_preparedCacheDirectory);
        NxPreparedCacheOptions cache{};
        cache.struct_size = sizeof(cache);
        cache.enabled = 1;
        cache.maximum_mebibytes = m_preparedCacheMaximumMebibytes;
        cache.directory_path = directory.c_str();
        result = nxSetPreparedCacheOptions(m_context, &cache);
    }
    if (result != NX_OK) { SetStatus(Wide(nxGetResultMessage(result))); return false; }
    SetStatus(m_preparedCacheEnabled ? L"World ready - cache enabled / K: Korea / R: reload / F6: S-104" :
        L"World ready - cache disabled / K: Korea / R: reload / F6: S-104");
    return true;
}


HWND CS100ViewerView::EnsureGpuChildWindow() {
    if (!m_mapGpuHwnd && m_hWnd) {
        CRect client; GetClientRect(&client);
        m_mapGpuHwnd = ::CreateWindowExW(
            0, L"STATIC", L"",
            WS_CHILD | WS_CLIPSIBLINGS | WS_DISABLED,
            0, 0, (std::max)(1, client.Width()), (std::max)(1, client.Height()),
            m_hWnd, nullptr, AfxGetInstanceHandle(), nullptr
        );
    }
    return m_mapGpuHwnd;
}

bool CS100ViewerView::GpuPresentationRequested() const noexcept {
    if (m_renderBackend == "bgra" || m_gpuPresentFailed) return false;
    double rotation = 0.0;
    if (m_context && nxGetRotationDegrees(m_context, &rotation) == NX_OK && std::abs(rotation) > 1e-6) return false;
    uint32_t globe = 0;
    if (m_context && nxIsGlobeActive(m_context, &globe) == NX_OK && globe != 0) return false;
    if (m_s111Enabled || m_s102Enabled || m_s104Adjust || m_s104Map || m_depthPanelVisible || !m_routeStatus.IsEmpty()) return false;
    return true;
}

void CS100ViewerView::OnInitialUpdate()
{
    CView::OnInitialUpdate();
    if(wcsstr(GetCommandLineW(),L"--viewer-chrome-smoke"))SetTimer(19,150,nullptr);
    if(wcsstr(GetCommandLineW(),L"--wipe-interaction-smoke"))SetTimer(29,500,nullptr);
    if(wcsstr(GetCommandLineW(),L"--navigation-integration-smoke"))SetTimer(18,150,nullptr);
    if (!LoadViewerSettings()) {
        SetStatus(m_sources.gridError.empty()?CString(L"설정 파일 또는 World.shp 경로를 확인하세요."):CString(CA2W(m_sources.gridError.c_str(),CP_UTF8)));
        return;
    }
    if (OpenWorldMap()) m_initialViewPending = true;
    if(wcsstr(GetCommandLineW(),L"--multi-layer-profile")){GetParentFrame()->ShowWindow(SW_SHOWNORMAL);GetParentFrame()->SetWindowPos(nullptr,30,30,1700,1050,SWP_NOZORDER|SWP_NOACTIVATE);SetTimer(20,150,nullptr);}
    if(wcsstr(GetCommandLineW(),L"--s111-viewer-smoke")){GetParentFrame()->ShowWindow(SW_SHOWNORMAL);GetParentFrame()->SetWindowPos(nullptr,50,50,1100,800,SWP_NOZORDER|SWP_NOACTIVATE);SetTimer(14,150,nullptr);}
    if (wcsstr(GetCommandLineW(), L"--s104-viewer-smoke")) {
        GetParentFrame()->ShowWindow(SW_SHOWNORMAL);
        GetParentFrame()->SetWindowPos(nullptr,50,50,1200,850,SWP_NOZORDER|SWP_NOACTIVATE);
        SetTimer(11,150,nullptr);
    }
    if (wcsstr(GetCommandLineW(), L"--s102-viewer-smoke")) {
        GetParentFrame()->ShowWindow(SW_SHOWNORMAL);
        GetParentFrame()->SetWindowPos(nullptr,50,50,1100,800,SWP_NOZORDER|SWP_NOACTIVATE);
        SetTimer(9,150,nullptr);
    }
        if (wcsstr(GetCommandLineW(), L"--gpu-presentation-smoke") ||
            wcsstr(GetCommandLineW(), L"--release-zoom-smoke")) {
        GetParentFrame()->ShowWindow(SW_SHOWNORMAL);
        GetParentFrame()->SetWindowPos(nullptr,50,50,1100,800,SWP_NOZORDER|SWP_NOACTIVATE);
        SetTimer(12,150,nullptr);
    }
    if (wcsstr(GetCommandLineW(), L"--alaska-viewer-smoke")) {
        GetParentFrame()->ShowWindow(SW_SHOWNORMAL);
        GetParentFrame()->SetWindowPos(nullptr,50,50,1100,800,SWP_NOZORDER|SWP_NOACTIVATE);
        SetTimer(10,150,nullptr);
    }
    if (wcsstr(GetCommandLineW(), L"--projection-auto")) {
        m_projectionPolicy = ViewerProjectionPolicy::Auto;
    }
    if (wcsstr(GetCommandLineW(), L"--polar-drag-smoke")) {
        GetParentFrame()->ShowWindow(SW_SHOWNORMAL);
        GetParentFrame()->SetWindowPos(nullptr,50,50,1100,800,SWP_NOZORDER|SWP_NOACTIVATE);
        SetTimer(30,150,nullptr);
    }
    if (wcsstr(GetCommandLineW(), L"--polar-auto-smoke")) {
        m_projectionPolicy = ViewerProjectionPolicy::Auto;
        GetParentFrame()->ShowWindow(SW_SHOWNORMAL);
        GetParentFrame()->SetWindowPos(nullptr,50,50,1100,800,SWP_NOZORDER|SWP_NOACTIVATE);
        SetTimer(31,150,nullptr);
    }
    if (wcsstr(GetCommandLineW(), L"--polar-s102-smoke")) {
        GetParentFrame()->ShowWindow(SW_SHOWNORMAL);
        GetParentFrame()->SetWindowPos(nullptr,50,50,1100,800,SWP_NOZORDER|SWP_NOACTIVATE);
        SetTimer(32,150,nullptr);
    }
    if (wcsstr(GetCommandLineW(), L"--polar-s104-smoke")) {
        GetParentFrame()->ShowWindow(SW_SHOWNORMAL);
        GetParentFrame()->SetWindowPos(nullptr,50,50,1100,800,SWP_NOZORDER|SWP_NOACTIVATE);
        SetTimer(33,150,nullptr);
    }
    if (wcsstr(GetCommandLineW(), L"--polar-s111-smoke")) {
        GetParentFrame()->ShowWindow(SW_SHOWNORMAL);
        GetParentFrame()->SetWindowPos(nullptr,50,50,1100,800,SWP_NOZORDER|SWP_NOACTIVATE);
        SetTimer(34,150,nullptr);
    }
    if (wcsstr(GetCommandLineW(), L"--globe-viewmode-smoke")) {
        GetParentFrame()->ShowWindow(SW_SHOWNORMAL);
        GetParentFrame()->SetWindowPos(nullptr,50,50,1200,800,SWP_NOZORDER|SWP_NOACTIVATE);
        SetTimer(35,150,nullptr);
    }
    if (wcsstr(GetCommandLineW(), L"--drag-benchmark") != nullptr || wcsstr(GetCommandLineW(), L"--async-drag-smoke")) {
        m_renderBackend = "bgra";
        SetTimer(kDragBenchmarkTimer, 2000, nullptr);
    }
}

#include "RegisteredS101Viewer.inl"

uint32_t CS100ViewerView::S101SourceFlags() const
{
    if(m_sources.UsesRegistry() || !m_s101Protected) return 0; // Explicit plain dataset mode, never a failed-permit fallback.
#ifdef _DEBUG
    return NX_PROTECTED_OPEN_DEVELOPMENT_ALLOW_UNTRUSTED;
#else
    return NX_PROTECTED_OPEN_REQUIRE_TRUSTED_SIGNATURE;
#endif
}
NxResult NX_CALL CS100ViewerView::CredentialCallback(void* userData, uint32_t request,
    char* output, uint32_t outputCapacity, uint32_t* requiredBytes)
{
    if (!userData || !requiredBytes) return NX_ERROR_INVALID_ARGUMENT;
    auto* view = static_cast<CS100ViewerView*>(userData);
    return SourceCredentialCallback(&view->m_sources.s101Credentials,request,output,outputCapacity,requiredBytes);
}
NxResult NX_CALL CS100ViewerView::SourceCredentialCallback(void* userData,uint32_t request,char* output,uint32_t outputCapacity,uint32_t* requiredBytes) {
    if(!userData || !requiredBytes)return NX_ERROR_INVALID_ARGUMENT;
    std::ifstream input(*static_cast<fs::path*>(userData),std::ios::binary);
    if (!input) return NX_ERROR_IO;
    std::string identifier, keyText, hardwareText, line;
    while (std::getline(input, line)) {
        line = Trim(line);
        if (line.empty() || line[0] == '#') continue;
        const auto separator = line.find('=');
        if (separator == std::string::npos) return NX_ERROR_DATA;
        const auto name = Trim(line.substr(0, separator));
        auto value = Trim(line.substr(separator + 1));
        if (name == "M_ID") identifier = value;
        else if (name == "M_KEY") keyText = value;
        else if (name == "HW_ID") hardwareText = value;
        SecureZeroMemory(value.data(),value.size());SecureZeroMemory(line.data(),line.size());
    }
    std::array<unsigned char, 16> key{}, hardware{};
    const bool valid = identifier.size() == 6 && ParseHex16(keyText, key) && ParseHex16(hardwareText, hardware);
    SecureZeroMemory(keyText.data(),keyText.size());SecureZeroMemory(hardwareText.data(),hardwareText.size());
    if (!valid) { SecureZeroMemory(key.data(), key.size()); SecureZeroMemory(hardware.data(), hardware.size()); return NX_ERROR_AUTHORIZATION; }
    const void* source = request == NX_CREDENTIAL_MANUFACTURER_ID ? static_cast<const void*>(identifier.data()) : request == NX_CREDENTIAL_MANUFACTURER_KEY ? static_cast<const void*>(key.data()) : request == NX_CREDENTIAL_HARDWARE_ID ? static_cast<const void*>(hardware.data()) : nullptr;
    const uint32_t size = request == NX_CREDENTIAL_MANUFACTURER_ID ? 6u : source ? 16u : 0u;
    *requiredBytes = size;
    if (!source) { SecureZeroMemory(key.data(), key.size()); SecureZeroMemory(hardware.data(), hardware.size()); return NX_ERROR_INVALID_ARGUMENT; }
    if (!output || outputCapacity < size) { SecureZeroMemory(key.data(), key.size()); SecureZeroMemory(hardware.data(), hardware.size()); return NX_ERROR_BUFFER_TOO_SMALL; }
    std::memcpy(output, source, size);
    SecureZeroMemory(key.data(), key.size());
    SecureZeroMemory(hardware.data(), hardware.size());
    return NX_OK;
}

NxResult CS100ViewerView::BeginExchangeScenePreparation(bool progressive)
{
    UiScope uiPhase{*this,L"scene_begin"};
    if (!m_context) return NX_ERROR_NOT_READY;
    m_sceneCancelMs = 0;
    if (m_scenePreparation) {
        if (m_scenePollTimer) { KillTimer(m_scenePollTimer); m_scenePollTimer = 0; }
        if (m_progressRenderTimer) { KillTimer(m_progressRenderTimer); m_progressRenderTimer = 0; }
        const auto cancelStarted = GetTickCount64();
        if (m_sceneWorkerStartedAt && cancelStarted >= m_sceneWorkerStartedAt) {
            m_cancelledWorkerMs += cancelStarted - m_sceneWorkerStartedAt;
            ++m_cancelledJobs;
        }
        MeasureUi(L"scene_cancel",[&]{return nxCancelExchangeScenePreparation(m_context, m_scenePreparation);});
        m_sceneCancelMs = GetTickCount64() - cancelStarted;
        if (ViewerTraceEnabled()) {
            CString line;
            line.Format(L"scene_cancel id=%llu gesture=%llu elapsed=%llu ms",
                m_traceSceneId, m_traceSceneGestureId, m_sceneCancelMs);
            TraceViewer(line);
        }
        m_scenePreparation = nullptr;
    }
    const fs::path fc = m_sources.s101Feature;
    const fs::path pc = m_sources.s101Portrayal;
    const fs::path base = m_sources.S101Catalogue();
    const fs::path update = m_sources.S101UpdateCatalogue();
    const fs::path permit = m_sources.s101Permit;
    const std::string signaturePath=Utf8(m_sources.s101Signature);
    NxPlanarCameraInfo polarCam{ sizeof(polarCam) };
    const bool polarActive = IsPolarProjectionActive(&polarCam);
    NxGeoBounds view{}; view.struct_size = sizeof(view);
    NxResult result = NX_OK;
    if (!polarActive) {
        result = nxGetViewBounds(m_context, &view);
        if (result != NX_OK) return result;
    }

    const std::string fcPath = Utf8(fc), pcPath = Utf8(pc), basePath = Utf8(base), updatePath = Utf8(update), permitPath = Utf8(permit);
    NxExchangeSceneOptions options{};
    options.struct_size = sizeof(options);
    options.flags = S101SourceFlags();
    /* One scale band is selected internally; retain all visible Cells in that
       band up to the public scene limit to avoid arbitrary coverage holes. */
    const auto movedSincePass = [&] {
        if (polarActive) {
            return !m_preparingPolarActive ||
                polarCam.projection_type != m_preparingPolarCamera.projection_type ||
                std::abs(polarCam.projected_center_x - m_preparingPolarCamera.projected_center_x) > 1e-3 ||
                std::abs(polarCam.projected_center_y - m_preparingPolarCamera.projected_center_y) > 1e-3;
        }
        constexpr double tolerance = 1e-8;
        return std::abs(view.west_longitude_degrees - m_preparingSceneView.west_longitude_degrees) > tolerance ||
            std::abs(view.east_longitude_degrees - m_preparingSceneView.east_longitude_degrees) > tolerance ||
            std::abs(view.south_latitude_degrees - m_preparingSceneView.south_latitude_degrees) > tolerance ||
            std::abs(view.north_latitude_degrees - m_preparingSceneView.north_latitude_degrees) > tolerance;
    };
    if (m_expandScenePending && movedSincePass()) m_expandScenePending = false;
    if (!m_expandScenePending) m_sceneCellLimit = 32;
    options.maximum_cells = m_sceneCellLimit;
    m_expandScenePending = false;
    options.portrayal_mode = 1;
    options.palette = m_palette;
    options.feature_catalogue_path = fcPath.c_str();
    options.portrayal_catalogue_path = pcPath.c_str();
    options.base_catalogue_path = basePath.c_str();
    options.update_catalogue_path = fs::exists(update) ? updatePath.c_str() : nullptr;
    options.permit_path = permitPath.empty() ? nullptr : permitPath.c_str();
    options.permit_signature_path = signaturePath.empty() ? nullptr : signaturePath.c_str();
    options.credential_callback = &CredentialCallback;
    options.credential_user_data = this;
    ConfigureRegisteredRequest(options);
    options.bounds = view;
    NxGeoBounds selection = view;
    if (!polarActive) {
        const double longitudeMargin = (view.east_longitude_degrees - view.west_longitude_degrees) * 0.20;
        const double latitudeMargin = (view.north_latitude_degrees - view.south_latitude_degrees) * 0.20;
        selection.west_longitude_degrees = (std::max)(-180.0, view.west_longitude_degrees - longitudeMargin);
        selection.east_longitude_degrees = (std::min)(180.0, view.east_longitude_degrees + longitudeMargin);
        selection.south_latitude_degrees = (std::max)(-90.0, view.south_latitude_degrees - latitudeMargin);
        selection.north_latitude_degrees = (std::min)(90.0, view.north_latitude_degrees + latitudeMargin);
    }
    const auto beginStarted = GetTickCount64();
    const uint64_t sourceGestureId = m_sceneScheduledAt ? m_traceScheduledGestureId :
        (m_dragging ? m_traceGestureId : 0);
    m_sceneFlowStartedAt = m_sceneScheduledAt ? m_sceneScheduledAt : beginStarted;
    m_progressFirstPaintMs = 0;
    m_progressFirstPaintPending = false;
    m_lastProgressRenderAt = 0;
    if (m_progressRenderTimer) { KillTimer(m_progressRenderTimer); m_progressRenderTimer = 0; }
    m_sceneWaitMs = beginStarted - m_sceneFlowStartedAt;
    m_sceneScheduledAt = 0;
    m_traceScheduledGestureId = 0;
    m_sceneProgressive = progressive;
    m_preparationHadProgressiveCommit = false;
    result = progressive ? nxBeginProgressiveViewportScenePreparation(m_context, &options, &selection, &m_scenePreparation)
        : nxBeginViewportScenePreparation(m_context, &options, &selection, &m_scenePreparation);
    m_sceneBeginMs = GetTickCount64() - beginStarted;
    if (result == NX_OK) SetStatus(L"S-101 ENC loading");
    else if (result == NX_ERROR_NOT_FOUND)
        SetStatus(L"No S-101 ENC coverage in this view");
    ++m_traceSceneId;
    m_traceSceneGestureId = sourceGestureId;
    if (ViewerTraceEnabled()) {
        CString line;
        line.Format(L"scene_begin id=%llu gesture=%llu result=%u wait=%llu begin=%llu ms progressive=%u",
            m_traceSceneId, m_traceSceneGestureId, static_cast<unsigned>(result), m_sceneWaitMs,
            m_sceneBeginMs, progressive ? 1u : 0u);
        TraceViewer(line);
    }
    if (result != NX_OK) return result;
    m_preparationPalette = options.palette;
    m_sceneWorkerStartedAt = GetTickCount64();
    m_sceneProcessCpuStarted100ns = ProcessCpuTime100ns();
    m_preparingSceneView = view;
    m_preparingPolarActive = polarActive;
    m_preparingPolarCamera = polarCam;
    m_preparingSceneScale = 0.0;
    (void)nxGetDisplayScale(m_context, &m_preparingSceneScale);
    m_scenePollTimer = SetTimer(kScenePollTimer, kScenePollIntervalMilliseconds, nullptr);
    if (!m_scenePollTimer) {
        MeasureUi(L"scene_cancel",[&]{return nxCancelExchangeScenePreparation(m_context, m_scenePreparation);});
        m_scenePreparation = nullptr;
        return NX_ERROR_INTERNAL;
    }
    SetStatus(L"S-101 Cells loading...");
    return result;
}

bool CS100ViewerView::ReportLoadedScene(const NxSceneReport& report)
{
    m_sceneLoaded = true;
    m_loadedSceneView = m_preparingSceneView;
    m_loadedSceneScale = m_preparingSceneScale;
    m_loadedPolarActive = m_preparingPolarActive;
    m_loadedPolarCamera = m_preparingPolarCamera;
    m_hudCellCount=report.selected_cells;
    CString text;
    text.Format(L"S-101 loaded - Cells: %u, updates: %u, PC fallbacks: %u", report.selected_cells, report.applied_updates, report.portrayal_fallbacks);
    const wchar_t* modeNames[] = { L"Base", L"Standard", L"Other" };
    const wchar_t* colorNames[] = { L"Day", L"Dusk", L"Night" };
    CString displayState;
    displayState.Format(L", Mode: %s, Color: %s", modeNames[m_displayMode], colorNames[m_palette]);
    text += displayState;
    bool sceneReused = false;
    uint32_t required = 0;
    if (nxGetSceneInfo(m_context, nullptr, 0, &required) == NX_ERROR_BUFFER_TOO_SMALL && required > 1) {
        std::vector<char> scene(required);
        if (nxGetSceneInfo(m_context, scene.data(), required, &required) == NX_OK) {
            const std::string info(scene.data());
            uint64_t candidateCount = 0;
            uint64_t skippedCells = 0;
            (void)ReadSceneNumber(info, "skipped_cells", skippedCells);
            if (ReadSceneNumber(info, "candidate_count", candidateCount) &&
                candidateCount > m_sceneCellLimit && m_sceneCellLimit < 128) {
                m_sceneCellLimit = static_cast<uint32_t>((std::min)(candidateCount,
                    uint64_t{(std::min)(m_sceneCellLimit + 32u, 128u)}));
                m_expandScenePending = true;
                CString expansion;
                expansion.Format(L", extending to %u Cells", m_sceneCellLimit);
                text += expansion;
            } else if (candidateCount > m_sceneCellLimit) {
                text += L", coverage limited";
            }
            if (skippedCells) {
                CString warning;
                warning.Format(L", skipped Cells: %llu", static_cast<unsigned long long>(skippedCells));
                text += warning;
                const std::string marker = "\"skipped_reasons\":[";
                const auto begin = info.find(marker);
                if (begin != std::string::npos) {
                    const auto end = info.find(']', begin + marker.size());
                    const auto reasons = info.substr(begin + marker.size(),
                        end == std::string::npos ? 400 : (std::min)(end - begin - marker.size(), size_t{400}));
                    CString detail;
                    detail.Format(L"[NEXORA skipped] scene=%llu count=%llu reasons=%s\n",
                        m_traceSceneId, static_cast<unsigned long long>(skippedCells),
                        static_cast<LPCWSTR>(Wide(reasons)));
                    OutputDebugStringW(detail);
                }
            }
            CString coverage;
            coverage.Format(L"[NEXORA coverage] scene=%llu selected=%u candidates=%llu skipped=%llu limit=%u\n",
                m_traceSceneId, report.selected_cells, static_cast<unsigned long long>(candidateCount),
                static_cast<unsigned long long>(skippedCells), m_sceneCellLimit);
            OutputDebugStringW(coverage);
            sceneReused = info.find("\"scene_reused\":true") != std::string::npos;
            if (sceneReused)
                text += L", scene reused";
            uint64_t memoryHits = 0, diskHits = 0, portrayalMs = 0, loadMs = 0;
            const bool hasMemory = ReadSceneStatistic(info, "prepared_cache", "hits", memoryHits);
            const bool hasDisk = ReadSceneStatistic(info, "prepared_cache", "disk_hits", diskHits);
            const bool hasPortrayal = ReadSceneStatistic(info, "timing_ms", "portrayal_prepare", portrayalMs);
            const bool hasLoad = ReadSceneStatistic(info, "timing_ms", "total", loadMs);
            const char* phases[] = { "authorization", "catalogue", "selection", "input_read",
                  "source_hash", "cache_snapshot", "cache_lookup", "worker_cache_copy", "disk_save",
                "decrypt", "inflate", "base_parse", "update_merge", "drawing_model",
                "resource_open", "portrayal_lua", "portrayal_renderer", "worker_first_cell_wall", "worker_parse_wall", "worker_early_portrayal_wall", "worker_early_model_wait_wall", "worker_early_portrayal_disk_read", "worker_early_compiled_disk_read", "worker_early_compiled_import", "worker_early_compiled_restore_wall", "worker_early_publish_wall", "worker_assembly_wall", "worker_portrayal_wall", "worker_total", "worker_parse_threads", "worker_final_compiled_reuses", "logical_processors", "context_commit" };
            CString breakdown(L"[NEXORA scene]");
            for (const char* phase : phases) {
                uint64_t milliseconds = 0;
                if (ReadSceneStatistic(info, "timing_ms", phase, milliseconds)) {
                    CString item;
                    item.Format(L" %hs=%llu", phase, static_cast<unsigned long long>(milliseconds));
                    breakdown += item;
                }
            }
            breakdown += L" ms\n";
            OutputDebugStringW(breakdown);
            uint64_t modelMisses = 0, diskMisses = 0, evictions = 0;
            uint64_t luaHits = 0, compiledHits = 0, portrayalDiskHits = 0;
            uint64_t portrayalBytes = 0, portrayalEvictions = 0;
            ReadSceneStatistic(info, "prepared_cache", "misses", modelMisses);
            ReadSceneStatistic(info, "prepared_cache", "disk_misses", diskMisses);
            ReadSceneStatistic(info, "prepared_cache", "evictions", evictions);
            ReadSceneNumber(info, "portrayal_lua_cache_hits", luaHits);
            ReadSceneNumber(info, "portrayal_compiled_cache_hits", compiledHits);
            ReadSceneNumber(info, "portrayal_disk_cache_hits", portrayalDiskHits);
            ReadSceneStatistic(info, "portrayal_cache", "bytes", portrayalBytes);
            ReadSceneStatistic(info, "portrayal_cache", "evictions", portrayalEvictions);
            CString cacheTrace;
            cacheTrace.Format(L"[NEXORA cache] scene=%llu model_memory=%llu/%llu model_disk=%llu/%llu evictions=%llu portrayal_lua_hits=%llu compiled_hits=%llu portrayal_disk_hits=%llu portrayal_memory_mib=%.1f portrayal_evictions=%llu limit_mib=%u\n",
                m_traceSceneId, static_cast<unsigned long long>(memoryHits),
                static_cast<unsigned long long>(modelMisses), static_cast<unsigned long long>(diskHits),
                static_cast<unsigned long long>(diskMisses), static_cast<unsigned long long>(evictions),
                static_cast<unsigned long long>(luaHits), static_cast<unsigned long long>(compiledHits),
                static_cast<unsigned long long>(portrayalDiskHits),
                static_cast<double>(portrayalBytes) / (1024.0 * 1024.0),
                static_cast<unsigned long long>(portrayalEvictions), m_preparedCacheMaximumMebibytes);
            OutputDebugStringW(cacheTrace);
            CString statistics;
            if (hasMemory && hasDisk) {
                statistics.Format(L", cache memory/disk: %llu/%llu",
                    static_cast<unsigned long long>(memoryHits), static_cast<unsigned long long>(diskHits));
                text += statistics;
            }
            if (hasPortrayal && hasLoad) {
                statistics.Format(L", PC: %llu ms, load: %llu ms",
                    static_cast<unsigned long long>(portrayalMs), static_cast<unsigned long long>(loadMs));
                text += statistics;
            }
        }
    }
    CString latency;
    latency.Format(L" | wait/begin/worker/commit/cancel %llu/%llu/%llu/%llu/%llu ms",
        m_sceneWaitMs, m_sceneBeginMs, m_sceneWorkerMs, m_sceneCommitMs, m_sceneCancelMs);
    text += latency;
    SetStatus(text);
    m_sceneFirstPaintPending = true;
    return sceneReused;
}

void CS100ViewerView::PollExchangeScenePreparation()
{
    UiScope uiPhase{*this,L"scene_poll"};
    if (!m_scenePreparation) return;
    // A pan/zoom can make a prepared viewport obsolete while the worker is
    // still running. Release it at the next poll instead of waiting for an
    // expected NX_ERROR_BUSY at commit, then coalesce the replacement request.
    uint32_t relevant = 0;
    if (nxIsViewportScenePreparationRelevant(m_context, m_scenePreparation, &relevant) == NX_OK && !relevant) {
        if (m_scenePollTimer) { KillTimer(m_scenePollTimer); m_scenePollTimer = 0; }
        if (m_progressRenderTimer) { KillTimer(m_progressRenderTimer); m_progressRenderTimer = 0; }
        const auto cancelStarted = GetTickCount64();
        MeasureUi(L"scene_cancel",[&]{return nxCancelExchangeScenePreparation(m_context, m_scenePreparation);});
        m_scenePreparation = nullptr;
        m_sceneCancelMs += GetTickCount64() - cancelStarted;
        ++m_cancelledJobs;
        if (ViewerTraceEnabled()) {
            CString line;
            line.Format(L"scene_stale id=%llu gesture=%llu age=%llu ms",
                m_traceSceneId, m_traceSceneGestureId, cancelStarted - m_sceneWorkerStartedAt);
            TraceViewer(line);
        }
        ScheduleSceneReload();
        return;
    }
    NxScenePreparationStatus status{}; status.struct_size = sizeof(status);
    NxResult result = nxGetExchangeScenePreparationStatus(m_context, m_scenePreparation, &status);
    if (result == NX_OK && !status.completed) {
        if (m_sceneProgressive) {
            uint32_t readyCells = 0;
            const NxResult progress = MeasureUi(L"scene_progress_commit",[&]{return nxCommitExchangeSceneProgress(m_context, m_scenePreparation, &readyCells);});
            if (progress == NX_OK) {
                if (m_preparationPalette != m_palette) {
                    uint32_t fallbacks = 0;
                    const NxResult recolor = nxSetPortrayalMode(m_context, 1, m_palette, &fallbacks);
                    if (recolor != NX_OK) { SetStatus(Diagnostic(m_context, recolor)); return; }
                }
                m_preparationHadProgressiveCommit = true;
                CString text; text.Format(L"S-101 loading - %u Cells ready", readyCells);
                SetStatus(text);
                if (!m_progressFirstPaintMs) m_progressFirstPaintPending = true;
                const auto now = GetTickCount64();
                if (ViewerTraceEnabled()) {
                    CString line;
                    line.Format(L"scene_progress id=%llu ready_cells=%u render_due=%u",
                        m_traceSceneId, readyCells,
                        (!m_lastProgressRenderAt || now - m_lastProgressRenderAt >= kProgressRenderIntervalMilliseconds) ? 1u : 0u);
                    TraceViewer(line);
                }
                if (!m_lastProgressRenderAt ||
                    now - m_lastProgressRenderAt >= kProgressRenderIntervalMilliseconds)
                    RedrawMap();
                else if (!m_progressRenderTimer)
                    m_progressRenderTimer = SetTimer(kProgressRenderTimer,
                        static_cast<UINT>(kProgressRenderIntervalMilliseconds -
                            (now - m_lastProgressRenderAt)), nullptr);
            }
        }
        return;
    }
    m_sceneWorkerMs = GetTickCount64() - m_sceneWorkerStartedAt;
    const ULONGLONG processCpuNow100ns = ProcessCpuTime100ns();
    const ULONGLONG processCpuMs = m_sceneProcessCpuStarted100ns && processCpuNow100ns >= m_sceneProcessCpuStarted100ns
        ? (processCpuNow100ns - m_sceneProcessCpuStarted100ns) / 10000 : 0;
    const DWORD logicalProcessors = (std::max)(DWORD{1}, GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    const double averageSystemCpuPercent = m_sceneWorkerMs
        ? 100.0 * static_cast<double>(processCpuMs) / static_cast<double>(m_sceneWorkerMs) / logicalProcessors : 0.0;
    NxSceneReport report{}; report.struct_size = sizeof(report);
    // Commit also transfers a completed worker's detailed diagnostic to the
    // Context last-error string when preparation failed.
    if (result == NX_OK) {
        const auto commitStarted = GetTickCount64();
        result = MeasureUi(L"scene_final_commit",[&]{return nxCommitExchangeScenePreparation(m_context, m_scenePreparation, &report);});
        m_sceneCommitMs = GetTickCount64() - commitStarted;
        if (result == NX_OK && m_preparationPalette != m_palette) {
            uint32_t fallbacks = 0;
            result = nxSetPortrayalMode(m_context, 1, m_palette, &fallbacks);
        }
    }
    const CString failure = result == NX_OK ? CString() : Diagnostic(m_context, result);
    if (m_scenePollTimer) { KillTimer(m_scenePollTimer); m_scenePollTimer = 0; }
    if (m_progressRenderTimer) { KillTimer(m_progressRenderTimer); m_progressRenderTimer = 0; }
    MeasureUi(L"scene_cancel",[&]{return nxCancelExchangeScenePreparation(m_context, m_scenePreparation);});
    m_scenePreparation = nullptr;
    if (ViewerTraceEnabled()) {
        CString line;
        line.Format(L"scene_finish id=%llu gesture=%llu result=%u worker=%llu commit=%llu ms progressive_committed=%u process_cpu=%llu ms avg_system_cpu=%.2f%% logical_processors=%u",
            m_traceSceneId, m_traceSceneGestureId, static_cast<unsigned>(result), m_sceneWorkerMs,
            m_sceneCommitMs, m_preparationHadProgressiveCommit ? 1u : 0u,
            processCpuMs, averageSystemCpuPercent, logicalProcessors);
        TraceViewer(line);
    }
    if (result == NX_OK) {
        const bool sceneReused = ReportLoadedScene(report);
        if (sceneReused && !m_preparationHadProgressiveCommit && !m_frameDirty &&
            m_viewWidth && m_viewHeight && HasActiveFrame())
            Invalidate(FALSE); // OnDraw validates the cached frame's view and falls back if needed.
        else
            RedrawMap();
        if (m_expandScenePending || NeedsSceneReload()) ScheduleSceneReload();
    }
    else if (result == NX_ERROR_BUSY) {
        // Stale work is a normal viewport transition, not a chart failure.
        ScheduleSceneReload();
    }
    else {
#ifdef _DEBUG
        SetStatus(failure + L" - verify local data paths and development permit settings.");
#else
        SetStatus(failure);
#endif
    }
}

bool CS100ViewerView::NeedsSceneReload() const
{
    uint32_t needed = 0;
    return m_context && nxNeedsExchangeSceneReload(m_context, &needed) == NX_OK && needed != 0;
}

bool CS100ViewerView::IsPolarProjectionActive(NxPlanarCameraInfo* outCamera) const
{
    if (!m_context) return false;
    NxPlanarCameraInfo cam{ sizeof(cam) };
    if (nxGetPlanarCamera(m_context, &cam) != NX_OK) return false;
    if (outCamera) *outCamera = cam;
    return cam.projection_type != NX_PROJECTION_MERCATOR;
}

bool CS100ViewerView::SwitchPlanarProjection(uint32_t targetProjection, bool skipReload)
{
    if (!m_context || targetProjection > 2u) return false;
    if (targetProjection != NX_PROJECTION_MERCATOR && m_displayModeState != ViewerDisplayMode::S101_Only) {
        SetStatus(L"Dual Fuel / S-57 모드에서는 Polar 투영으로 전환할 수 없습니다.");
        return false;
    }
    NxPlanarCameraInfo before{ sizeof(before) };
    if (nxGetPlanarCamera(m_context, &before) != NX_OK) return false;
    if (before.projection_type == targetProjection) return false;

    const auto started = std::chrono::steady_clock::now();
    if (nxSetPlanarProjection(m_context, targetProjection) != NX_OK) {
        SetStatus(Diagnostic(m_context, NX_ERROR_RENDER));
        return false;
    }
    ++m_autoTransitionCount;
    ResetProjectionPresentation();
    const double stallMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    m_lastSwitchFnMs = stallMs;
    m_maxSwitchUiStallMs = (std::max)(m_maxSwitchUiStallMs, stallMs);
    if (!skipReload) {
        ScheduleSceneReload(false, true);
    }
    return true;
}

void CS100ViewerView::ResetProjectionPresentation()
{
    ++m_s111Serial;
    m_s111Values.clear();
    m_s111ArrowSegments.clear();
    m_s111Signature.clear();
    m_s111QueryCameraKey.clear();
    m_s111ArrowView.clear();
    m_s111Drawn = 0;
    m_s111PointPending = false;
    if (m_asyncRender) {
        m_asyncRender->Cancel();
        m_asyncRequestValid = false;
    }
    m_asyncFront.reset();
    m_pixels.clear();
    if (m_lastFrameWasGpu) {
        m_lastFrameWasGpu = false;
        if (m_mapGpuHwnd) ::ShowWindow(m_mapGpuHwnd, SW_HIDE);
    }
    m_frameDirty = true;
    m_expandFrameDue = false;
    m_frameOffset = CPoint(0, 0);
    m_lastProjectionSwitchAt = GetTickCount64();
    m_firstFrameAfterSwitchPending = true;
}

bool CS100ViewerView::EvaluateAutoPlanarProjection(bool deferReload)
{
    if (!m_context || m_projectionPolicy != ViewerProjectionPolicy::Auto) return false;

    if (m_displayModeState != ViewerDisplayMode::S101_Only) {
        if (IsPolarProjectionActive()) {
            return SwitchPlanarProjection(NX_PROJECTION_MERCATOR, deferReload);
        }
        return false;
    }

    uint32_t globeActiveFlag = 0;
    if (nxIsGlobeActive(m_context, &globeActiveFlag) == NX_OK && globeActiveFlag != 0) {
        return false;
    }

    NxPlanarCameraInfo cam{ sizeof(cam) };
    if (nxGetPlanarCamera(m_context, &cam) != NX_OK) return false;

    // 2. Evaluate center latitude + viewport edges + pole visibility
    constexpr double kEnterPolarCenterLat = 75.0;
    constexpr double kEnterPolarEdgeLat = 80.0;
    constexpr double kExitPolarCenterLat = 70.0;
    constexpr double kExitPolarEdgeLat = 75.0;

    double maxAbsLat = std::abs(cam.center_latitude_degrees);
    bool coversPole = false;
    CRect client;
    GetClientRect(&client);
    const double vw = (m_viewWidth > 0) ? static_cast<double>(m_viewWidth) : static_cast<double>(client.Width());
    const double vh = (m_viewHeight > 0) ? static_cast<double>(m_viewHeight) : static_cast<double>(client.Height());
    if (vw > 0.0 && vh > 0.0) {
        const double pts[6][2] = {
            {0.0, 0.0}, {vw, 0.0}, {vw, vh}, {0.0, vh}, {vw * 0.5, 0.0}, {vw * 0.5, vh}
        };
        for (const auto& pt : pts) {
            double lon = 0.0, lat = 0.0;
            if (nxCameraScreenToGeo(m_context, pt[0], pt[1], &lon, &lat) == NX_OK && std::isfinite(lat)) {
                maxAbsLat = (std::max)(maxAbsLat, std::abs(lat));
            }
        }
        if (cam.projection_type != NX_PROJECTION_MERCATOR) {
            const double poleLat = (cam.projection_type == NX_PROJECTION_POLAR_NORTH) ? 90.0 : -90.0;
            double px = 0.0, py = 0.0;
            if (nxCameraGeoToScreen(m_context, 0.0, poleLat, &px, &py) == NX_OK &&
                px >= 0.0 && px <= vw && py >= 0.0 && py <= vh) {
                coversPole = true;
                maxAbsLat = 90.0;
            }
        }
    }

    if (cam.projection_type == NX_PROJECTION_MERCATOR) {
        if (std::abs(cam.center_latitude_degrees) >= kEnterPolarCenterLat || maxAbsLat >= kEnterPolarEdgeLat) {
            const uint32_t target = (cam.center_latitude_degrees >= 0.0) ? NX_PROJECTION_POLAR_NORTH : NX_PROJECTION_POLAR_SOUTH;
            return SwitchPlanarProjection(target, deferReload);
        }
    } else {
        if (!coversPole && std::abs(cam.center_latitude_degrees) <= kExitPolarCenterLat && maxAbsLat <= kExitPolarEdgeLat) {
            return SwitchPlanarProjection(NX_PROJECTION_MERCATOR, deferReload);
        }
    }
    return false;
}

void CS100ViewerView::ToggleAutoPlanarProjection()
{
    if (!m_context) return;
    if (m_projectionPolicy == ViewerProjectionPolicy::Auto) {
        NxPlanarCameraInfo cam{ sizeof(cam) };
        if (nxGetPlanarCamera(m_context, &cam) == NX_OK) {
            m_projectionPolicy = (cam.projection_type == NX_PROJECTION_POLAR_NORTH) ? ViewerProjectionPolicy::ManualPolarNorth
                : (cam.projection_type == NX_PROJECTION_POLAR_SOUTH) ? ViewerProjectionPolicy::ManualPolarSouth
                : ViewerProjectionPolicy::ManualMercator;
        } else {
            m_projectionPolicy = ViewerProjectionPolicy::ManualMercator;
        }
        SetStatus(L"Projection Policy: Manual");
    } else {
        m_projectionPolicy = ViewerProjectionPolicy::Auto;
        SetStatus(L"Projection Policy: Auto");
        EvaluateAutoPlanarProjection();
    }
    UpdateNavigation();
    RedrawMap();
}

void CS100ViewerView::CycleManualPlanarProjection()
{
    if (!m_context) return;
    if (m_displayModeState != ViewerDisplayMode::S101_Only) {
        SetStatus(L"Dual Fuel / S-57 모드에서는 Polar 투영으로 전환할 수 없습니다.");
        return;
    }
    NxPlanarCameraInfo cam{ sizeof(cam) };
    if (nxGetPlanarCamera(m_context, &cam) != NX_OK) return;
    const uint32_t nextProj = (cam.projection_type + 1u) % 3u;
    m_projectionPolicy = (nextProj == NX_PROJECTION_POLAR_NORTH) ? ViewerProjectionPolicy::ManualPolarNorth
        : (nextProj == NX_PROJECTION_POLAR_SOUTH) ? ViewerProjectionPolicy::ManualPolarSouth
        : ViewerProjectionPolicy::ManualMercator;
    if (!SwitchPlanarProjection(nextProj, false)) return;
    const wchar_t* names[] = { L"Mercator (Manual)", L"Polar North UPS (Manual)", L"Polar South UPS (Manual)" };
    SetStatus(CString(L"Projection: ") + names[nextProj]);
    UpdateNavigation();
    RedrawMap();
}

void CS100ViewerView::ScheduleSceneReload(bool afterDragRelease, bool immediate)
{
    if (wcsstr(GetCommandLineW(), L"--s102-viewer-smoke")) return;
    if (!m_context || m_sources.s101Root.empty()) return;
    uint32_t globe = 0;
    if (nxIsGlobeActive(m_context, &globe) == NX_OK && globe) return;
    // Keep map interaction responsive: start new Cell work after the pointer
    // pauses or the button is released. The cached overscan frame still moves
    // continuously while dragging.
    if (m_dragging && GetTickCount64() - m_lastDragMoveAt < kDragRefreshDelayMilliseconds) return;
    if (m_scenePreparation) {
        uint32_t relevant = 0;
        if (nxIsViewportScenePreparationRelevant(m_context, m_scenePreparation, &relevant) == NX_OK && relevant) return;
    }
    if (m_sceneLoaded && !m_expandScenePending && !NeedsSceneReload()) return;
    NxPlanarCameraInfo polarCam{ sizeof(polarCam) };
    const bool polarActive = IsPolarProjectionActive(&polarCam);
    if (!polarActive) {
        NxGeoBounds current{};
        current.struct_size = sizeof(current);
        if (nxGetViewBounds(m_context, &current) != NX_OK || !IsChartLoadingView(current)) return;
        if (m_sceneLoaded && !m_expandScenePending && m_loadedSceneScale > 0.0 && !m_loadedPolarActive) {
            double scale = 0.0;
            if (nxGetDisplayScale(m_context, &scale) == NX_OK) {
                constexpr double boundsTolerance = 1e-7;
                const bool unchanged = std::abs(current.west_longitude_degrees - m_loadedSceneView.west_longitude_degrees) < boundsTolerance &&
                    std::abs(current.east_longitude_degrees - m_loadedSceneView.east_longitude_degrees) < boundsTolerance &&
                    std::abs(current.south_latitude_degrees - m_loadedSceneView.south_latitude_degrees) < boundsTolerance &&
                    std::abs(current.north_latitude_degrees - m_loadedSceneView.north_latitude_degrees) < boundsTolerance &&
                    std::abs(scale - m_loadedSceneScale) <= m_loadedSceneScale * 1e-5;
                if (unchanged) return; // A failed coverage retry needs a new view or an explicit R request.
            }
        }
    } else if (m_sceneLoaded && !m_expandScenePending && m_loadedSceneScale > 0.0 && m_loadedPolarActive) {
        double scale = 0.0;
        if (nxGetDisplayScale(m_context, &scale) == NX_OK) {
            const bool unchanged = polarCam.projection_type == m_loadedPolarCamera.projection_type &&
                std::abs(polarCam.projected_center_x - m_loadedPolarCamera.projected_center_x) < 1e-3 &&
                std::abs(polarCam.projected_center_y - m_loadedPolarCamera.projected_center_y) < 1e-3 &&
                std::abs(scale - m_loadedSceneScale) <= m_loadedSceneScale * 1e-5;
            if (unchanged) return;
        }
    }
    // Keep the first pending reload deadline while the pointer is moving;
    // resetting it on every mouse event would defer new Cells until release.
    if (m_sceneReloadTimer) {
        if (m_dragging) return;
        KillTimer(m_sceneReloadTimer);
    }
    m_sceneScheduledAt = GetTickCount64();
    m_traceScheduledGestureId = (m_dragging || afterDragRelease) ? m_traceGestureId : 0;
    const UINT delayMilliseconds = immediate ? 1u :
        (afterDragRelease ? kReleasedDragReloadDelayMilliseconds : kSceneReloadDelayMilliseconds);
    m_sceneReloadTimer = SetTimer(kSceneReloadTimer, delayMilliseconds, nullptr);
    if (m_sceneReloadTimer && ViewerTraceEnabled()) {
        ++m_traceSceneSchedules;
        CString line;
        line.Format(L"scene_scheduled gesture=%llu count=%u delay=%u ms",
            m_traceScheduledGestureId, m_traceSceneSchedules,
            delayMilliseconds);
        TraceViewer(line);
    }
}

void CS100ViewerView::RedrawMap()
{
    if (m_expandFrameTimer) { KillTimer(m_expandFrameTimer); m_expandFrameTimer = 0; }
    m_expandFrameDue = false;
    m_frameDirty = true;
    Invalidate(FALSE);
}

bool CS100ViewerView::ApplyDragPosition(CPoint point)
{
    if (!m_dragging || !m_context || point == m_lastPoint ||
        nxPanChart(m_context, point.x - m_lastPoint.x, point.y - m_lastPoint.y) != NX_OK)
        return false;
    m_lastPoint = point;
    m_lastDragMoveAt = GetTickCount64();
    if (ViewerTraceEnabled()) ++m_tracePanMoves;
    (void)EvaluateAutoPlanarProjection();
    if (m_displayModeState != ViewerDisplayMode::S101_Only && m_strAdapter.IsInitialized()) {
        SyncCameraToS57(true);
    }
    SetTimer(kDragRefreshTimer, kDragRefreshDelayMilliseconds, nullptr);
    return true;
}
bool CS100ViewerView::RefillExposedCanvas(uint32_t viewWidth, uint32_t viewHeight)
{
    if (!m_context || !HasActiveFrame() || !m_renderedWidth || !m_renderedHeight) return false;
    if(m_asyncFront){m_pixels=FramePixels();m_asyncFront.reset();} // legacy fallback only
    const int deltaX = m_frameOffset.x;
    const int deltaY = m_frameOffset.y;
    if (deltaX == 0 && deltaY == 0) return true;

    const auto refillStarted = std::chrono::steady_clock::now();
    const uint32_t canvasW = m_renderedWidth;
    const uint32_t canvasH = m_renderedHeight;
    const uint32_t stride = canvasW * 4;
    const size_t totalBytes = static_cast<size_t>(stride) * canvasH;

    static const bool disablePatchRefill = [] {
        char val[32]{};
        return GetEnvironmentVariableA("NEXORA_DISABLE_PATCH_REFILL", val, sizeof(val)) > 0 && val[0] == '1';
    }();

    if (disablePatchRefill) {
        const auto oldStarted = std::chrono::steady_clock::now();
        const NxResult res = nxRenderChartOverscan(m_context, viewWidth, viewHeight, canvasW, canvasH, stride, m_pixels.data(), totalBytes);
        const double oldMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - oldStarted).count();
        if (res != NX_OK) return false;
        ++m_s102BaseRevision;
        if (nxGetViewBounds(m_context, &m_frameBounds) != NX_OK) return false;
    nxGetRotationDegrees(m_context, &m_frameRotation);
        m_frameOffset = CPoint(0, 0);
        m_lastExposedFrameRenderAt = GetTickCount64();
        m_lastRenderMilliseconds = oldMs;
        ++m_benchmarkRefillCount;
        m_benchmarkRefillPatchMs += oldMs;
        m_benchmarkRefillTotalMs += oldMs;
        m_benchmarkRefillDurations.push_back(oldMs);
        if (ViewerTraceEnabled()) {
            ++m_traceRenders;
            m_traceRenderUs += static_cast<uint64_t>(oldMs * 1000.0);
            CString line;
            line.Format(L"patch_refill [OLD_FULL] gesture=%llu total=%.1f ms dx=%d dy=%d canvas=%ux%u",
                m_traceGestureId, oldMs, deltaX, deltaY, canvasW, canvasH);
            TraceViewer(line);
        }
        return true;
    }

    const auto allocStarted = std::chrono::steady_clock::now();
    if (m_refillScratch.size() != totalBytes) {
        m_refillScratch.resize(totalBytes, 0);
    }
    const double allocMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - allocStarted).count();

    double copyMs = 0.0;
    double patchMs = 0.0;

    if (std::abs(deltaX) >= static_cast<int>(canvasW) || std::abs(deltaY) >= static_cast<int>(canvasH)) {
        const auto patchStarted = std::chrono::steady_clock::now();
        const NxResult res = nxRenderChartOverscanPatch(m_context, viewWidth, viewHeight,
            canvasW, canvasH, 0, 0, canvasW, canvasH, stride, m_refillScratch.data(), m_refillScratch.size());
        patchMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - patchStarted).count();
        if (res != NX_OK) return false;
    } else {
        const int W = static_cast<int>(canvasW);
        const int H = static_cast<int>(canvasH);
        const int srcX = (deltaX > 0) ? 0 : -deltaX;
        const int srcY = (deltaY > 0) ? 0 : -deltaY;
        const int dstX = (deltaX > 0) ? deltaX : 0;
        const int dstY = (deltaY > 0) ? deltaY : 0;
        const int copyW = W - std::abs(deltaX);
        const int copyH = H - std::abs(deltaY);

        const auto copyStarted = std::chrono::steady_clock::now();
        // Direct single-pass copy into m_refillScratch to avoid altering m_pixels before patch succeeds
        for (int y = 0; y < copyH; ++y) {
            std::memcpy(m_refillScratch.data() + (static_cast<size_t>(dstY + y) * stride + static_cast<size_t>(dstX) * 4),
                FramePixels().data() + (static_cast<size_t>(srcY + y) * stride + static_cast<size_t>(srcX) * 4),
                static_cast<size_t>(copyW) * 4);
        }
        copyMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - copyStarted).count();

        const auto patchStarted = std::chrono::steady_clock::now();
        if (deltaX != 0) {
            const uint32_t patchX = (deltaX > 0) ? 0u : static_cast<uint32_t>(W + deltaX);
            const uint32_t patchW = static_cast<uint32_t>(std::abs(deltaX));
            const size_t byteOffset = static_cast<size_t>(patchX) * 4;
            const size_t remainingBytes = (byteOffset < totalBytes) ? (totalBytes - byteOffset) : 0;
            const NxResult res = nxRenderChartOverscanPatch(m_context, viewWidth, viewHeight,
                canvasW, canvasH, patchX, 0, patchW, canvasH,
                stride, m_refillScratch.data() + byteOffset, remainingBytes);
            if (res != NX_OK) return false;
        }

        if (deltaY != 0) {
            const uint32_t patchX = (deltaX > 0) ? static_cast<uint32_t>(deltaX) : 0u;
            const uint32_t patchW = (deltaX != 0) ? static_cast<uint32_t>(copyW) : canvasW;
            const uint32_t patchY = (deltaY > 0) ? 0u : static_cast<uint32_t>(H + deltaY);
            const uint32_t patchH = static_cast<uint32_t>(std::abs(deltaY));
            const size_t byteOffset = static_cast<size_t>(patchY) * stride + static_cast<size_t>(patchX) * 4;
            const size_t remainingBytes = (byteOffset < totalBytes) ? (totalBytes - byteOffset) : 0;
            const NxResult res = nxRenderChartOverscanPatch(m_context, viewWidth, viewHeight,
                canvasW, canvasH, patchX, patchY, patchW, patchH,
                stride, m_refillScratch.data() + byteOffset, remainingBytes);
            if (res != NX_OK) return false;
        }
        patchMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - patchStarted).count();
    }

    if (nxGetViewBounds(m_context, &m_frameBounds) != NX_OK) return false;
    nxGetRotationDegrees(m_context, &m_frameRotation);
    ++m_s102BaseRevision;
    m_pixels.swap(m_refillScratch);
    m_frameOffset = CPoint(0, 0);
    m_lastExposedFrameRenderAt = GetTickCount64();
    m_lastRenderMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - refillStarted).count();
    ++m_benchmarkRefillCount;
    m_benchmarkRefillAllocMs += allocMs;
    m_benchmarkRefillCopyMs += copyMs;
    m_benchmarkRefillPatchMs += patchMs;
    m_benchmarkRefillTotalMs += m_lastRenderMilliseconds;
    m_benchmarkRefillDurations.push_back(m_lastRenderMilliseconds);
    if (ViewerTraceEnabled()) {
        ++m_traceRenders;
        m_traceRenderUs += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - refillStarted).count());
        CString line;
        line.Format(L"patch_refill gesture=%llu total=%.1f ms (alloc=%.2f copy=%.2f patch=%.1f) dx=%d dy=%d canvas=%ux%u",
            m_traceGestureId, m_lastRenderMilliseconds, allocMs, copyMs, patchMs, deltaX, deltaY, canvasW, canvasH);
        TraceViewer(line);
    }
    return true;
}


void CS100ViewerView::RunDragBenchmark()
{
    const fs::path logPath = L"C:\\Projects\\[Private]\\NEXORA\\NEXORA\\logs\\viewer-drag-benchmark-20261023.log";
    std::ofstream logFile(logPath, std::ios::app);
    auto logOut = [&](const std::string& msg) {
        std::cout << msg << std::endl;
        OutputDebugStringA((msg + "\n").c_str());
        if (logFile.is_open()) logFile << msg << std::endl;
    };

    char val[2]{};
    const bool isBefore = GetEnvironmentVariableA("NEXORA_DISABLE_PATCH_REFILL", val, sizeof(val)) == 1 && val[0] == '1';
    char buildCfg[32]{};
#ifdef _DEBUG
    strcpy_s(buildCfg, "Debug x64");
#else
    strcpy_s(buildCfg, "Release x64");
#endif

    HMODULE hNexora = GetModuleHandleW(L"NEXORA.dll");
    wchar_t nexoraDllPath[MAX_PATH] = {0};
    if (hNexora) GetModuleFileNameW(hNexora, nexoraDllPath, MAX_PATH);
    const std::string dllSha256 = ComputeFileSha256(nexoraDllPath);
    char backend[64] = "unknown";
    if (m_context) nxGetRenderBackend(m_context, backend, sizeof(backend));

    logOut("================================================================================");
    logOut(std::string("[DRAG BENCHMARK START] Build: ") + buildCfg + " | Mode: " + (isBefore ? "BEFORE (Full Overscan Synchronous Refill)" : "AFTER (Patch Slice Refill)"));
    logOut(std::string("Loaded NEXORA.dll: ") + (nexoraDllPath[0] ? std::string(CW2A(nexoraDllPath)) : "NOT_FOUND"));
    logOut(std::string("NEXORA.dll SHA-256: ") + dllSha256);
    logOut(std::string("Render Backend: ") + backend);

    struct RunStats {
        int moves = 0;
        int presents = 0;
        double total_duration_ms = 0.0;
        double input_ms = 0.0;
        double dispatch_ms = 0.0;
        double sleep_ms = 0.0;
        double max_ui_block_ms = 0.0;

        // Stage A: Input + Dispatch
        double stage_a_min_ms = 0.0;
        double stage_a_p50_ms = 0.0;
        double stage_a_p95_ms = 0.0;
        double stage_a_max_ms = 0.0;

        // Stage B: Presentation (BitBlt + clipped copy)
        double stage_b_min_ms = 0.0;
        double stage_b_p50_ms = 0.0;
        double stage_b_p95_ms = 0.0;
        double stage_b_max_ms = 0.0;

        // Stage C: Refill
        double stage_c_min_ms = 0.0;
        double stage_c_p50_ms = 0.0;
        double stage_c_p95_ms = 0.0;
        double stage_c_max_ms = 0.0;

        // Intervals between presents
        double min_interval_ms = 0.0;
        double median_interval_ms = 0.0;
        double p95_interval_ms = 0.0;
        double max_interval_ms = 0.0;
        int bucket_under_20 = 0;
        int bucket_20_to_35 = 0;
        int bucket_35_to_50 = 0;
        int bucket_over_50 = 0;

        int refill_count = 0;
        double refill_alloc_ms = 0.0;
        double refill_copy_ms = 0.0;
        double refill_patch_ms = 0.0;
        double refill_total_ms = 0.0;
    };

    auto calcQuantiles = [](std::vector<double>& v, double& minVal, double& p50Val, double& p95Val, double& maxVal) {
        if (v.empty()) { minVal = p50Val = p95Val = maxVal = 0.0; return; }
        std::sort(v.begin(), v.end());
        minVal = v.front();
        p50Val = v[v.size() / 2];
        p95Val = v[static_cast<size_t>(v.size() * 0.95)];
        maxVal = v.back();
    };

    auto executeRun = [&](int steps, int stepDx, int stepDy, bool duringLoading) -> RunStats {
        RunStats s;
        s.moves = steps;
        m_benchmarkRefillCount = 0;
        m_benchmarkRefillAllocMs = 0.0;
        m_benchmarkRefillCopyMs = 0.0;
        m_benchmarkRefillPatchMs = 0.0;
        m_benchmarkRefillTotalMs = 0.0;
        m_benchmarkPresentTimes.clear();
        m_benchmarkPresentDurations.clear();
        m_benchmarkRefillDurations.clear();

        if (duringLoading) {
            ScheduleSceneReload(false, true);
        }

        CRect clientRect; GetClientRect(&clientRect);
        CPoint pt(clientRect.Width() / 2, clientRect.Height() / 2);
        OnLButtonDown(MK_LBUTTON, pt);

        std::vector<double> stageATimes;
        stageATimes.reserve(steps);

        const auto testStart = std::chrono::steady_clock::now();
        for (int i = 0; i < steps; ++i) {
            pt.x += stepDx;
            pt.y += stepDy;

            const auto inputStart = std::chrono::steady_clock::now();
            OnMouseMove(MK_LBUTTON, pt);
            const double curInput = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - inputStart).count();
            s.input_ms += curInput;

            const auto dispatchStart = std::chrono::steady_clock::now();
            MSG msg;
            while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessage(&msg);
            }
            const double curDispatch = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - dispatchStart).count();
            s.dispatch_ms += curDispatch;

            const double uiBlock = curInput + curDispatch;
            stageATimes.push_back(uiBlock);
            if (uiBlock > s.max_ui_block_ms) s.max_ui_block_ms = uiBlock;

            const auto sleepStart = std::chrono::steady_clock::now();
            Sleep(15);
            s.sleep_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - sleepStart).count();
        }

        OnLButtonUp(0, pt);
        s.total_duration_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - testStart).count();

        MSG msg;
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }

        s.presents = static_cast<int>(m_benchmarkPresentTimes.size());
        s.refill_count = m_benchmarkRefillCount;
        s.refill_alloc_ms = m_benchmarkRefillAllocMs;
        s.refill_copy_ms = m_benchmarkRefillCopyMs;
        s.refill_patch_ms = m_benchmarkRefillPatchMs;
        s.refill_total_ms = m_benchmarkRefillTotalMs;

        calcQuantiles(stageATimes, s.stage_a_min_ms, s.stage_a_p50_ms, s.stage_a_p95_ms, s.stage_a_max_ms);
        calcQuantiles(m_benchmarkPresentDurations, s.stage_b_min_ms, s.stage_b_p50_ms, s.stage_b_p95_ms, s.stage_b_max_ms);
        calcQuantiles(m_benchmarkRefillDurations, s.stage_c_min_ms, s.stage_c_p50_ms, s.stage_c_p95_ms, s.stage_c_max_ms);

        std::vector<double> intervals;
        for (size_t k = 1; k < m_benchmarkPresentTimes.size(); ++k) {
            const double dt = std::chrono::duration<double, std::milli>(
                m_benchmarkPresentTimes[k] - m_benchmarkPresentTimes[k - 1]).count();
            intervals.push_back(dt);
            if (dt < 20.0) s.bucket_under_20++;
            else if (dt <= 35.0) s.bucket_20_to_35++;
            else if (dt <= 50.0) s.bucket_35_to_50++;
            else s.bucket_over_50++;
        }
        calcQuantiles(intervals, s.min_interval_ms, s.median_interval_ms, s.p95_interval_ms, s.max_interval_ms);

        Sleep(50);
        return s;
    };

    auto runPattern3Times = [&](const std::string& patternName, int steps, int stepDx, int stepDy, bool duringLoading) {
        logOut("  ----------------------------------------------------------------");
        logOut("  [" + patternName + "] (3 Iterations)");
        std::vector<RunStats> runs;
        for (int it = 0; it < 3; ++it) {
            runs.push_back(executeRun(steps, stepDx, stepDy, duringLoading));
        }

        std::vector<size_t> idx{0, 1, 2};
        std::sort(idx.begin(), idx.end(), [&](size_t a, size_t b) {
            return runs[a].total_duration_ms < runs[b].total_duration_ms;
        });
        const RunStats& med = runs[idx[1]];

        for (int it = 0; it < 3; ++it) {
            const auto& r = runs[it];
            std::stringstream ss;
            ss << "    Iter #" << (it + 1) << ": duration=" << std::fixed << std::setprecision(1) << r.total_duration_ms << "ms"
               << " (input=" << r.input_ms << "ms, dispatch=" << r.dispatch_ms << "ms, sleep=" << r.sleep_ms << "ms)"
               << " | presents=" << r.presents << " (" << std::setprecision(1) << (r.presents / (r.total_duration_ms / 1000.0)) << " pres/s)"
               << " | intervals: min=" << std::setprecision(1) << r.min_interval_ms
               << " med=" << r.median_interval_ms << " p95=" << r.p95_interval_ms << " max=" << r.max_interval_ms << "ms"
               << " | max_ui_block=" << std::setprecision(1) << r.max_ui_block_ms << "ms"
               << " | refills=" << r.refill_count << " (alloc=" << r.refill_alloc_ms << " copy=" << r.refill_copy_ms
               << " patch=" << r.refill_patch_ms << " total=" << r.refill_total_ms << "ms)"
               << " | Stage A: p50=" << std::setprecision(1) << r.stage_a_p50_ms << " p95=" << r.stage_a_p95_ms << " max=" << r.stage_a_max_ms << "ms"
               << " | Stage B: p50=" << std::setprecision(1) << r.stage_b_p50_ms << " p95=" << r.stage_b_p95_ms << " max=" << r.stage_b_max_ms << "ms"
               << " | Stage C: p50=" << std::setprecision(1) << r.stage_c_p50_ms << " p95=" << r.stage_c_p95_ms << " max=" << r.stage_c_max_ms << "ms";
            logOut(ss.str());
        }

        std::stringstream ssMed;
        ssMed << "    >>> MEDIAN: duration=" << std::fixed << std::setprecision(1) << med.total_duration_ms << "ms"
              << " | presents=" << med.presents << " (" << std::setprecision(1) << (med.presents / (med.total_duration_ms / 1000.0)) << " pres/s)"
              << " | interval_median=" << std::setprecision(1) << med.median_interval_ms << "ms"
              << " | max_ui_block=" << std::setprecision(1) << med.max_ui_block_ms << "ms"
              << " | refills=" << med.refill_count << " (patch=" << med.refill_patch_ms << " total=" << med.refill_total_ms << "ms)"
              << " | Stage A: p50=" << std::setprecision(1) << med.stage_a_p50_ms << " max=" << med.stage_a_max_ms << "ms"
              << " | Stage B: p50=" << std::setprecision(1) << med.stage_b_p50_ms << " max=" << med.stage_b_max_ms << "ms"
              << " | Stage C: p50=" << std::setprecision(1) << med.stage_c_p50_ms << " max=" << med.stage_c_max_ms << "ms";
        logOut(ssMed.str());
    };

    auto runSuiteForCurrentSize = [&]() {
        CRect clientRect; GetClientRect(&clientRect);
        logOut("================================================================");
        logOut(">> Window Size: " + std::to_string(clientRect.Width()) + "x" + std::to_string(clientRect.Height()) +
               " | Canvas: " + std::to_string(m_renderedWidth) + "x" + std::to_string(m_renderedHeight));

        runPattern3Times("Pattern 1: Fast Horizontal Drag (dx=+30px, 50 moves)", 50, 30, 0, false);
        runPattern3Times("Pattern 2: Fast Vertical Drag (dy=+25px, 50 moves)", 50, 0, 25, false);
        runPattern3Times("Pattern 3: Fast Diagonal Drag (dx=+25px, dy=+25px, 50 moves)", 50, 25, 25, false);
        runPattern3Times("Pattern 4: Drag during Cell Loading (dx=+25px, 30 moves)", 30, 25, 0, true);
    };

    // 1. Run for current (maximized) size
    runSuiteForCurrentSize();

    // 2. Resize to 1714x1243 and run
    CWnd* mainWnd = AfxGetMainWnd();
    if (mainWnd) {
        mainWnd->ShowWindow(SW_RESTORE);
        CRect curClient; GetClientRect(&curClient);
        CRect mainRect; mainWnd->GetWindowRect(&mainRect);
        int deltaW = 1714 - curClient.Width();
        int deltaH = 1243 - curClient.Height();
        mainWnd->SetWindowPos(nullptr, 20, 20, mainRect.Width() + deltaW, mainRect.Height() + deltaH, SWP_NOZORDER);
        MSG msg;
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); }
        Sleep(300);
        Invalidate(FALSE); UpdateWindow();
        Sleep(200);
    }
    runSuiteForCurrentSize();

    // 3. Globe Drag Benchmark
    {
        logOut("================================================================");
        logOut(">> [Pattern 5: Globe Drag (World Overview, dx=+20px, dy=+10px, 50 moves)] (3 Iterations)");
        OnFitMap();
        MSG msg;
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); }
        UpdateWindow();
        Sleep(300);
        uint32_t globeActive = 0;
        nxIsGlobeActive(m_context, &globeActive);
        logOut(std::string("Globe Active Status: ") + (globeActive ? "YES" : "NO"));
        runPattern3Times("Globe Rotation Drag", 50, 20, 10, false);
        uint32_t req = 0;
        if (nxGetSceneInfo(m_context, nullptr, 0, &req) == NX_ERROR_BUFFER_TOO_SMALL && req > 1) {
            std::vector<char> info(req);
            if (nxGetSceneInfo(m_context, info.data(), req, &req) == NX_OK) {
                logOut(std::string("  Last Globe Render Breakdown: ") + info.data());
            }
        }
    }

    // 4. Day/Dusk/Night Palette Switching Benchmark
    {
        logOut("================================================================");
        logOut(">> [Day/Dusk/Night Color Palette Switching Benchmark]");
        OnShowKorea();
        MSG msg;
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); }
        UpdateWindow();
        Sleep(500);

        const char* pNames[] = { "Day -> Dusk", "Dusk -> Night", "Night -> Day" };
        for (int p = 0; p < 3; ++p) {
            const auto swStart = std::chrono::steady_clock::now();
            const bool hadPrepBefore = (m_scenePreparation != nullptr);
            OnDisplayColor();
            while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); }
            UpdateWindow();
            const double swMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - swStart).count();
            const bool hadPrepAfter = (m_scenePreparation != nullptr);
            const bool reloadedScene = (hadPrepAfter && !hadPrepBefore);
            logOut(std::string("  Palette Switch [") + pNames[p] + "]: latency=" + std::to_string(swMs) + "ms | reloaded_scene=" + (reloadedScene ? "YES (FAIL)" : "NO (IN-PLACE PASS)"));
        }
    }

    logOut("================================================================================");
    logOut("[DRAG BENCHMARK COMPLETE]");
    logOut("================================================================================");

    if (AfxGetMainWnd()) AfxGetMainWnd()->PostMessage(WM_CLOSE);
}

void CS100ViewerView::UpdateNavigation()
{
    UiScope uiPhase{*this,L"navigation"};
    if (!m_context) return;
    double scale = 0.0;
    if (nxGetDisplayScale(m_context, &scale) != NX_OK) return;
    NxPlanarCameraInfo cam{ sizeof(cam) };
    const bool haveCam = (nxGetPlanarCamera(m_context, &cam) == NX_OK);
    uint32_t globeFlag = 0;
    const bool globeActive = (nxIsGlobeActive(m_context, &globeFlag) == NX_OK && globeFlag != 0);
    double longitude = 0.0, latitude = 0.0;
    if (haveCam && !globeActive) {
        longitude = cam.center_longitude_degrees;
        latitude = cam.center_latitude_degrees;
    } else {
        CRect client; GetClientRect(&client);
        if (nxScreenToGeo(m_context, client.Width() * 0.5, client.Height() * 0.5, &longitude, &latitude) != NX_OK) return;
    }
    double rotation = 0.0;
    (void)nxGetRotationDegrees(m_context, &rotation);
    const wchar_t* projLabel = globeActive ? L"GLOBE"
        : (haveCam && cam.projection_type == NX_PROJECTION_POLAR_NORTH) ? L"UPS-N"
        : (haveCam && cam.projection_type == NX_PROJECTION_POLAR_SOUTH) ? L"UPS-S"
        : L"MERC";
    const wchar_t* policyLabel = (m_projectionPolicy == ViewerProjectionPolicy::Auto) ? L"AUTO" : L"MAN";
    if (auto* mainFrame = DYNAMIC_DOWNCAST(CMainFrame, GetParentFrame())) {
        CString text;
        text.Format(L"[%s:%s ROT %.0f]  LAT %.5f   LON %.5f   |   1 : %.0f",
            policyLabel, projLabel, rotation, latitude, longitude, scale);
        if (globeActive) text += L"  |  World overview";
        else if (m_scenePreparation || m_sceneReloadTimer) text += L"  |  ENC loading";
        else if (m_status.Find(L"No S-101 ENC coverage") >= 0) text += L"  |  No ENC coverage";
        else if (!m_sceneLoaded) text += L"  |  World background";
        mainFrame->SetNavigationText(text);
        mainFrame->SetDisplayScale(scale);
    }
}

void CS100ViewerView::UpdatePointerCoordinates(CPoint point)
{
    UiScope uiPhase{*this,L"pointer"};
    if (!m_context) return;
    double longitude = 0.0, latitude = 0.0;
    if (nxScreenToGeo(m_context, point.x, point.y, &longitude, &latitude) != NX_OK) return;
    if (auto* mainFrame = DYNAMIC_DOWNCAST(CMainFrame, GetParentFrame()))
        mainFrame->SetPointerCoordinates(latitude, longitude);
}

void CS100ViewerView::ClearRouteOverlays()
{
    if (m_context) {
        for (const uint32_t id : m_routeOverlayIds) (void)nxRemoveOverlay(m_context, id);
    }
    m_routeOverlayIds.clear();
    m_combinedRouteOverlayIds.clear();m_combinedRouteApplied=false;m_combinedRouteJson.clear();m_routePage=0;
    m_routePoints.clear();
    m_routeWaypoints.clear();
    m_routeDetails.clear();
    m_routeStatus.Empty();
    if (m_context) RedrawMap();
}

void CS100ViewerView::CancelRouteValidation()
{
    CancelCombinedRoute();
    if (m_routePollTimer) { KillTimer(m_routePollTimer); m_routePollTimer = 0; }
    if (m_context && m_routeValidation) {
        (void)nxCancelExchangeRouteValidation(m_context, m_routeValidation);
        m_routeValidation = nullptr;
    }
}

void CS100ViewerView::AddRoutePoint(CPoint point)
{
    if (!m_context || m_routePoints.size() >= 256) {
        SetStatus(L"Route: maximum 256 points. Right-click to check or press Esc to cancel.");
        return;
    }
    double longitude = 0.0, latitude = 0.0;
    const NxResult coordinate = nxScreenToGeo(m_context, point.x, point.y, &longitude, &latitude);
    if (coordinate != NX_OK) { SetStatus(Diagnostic(m_context, coordinate)); return; }
    m_routePoints.push_back({ longitude, latitude });
    const uint32_t pointId = kRoutePointOverlay + static_cast<uint32_t>(m_routePoints.size());
    NxOverlayOptions marker{ sizeof(NxOverlayOptions), NX_GEOMETRY_POINT, 0x00ffcc00u, 100, 1, 0 };
    if (nxSetOverlay(m_context, pointId, &marker, &m_routePoints.back(), 1) == NX_OK)
        m_routeOverlayIds.push_back(pointId);
    if (m_routePoints.size() >= 2) {
        NxOverlayOptions line{ sizeof(NxOverlayOptions), NX_GEOMETRY_LINE, 0x0000e5ffu, 99, 1, 0 };
        if (nxSetOverlay(m_context, kRouteLineOverlay, &line, m_routePoints.data(),
            static_cast<uint32_t>(m_routePoints.size())) == NX_OK &&
            std::find(m_routeOverlayIds.begin(), m_routeOverlayIds.end(), kRouteLineOverlay) == m_routeOverlayIds.end())
            m_routeOverlayIds.push_back(kRouteLineOverlay);
    }
    m_routeStatus.Format(L"Route: %zu points. Left-click to add, right-click to check, Esc to cancel. XTD 20 m; draught 4 m + UKC 1 m.",
        m_routePoints.size());
    SetStatus(m_routeStatus);
    RedrawMap();
}

void CS100ViewerView::StartRouteValidation()
{
    if (!m_context || m_routePoints.size() < 2) {
        SetStatus(L"Route: add at least two points before right-clicking.");
        return;
    }
    // The SDK accepts legs up to 20 km. Split longer clicked segments while
    // retaining the visible user's waypoint polyline.
    std::vector<NxRouteWaypoint> waypoints;
    constexpr double earthRadius = 6371008.8;
    constexpr double radians = 3.14159265358979323846 / 180.0;
    for (size_t index = 0; index + 1 < m_routePoints.size(); ++index) {
        const auto& a = m_routePoints[index];
        const auto& b = m_routePoints[index + 1];
        if (std::abs(b.longitude_degrees - a.longitude_degrees) > 180.0) {
            SetStatus(L"Route: crossing the date line is not supported by this test."); return;
        }
        const double dLat = (b.latitude_degrees - a.latitude_degrees) * radians;
        const double dLon = (b.longitude_degrees - a.longitude_degrees) * radians;
        const double hav = std::pow(std::sin(dLat / 2.0), 2) +
            std::cos(a.latitude_degrees * radians) * std::cos(b.latitude_degrees * radians) *
            std::pow(std::sin(dLon / 2.0), 2);
        const double distance = 2.0 * earthRadius * std::asin((std::min)(1.0, std::sqrt((std::max)(0.0, hav))));
        const uint32_t segments = (std::max)(1u, static_cast<uint32_t>(std::ceil(distance / 18000.0)));
        if (waypoints.size() + segments + 1 > 256) {
            SetStatus(L"Route: more than 256 check points after splitting 20 km legs. Choose a shorter route."); return;
        }
        for (uint32_t step = 0; step < segments; ++step) {
            const double t = static_cast<double>(step) / segments;
            waypoints.push_back({ a.longitude_degrees + (b.longitude_degrees - a.longitude_degrees) * t,
                a.latitude_degrees + (b.latitude_degrees - a.latitude_degrees) * t,
                kRouteXtdMeters, kRouteXtdMeters });
        }
    }
    const auto& last = m_routePoints.back();
    waypoints.push_back({ last.longitude_degrees, last.latitude_degrees, kRouteXtdMeters, kRouteXtdMeters });

    const fs::path fc = m_sources.s101Feature;
    const fs::path pc = m_sources.s101Portrayal;
    const fs::path base = m_sources.S101Catalogue();
    const fs::path update = m_sources.S101UpdateCatalogue();
    const fs::path permit = m_sources.s101Permit;
    const std::string fcPath = Utf8(fc), pcPath = Utf8(pc), basePath = Utf8(base);
    const std::string updatePath = Utf8(update), permitPath = Utf8(permit);
    const std::string signaturePath=Utf8(m_sources.s101Signature);
    NxExchangeSceneOptions sources{};
    sources.struct_size = sizeof(sources);
    sources.flags = S101SourceFlags();
    sources.feature_catalogue_path = fcPath.c_str();
    sources.portrayal_catalogue_path = pcPath.c_str();
    sources.base_catalogue_path = basePath.c_str();
    sources.update_catalogue_path = fs::exists(update) ? updatePath.c_str() : nullptr;
    sources.permit_path = permitPath.empty() ? nullptr : permitPath.c_str();
    sources.permit_signature_path = signaturePath.empty() ? nullptr : signaturePath.c_str();
    sources.credential_callback = &CredentialCallback;
    sources.credential_user_data = this;
    ConfigureRegisteredRequest(sources);
    NxRouteSafetyProfile safety{ sizeof(NxRouteSafetyProfile), 0, kRouteDraughtMeters,
        kRouteStaticUkcMeters, 0.0, kRouteMinimumDepthMeters };
    m_routeWaypoints=waypoints;
    const NxResult result = nxBeginExchangeRouteValidation(m_context, &sources, waypoints.data(),
        static_cast<uint32_t>(waypoints.size()), &safety, &m_routeValidation);
    if (result != NX_OK) {
        m_routeStatus = L"Route check failed: " + Diagnostic(m_context, result);
        SetStatus(m_routeStatus);
        return;
    }
    m_routeEditing = false;
    m_routeStatus.Format(L"Route: checking %zu clicked points (%zu segments), all intersecting Cell levels...",
        m_routePoints.size(), waypoints.size() - 1);
    SetStatus(m_routeStatus);
    m_routePollTimer = SetTimer(kRoutePollTimer, kRoutePollIntervalMilliseconds, nullptr);
    if (!m_routePollTimer) {
        CancelRouteValidation();
        m_routeStatus = L"Route: could not start result polling.";
        SetStatus(m_routeStatus);
    }
    Invalidate(FALSE);
}

void CS100ViewerView::PollRouteValidation()
{
    if (!m_context || !m_routeValidation) return;
    NxScenePreparationStatus state{ sizeof(NxScenePreparationStatus) };
    NxResult result = nxGetExchangeRouteValidationStatus(m_context, m_routeValidation, &state);
    if (result == NX_OK && !state.completed) return;
    if (m_routePollTimer) { KillTimer(m_routePollTimer); m_routePollTimer = 0; }
    if (result == NX_OK) result = state.result;
    if (result != NX_OK) {
        m_routeStatus = L"Route check failed: " + Diagnostic(m_context, result);
        CancelRouteValidation(); SetStatus(m_routeStatus); Invalidate(FALSE); return;
    }
    NxExchangeRouteSummary summary{ sizeof(NxExchangeRouteSummary) };
    uint32_t issueCount = 0;
    result = nxCollectExchangeRouteValidation(m_context, m_routeValidation, &summary,
        nullptr, 0, &issueCount);
    std::vector<NxExchangeRouteIssue> issues;
    if (result == NX_ERROR_BUFFER_TOO_SMALL) {
        issues.resize(issueCount);
        for (auto& issue : issues) issue.struct_size = sizeof(NxExchangeRouteIssue);
        result = nxCollectExchangeRouteValidation(m_context, m_routeValidation, &summary,
            issues.data(), issueCount, &issueCount);
    }
    if (result != NX_OK) {
        m_routeStatus = L"Route result failed: " + Diagnostic(m_context, result);
        CancelRouteValidation(); SetStatus(m_routeStatus); Invalidate(FALSE); return;
    }
    m_routeValidation = nullptr; // A successful collect consumes the handle.
    const wchar_t* verdict = summary.status == NX_ROUTE_DANGER ? L"DANGER" :
        summary.status == NX_ROUTE_WARNING ? L"WARNING" :
        summary.status == NX_ROUTE_UNKNOWN ? L"UNKNOWN" : L"NO ISSUE FOUND";
    m_routeStatus.Format(L"Route %s | %u legs, %u Cells, %u issues, %u unavailable | required depth %.1f m (test profile; not a safety verdict)",
        verdict, summary.checked_leg_count, summary.checked_cell_count,
        summary.issue_count, summary.unavailable_cell_count, summary.required_depth_meters);
    m_routeDetails.clear();
    uint32_t markerNumber = 0;
    for (const auto& evidence : issues) {
        const NxRouteIssue& issue = evidence.issue;
        {
            const wchar_t* severity = issue.severity == NX_ROUTE_DANGER ? L"DANGER" :
                issue.severity == NX_ROUTE_WARNING ? L"WARNING" : L"UNKNOWN";
            const wchar_t* rule = issue.rule == NX_ROUTE_RULE_LAND ? L"land" :
                issue.rule == NX_ROUTE_RULE_COASTLINE ? L"coastline" :
                issue.rule == NX_ROUTE_RULE_DEPTH ? L"depth" :
                issue.rule == NX_ROUTE_RULE_COVERAGE ? L"coverage" :
                issue.rule == NX_ROUTE_RULE_UNCHECKED_GEOMETRY ? L"unchecked geometry" :
                issue.rule == NX_ROUTE_RULE_CHART_UNAVAILABLE ? L"chart unavailable" : L"other";
            CString detail;
            detail.Format(L"Leg %u  %s / %s  L%u  %s%s", issue.leg_index + 1,
                severity, rule, evidence.usage_level, Wide(issue.dataset_id).GetString(),
                evidence.evidence_role == NX_ROUTE_EVIDENCE_UNAVAILABLE ? L" (unavailable)" : L"");
            if (issue.rule == NX_ROUTE_RULE_DEPTH && std::isfinite(issue.observed_depth_meters)) {
                CString depths;
                depths.Format(L"  observed %.1f m / required %.1f m", issue.observed_depth_meters,
                    issue.required_depth_meters);
                detail += depths;
            }
            m_routeDetails.push_back(detail);
        }
        if (markerNumber >= 128 || !std::isfinite(issue.longitude_degrees) ||
            !std::isfinite(issue.latitude_degrees)) continue;
        NxGeoPoint location{ issue.longitude_degrees, issue.latitude_degrees };
        const uint32_t color = issue.severity == NX_ROUTE_DANGER ? 0x00ff3030u :
            issue.severity == NX_ROUTE_WARNING ? 0x00ff9900u : 0x00888888u;
        NxOverlayOptions marker{ sizeof(NxOverlayOptions), NX_GEOMETRY_POINT, color, 101, 1, 0 };
        const uint32_t id = kRouteIssueOverlay + markerNumber++;
        if (nxSetOverlay(m_context, id, &marker, &location, 1) == NX_OK)
            m_routeOverlayIds.push_back(id);
    }
    StartCombinedRoute();
    SetStatus(m_routeStatus);
    RedrawMap();
}

void CS100ViewerView::ShowSounding(CPoint point)
{
    if (!m_context) return;
    double longitude = 0.0, latitude = 0.0;
    NxResult result = nxScreenToGeo(m_context, point.x, point.y, &longitude, &latitude);
    if (result != NX_OK) { SetStatus(Diagnostic(m_context, result)); return; }
    ++m_depthQuerySerial; // Ignore an older asynchronous S-102 result.
    m_s102DepthPending=false; m_depthSource=1; m_depthPanelVisible=true;
    m_depthLongitude=longitude; m_depthLatitude=latitude;
    m_s102DepthStatus.Empty();
    const fs::path fc = m_sources.s101Feature;
    const fs::path pc = m_sources.s101Portrayal;
    const fs::path base = m_sources.S101Catalogue();
    const fs::path update = m_sources.S101UpdateCatalogue();
    const fs::path permit = m_sources.s101Permit;
    const fs::path signature = m_sources.s101Signature;
    const std::string fcPath = Utf8(fc), pcPath = Utf8(pc), basePath = Utf8(base);
    const std::string updatePath = Utf8(update), permitPath = Utf8(permit), signaturePath = Utf8(signature);
    NxExchangeSceneOptions sources{};
    sources.struct_size = sizeof(sources);
    sources.flags = S101SourceFlags();
    sources.feature_catalogue_path = fcPath.c_str();
    sources.portrayal_catalogue_path = pcPath.c_str();
    sources.base_catalogue_path = basePath.c_str();
    sources.update_catalogue_path = fs::exists(update) ? updatePath.c_str() : nullptr;
    sources.permit_path = permitPath.empty() ? nullptr : permitPath.c_str();
    sources.permit_signature_path = signaturePath.empty() ? nullptr : signaturePath.c_str();
    sources.credential_callback = &CredentialCallback;
    sources.credential_user_data = this;
    ConfigureRegisteredRequest(sources);
    NxSoundingInfo sounding{ sizeof(NxSoundingInfo) };
    result = nxFindNearestExchangeSounding(m_context, &sources, longitude, latitude, 1000000.0, &sounding);
    CString message;
    if (result == NX_OK) {
        message.Format(L"S-101 Sounding: %.1f m, %.0f m away | LAT %.6f LON %.6f | %s",
            sounding.depth_meters, sounding.distance_meters, sounding.latitude_degrees,
            sounding.longitude_degrees, Wide(sounding.dataset_id).GetString());
    } else if (result == NX_ERROR_NOT_FOUND) {
        message.Format(L"S-101 Sounding: no depth point covering LAT %.6f LON %.6f.",
            latitude, longitude);
    } else {
        message = L"S-101 Sounding: " + Diagnostic(m_context, result);
    }
    m_s101DepthStatus=message;
    SetStatus(message);
    Invalidate(FALSE);
}

void CS100ViewerView::DrawRoutePanel(CDC* dc, const CRect& viewport)
{
    if (m_routeStatus.IsEmpty() || viewport.Width() < 260 || viewport.Height() < 80) return;
    const int width = (std::min)(ViewerPanelRight(viewport)-10, 900);
    if(m_combinedRouteApplied && (m_combinedRouteScene!=m_traceSceneId || m_combinedRouteEpoch!=m_s102Epoch || m_combinedRouteTime!=m_s104Time))InvalidateCombinedRoute();
    const int rowHeight=ViewerUiRow();
    const size_t visible=ViewerRouteRows(viewport);
    const size_t pages=(std::max)(size_t(1),(m_routeDetails.size()+visible-1)/visible);
    m_routePage=(std::min)(m_routePage,pages-1);
    const size_t first=m_routePage*visible,last=(std::min)(first+visible,m_routeDetails.size());
    const int height = ViewerRouteHeight(viewport);
    CRect panel(10, 10, 10 + width, 10 + height);
    dc->FillSolidRect(panel, RGB(23, 37, 52));
    const int oldBk = dc->SetBkMode(TRANSPARENT);
    const COLORREF oldText = dc->SetTextColor(RGB(245, 249, 252));
    CRect line = panel;
    line.DeflateRect(9, 5);
    line.bottom = line.top + rowHeight;
    dc->DrawText(m_routeStatus, line, DT_SINGLELINE | DT_END_ELLIPSIS | DT_VCENTER);
    for (size_t i=first;i<last;++i) {
        line.OffsetRect(0, rowHeight);
        dc->DrawText(m_routeDetails[i], line, DT_SINGLELINE | DT_END_ELLIPSIS | DT_VCENTER);
    }
    line.OffsetRect(0,rowHeight);CString page;page.Format(L"상세 %zu/%zu · PgUp/PgDn · L: 전체 결과 · 안전 통과 판정 아님",m_routePage+1,pages);
    dc->DrawText(page,line,DT_SINGLELINE|DT_END_ELLIPSIS|DT_VCENTER);
    dc->SetTextColor(oldText);
    dc->SetBkMode(oldBk);
}

#include "S101ViewerRenderIntegration.inl"
namespace {
constexpr double kStrMinScale = 1000.0;
constexpr double kStrMaxScale = 10000000.0;

double StrScaleFactor(double latitudeDegrees)
{
    // STR Scaler::UpdateScale uses the projected longitude span and a fixed
    // 6378.1 km radius. NEXORA reports ground scale at the view center.
    constexpr double radians = 3.14159265358979323846 / 180.0;
    constexpr double strRadius = 6378100.0;
    constexpr double wgs84Major = 6378137.0;
    constexpr double eccentricitySquared = 0.0066943799901413165;
    const double latitude = latitudeDegrees * radians;
    const double sine = std::sin(latitude);
    const double groundRadius = wgs84Major * std::cos(latitude) /
        std::sqrt(1.0 - eccentricitySquared * sine * sine);
    return strRadius / groundRadius;
}
}

#include "S101ViewerRenderSmoke.inl"

void CS100ViewerView::OnDraw(CDC* pDC)
{
    UpdatePaneLayout();
    RefreshViewerChrome();
    const int savedUi=pDC->SaveDC();
    struct RestoreUi {CDC* dc;int saved;~RestoreUi(){if(saved)dc->RestoreDC(saved);}} restoreUi{pDC,savedUi};
    pDC->SelectObject(&m_uiFonts.body);
    CRect rect; GetClientRect(&rect);
    if (!m_context || rect.Width() <= 0 || rect.Height() <= 0) {
        pDC->FillSolidRect(rect, RGB(30, 42, 55));
        pDC->SetTextColor(RGB(235, 235, 235)); pDC->SetBkMode(TRANSPARENT);
        pDC->TextOutW(16, 16, m_status); return;
    }
        if (m_displayModeState == ViewerDisplayMode::S57_Only) {
        if (m_mapGpuHwnd && ::IsWindow(m_mapGpuHwnd)) ::ShowWindow(m_mapGpuHwnd, SW_HIDE);
        if (m_viewWidth!=static_cast<uint32_t>(rect.Width()) || m_viewHeight!=static_cast<uint32_t>(rect.Height())) {
            NxRenderSnapshot snapshot=nullptr; NxRenderSnapshotInfo info{sizeof(info)};
            info.viewport_width=rect.Width(); info.viewport_height=rect.Height();
            if(nxCaptureRenderSnapshot(m_context,&snapshot,&info)==NX_OK) {
                nxReleaseRenderSnapshot(snapshot);
                m_viewWidth=rect.Width(); m_viewHeight=rect.Height();
            }
        }
        SyncCameraToS57();
        pDC->SetTextColor(RGB(255, 255, 255));
        pDC->SetBkMode(TRANSPARENT);
        pDC->TextOutW(16, 16, L"[ S-57 (STRLib) ]");
        return;
    }
    CRect activeS101Rect;
    uint32_t viewWidth = 0, viewHeight = 0;
    GetActiveS101Viewport(activeS101Rect, viewWidth, viewHeight);
    if (viewWidth == 0 || viewHeight == 0) return;
    InitializeViewerView(viewWidth, viewHeight);
    uint32_t globeActiveFlag = 0;
    const bool globeActive = nxIsGlobeActive(m_context, &globeActiveFlag) == NX_OK && globeActiveFlag != 0;
    const bool polarActive = IsPolarProjectionActive();
    if (HasActiveFrame() && globeActive != m_frameGlobeActive) {
        // A globe image and a planar World image cannot share a translated
        // preview, even when their geographic bounds happen to have equal spans.
        if (m_expandFrameTimer) { KillTimer(m_expandFrameTimer); m_expandFrameTimer = 0; }
        if (m_exposedFrameTimer) { KillTimer(m_exposedFrameTimer); m_exposedFrameTimer = 0; }
        m_expandFrameDue = false;
        m_exposedFrameRenderDue = false;
        m_frameOffset = CPoint(0, 0);
        m_frameDirty = true;
    }
    if (globeActive || polarActive) {
        if (m_lastFrameWasGpu) {
            m_lastFrameWasGpu = false;
            if (m_mapGpuHwnd) ::ShowWindow(m_mapGpuHwnd, SW_HIDE);
        }
        if (m_asyncRender) {
            m_asyncRender->Cancel();
            m_asyncRequestValid = false;
        }
    }
    bool moving = m_dragging && GetTickCount64() - m_lastDragMoveAt < kDragRefreshDelayMilliseconds;
    if (m_dragging && !moving) {
        POINT cursor{};
        if (::GetCursorPos(&cursor) && ::ScreenToClient(GetSafeHwnd(), &cursor) &&
            CPoint(cursor) != m_lastPoint) moving = true;
    }
    // Resolve resized CPU camera dimensions before mapping the old canvas.
    if(!globeActive && !polarActive && AsyncFrameEnabled() && HasActiveFrame() &&
        (m_viewWidth!=viewWidth || m_viewHeight!=viewHeight))QueueAsyncFrame(viewWidth,viewHeight);
    bool previewActive = false;
    auto presentFrame = [&](bool allowDirty = false, bool allowClipped = false, bool freshlyRendered = false) -> bool {
        UiScope uiPhase{*this,L"present"};
        const auto presentStarted = std::chrono::steady_clock::now();
        // A rotating globe cannot be translated like a Mercator cached image.
        if (globeActive) {
            if (!freshlyRendered || !m_frameGlobeActive || !m_canvasDC) return false;
            const bool ok = BitBlt(pDC->GetSafeHdc(), 0, 0, viewWidth, viewHeight,
                m_canvasDC, 0, 0, SRCCOPY) != FALSE;
            if (ok) DrawGlobeOverviewHud(pDC, rect);
            return ok;
        }
        auto ensurePresentSurface = [&]() -> bool {
            if (!m_presentDC) m_presentDC = CreateCompatibleDC(pDC->GetSafeHdc());
            if (!m_presentDC) return false;
            if (m_presentWidth != viewWidth || m_presentHeight != viewHeight) {
                if (m_presentBitmap) {
                    SelectObject(m_presentDC, m_presentOldBitmap);
                    DeleteObject(m_presentBitmap);
                    m_presentBitmap = nullptr;
                    m_presentBits = nullptr;
                }
                BITMAPINFO bitmap{};
                bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                bitmap.bmiHeader.biWidth = static_cast<LONG>(viewWidth);
                bitmap.bmiHeader.biHeight = -static_cast<LONG>(viewHeight);
                bitmap.bmiHeader.biPlanes = 1;
                bitmap.bmiHeader.biBitCount = 32;
                bitmap.bmiHeader.biCompression = BI_RGB;
                void* bits = nullptr;
                m_presentBitmap = CreateDIBSection(m_presentDC, &bitmap, DIB_RGB_COLORS, &bits, nullptr, 0);
                if (!m_presentBitmap || !bits) return false;
                m_presentOldBitmap = SelectObject(m_presentDC, m_presentBitmap);
                m_presentBits = static_cast<unsigned char*>(bits);
                m_presentWidth = viewWidth;
                m_presentHeight = viewHeight;
            }
            return true;
        };
        if (polarActive) {
            const bool canReusePolar = !m_frameDirty && !moving && !m_scenePreparation && !m_asyncRequestValid &&
                m_viewWidth == viewWidth && m_viewHeight == viewHeight;
            if ((!freshlyRendered && !canReusePolar) || m_renderedWidth != viewWidth || m_renderedHeight != viewHeight ||
                FramePixels().size() != static_cast<size_t>(viewWidth) * viewHeight * 4) return false;
            if (!ensurePresentSurface()) return false;
            std::memcpy(m_presentBits, FramePixels().data(), static_cast<size_t>(viewWidth) * viewHeight * 4);
            QueueS102(viewWidth, viewHeight, m_renderedWidth, m_renderedHeight);
            BlendS102(viewWidth, viewHeight);
            const int bltWidth = (m_displayModeState == ViewerDisplayMode::DualFuel) ? (static_cast<int>(viewWidth) / 2) : static_cast<int>(viewWidth);
            const bool bltOk = BitBlt(pDC->GetSafeHdc(), 0, 0, bltWidth, viewHeight,
                m_presentDC, 0, 0, SRCCOPY) != FALSE;
            DrawS111(pDC, rect);
            DrawRoutePanel(pDC, rect);
            DrawS102Panel(pDC, rect);
            DrawDepthPanel(pDC, rect);
            return bltOk;
        }
        if (!freshlyRendered && m_frameGlobeActive) return false;
        // A progressive Cell commit dirties the frame, but rendering it while
        // the pointer is moving blocks the UI thread. Keep presenting the old
        // overscan frame until the drag pauses or ends.
        if ((m_frameDirty && !moving && !allowDirty && !AsyncFrameEnabled()) || (!AsyncFrameEnabled() && (m_viewWidth != viewWidth || m_viewHeight != viewHeight)) ||
            (!m_lastFrameWasGpu && FramePixels().size() != static_cast<size_t>(m_renderedWidth) * m_renderedHeight * 4))
            return false;
        // Cell progress/commit can replace the SDK scene between mouse events.
        // Derive the preview translation from the map's current geographic
        // view, never from a sum of pointer deltas across frame generations.
        NxGeoBounds current{ sizeof(NxGeoBounds) };
        if (nxGetViewBounds(m_context, &current) != NX_OK) return false;
        const double frameLongitudeSpan = m_frameBounds.east_longitude_degrees - m_frameBounds.west_longitude_degrees;
        const double currentLongitudeSpan = current.east_longitude_degrees - current.west_longitude_degrees;
        double rotation=0.0;
        if(nxGetRotationDegrees(m_context,&rotation)!=NX_OK ||
            std::abs(rotation-m_frameRotation)>1e-8 || frameLongitudeSpan<=0 || currentLongitudeSpan<=0) return false;
        const double angle=rotation*3.14159265358979323846/180.0,c=std::cos(angle),s=std::sin(angle);
        const double oldSpan=std::abs(c)*m_viewWidth+std::abs(s)*m_viewHeight;
        const double newSpan=std::abs(c)*viewWidth+std::abs(s)*viewHeight;
        const double zoomFactor = (frameLongitudeSpan/oldSpan) / (currentLongitudeSpan/newSpan);
        if(!std::isfinite(zoomFactor) || zoomFactor <= 1e-4 || zoomFactor >= 1e4) return false;
        const bool isScaleMatching = std::abs(zoomFactor-1.0) <= 1e-6;
        if (!isScaleMatching) previewActive = true;

        constexpr double radians=3.14159265358979323846/180.0;
        const double rpp=frameLongitudeSpan*radians/(std::abs(c)*m_viewWidth+std::abs(s)*m_viewHeight);
        const auto northing=[](double degrees) {
            constexpr double rad=3.14159265358979323846/180.0,e=.08181919084262149;
            const double phi=degrees*rad;
            return std::asinh(std::tan(phi))-e*std::atanh(e*std::sin(phi));
        };
        // Offset is in source-frame pixels; zoom is applied exactly once below.
        // Use the captured frame camera, never the current camera at adoption.
        const double frameLon = m_frameCenterLon;
        const double frameNorth = northing(m_frameCenterLat);
        double currentLon = 0.0, currentLat = 0.0;
        if (nxScreenToGeo(m_context, viewWidth * .5, viewHeight * .5, &currentLon, &currentLat) != NX_OK) return false;
        const double dx = std::remainder(frameLon-currentLon, 360.0)*radians/rpp;
        const double dy = -(frameNorth-northing(currentLat))/rpp;
        if (!std::isfinite(dx) || !std::isfinite(dy) || std::abs(dx)>1e7 || std::abs(dy)>1e7) return false;
        m_frameOffset.x = static_cast<int>(std::lround(c*dx-s*dy));
        m_frameOffset.y = static_cast<int>(std::lround(s*dx+c*dy));

        if (m_lastFrameWasGpu) {
            if (globeActive || globeActive != m_frameGlobeActive) {
                m_lastFrameWasGpu = false;
                if (m_mapGpuHwnd) ::ShowWindow(m_mapGpuHwnd, SW_HIDE);
                return false;
            }
            if (m_mapGpuHwnd) {
                const int newW = (std::max)(1, static_cast<int>(std::lround(static_cast<double>(m_renderedWidth) * zoomFactor)));
                const int newH = (std::max)(1, static_cast<int>(std::lround(static_cast<double>(m_renderedHeight) * zoomFactor)));
                const int newX = static_cast<int>(std::lround(static_cast<double>(viewWidth) * 0.5 - static_cast<double>(newW) * 0.5 + static_cast<double>(m_frameOffset.x) * zoomFactor));
                const int newY = static_cast<int>(std::lround(static_cast<double>(viewHeight) * 0.5 - static_cast<double>(newH) * 0.5 + static_cast<double>(m_frameOffset.y) * zoomFactor));
                // A window region is child-local: compensate for preview motion
                // so the wipe seam remains fixed in the parent's client space.
                if (m_displayModeState == ViewerDisplayMode::DualFuel) {
                    HRGN clip = ::CreateRectRgn((std::max)(0, -newX), (std::max)(0, -newY),
                        (std::max)(0, (std::min)(newW, static_cast<int>(viewWidth)/2-newX)),
                        (std::max)(0, (std::min)(newH, static_cast<int>(viewHeight)-newY)));
                    if (clip && !::SetWindowRgn(m_mapGpuHwnd, clip, FALSE)) ::DeleteObject(clip);
                }
                ::SetWindowPos(m_mapGpuHwnd, nullptr, newX, newY, newW, newH, SWP_NOZORDER | SWP_NOACTIVATE);
                if (!isScaleMatching) ++m_zoomPreviewPresents;
            }
            RefreshViewerChrome();
            const double presentMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - presentStarted).count();
            m_benchmarkPresentTimes.push_back(std::chrono::steady_clock::now());
            m_benchmarkPresentDurations.push_back(presentMs);
            return true;
        }

        const double canvasCenterX = static_cast<double>(m_renderedWidth) * 0.5 - m_frameOffset.x;
        const double canvasCenterY = static_cast<double>(m_renderedHeight) * 0.5 - m_frameOffset.y;
        const double srcW = static_cast<double>(viewWidth) / zoomFactor;
        const double srcH = static_cast<double>(viewHeight) / zoomFactor;
        const double srcX = canvasCenterX - srcW * 0.5;
        const double srcY = canvasCenterY - srcH * 0.5;

        const int sourceX = (static_cast<int>(m_renderedWidth) - static_cast<int>(viewWidth)) / 2 - m_frameOffset.x;
        const int sourceY = (static_cast<int>(m_renderedHeight) - static_cast<int>(viewHeight)) / 2 - m_frameOffset.y;
        const bool withinCanvas = srcX >= 0.0 && srcY >= 0.0 &&
            srcX + srcW <= static_cast<double>(m_renderedWidth) &&
            srcY + srcH <= static_cast<double>(m_renderedHeight);
        const bool planarDrag = moving && !globeActive;
        if (!withinCanvas && !planarDrag && !allowClipped && isScaleMatching) return false;

        const double clipSrcLeft = (std::max)(0.0, srcX);
        const double clipSrcTop = (std::max)(0.0, srcY);
        const double clipSrcRight = (std::min)(static_cast<double>(m_renderedWidth), srcX + srcW);
        const double clipSrcBottom = (std::min)(static_cast<double>(m_renderedHeight), srcY + srcH);

        const int clippedX = (std::max)(0, sourceX);
        const int clippedY = (std::max)(0, sourceY);
        const int clippedRight = (std::min)(static_cast<int>(m_renderedWidth), sourceX + static_cast<int>(viewWidth));
        const int clippedBottom = (std::min)(static_cast<int>(m_renderedHeight), sourceY + static_cast<int>(viewHeight));

        // Keep a top-down DIB selected into a memory DC. Re-uploading a whole
        // temporary vector through SetDIBitsToDevice on every mouse message
        // dominated the drag presentation time.
        if (!ensurePresentSurface()) return false;
        const size_t rowBytes = static_cast<size_t>(viewWidth) * 4;
        auto* pixels = reinterpret_cast<uint32_t*>(m_presentBits);
        constexpr uint32_t background = 0xff1e2a37u;
        if (clipSrcLeft >= clipSrcRight || clipSrcTop >= clipSrcBottom) {
            std::fill_n(pixels, static_cast<size_t>(viewWidth) * viewHeight, background);
        } else if (isScaleMatching) {
            if (clippedX >= clippedRight || clippedY >= clippedBottom) {
                std::fill_n(pixels, static_cast<size_t>(viewWidth) * viewHeight, background);
            } else {
                const int targetLeft = std::clamp(clippedX - sourceX, 0, static_cast<int>(viewWidth));
                const int targetRight = std::clamp(clippedRight - sourceX, 0, static_cast<int>(viewWidth));
                const int targetTop = std::clamp(clippedY - sourceY, 0, static_cast<int>(viewHeight));
                const int targetBottom = std::clamp(clippedBottom - sourceY, 0, static_cast<int>(viewHeight));
                for (int y = 0; y < targetTop; ++y)
                    std::fill_n(pixels + static_cast<size_t>(y) * viewWidth, viewWidth, background);
                for (int y = targetBottom; y < static_cast<int>(viewHeight); ++y)
                    std::fill_n(pixels + static_cast<size_t>(y) * viewWidth, viewWidth, background);
                for (int y = targetTop; y < targetBottom; ++y) {
                    auto* row = pixels + static_cast<size_t>(y) * viewWidth;
                    std::fill_n(row, targetLeft, background);
                    if (targetRight < static_cast<int>(viewWidth)) {
                        std::fill_n(row + targetRight, viewWidth - targetRight, background);
                    }
                }
            }
            if (clippedX < clippedRight && clippedY < clippedBottom) {
                const size_t copyBytes = static_cast<size_t>(clippedRight - clippedX) * 4;
                for (int y = clippedY; y < clippedBottom; ++y) {
                    const size_t destination = static_cast<size_t>(y - sourceY) * rowBytes +
                        static_cast<size_t>(clippedX - sourceX) * 4;
                    const size_t source = (static_cast<size_t>(y) * m_renderedWidth + clippedX) * 4;
                    std::memcpy(m_presentBits + destination, FramePixels().data() + source, copyBytes);
                }
            }
        } else {
            if(!UpdateCanvasBitmap(m_renderedWidth, m_renderedHeight, FramePixels().data()))return false;
            const int dstLeft = (std::max)(0, (std::min)(static_cast<int>(viewWidth), static_cast<int>(std::lround((clipSrcLeft - srcX) * zoomFactor))));
            const int dstTop = (std::max)(0, (std::min)(static_cast<int>(viewHeight), static_cast<int>(std::lround((clipSrcTop - srcY) * zoomFactor))));
            const int dstRight = (std::max)(0, (std::min)(static_cast<int>(viewWidth), static_cast<int>(std::lround((clipSrcRight - srcX) * zoomFactor))));
            const int dstBottom = (std::max)(0, (std::min)(static_cast<int>(viewHeight), static_cast<int>(std::lround((clipSrcBottom - srcY) * zoomFactor))));

            for (int y = 0; y < dstTop; ++y)
                std::fill_n(pixels + static_cast<size_t>(y) * viewWidth, viewWidth, background);
            for (int y = dstBottom; y < rect.Height(); ++y)
                std::fill_n(pixels + static_cast<size_t>(y) * viewWidth, viewWidth, background);
            for (int y = dstTop; y < dstBottom; ++y) {
                auto* row = pixels + static_cast<size_t>(y) * viewWidth;
                std::fill_n(row, dstLeft, background);
                std::fill_n(row + dstRight, viewWidth - dstRight, background);
            }

            const int sLeft = static_cast<int>(std::floor(clipSrcLeft));
            const int sTop = static_cast<int>(std::floor(clipSrcTop));
            const int sW = (std::min)(static_cast<int>(m_renderedWidth) - sLeft, static_cast<int>(std::ceil(clipSrcRight)) - sLeft);
            const int sH = (std::min)(static_cast<int>(m_renderedHeight) - sTop, static_cast<int>(std::ceil(clipSrcBottom)) - sTop);
            const int dW = dstRight - dstLeft;
            const int dH = dstBottom - dstTop;
            if (dW > 0 && dH > 0 && sW > 0 && sH > 0 && m_canvasDC) {
                SetStretchBltMode(m_presentDC, COLORONCOLOR);
                StretchBlt(m_presentDC, dstLeft, dstTop, dW, dH,
                    m_canvasDC, sLeft, sTop, sW, sH, SRCCOPY);
            }
            ++m_zoomPreviewPresents;
        }
        if (isScaleMatching) {
            QueueS102(viewWidth, viewHeight, m_renderedWidth, m_renderedHeight);
            BlendS102(viewWidth, viewHeight);
        }
        const int bltWidth = (m_displayModeState == ViewerDisplayMode::DualFuel) ? (static_cast<int>(viewWidth) / 2) : static_cast<int>(viewWidth);
        BitBlt(pDC->GetSafeHdc(), 0, 0, bltWidth, viewHeight,
            m_presentDC, 0, 0, SRCCOPY);
        DrawS111(pDC, rect);
        DrawRoutePanel(pDC, rect);
        DrawS102Panel(pDC, rect);
        DrawDepthPanel(pDC, rect);
        if (m_dragging && ViewerTraceEnabled()) {
            ++m_traceFramePresents;
            if (!withinCanvas) ++m_traceClippedPresents;
            m_tracePresentUs += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - presentStarted).count());
        }
        if (!withinCanvas && planarDrag && !m_exposedFrameTimer &&
            GetTickCount64() - m_lastExposedFrameRenderAt >= kExposedFrameMinimumIntervalMilliseconds)
            m_exposedFrameTimer = SetTimer(kExposedFrameTimer, 1, nullptr);
        const double presentMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - presentStarted).count();
        m_benchmarkPresentTimes.push_back(std::chrono::steady_clock::now());
        m_benchmarkPresentDurations.push_back(presentMs);
        return true;
    };
    const bool presented = presentFrame(false, true);

    if(!globeActive && !polarActive && !m_firstFrameAfterSwitchPending && AsyncFrameEnabled()) {
        const bool gpuCameraMoved = m_lastFrameWasGpu && (m_frameOffset.x != 0 || m_frameOffset.y != 0);
        const bool need=m_frameDirty || !presented || m_exposedFrameRenderDue || m_expandFrameDue || previewActive || gpuCameraMoved;
        if(need && QueueAsyncFrame(viewWidth,viewHeight)) {
            m_exposedFrameRenderDue=false;
            if(!presented) {
                // Keep the last valid pixels instead of filling with solid color to eliminate flash
                if (!FramePixels().empty() && m_renderedWidth > 0 && m_renderedHeight > 0) {
                    auto& oldPixels=FramePixels();
                    BITMAPINFO oldInfo{}; oldInfo.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
                    oldInfo.bmiHeader.biWidth=m_renderedWidth; oldInfo.bmiHeader.biHeight=-static_cast<LONG>(m_renderedHeight);
                    oldInfo.bmiHeader.biPlanes=1; oldInfo.bmiHeader.biBitCount=32; oldInfo.bmiHeader.biCompression=BI_RGB;
                    const int visibleW=m_displayModeState==ViewerDisplayMode::DualFuel?static_cast<int>(viewWidth)/2:static_cast<int>(viewWidth);
                    StretchDIBits(pDC->GetSafeHdc(),0,0,visibleW,viewHeight,
                        (m_renderedWidth-viewWidth)/2,(m_renderedHeight-viewHeight)/2,visibleW,viewHeight,
                        oldPixels.data(),&oldInfo,DIB_RGB_COLORS,SRCCOPY);
                } else {
                    pDC->FillSolidRect(rect,RGB(30,42,55));
                    ++m_zoomFlashCount;
                }
            }
            return;
        }
        // An unsupported/not-yet-ready source must never fall back to a
        // synchronous vector render while the pointer is being dragged.
        if(m_dragging) {
            if(!presented) {
                // Keep the last valid pixels instead of filling with solid color to eliminate flash
                if (!FramePixels().empty() && m_renderedWidth > 0 && m_renderedHeight > 0) {
                    auto& oldPixels=FramePixels();
                    BITMAPINFO oldInfo{}; oldInfo.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
                    oldInfo.bmiHeader.biWidth=m_renderedWidth; oldInfo.bmiHeader.biHeight=-static_cast<LONG>(m_renderedHeight);
                    oldInfo.bmiHeader.biPlanes=1; oldInfo.bmiHeader.biBitCount=32; oldInfo.bmiHeader.biCompression=BI_RGB;
                    const int visibleW=m_displayModeState==ViewerDisplayMode::DualFuel?static_cast<int>(viewWidth)/2:static_cast<int>(viewWidth);
                    StretchDIBits(pDC->GetSafeHdc(),0,0,visibleW,viewHeight,
                        (m_renderedWidth-viewWidth)/2,(m_renderedHeight-viewHeight)/2,visibleW,viewHeight,
                        oldPixels.data(),&oldInfo,DIB_RGB_COLORS,SRCCOPY);
                } else {
                    pDC->FillSolidRect(rect,RGB(30,42,55));
                    ++m_zoomFlashCount;
                }
            }
            return;
        }
    } else if (m_exposedFrameRenderDue && m_dragging) {
        m_exposedFrameRenderDue = false;
        if (RefillExposedCanvas(viewWidth, viewHeight)) {
            presentFrame(true, true);
            return;
        }
    }

    if (presented) {
        if (m_sceneFirstPaintPending) {
            m_sceneFirstPaintPending = false;
            CString latency;
            latency.Format(L"[NEXORA latency] wait=%llu begin=%llu worker=%llu commit=%llu cancel=%llu reused_frame=1 end_to_end=%llu ms\n",
                m_sceneWaitMs, m_sceneBeginMs, m_sceneWorkerMs, m_sceneCommitMs, m_sceneCancelMs,
                GetTickCount64() - m_sceneFlowStartedAt);
            OutputDebugStringW(latency);
            if (ViewerTraceEnabled()) {
                CString line;
                line.Format(L"first_paint id=%llu gesture=%llu reused=1 elapsed=%llu ms",
                    m_traceSceneId, m_traceSceneGestureId, GetTickCount64() - m_sceneFlowStartedAt);
                TraceViewer(line);
            }
        }
        return;
    }

    // Show the visible viewport before spending time on surrounding pixels.
    // The idle timer expands the frame for smooth subsequent panning.
    const bool overscan = !globeActive && !polarActive && !m_forceNominalRender;
    const bool expand = overscan && (m_exposedFrameRenderDue || (m_expandFrameDue && !moving));
    const bool dirtyBefore=m_frameDirty, expandDueBefore=m_expandFrameDue;
    const bool forceNominalBefore=m_forceNominalRender;
    const uint32_t width = expand ? (std::min)(4096u, viewWidth + viewWidth / 2) : viewWidth;
    const uint32_t height = expand ? (std::min)(4096u, viewHeight + viewHeight / 2) : viewHeight;
    const uint32_t stride = width * 4;
    std::vector<unsigned char> renderedPixels(static_cast<size_t>(stride) * height);
    const bool exposedRefill = m_exposedFrameRenderDue;
    const auto started = std::chrono::steady_clock::now();
    const NxResult result = nxRenderChartOverscan(m_context, viewWidth, viewHeight,
        width, height, stride, renderedPixels.data(), renderedPixels.size());
    m_lastRenderMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    if (m_exposedFrameRenderDue) {
        m_lastExposedFrameRenderAt = GetTickCount64();
        m_exposedFrameRenderDue = false;
    }
    if (ViewerTraceEnabled()) {
        if (m_dragging) {
            ++m_traceRenders;
            m_traceRenderUs += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - started).count());
        }
        CString line;
        line.Format(L"render gesture=%llu scene=%llu result=%u canvas=%ux%u elapsed=%.1f ms dragging=%u exposed_refill=%u dirty=%u expand_due=%u force_nominal=%u",
            m_traceGestureId, m_traceSceneId, static_cast<unsigned>(result), width, height,
            m_lastRenderMilliseconds, m_dragging ? 1u : 0u, exposedRefill ? 1u : 0u,
            dirtyBefore ? 1u : 0u, expandDueBefore ? 1u : 0u, forceNominalBefore ? 1u : 0u);
        TraceViewer(line);
        if (result != NX_OK) TraceViewer(L"render diagnostic=" + Diagnostic(m_context, result));
    }
    if (result != NX_OK) {
        m_frameDirty = true;
        if (presentFrame(true, true)) return;
        pDC->FillSolidRect(rect, RGB(30, 42, 55)); pDC->SetTextColor(RGB(235, 235, 235)); pDC->SetBkMode(TRANSPARENT);
        pDC->TextOutW(16, 16, Wide(nxGetResultMessage(result))); return;
    }
    if (m_scenePreparation && m_preparationHadProgressiveCommit) {
        m_lastProgressRenderAt = GetTickCount64();
        if (m_progressRenderTimer) { KillTimer(m_progressRenderTimer); m_progressRenderTimer = 0; }
    }
    ++m_s102BaseRevision;
    m_asyncFront.reset();m_pixels.swap(renderedPixels);
    UpdateCanvasBitmap(width, height, FramePixels().data());
    m_frameGlobeActive = globeActive;
    m_lastFrameWasGpu = false;
    if (m_mapGpuHwnd) ::ShowWindow(m_mapGpuHwnd, SW_HIDE);
    if (m_asyncRender) {
        m_asyncRender->Cancel();
        m_asyncRequestValid = false;
    }
    m_renderedWidth = width;
    m_renderedHeight = height;
    m_viewWidth = viewWidth;
    m_viewHeight = viewHeight;
    NxPlanarCameraInfo renderedCamera{sizeof(renderedCamera)};
    if (nxGetPlanarCamera(m_context, &renderedCamera) == NX_OK) {
        m_frameCenterLon = renderedCamera.center_longitude_degrees;
        m_frameCenterLat = renderedCamera.center_latitude_degrees;
    }
    m_frameBounds = NxGeoBounds{ sizeof(NxGeoBounds) };
    nxGetRotationDegrees(m_context, &m_frameRotation);
    if (!polarActive && nxGetViewBounds(m_context, &m_frameBounds) != NX_OK) {
        m_frameDirty = true;
        pDC->FillSolidRect(rect, RGB(30, 42, 55));
        return;
    }
    m_frameOffset = CPoint(0, 0);
    m_frameDirty = false;
    const bool firstFrameAfterSwitch = m_firstFrameAfterSwitchPending;
    if (firstFrameAfterSwitch) {
        m_firstFrameAfterSwitchPending = false;
        m_lastSwitchToFirstFrameMs = static_cast<double>(GetTickCount64() - m_lastProjectionSwitchAt);
    }
    m_forceNominalRender = false;
    m_expandFrameDue = false;
    if (firstFrameAfterSwitch && !globeActive && !polarActive && GpuPresentationRequested()) {
        (void)QueueAsyncFrame(viewWidth, viewHeight);
    }
    if (!presentFrame(false, false, true)) {
        Invalidate(FALSE);
        return;
    }
    // Progressive commits will repaint the visible viewport again soon.
    // Keep the costly surrounding render for an actual drag/refill or the final scene.
    if (overscan && !expand && !m_expandFrameTimer &&
        !(m_scenePreparation && m_preparationHadProgressiveCommit))
        m_expandFrameTimer = SetTimer(kExpandFrameTimer, kExpandFrameDelayMilliseconds, nullptr);
    if (m_progressFirstPaintPending) {
        m_progressFirstPaintPending = false;
        m_progressFirstPaintMs = GetTickCount64() - m_sceneFlowStartedAt;
        CString progressLatency;
        progressLatency.Format(L"[NEXORA latency] first_progressive_paint=%llu ms\n", m_progressFirstPaintMs);
        OutputDebugStringW(progressLatency);
        if (ViewerTraceEnabled()) {
            CString line;
            line.Format(L"first_progressive_paint id=%llu gesture=%llu elapsed=%llu ms",
                m_traceSceneId, m_traceSceneGestureId, m_progressFirstPaintMs);
            TraceViewer(line);
        }
    }
    if (m_sceneFirstPaintPending) {
        m_sceneFirstPaintPending = false;
        CString latency;
        PROCESS_MEMORY_COUNTERS memory{};
        const bool memoryAvailable = GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory)) != 0;
        latency.Format(L"[NEXORA latency] wait=%llu begin=%llu worker=%llu commit=%llu cancel=%llu first_progressive_paint=%llu final_paint=%.0f end_to_end=%llu ms cancelled_jobs=%u cancelled_worker_ms=%llu peak_working_set_mib=%llu\n",
            m_sceneWaitMs, m_sceneBeginMs, m_sceneWorkerMs, m_sceneCommitMs, m_sceneCancelMs,
            m_progressFirstPaintMs,
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count(),
            GetTickCount64() - m_sceneFlowStartedAt,
            m_cancelledJobs, m_cancelledWorkerMs,
            memoryAvailable ? static_cast<ULONGLONG>(memory.PeakWorkingSetSize / 1048576) : 0);
        OutputDebugStringW(latency);
        if (ViewerTraceEnabled()) {
            CString line;
            line.Format(L"first_paint id=%llu gesture=%llu reused=0 elapsed=%llu ms",
                m_traceSceneId, m_traceSceneGestureId, GetTickCount64() - m_sceneFlowStartedAt);
            TraceViewer(line);
        }
    }
    UpdateNavigation();
}

bool CS100ViewerView::UpdateCanvasBitmap(uint32_t width, uint32_t height, const unsigned char* pixels)
{
    if (!pixels || width == 0 || height == 0) return false;
    if(m_canvasBits && m_canvasWidth==width && m_canvasHeight==height && m_canvasRevision==m_s102BaseRevision)return true;
    UiScope phase{*this,L"canvas_upload"};
    if (!m_canvasDC) {
        CClientDC screen(this);
        m_canvasDC = CreateCompatibleDC(screen.GetSafeHdc());
    }
    if (!m_canvasDC) return false;
    if (m_canvasWidth != width || m_canvasHeight != height) {
        if (m_canvasBitmap) {
            SelectObject(m_canvasDC, m_canvasOldBitmap);
            DeleteObject(m_canvasBitmap);
            m_canvasBitmap = nullptr;
            m_canvasBits = nullptr;
        }
        BITMAPINFO bitmap{};
        bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bitmap.bmiHeader.biWidth = static_cast<LONG>(width);
        bitmap.bmiHeader.biHeight = -static_cast<LONG>(height);
        bitmap.bmiHeader.biPlanes = 1;
        bitmap.bmiHeader.biBitCount = 32;
        bitmap.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        m_canvasBitmap = CreateDIBSection(m_canvasDC, &bitmap, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!m_canvasBitmap || !bits) return false;
        m_canvasOldBitmap = SelectObject(m_canvasDC, m_canvasBitmap);
        m_canvasBits = static_cast<unsigned char*>(bits);
        m_canvasWidth = width;
        m_canvasHeight = height;
    }
    if (m_canvasBits) {
        // Flush prior GDI reads before writing directly to a selected DIB.
        GdiFlush();
        const auto bytes=static_cast<size_t>(width)*height*4;
        std::memcpy(m_canvasBits,pixels,bytes);m_canvasRevision=m_s102BaseRevision;
        ++m_canvasUploads;m_canvasUploadBytes+=bytes;
    }
    return m_canvasBits!=nullptr;
}

void CS100ViewerView::OnDestroy()
{
    m_strAdapter.Shutdown();
    if(m_shortcutHud.GetSafeHwnd())m_shortcutHud.DestroyWindow();
    CancelWaterLevelPreparation();m_wlaWorker.reset();
    CancelCombinedRoute();m_combinedRouteWorker.reset();
    StopZoomAnimation();
    m_asyncRender.reset();m_asyncRequestValid=false;
    m_s111Worker.reset();
    CloseS104();
    CloseS102();
    SaveViewerView();
    CancelRouteValidation();
    ClearRouteOverlays();
    if (m_exposedFrameTimer) { KillTimer(m_exposedFrameTimer); m_exposedFrameTimer = 0; }
    if (m_presentBitmap) {
        SelectObject(m_presentDC, m_presentOldBitmap);
        DeleteObject(m_presentBitmap);
        m_presentBitmap = nullptr;
    }
    if (m_presentDC) { DeleteDC(m_presentDC); m_presentDC = nullptr; }
    if (m_canvasBitmap) {
        SelectObject(m_canvasDC, m_canvasOldBitmap);
        DeleteObject(m_canvasBitmap);
        m_canvasBitmap = nullptr;
        m_canvasBits = nullptr;
    }
    if (m_canvasDC) { DeleteDC(m_canvasDC); m_canvasDC = nullptr; }
    if (m_sceneReloadTimer) { KillTimer(m_sceneReloadTimer); m_sceneReloadTimer = 0; }
    if (m_scenePollTimer) { KillTimer(m_scenePollTimer); m_scenePollTimer = 0; }
    if (m_expandFrameTimer) { KillTimer(m_expandFrameTimer); m_expandFrameTimer = 0; }
    if (m_progressRenderTimer) { KillTimer(m_progressRenderTimer); m_progressRenderTimer = 0; }
    KillTimer(11);
    KillTimer(kDragRefreshTimer);
    if (m_context && m_scenePreparation) {
        MeasureUi(L"scene_cancel",[&]{return nxCancelExchangeScenePreparation(m_context, m_scenePreparation);});
        m_scenePreparation = nullptr;
    }
    if (m_context) { nxCloseChart(m_context); nxDestroyContext(m_context); m_context = nullptr; }
    CView::OnDestroy();
}

BOOL CS100ViewerView::OnEraseBkgnd(CDC*)
{
    // OnDraw presents the complete viewport. Erasing first exposes a blank
    // frame whenever Windows invalidates the view during a long drag.
    return TRUE;
}

void CS100ViewerView::OnSize(UINT type, int cx, int cy)
{
    StopZoomAnimation();
    CView::OnSize(type, cx, cy);
    RefreshViewerChrome();
    // Ribbon/status updates can deliver WM_SIZE without changing the chart
    // viewport. Dirtying the frame here alternates a nominal render with the
    // idle overscan render even though neither map nor canvas has changed.
    if (cx > 0 && cy > 0 && static_cast<uint32_t>(cx) == m_viewWidth &&
        static_cast<uint32_t>(cy) == m_viewHeight) return;
    (void)EvaluateAutoPlanarProjection();
    RedrawMap();
}

void CS100ViewerView::StopZoomAnimation()
{
    if (m_zoomAnimating) {
        KillTimer(kZoomAnimTimer);
        m_zoomAnimating = false;
        if (m_displayModeState != ViewerDisplayMode::S101_Only) SyncCameraToS57();
    }
}

void CS100ViewerView::StartZoomAnimation(short delta, CPoint clientPoint)
{
    if (!m_context || delta == 0) return;
    double curScale = 0.0;
    if (nxGetDisplayScale(m_context, &curScale) != NX_OK || curScale <= 0.0) return;

    const double factor = std::pow(1.25, static_cast<double>(delta) / 120.0);
    if (!std::isfinite(factor) || factor <= 0.0) return;

    CRect client;
    GetClientRect(&client);
    const double viewW = (m_viewWidth > 0) ? static_cast<double>(m_viewWidth) : static_cast<double>(client.Width());
    const double viewH = (m_viewHeight > 0) ? static_cast<double>(m_viewHeight) : static_cast<double>(client.Height());

    double minimumScale = 100.0;
    double maximumScale = 250000000.0;
    if (m_displayModeState != ViewerDisplayMode::S101_Only) {
        double centerLon = 0.0, centerLat = 0.0;
        if (nxScreenToGeo(m_context, viewW * 0.5, viewH * 0.5, &centerLon, &centerLat) != NX_OK) return;
        const double strFactor = StrScaleFactor(centerLat);
        minimumScale = kStrMinScale / strFactor;
        maximumScale = kStrMaxScale / strFactor;
    }

    const int clampedX = (std::clamp)(static_cast<int>(clientPoint.x), 1, (std::max)(1, static_cast<int>(viewW) - 2));
    const int clampedY = (std::clamp)(static_cast<int>(clientPoint.y), 1, (std::max)(1, static_cast<int>(viewH) - 2));
    m_zoomAnchorClient = CPoint(clampedX, clampedY);
    uint32_t globe = 0;
    m_zoomHasAnchor = nxIsGlobeActive(m_context, &globe) == NX_OK && !globe &&
        nxCameraScreenToGeo(m_context, m_zoomAnchorClient.x, m_zoomAnchorClient.y,
            &m_zoomAnchorLon, &m_zoomAnchorLat) == NX_OK;

    if (m_zoomAnimating) {
        const bool wasZoomingIn = (m_zoomTargetScale < curScale - 1e-3);
        const bool wasZoomingOut = (m_zoomTargetScale > curScale + 1e-3);
        const bool isZoomingIn = (factor > 1.0);
        const bool isZoomingOut = (factor < 1.0);

        if ((wasZoomingIn && isZoomingOut) || (wasZoomingOut && isZoomingIn)) {
            // Direction reversed! Discard old opposing accumulated target and immediately zoom in the new direction starting from curScale.
            m_zoomStartScale = curScale;
            m_zoomTargetScale = (std::clamp)(curScale / factor, minimumScale, maximumScale);
        } else {
            // Same direction or neutral: accumulate on existing target.
            m_zoomStartScale = curScale;
            m_zoomTargetScale = (std::clamp)(m_zoomTargetScale / factor, minimumScale, maximumScale);
        }
        m_zoomAnimStartTick = GetTickCount64();
    } else {
        m_zoomStartScale = curScale;
        m_zoomTargetScale = (std::clamp)(curScale / factor, minimumScale, maximumScale);
        m_zoomAnimStartTick = GetTickCount64();
        m_zoomAnimating = true;
        SetTimer(kZoomAnimTimer, kZoomAnimIntervalMilliseconds, nullptr);
    }
    uint32_t viewPolicy = NX_VIEW_MODE_EXPLICIT_PLANAR;
    (void)nxGetViewModePolicy(m_context, &viewPolicy);
    NxPlanarCameraInfo camera{sizeof(camera)};
    if (viewPolicy == NX_VIEW_MODE_AUTO_GLOBE && m_zoomHasAnchor && nxGetPlanarCamera(m_context, &camera) == NX_OK) {
        constexpr double radians = 3.14159265358979323846 / 180.0;
        // Keep the center from the first animation tick of a gesture that will
        // cross into Globe. Limiting the rule to the crossing tick lets the
        // earlier cursor-anchored ticks pan by hundreds of kilometres.
        if (nexora::globe::ApparentRadiusFraction(camera.center_latitude_degrees * radians,
            m_zoomTargetScale, camera.viewport_width, camera.viewport_height) <= nexora::globe::kEnterRadiusFraction)
            m_zoomHasAnchor = false;
    }
    if (ViewerTraceEnabled()) {
        CString line;
        line.Format(L"wheel delta=%d start_scale=%.0f target_scale=%.0f anchor=(%d,%d)",
            delta, m_zoomStartScale, m_zoomTargetScale, m_zoomAnchorClient.x, m_zoomAnchorClient.y);
        TraceViewer(line);
    }
    OnZoomAnimTimer();
}

void CS100ViewerView::OnZoomAnimTimer()
{
    if (!m_context || !m_zoomAnimating) {
        StopZoomAnimation();
        return;
    }
    const ULONGLONG now = GetTickCount64();
    const double elapsed = static_cast<double>(now - m_zoomAnimStartTick);
    double t = (m_zoomAnimDurationMs > 0) ? (elapsed / static_cast<double>(m_zoomAnimDurationMs)) : 1.0;
    if (t >= 1.0) t = 1.0;

    const double logStart = std::log((std::max)(1.0, m_zoomStartScale));
    const double logTarget = std::log((std::max)(1.0, m_zoomTargetScale));
    const double currentScale = std::exp(logStart + t * (logTarget - logStart));

    uint32_t globeBefore = 0, globeAfter = 0;
    NxPlanarCameraInfo cameraBefore{sizeof(cameraBefore)}, cameraAfter{sizeof(cameraAfter)};
    nxIsGlobeActive(m_context, &globeBefore);
    nxGetPlanarCamera(m_context, &cameraBefore);
    if (nxSetDisplayScale(m_context, currentScale) != NX_OK) {
        StopZoomAnimation();
        return;
    }
    nxIsGlobeActive(m_context, &globeAfter);
    nxGetPlanarCamera(m_context, &cameraAfter);
    const bool displayChanged = globeBefore != globeAfter;
    if (displayChanged || cameraBefore.projection_type != cameraAfter.projection_type) {
        ResetProjectionPresentation();
    }

    const auto restorePlanarAnchor = [&] {
        for (int attempt = 0; attempt < 3; ++attempt) {
            double x = 0.0, y = 0.0;
            if (nxCameraGeoToScreen(m_context, m_zoomAnchorLon, m_zoomAnchorLat, &x, &y) != NX_OK) return;
            const double dx = m_zoomAnchorClient.x - x, dy = m_zoomAnchorClient.y - y;
            if (!std::isfinite(dx) || !std::isfinite(dy) ||
                std::abs(dx) > 2.0 * cameraAfter.viewport_width ||
                std::abs(dy) > 2.0 * cameraAfter.viewport_height) return;
            const int px = static_cast<int>(std::lround(dx)), py = static_cast<int>(std::lround(dy));
            if ((px == 0 && py == 0) || nxPanChart(m_context, px, py) != NX_OK) return;
        }
    };

    // Globe zoom uses the view center in both directions. A distant limb
    // point cannot be kept at the same pixel when changing map projections.
    if (displayChanged || globeAfter) m_zoomHasAnchor = false;
    if (m_zoomHasAnchor) restorePlanarAnchor();
    if (EvaluateAutoPlanarProjection(true) && m_zoomHasAnchor) restorePlanarAnchor();

    if (m_displayModeState != ViewerDisplayMode::S101_Only) SyncCameraToS57();
    if (t >= 1.0) {
        StopZoomAnimation();
        ScheduleSceneReload();
        UpdateNavigation();
        RedrawMap();
    } else {
        UpdateNavigation();
        Invalidate(FALSE);
        if (!globeAfter) UpdateWindow();
    }
}

BOOL CS100ViewerView::OnMouseWheel(UINT, short delta, CPoint point)
{
    if (!m_context || delta == 0) return TRUE;
    ScreenToClient(&point);
    CRect client;
    GetClientRect(&client);
    if (!client.PtInRect(point)) point = client.CenterPoint();
    StartZoomAnimation(delta, point);
    return TRUE;
}

void CS100ViewerView::OnLButtonDown(UINT flags, CPoint point)
{
    StopZoomAnimation();
    if (m_routeEditing && !m_globeOverviewMode) {
        AddRoutePoint(point);
        SetFocus();
        return;
    }
    if (ViewerTraceEnabled()) {
        ++m_traceGestureId;
        m_traceGestureStartedAt = GetTickCount64();
        m_tracePanMoves = m_traceFramePresents = m_traceClippedPresents = m_traceRenders = 0;
        m_tracePresentUs = m_traceRenderUs = 0;
        m_traceSceneSchedules = 0;
        CString line;
        line.Format(L"drag_begin gesture=%llu scene=%llu", m_traceGestureId, m_traceSceneId);
        TraceViewer(line);
    }
    m_lbuttonDownPoint = point;
    m_lbuttonMoved = false;
    m_lastPoint = point;
    m_lastDragMoveAt = GetTickCount64();
    if (m_sceneReloadTimer) {
        KillTimer(m_sceneReloadTimer);
        m_sceneReloadTimer = 0;
    }
    m_dragging = true; SetCapture(); CView::OnLButtonDown(flags, point);
}

void CS100ViewerView::OnLButtonUp(UINT flags, CPoint point)
{
    if (m_dragging) {
        if (m_exposedFrameTimer) { KillTimer(m_exposedFrameTimer); m_exposedFrameTimer = 0; }
        m_exposedFrameRenderDue = false;
        const auto releasedAt = GetTickCount64();
        const bool globeClick = m_globeOverviewMode && !m_lbuttonMoved &&
            std::hypot(static_cast<double>(point.x - m_lbuttonDownPoint.x),
                       static_cast<double>(point.y - m_lbuttonDownPoint.y)) <= 4.0;
        if (globeClick && m_context) {
            double lon = 0.0, lat = 0.0;
            if (nxScreenToGeo(m_context, point.x, point.y, &lon, &lat) == NX_OK) {
                m_globeHasSelection = true;
                m_globeSelectedLon = lon;
                m_globeSelectedLat = lat;
                CString msg;
                msg.Format(L"Globe target selected: LAT %.4f, LON %.4f (Enter: Open Chart Here)", lat, lon);
                SetStatus(msg);
            } else {
                SetStatus(L"Globe Overview: 지구본 영역 안쪽을 클릭해 위치를 선택하세요.");
            }
        } else if (m_context && point != m_lastPoint &&
            nxPanChart(m_context, point.x - m_lastPoint.x, point.y - m_lastPoint.y) == NX_OK &&
            ViewerTraceEnabled()) ++m_tracePanMoves;
        (void)EvaluateAutoPlanarProjection();
        m_dragging = false;
        ReleaseCapture();
        if (m_displayModeState != ViewerDisplayMode::S101_Only) SyncCameraToS57();
        KillTimer(kDragRefreshTimer);
        // If the current frame no longer covers the released viewport, render
        // the expanded canvas directly instead of flashing a nominal frame.
        m_expandFrameDue = true;
        m_frameDirty = true;
        ScheduleSceneReload(true);
        Invalidate(FALSE);
        UpdateWindow();
        UpdateNavigation();
        if (ViewerTraceEnabled()) {
            CString line;
            line.Format(L"drag_end gesture=%llu duration=%llu ms pan_moves=%u frame_presents=%u clipped=%u full_renders=%u present=%.1f render=%.1f ms scene_schedules=%u",
                m_traceGestureId, releasedAt - m_traceGestureStartedAt, m_tracePanMoves,
                m_traceFramePresents, m_traceClippedPresents, m_traceRenders,
                m_tracePresentUs / 1000.0, m_traceRenderUs / 1000.0, m_traceSceneSchedules);
            TraceViewer(line);
        }
    }
    CView::OnLButtonUp(flags, point);
}

void CS100ViewerView::OnCaptureChanged(CWnd* window)
{
    if (m_dragging && window != this) {
        m_dragging=false;
        KillTimer(kDragRefreshTimer);
        if(m_displayModeState!=ViewerDisplayMode::S101_Only)SyncCameraToS57();
        m_frameDirty=true;
        ScheduleSceneReload(true);
        Invalidate(FALSE);
    }
    CView::OnCaptureChanged(window);
}

void CS100ViewerView::OnCancelMode()
{
    StopZoomAnimation();
    if(GetCapture()==this)ReleaseCapture();
    CView::OnCancelMode();
}

void CS100ViewerView::OnRButtonUp(UINT flags, CPoint point)
{
    if (m_globeOverviewMode) {
        CView::OnRButtonUp(flags, point);
        return;
    }
    if (m_routeEditing) StartRouteValidation();
    else if (m_routeValidation || m_combinedRoutePending) SetStatus(L"Route check is still running. Press Esc to cancel it.");
    // Normal right-click does not query depth; D/F are separate shortcuts.
    CView::OnRButtonUp(flags, point);
}

void CS100ViewerView::OnMouseMove(UINT flags, CPoint point)
{
    const auto inputStarted=std::chrono::steady_clock::now();
    if(const auto* message=GetCurrentMessage();message && message->message==WM_MOUSEMOVE)
        RecordUiPhase(L"posted_mouse_queue_ms_coarse",double(DWORD(GetTickCount()-DWORD(GetMessageTime()))));
    // Use only this message's coordinates for pan. Mixing them with a later
    // GetCursorPos sample can make a queued mouse message pan backwards.
    // The message also carries the button state, so globe rotation does not
    // depend on a separate async-key query.
    if (m_dragging && (flags & MK_LBUTTON)) {
        if (!m_lbuttonMoved &&
            std::hypot(static_cast<double>(point.x - m_lbuttonDownPoint.x),
                       static_cast<double>(point.y - m_lbuttonDownPoint.y)) > 4.0) {
            m_lbuttonMoved = true;
        }
    }
    if (m_dragging && (flags & MK_LBUTTON) && ApplyDragPosition(point)) {
        // WM_PAINT has lower priority than a stream of mouse messages.
        Invalidate(FALSE);
        MSG nextMove{};
        const bool pendingMove=PeekMessage(&nextMove,GetSafeHwnd(),WM_MOUSEMOVE,WM_MOUSEMOVE,PM_NOREMOVE)!=FALSE;
        if(!pendingMove || GetTickCount64()-m_lastInputPaintAt>=16){
            m_lastInputPaintAt=GetTickCount64();UpdateWindow();UpdateNavigation();
        }
    }
    UpdatePointerCoordinates(m_dragging ? m_lastPoint : point);
    if(m_dragging){const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-inputStarted).count();RecordUiPhase(L"input_handler",ms);m_asyncMaximumInputMs=(std::max)(m_asyncMaximumInputMs,ms);if(ms>33)++m_asyncInputJank;}
    CView::OnMouseMove(flags, point);
}

bool CS100ViewerView::HandleDepthKey(UINT character,UINT flags,CPoint point)
{
    if(character!='D' && character!='F' && character!='G') return false;
    if(m_globeOverviewMode) return true;
    if(flags&0x4000u) return true; // Key autorepeat: one query per press.
    CRect client; GetClientRect(&client);
    if(!m_context || !client.PtInRect(point)) return true;
    if(character=='G')QueryS104Point(point);
    else if(character=='D') ShowSounding(point);
    else {
        double longitude=0,latitude=0;
        const auto status=nxScreenToGeo(m_context,point.x,point.y,&longitude,&latitude);
        if(status!=NX_OK) { SetStatus(Diagnostic(m_context,status)); return true; }
        QueueS102Depth(longitude,latitude);
        SetStatus(m_s102DepthStatus); Invalidate(FALSE);
    }
    return true;
}
void CS100ViewerView::OnKeyDown(UINT character,UINT repeatCount,UINT flags)
{
    if (character == 'P' && (GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_SHIFT) & 0x8000)) {
        CycleManualPlanarProjection();
        return;
    }
    if (character == 'A' && (GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_SHIFT) & 0x8000)) {
        ToggleAutoPlanarProjection();
        return;
    }
    if (character == 'G' && (GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_SHIFT) & 0x8000)) {
        OnGlobeOverview();
        return;
    }
    if (m_globeOverviewMode) {
        if (character == VK_RETURN) {
            OpenChartHere();
            return;
        }
        if (character == VK_ESCAPE) {
            CloseGlobeOverview();
            return;
        }
    }
    if(HandleViewerShortcut(character,flags))return;
    CView::OnKeyDown(character,repeatCount,flags);
}

void CS100ViewerView::OnTimer(UINT_PTR eventId)
{
    if (eventId == 30) { RunPolarDragSmoke(); return; }
    if (eventId == 31) { RunPolarAutoSmoke(); return; }
    if (eventId == 32) { RunPolarS102Smoke(); return; }
    if (eventId == 33) { RunPolarS104Smoke(); return; }
    if (eventId == 34) { RunPolarS111Smoke(); return; }
    if (eventId == 35) { RunGlobeViewModeSmoke(); return; }
    if (eventId == 21) { PollWaterLevelPreparation(); return; }
    if (eventId == 20) { RunLayerProfileSmoke(); return; }
    if (eventId == 19) { RunViewerChromeSmoke(); return; }
    if (eventId == 18) { RunNavigationIntegrationSmoke(); return; }
    if (eventId == 17) { PollCombinedRoute(); return; }
    if (eventId == 14) { RunS111Smoke(); return; }
    if (eventId == 11) { RunS104Smoke(); return; }
    if (eventId == 9) { RunS102Smoke(); return; }
    if (eventId == 10) { RunAlaskaSmoke(); return; }
    if (eventId == 29) { KillTimer(29); RunWipeInteractionSmoke(); return; }
    if (eventId == 12) { RunGpuPresentationSmoke(); return; }
    if (eventId == kDragBenchmarkTimer) {
        if (m_scenePreparation || m_renderedWidth == 0 || m_renderedWidth <= m_presentWidth) {
            SetTimer(kDragBenchmarkTimer, 500, nullptr);
            return;
        }
        KillTimer(eventId);
        if(wcsstr(GetCommandLineW(),L"--async-drag-smoke"))RunAsyncDragSmoke();else RunDragBenchmark();
        return;
    }
    if (eventId == kZoomAnimTimer) { OnZoomAnimTimer(); return; }
    if (eventId == kRoutePollTimer) { PollRouteValidation(); return; }
    if (eventId == kProgressRenderTimer) {
        KillTimer(eventId);
        m_progressRenderTimer = 0;
        if (m_scenePreparation && m_preparationHadProgressiveCommit) RedrawMap();
        return;
    }
    if (eventId == kExposedFrameTimer) {
        KillTimer(eventId);
        m_exposedFrameTimer = 0;
        if (m_dragging && m_context) {
            m_exposedFrameRenderDue = true;
            Invalidate(FALSE);
            UpdateWindow();
        }
        return;
    }
    if (eventId == kExpandFrameTimer) {
        KillTimer(eventId);
        m_expandFrameTimer = 0;
        if (m_dragging && GetTickCount64() - m_lastDragMoveAt < kDragRefreshDelayMilliseconds) {
            m_expandFrameTimer = SetTimer(kExpandFrameTimer, kExpandFrameDelayMilliseconds, nullptr);
            return;
        }
        if (!m_context || m_frameDirty || m_renderedWidth > m_viewWidth ||
            m_renderedHeight > m_viewHeight) return;
        m_expandFrameDue = true;
        m_frameDirty = true;
        Invalidate(FALSE);
        return;
    }
    if (eventId == kDragRefreshTimer) {
        KillTimer(eventId);
        // A synchronous paint may have delayed the next WM_MOUSEMOVE. The
        // cursor check is only an idle check; it never pans the map, so we do
        // not mix physical and queued coordinates in the drag calculation.
        if (m_dragging) {
            POINT cursor{};
            if (::GetCursorPos(&cursor) && ::ScreenToClient(GetSafeHwnd(), &cursor) &&
                CPoint(cursor) != m_lastPoint) {
                SetTimer(kDragRefreshTimer, kDragRefreshDelayMilliseconds, nullptr);
                return;
            }
        }
        if (m_dragging && GetTickCount64() - m_lastDragMoveAt >= kDragRefreshDelayMilliseconds) {
            const bool overscanLow = m_renderedWidth >= m_viewWidth && m_renderedHeight >= m_viewHeight &&
                (std::abs(m_frameOffset.x) > static_cast<int>((m_renderedWidth - m_viewWidth) / 4) ||
                 std::abs(m_frameOffset.y) > static_cast<int>((m_renderedHeight - m_viewHeight) / 4));
            if (overscanLow || m_frameDirty) {
                // Refill the surroundings in one paint after motion stops.
                // A nominal intermediate frame would be exhausted by the
                // next mouse move and cause repeated full renders.
                m_expandFrameDue = true;
                m_frameDirty = true;
                if (m_expandFrameTimer) { KillTimer(m_expandFrameTimer); m_expandFrameTimer = 0; }
            }
            if (m_frameDirty) {
                Invalidate(FALSE);
                UpdateWindow();
            }
        }
        if (m_dragging) ScheduleSceneReload();
        return;
    }
    if (eventId == kSceneReloadTimer) {
        KillTimer(eventId);
        m_sceneReloadTimer = 0;
        if (m_dragging && GetTickCount64() - m_lastDragMoveAt < kDragRefreshDelayMilliseconds) {
            SetTimer(kDragRefreshTimer, kDragRefreshDelayMilliseconds, nullptr);
            return;
        }
        const bool polarActive = IsPolarProjectionActive();
        NxGeoBounds view{}; view.struct_size = sizeof(view);
        uint32_t globe = 0;
        nxIsGlobeActive(m_context, &globe);
        const bool viewReady = !globe && (polarActive ||
            (nxGetViewBounds(m_context, &view) == NX_OK && IsChartLoadingView(view)));
        if (m_context && viewReady &&
            (m_expandScenePending || !m_sceneLoaded || NeedsSceneReload())) {
            uint32_t relevant = 0;
            if (m_scenePreparation &&
                nxIsViewportScenePreparationRelevant(m_context, m_scenePreparation, &relevant) == NX_OK && relevant) return;
            const NxResult result = BeginExchangeScenePreparation();
            if (result == NX_ERROR_BUSY) ScheduleSceneReload();
            else if (result != NX_OK) SetStatus(Diagnostic(m_context, result));
        }
        return;
    }
    if (eventId == kScenePollTimer) { PollExchangeScenePreparation(); return; }
    CView::OnTimer(eventId);
}

void CS100ViewerView::OnShowKorea()
{
    if (!m_context) return;
    NxGeoBounds korea{ sizeof(NxGeoBounds), 0, 120.0, 31.0, 134.0, 40.0 };
    if (nxSetViewBounds(m_context, &korea) != NX_OK) { SetStatus(L"Render World once before setting the map extent."); return; }
    ScheduleSceneReload();
    RedrawMap();
}

void CS100ViewerView::OnLoadScene()
{
    if (!m_context) return;
    if (m_sceneReloadTimer) { KillTimer(m_sceneReloadTimer); m_sceneReloadTimer = 0; }
    m_sceneScheduledAt = 0;
    const NxResult result = BeginExchangeScenePreparation(false);
    if (result != NX_OK) {
#ifdef _DEBUG
        SetStatus(Diagnostic(m_context, result) + L" - verify local data paths and development permit settings.");
#else
        SetStatus(Wide(nxGetResultMessage(result)) + L" - Release requires provider-trusted Part 15 signatures.");
#endif
    }
}

void CS100ViewerView::OnFitMap()
{
    if (m_context && nxFitChart(m_context) == NX_OK) {
        m_forceNominalRender = true;
        if (m_sceneReloadTimer) { KillTimer(m_sceneReloadTimer); m_sceneReloadTimer = 0; }
        UpdateNavigation(); RedrawMap();
    }
}

void CS100ViewerView::OnDisplayMode()
{
    if (!m_context) return;
    const uint32_t next = (m_displayMode + 1) % 3;
    const NxResult result = nxSetDisplayMode(m_context, next);
    if (result != NX_OK) { SetStatus(Diagnostic(m_context, result)); return; }
    if (m_strAdapter.IsInitialized() && !m_strAdapter.SetDisplayMode(static_cast<int>(next))) {
        nxSetDisplayMode(m_context,m_displayMode);
        m_strAdapter.SetDisplayMode(static_cast<int>(m_displayMode));
        SetStatus(L"Display mode update failed in S-57; previous mode restored.");
        return;
    }
    m_displayMode = next;
    if (m_strAdapter.IsInitialized()) {
        m_strAdapter.Invalidate();
    }
    const wchar_t* names[] = { L"Base", L"Standard", L"Other" };
    CString status;
    status.Format(L"Display mode: %s", names[next]);
    SetStatus(status);
    RedrawMap();
}

void CS100ViewerView::OnDisplayColor()
{
    if (!m_context) return;
    const uint32_t next = (m_palette + 1) % 3;
    if (m_sceneLoaded) {
        uint32_t fallbacks = 0;
        const NxResult result = nxSetPortrayalMode(m_context, 1, next, &fallbacks);
        if (result != NX_OK) { SetStatus(Diagnostic(m_context, result)); return; }
    }
    if (m_strAdapter.IsInitialized()) {
        const int targetColor=(next==1)?3:((next==2)?4:0);
        if (!m_strAdapter.SetDisplayColor(targetColor)) {
            uint32_t fallbacks=0;
            if(m_sceneLoaded)nxSetPortrayalMode(m_context,1,m_palette,&fallbacks);
            m_strAdapter.SetDisplayColor((m_palette==1)?3:((m_palette==2)?4:0));
            SetStatus(L"Display color update failed in S-57; previous palette restored.");
            return;
        }
    }
    m_palette = next;
    if (m_strAdapter.IsInitialized()) {
        // Map Viewer Color: Day(0) -> DAY_BRIGHT(0), Dusk(1) -> SUNSET(3), Night(2) -> NIGHT(4)
        int strColor = (next == 1) ? 3 : ((next == 2) ? 4 : 0);
        (void)strColor;
        m_strAdapter.Invalidate();
    }
    ResetS102Settings();
    const wchar_t* names[] = { L"Day", L"Dusk", L"Night" };
    CString status;
    status.Format(L"Display color: %s", names[next]);
    SetStatus(status);
    RedrawMap();
}

void CS100ViewerView::OnMainSetting()
{
    if (!m_context) return;
    CMainSetting dialog(this);
    NxResult result = nxGetDepthPortrayalSettings(m_context, &dialog.m_settings);
    if (result != NX_OK) { SetStatus(Diagnostic(m_context, result)); return; }
    const NxDepthPortrayalSettings previous = dialog.m_settings;
    if (dialog.DoModal() != IDOK) return;
    const auto& next = dialog.m_settings;
    if (next.four_shades == previous.four_shades &&
        next.safety_depth_meters == previous.safety_depth_meters &&
        next.shallow_contour_meters == previous.shallow_contour_meters &&
        next.safety_contour_meters == previous.safety_contour_meters &&
        next.deep_contour_meters == previous.deep_contour_meters) return;

    result = nxSetDepthPortrayalSettings(m_context, &next);
    if (result != NX_OK) { SetStatus(Diagnostic(m_context, result)); return; }
    ResetS102Settings();
    if (!SaveViewerView())
        AfxMessageBox(L"Depth setting was applied, but S100Viewer.settings could not be saved.", MB_ICONWARNING);
    RedrawMap();
    if (m_scenePreparation) {
        // The outstanding worker started with the previous portrayal settings.
        // Begin cancels it and starts a fresh preparation for this same viewport.
        result = BeginExchangeScenePreparation();
        if (result != NX_OK) SetStatus(Diagnostic(m_context, result));
    } else {
        CString status;
        status.Format(L"Depth portrayal: %u shades, safety depth %.1f m, safety contour %.1f m",
            next.four_shades ? 4u : 2u, next.safety_depth_meters, next.safety_contour_meters);
        SetStatus(status);
    }
}

void CS100ViewerView::OnUpdateMainSetting(CCmdUI* command)
{
    command->Enable(m_context != nullptr);
}

void CS100ViewerView::OnRouteCheck()
{
    if (!m_context) return;
    if (m_globeOverviewMode) {
        SetStatus(L"Globe Overview에서는 항로 편집을 사용할 수 없습니다.");
        return;
    }
    CancelRouteValidation();
    if (m_routeEditing) {
        m_routeEditing = false;
        ClearRouteOverlays();
        SetStatus(L"Route entry cancelled. Hover over the chart: D = S-101 depth, F = S-102 depth.");
    } else {
        ClearRouteOverlays();
        m_routeEditing = true;
        m_routeStatus = L"Route: left-click to add points, right-click to check (at least two), Esc to cancel. XTD 20 m; draught 4 m + UKC 1 m.";
        SetStatus(m_routeStatus);
        SetFocus();
        Invalidate(FALSE);
    }
}

void CS100ViewerView::OnUpdateRouteCheck(CCmdUI* command)
{
    command->SetCheck(m_routeEditing ? 1 : 0);
    command->Enable(m_context != nullptr && !m_globeOverviewMode);
}

void CS100ViewerView::OnScaleSelection()
{
    auto* mainFrame = DYNAMIC_DOWNCAST(CMainFrame, GetParentFrame());
    if (!m_context || !mainFrame) return;
    double scale = 0.0;
    if (!ParseScaleDenominator(mainFrame->GetRequestedScaleText(), scale)) {
        SetStatus(L"Select a numeric scale denominator, for example 100,000.");
        return;
    }
    const NxResult result = nxSetDisplayScale(m_context, scale);
    if (result != NX_OK) {
        SetStatus(Diagnostic(m_context, result));
        return;
    }
    ScheduleSceneReload();
    UpdateNavigation();
    RedrawMap();
    if (m_displayModeState != ViewerDisplayMode::S101_Only) {
        SyncCameraToS57();
    }
}

#ifdef _DEBUG
void CS100ViewerView::AssertValid() const { CView::AssertValid(); }
void CS100ViewerView::Dump(CDumpContext& dc) const { CView::Dump(dc); }
CS100ViewerDoc* CS100ViewerView::GetDocument() const
{
    ASSERT(m_pDocument->IsKindOf(RUNTIME_CLASS(CS100ViewerDoc)));
    return static_cast<CS100ViewerDoc*>(m_pDocument);
}
#endif

#include "ViewerChromeIntegration.inl"
#include "ViewerChromeSmoke.inl"
#include "ViewerNavigationIntegration.inl"
#include "S102ViewerIntegration.inl"

#include "S102ViewerSmoke.inl"

#include "AlaskaViewerSmoke.inl"
#include "PolarDragSmoke.inl"
#include "PolarAutoSmoke.inl"
#include "PolarS102Smoke.inl"
#include "PolarS104Smoke.inl"
#include "PolarS111Smoke.inl"
#include "GlobeOverviewIntegration.inl"
#include "GlobeViewModeSmoke.inl"

#include "S111ViewerIntegration.inl"
#include "S111ViewerSmoke.inl"
#include "S104ViewerIntegration.inl"
#include "S104ViewerSmoke.inl"


// ============================================================================
// Dual-Fuel & Rotation Implementation
// ============================================================================

void CS100ViewerView::GetActiveS101Viewport(CRect& outRect, uint32_t& outW, uint32_t& outH) const
{
    CRect client;
    GetClientRect(&client);
    if (client.Width() <= 0 || client.Height() <= 0) {
        outRect = CRect(0, 0, 0, 0);
        outW = 0;
        outH = 0;
        return;
    }

    switch (m_displayModeState) {
    case ViewerDisplayMode::S101_Only:
        outRect = client;
        outW = static_cast<uint32_t>(client.Width());
        outH = static_cast<uint32_t>(client.Height());
        break;
    case ViewerDisplayMode::DualFuel: {
        int halfW = client.Width() / 2;
        outRect = CRect(0, 0, halfW, client.Height());
        // Wipe Comparison: S101 renders full canvas W x H, clipped to left half [0, halfW)
        outW = static_cast<uint32_t>(client.Width());
        outH = static_cast<uint32_t>(client.Height());
        break;
    }
    case ViewerDisplayMode::S57_Only:
        outRect = CRect(0, 0, 0, 0);
        outW = 0;
        outH = 0;
        break;
    }
}

LRESULT CALLBACK CS100ViewerView::StrChildSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
{
    if (uMsg == WM_NCDESTROY) {
        ::RemoveWindowSubclass(hWnd, StrChildSubclassProc, uIdSubclass);
        return ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
    }
    HWND parentHwnd = reinterpret_cast<HWND>(dwRefData);
    if (!parentHwnd || !::IsWindow(parentHwnd)) {
        return ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
    }

    // Unified input routing: Forward mouse actions from S-57 child to Host View
    if (uMsg == WM_LBUTTONDOWN) {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        ::ClientToScreen(hWnd, &pt);
        ::ScreenToClient(parentHwnd, &pt);
        ::SendMessage(parentHwnd, WM_LBUTTONDOWN, wParam, MAKELPARAM(pt.x, pt.y));
        return 0; // Host captures and drives unified map interaction
    }
    if (uMsg == WM_MOUSEWHEEL) {
        ::SendMessage(parentHwnd, WM_MOUSEWHEEL, wParam, lParam);
        return 0;
    }
    if (uMsg == WM_RBUTTONDOWN || uMsg == WM_RBUTTONUP) {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        ::ClientToScreen(hWnd, &pt);
        ::ScreenToClient(parentHwnd, &pt);
        ::SendMessage(parentHwnd, uMsg, wParam, MAKELPARAM(pt.x, pt.y));
        return 0;
    }

    return ::DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

LRESULT CS100ViewerView::OnStrCameraChanged(WPARAM, LPARAM)
{
    if (m_displayModeState != ViewerDisplayMode::S101_Only) {
        SyncCameraToS101();
    }
    return 0;
}

static void WriteDualFuelLog(const wchar_t* msg) {
    wchar_t exePath[MAX_PATH] = { 0 };
    ::GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    fs::path dir = fs::path(exePath).parent_path();
    fs::path candidate1 = LR"(c:\Projects\[Private]\NEXORA\logs\viewer-dualfuel-rotation-20261106\viewer_dualfuel.log)";
    fs::path logPath = fs::exists(candidate1.parent_path()) ? candidate1 : (dir / L"viewer_dualfuel.log");

    FILE* fp = nullptr;
    if (_wfopen_s(&fp, logPath.c_str(), L"a, ccs=UTF-8") == 0 && fp) {
        fwprintf(fp, L"%s\n", msg);
        fclose(fp);
    }
}

bool CS100ViewerView::EnsureStrAdapter(CString& outErrorMessage)
{
    WriteDualFuelLog(L"[EnsureStrAdapter] Enter");
    if (m_strAdapter.IsInitialized()) {
        WriteDualFuelLog(L"[EnsureStrAdapter] Already initialized");
        return true;
    }

    wchar_t exePath[MAX_PATH] = { 0 };
    ::GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    const fs::path exeDir = fs::path(exePath).parent_path();

    // Respect configured projection root, otherwise fallback to exeDir / proj
    fs::path projDir = m_sources.projectionRoot;
    if (projDir.empty() || !fs::exists(projDir / L"proj.db")) {
        projDir = exeDir / L"proj";
    }
    if (fs::exists(projDir / L"proj.db")) {
        wchar_t existingProj[MAX_PATH] = { 0 };
        size_t len = 0;
        _wgetenv_s(&len, existingProj, MAX_PATH, L"PROJ_LIB");
        if (len == 0 || !fs::exists(fs::path(existingProj) / L"proj.db")) {
            _wputenv_s(L"PROJ_LIB", projDir.c_str());
            _wputenv_s(L"PROJ_DATA", projDir.c_str());
        }
    }

#ifdef _DEBUG
    constexpr auto defaultStrDll = L"../../STRLibrary/Debug/library/STRLib.dll";
#else
    constexpr auto defaultStrDll = L"../../STRLibrary/Release/library/STRLib.dll";
#endif
    fs::path dllPath = m_s57DllPath.empty() ? (exeDir / defaultStrDll) : m_s57DllPath;
    fs::path encDir = m_s57EncDataDir.empty() ? LR"(C:\STR\SMATRAN\ENCData)" : m_s57EncDataDir;
    fs::path progDir = m_s57ProgramDataDir.empty() ? LR"(C:\STR\SMATRAN\ProgramData)" : m_s57ProgramDataDir;

    try {
        if (dllPath.is_relative()) dllPath = fs::weakly_canonical(exeDir / dllPath);
        if (encDir.is_relative()) encDir = fs::weakly_canonical(exeDir / encDir);
        if (progDir.is_relative()) progDir = fs::weakly_canonical(exeDir / progDir);
    } catch (...) {}

    CRect rect;
    GetClientRect(&rect);
    int s101Width = rect.Width() / 2;
    int s57Width = rect.Width() - s101Width;

    std::wstring err;
    WriteDualFuelLog(L"[EnsureStrAdapter] Calling m_strAdapter.Initialize...");
    if (!m_strAdapter.Initialize(dllPath, encDir, progDir, m_hWnd, s101Width, 0, s57Width, rect.Height(), err)) {
        WriteDualFuelLog((L"[EnsureStrAdapter] Initialize FAILED: " + err).c_str());
        outErrorMessage = err.c_str();
        return false;
    }

    HWND strHwnd = m_strAdapter.GetViewHwnd();
    if (strHwnd && ::IsWindow(strHwnd)) {
        ::SetWindowSubclass(strHwnd, StrChildSubclassProc, 1001, reinterpret_cast<DWORD_PTR>(m_hWnd));
    }

    m_strAdapterInitialized = true;
    // Apply current display mode and color to STR
    int strColor = (m_palette == 1) ? 3 : ((m_palette == 2) ? 4 : 0);
    if (!m_strAdapter.SetDisplayMode(static_cast<int>(m_displayMode)) || !m_strAdapter.SetDisplayColor(strColor)) {
        outErrorMessage=L"S-57 display settings could not be applied.";
        m_strAdapter.Show(false);
        m_strAdapter.Shutdown();
        m_strAdapterInitialized=false;
        return false;
    }
    WriteDualFuelLog(L"[EnsureStrAdapter] Initialize SUCCESS!");
    return true;
}

void CS100ViewerView::EnsureStrClipHost()
{
    if (m_strClipHostHwnd && ::IsWindow(m_strClipHostHwnd)) return;
    CRect rect; GetClientRect(&rect);
    m_strClipHostHwnd = ::CreateWindowExW(
        0, L"STATIC", L"",
        WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_VISIBLE,
        0, 0, rect.Width(), rect.Height(),
        m_hWnd, nullptr, AfxGetInstanceHandle(), nullptr);
}

LRESULT CS100ViewerView::OnAsyncGpuPresented(WPARAM wParam, LPARAM)
{
    // Legacy queued notifications cannot adopt a frame. Present completion now
    // travels through OnAsyncFrameReady with its immutable snapshot and serial.
    (void)wParam;
    return 0;
}

void CS100ViewerView::UpdatePaneLayout()
{
    CRect rect;
    GetClientRect(&rect);
    int cx = rect.Width();
    int cy = rect.Height();
    if (cx <= 0 || cy <= 0) return;

    const int mode = static_cast<int>(m_displayModeState);
    if (m_paneLayoutWidth == cx && m_paneLayoutHeight == cy &&
        m_paneLayoutMode == mode && m_paneLayoutGpu == m_lastFrameWasGpu) return;
    m_paneLayoutWidth = cx; m_paneLayoutHeight = cy;
    m_paneLayoutMode = mode; m_paneLayoutGpu = m_lastFrameWasGpu;
    EnsureStrClipHost();

    const bool canShowGpu = m_lastFrameWasGpu && (m_displayModeState != ViewerDisplayMode::S57_Only);
    HWND strHwnd = m_strAdapter.GetViewHwnd();

    switch (m_displayModeState) {
    case ViewerDisplayMode::S101_Only:
        if (m_mapGpuHwnd && ::IsWindow(m_mapGpuHwnd)) {
            ::SetWindowRgn(m_mapGpuHwnd, nullptr, TRUE);
            if (canShowGpu) {
                ::SetWindowPos(m_mapGpuHwnd, nullptr, 0, 0, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            } else {
                ::ShowWindow(m_mapGpuHwnd, SW_HIDE);
            }
        }
        if (m_strClipHostHwnd && ::IsWindow(m_strClipHostHwnd)) {
            ::ShowWindow(m_strClipHostHwnd, SW_HIDE);
        }
        m_strAdapter.Show(false);
        break;

    case ViewerDisplayMode::DualFuel: {
        int s101W = cx / 2;
        int s57W = cx - s101W;

        // Wipe S101 GPU: Render full canvas cx x cy, clip visible region to left half [0, s101W)
        if (m_mapGpuHwnd && ::IsWindow(m_mapGpuHwnd)) {
            HRGN hRgn = ::CreateRectRgn(0, 0, s101W, cy);
            ::SetWindowRgn(m_mapGpuHwnd, hRgn, TRUE);
            ::SetWindowPos(m_mapGpuHwnd, nullptr, 0, 0, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE | (canShowGpu ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
        }

        // Wipe S57: Clip host sits at [s101W, 0, s57W, cy], child placed at local x = -s101W with full width cx
        if (m_strClipHostHwnd && ::IsWindow(m_strClipHostHwnd)) {
            ::SetWindowPos(m_strClipHostHwnd, nullptr, s101W, 0, s57W, cy, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            if (strHwnd && ::IsWindow(strHwnd)) {
                if (::GetParent(strHwnd) != m_strClipHostHwnd) {
                    ::SetParent(strHwnd, m_strClipHostHwnd);
                }
                m_strAdapter.SetBounds(-s101W, 0, cx, cy);
                m_strAdapter.Show(true);
            }
        }
        break;
    }

    case ViewerDisplayMode::S57_Only:
        if (m_mapGpuHwnd && ::IsWindow(m_mapGpuHwnd)) {
            ::ShowWindow(m_mapGpuHwnd, SW_HIDE);
        }
        if (m_strClipHostHwnd && ::IsWindow(m_strClipHostHwnd)) {
            ::SetWindowPos(m_strClipHostHwnd, nullptr, 0, 0, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            if (strHwnd && ::IsWindow(strHwnd)) {
                if (::GetParent(strHwnd) != m_strClipHostHwnd) {
                    ::SetParent(strHwnd, m_strClipHostHwnd);
                }
                m_strAdapter.SetBounds(0, 0, cx, cy);
                m_strAdapter.Show(true);
            }
        }
        break;
    }
    // Native chart children may have been created or shown above the HUD.
    RefreshViewerChrome();
}

void CS100ViewerView::SyncCameraToS57(bool invalidate)
{
    if (m_syncingCamera || !m_strAdapter.IsInitialized() || !m_context) return;
    uint32_t globeActiveFlag = 0;
    if (nxIsGlobeActive(m_context, &globeActiveFlag) == NX_OK && globeActiveFlag != 0) return;

    m_syncingCamera = true;
    CRect cl; GetClientRect(&cl);
    uint32_t fullW = (cl.Width() > 0) ? static_cast<uint32_t>(cl.Width()) : 800;
    uint32_t fullH = (cl.Height() > 0) ? static_cast<uint32_t>(cl.Height()) : 600;

    double lon = 0.0, lat = 0.0, scale = 0.0;
    if (nxScreenToGeo(m_context, static_cast<double>(fullW) * 0.5, static_cast<double>(fullH) * 0.5, &lon, &lat) == NX_OK &&
        nxGetDisplayScale(m_context, &scale) == NX_OK) {
        const double strFactor = StrScaleFactor(lat);
        const double requestedStrScale = scale * strFactor;
        const double boundedStrScale = std::clamp(requestedStrScale, kStrMinScale, kStrMaxScale);
        if (std::abs(boundedStrScale - requestedStrScale) > 1e-6) {
            nxSetDisplayScale(m_context, boundedStrScale / strFactor);
        }
        double oldLon=0.0, oldLat=0.0, rotation=0.0;
        const bool haveCenter=m_strAdapter.GetCenter(oldLon,oldLat);
        const int scaleValue=static_cast<int>(std::lround(boundedStrScale));
        (void)nxGetRotationDegrees(m_context,&rotation);
        bool changed=false;
        if (!haveCenter || std::abs(oldLon-lon)>1e-10 || std::abs(oldLat-lat)>1e-10) {
            m_strAdapter.SetCenter(lon,lat); changed=true;
        }
        if (m_strAdapter.GetScale()!=scaleValue) { m_strAdapter.SetScale(scaleValue); changed=true; }
        if (std::abs(m_strAdapter.GetRotate()-rotation)>1e-8) { m_strAdapter.SetRotate(rotation); changed=true; }
        if (invalidate && changed) {
            m_strAdapter.Invalidate();
        }
    }
    m_syncingCamera = false;
}

void CS100ViewerView::SyncCameraToS101()
{
    if (m_syncingCamera || !m_strAdapter.IsInitialized() || !m_context) return;
    m_syncingCamera = true;
    double lon = 0.0, lat = 0.0;
    if (m_strAdapter.GetCenter(lon, lat)) {
        int strScale = m_strAdapter.GetScale();
        double strRotate = m_strAdapter.GetRotate();
        nxSetViewCenter(m_context, lon, lat);
        const double boundedStrScale = std::clamp(static_cast<double>(strScale), kStrMinScale, kStrMaxScale);
        nxSetDisplayScale(m_context, boundedStrScale / StrScaleFactor(lat));
        if (strRotate >= 0.0 && strRotate < 360.0 && std::abs(strRotate - m_currentRotationDegrees) > 1e-4) {
            m_currentRotationDegrees = strRotate;
            nxSetRotationDegrees(m_context, m_currentRotationDegrees);
        }
        ScheduleSceneReload();
        UpdateNavigation();
        RedrawMap();
    }
    m_syncingCamera = false;
}

void CS100ViewerView::OnDualFuel()
{
    if (m_displayModeState == ViewerDisplayMode::S101_Only && m_context) {
        uint32_t globe = 0;
        if (m_globeOverviewMode || (nxIsGlobeActive(m_context, &globe) == NX_OK && globe)) {
            SetStatus(L"Globe Overview에서는 Dual Fuel을 사용할 수 없습니다. 먼저 Close Globe 또는 Open Chart Here로 평면 해도로 돌아가 주세요.");
            return;
        }
        if (IsPolarProjectionActive()) {
            SetStatus(L"극지(Polar UPS) 투영에서는 Dual Fuel을 사용할 수 없습니다. Mercator로 전환해 주세요.");
            return;
        }
    }

    WriteDualFuelLog(L"[OnDualFuel] Clicked");
    if (m_displayModeState == ViewerDisplayMode::S101_Only) {
        CString error;
        if (!EnsureStrAdapter(error)) {
            WriteDualFuelLog(error.GetString());
            AfxMessageBox(error, MB_OK | MB_ICONWARNING);
            return;
        }
    }

    OnCancelMode();
    ++m_layoutGeneration;
    if (m_asyncRender) m_asyncRender->Cancel();
    m_asyncRequestValid = false;

    switch (m_displayModeState) {
    case ViewerDisplayMode::S101_Only: {
        m_displayModeState = ViewerDisplayMode::DualFuel;
        UpdatePaneLayout();
        SyncCameraToS57();
        ScheduleSceneReload();
        RedrawMap();
        WriteDualFuelLog(L"[OnDualFuel] Transitioned to DualFuel");
        break;
    }
    case ViewerDisplayMode::DualFuel: {
        WriteDualFuelLog(L"[OnDualFuel] DualFuel -> S57_Only");
        m_displayModeState = ViewerDisplayMode::S57_Only;
        UpdatePaneLayout();
        SyncCameraToS57();
        Invalidate(FALSE);
        WriteDualFuelLog(L"[OnDualFuel] Transitioned to S57_Only");
        break;
    }
    case ViewerDisplayMode::S57_Only: {
        WriteDualFuelLog(L"[OnDualFuel] S57_Only -> S101_Only");
        m_displayModeState = ViewerDisplayMode::S101_Only;
        UpdatePaneLayout();
        ScheduleSceneReload();
        RedrawMap();
        WriteDualFuelLog(L"[OnDualFuel] Transitioned to S101_Only");
        break;
    }
    }
}

void CS100ViewerView::OnDisplayRotate()
{
    StopZoomAnimation();

    double currentEngineRot = m_currentRotationDegrees;
    if (m_context) {
        double engRot = 0.0;
        if (nxGetRotationDegrees(m_context, &engRot) == NX_OK) {
            currentEngineRot = engRot;
        }
    }

    CDisplayRotate dlg(this);
    dlg.SetInitialRotation(currentEngineRot);
    if (dlg.DoModal() == IDOK) {
        double newRot = dlg.GetRotationDegrees();
        if (std::abs(newRot - currentEngineRot) <= 1e-4) {
            return;
        }

        double prevRot = currentEngineRot;
        if (m_context) {
            NxResult nxRes = nxSetRotationDegrees(m_context, newRot);
            if (nxRes != NX_OK) {
                AfxMessageBox(L"NEXORA SDK 화면 회전 적용에 실패했습니다.", MB_OK | MB_ICONWARNING);
                return;
            }
        }

        if (m_strAdapter.IsInitialized()) {
            if (!m_strAdapter.SetRotate(newRot)) {
                if (m_context) {
                    nxSetRotationDegrees(m_context, prevRot);
                }
                AfxMessageBox(L"S-57 엔진 화면 회전 적용에 실패하여 이전 각도로 복구합니다.", MB_OK | MB_ICONWARNING);
                return;
            }
            m_strAdapter.Invalidate();
        }

        m_currentRotationDegrees = newRot;
        (void)EvaluateAutoPlanarProjection();
        ScheduleSceneReload();
        RedrawMap();
    }
}

void CS100ViewerView::OnUpdateDisplayRotate(CCmdUI* command)
{
    if (command) {
        command->Enable(TRUE);
    }
}
