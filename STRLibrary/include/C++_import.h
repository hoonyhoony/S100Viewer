#pragma once
#include <Windows.h>

// Public route validation types; keep in sync with STRLib/RouteValidationTypes.h.
struct RouteWaypoint
{
    double latitude, longitude, speedKnots, portXtdMeters, starboardXtdMeters;
};

struct VesselSafetyProfile
{
    double draughtMeters, staticUkcMeters, dynamicUkcMeters, safetyDepthMeters;
    double defaultPortXtdMeters, defaultStarboardXtdMeters;
};

struct RouteValidationOptions
{
    int inspectDepthAreas, inspectLandAreas, inspectCoverage;
};

enum RouteValidationStatus
{
    ROUTE_VALIDATION_SAFE = 0, ROUTE_VALIDATION_WARNING = 1,
    ROUTE_VALIDATION_DANGER = 2, ROUTE_VALIDATION_UNKNOWN = 3,
    ROUTE_VALIDATION_ERROR = 4
};

enum RouteValidationRule
{
    ROUTE_RULE_LAND_INTERSECTION = 1, ROUTE_RULE_COASTLINE_INTERSECTION = 2,
    ROUTE_RULE_INSUFFICIENT_DEPTH_AREA = 3, ROUTE_RULE_DEPTH_AREA_UNCERTAIN = 4,
    ROUTE_RULE_COVERAGE_MISSING = 5, ROUTE_RULE_CHART_UNAVAILABLE = 6
};

struct RouteValidationIssue
{
    int severity, rule, legIndex, featureObjectCode;
    __int64 featureId;
    double latitude, longitude, requiredDepthMeters, observedDepthMeters;
    wchar_t cellName[64];
};

struct RouteValidationSummary
{
    int overallStatus, checkedCellCount, issueCount;
    double requiredDepthMeters;
};

// Device-space coordinate.
struct DevicePoint {
    int x;
    int y;
};

// World-space coordinate.
struct WorldPoint {
    double x;
    double y;
};

// Chart metadata returned by SearchChart.
struct ChartInfo {
    const wchar_t* fileName;
    const wchar_t* encKey;
    const wchar_t* chartType;
    const wchar_t* filePath;
};

// Higher-scale chart metadata.
struct CellData
{
	double minLat, minLon, maxLat, maxLon;
	int level;
	const wchar_t* name;
};

struct DepthPresentationSettings
{
	double safetyDepth;
	double shallowContour;
	double safetyContour;
	double deepContour;
	int twoShades;
};

// Color-table selection.
enum DISPLAYCOLOR {
    DAY_BRIGHT = 0,
    DAY_WHITEBACK,
    DAY_BLACKBACK,
    SUNSET,
    NIGHT,
    NIGHT_BRIGHT
};

// Display-detail selection.
enum DISPLAYMODE {
    BASE = 0,
    STANDARD,
    ALL
};

// Mouse interaction mode.
enum MOUSEMODE {
    Default = 0,
    Distance,
    Area
};

// Forward declaration of the native ENC instance.
class ENC;
class CDC; // Only required when calling the MFC-specific drawing API.
using NativeMapPointPickCallback = void(__cdecl*)(double latitude, double longitude);

#define ENC_DECLSPEC __declspec(dllimport)

extern "C" {

    // ENC instance lifetime and initialization.
    ENC_DECLSPEC ENC* CreateClass();
    ENC_DECLSPEC void DeleteClass(ENC* obj);

    // 0 valid, 1 dongle unavailable, 2 Feature 1 unavailable, 3 HASP error.
    ENC_DECLSPEC int GetENCLicenseState(ENC* obj);
    // Raw Sentinel HASP status from the latest license check.
    ENC_DECLSPEC int GetENCLastHaspStatus(ENC* obj);
    ENC_DECLSPEC bool SetEncChartDir(ENC* obj, const wchar_t* path);
    ENC_DECLSPEC bool SetProgramDataDir(ENC* obj, const wchar_t* path);
    ENC_DECLSPEC bool InitializeENC(ENC* obj, int width, int height);
    ENC_DECLSPEC bool CreateENCNativeView(ENC* obj, HWND parentHwnd, int x, int y, int width, int height, HWND* outViewHwnd);
    ENC_DECLSPEC bool SetENCNativeViewBounds(ENC* obj, int x, int y, int width, int height);
    ENC_DECLSPEC void InvalidateENCNativeView(ENC* obj, bool fullRefresh = true);
    ENC_DECLSPEC void DestroyENCNativeView(ENC* obj);
    ENC_DECLSPEC bool BeginENCNativeMapPointPick(ENC* obj, NativeMapPointPickCallback callback);
    ENC_DECLSPEC void CancelENCNativeMapPointPick(ENC* obj);
    // Registers a persistent WGS84 callback for native-map right clicks; pass nullptr to clear it.
    ENC_DECLSPEC void SetENCNativeMapRightClickCallback(ENC* obj, NativeMapPointPickCallback callback);

    ENC_DECLSPEC HBITMAP DrawMapForMFC(ENC* obj, CDC* pDC, int width, int height, bool isAll = false);
    
    ENC_DECLSPEC void LMouseDown(ENC* obj, DevicePoint p);
    ENC_DECLSPEC void LMouseUp(ENC* obj, DevicePoint p);
    ENC_DECLSPEC void RMouseDown(ENC* obj, DevicePoint p);
    ENC_DECLSPEC void RMouseUp(ENC* obj, DevicePoint p);
    ENC_DECLSPEC void MouseMove(ENC* obj, DevicePoint p);
    ENC_DECLSPEC void MouseWheel(ENC* obj, DevicePoint p, int zDelta);

    ENC_DECLSPEC void MoveMapWorld(ENC* obj, WorldPoint p);
    ENC_DECLSPEC void MoveMapDevice(ENC* obj, DevicePoint p);

    ENC_DECLSPEC WorldPoint GetMapCenter(ENC* obj);
    ENC_DECLSPEC WorldPoint GetWorldPoint(ENC* obj, DevicePoint p);
    ENC_DECLSPEC DevicePoint GetDevicePoint(ENC* obj, WorldPoint p);

    // Returns the selected DEPARE DRVAL1/DRVAL2 pair plus the nearest SOUNDG observation.
    // Individual unavailable output values are NaN; false means no ENC coverage at the point.
    // The nearest SOUNDG distance is expressed in metres.
    ENC_DECLSPEC bool GetDepth(ENC* obj, WorldPoint p, double* outMinimumDepthMeters,
        double* outMaximumDepthMeters, double* outNearestSoundingDepthMeters,
        double* outNearestSoundingDistanceMeters);
    ENC_DECLSPEC bool SetRotate(ENC* obj, double rotate);
    ENC_DECLSPEC double GetRotate(ENC* obj);
    ENC_DECLSPEC bool SetScale(ENC* obj, int scale);
    ENC_DECLSPEC int GetScale(ENC* obj);

    ENC_DECLSPEC bool SetDisplayColor(ENC* obj, DISPLAYCOLOR color);
    ENC_DECLSPEC bool SetDisplayMode(ENC* obj, DISPLAYMODE mode);
    ENC_DECLSPEC DISPLAYCOLOR GetDisplayColor(ENC* obj);
    ENC_DECLSPEC DISPLAYMODE GetDisplayMode(ENC* obj);
    ENC_DECLSPEC bool GetDepthPresentationSettings(ENC* obj, DepthPresentationSettings* outSettings);
    ENC_DECLSPEC bool SetDepthPresentationSettings(ENC* obj, const DepthPresentationSettings* settings);

    ENC_DECLSPEC double GetDistance(ENC* obj, WorldPoint start, WorldPoint end);
    ENC_DECLSPEC double GetBearing(ENC* obj, WorldPoint start, WorldPoint end);
    ENC_DECLSPEC double GetArea(ENC* obj, const WorldPoint* pts, int count);
    ENC_DECLSPEC WorldPoint GetDestination(ENC* obj, WorldPoint start, double distance, double bearing);

    ENC_DECLSPEC void SetMouseMode(ENC* obj, MOUSEMODE mode);
    ENC_DECLSPEC void EndDrawMeasure(ENC* obj);
    ENC_DECLSPEC void ClearMeasure(ENC* obj);

    // ---> ENC Chart Update
    ENC_DECLSPEC const wchar_t* GenerationPermit(ENC* obj);
    // bInternal=true generates a permit for the internal fixed hardware ID.
    ENC_DECLSPEC const wchar_t* GenerationPermitEx(ENC* obj, bool bInternal = false);
    ENC_DECLSPEC void SearchChart(ENC* obj, const wchar_t* src, const wchar_t* dst, const wchar_t* cellPermit);
    ENC_DECLSPEC void GetChartInfo(ENC* obj, ChartInfo** outArray, int* outCount);
    ENC_DECLSPEC bool DecryptChart(ENC* obj);
    ENC_DECLSPEC bool DecryptSelectedCharts(ENC* obj, const wchar_t* const* cellNames, int cellCount);
	// Returns the detailed reason for the most recent decrypt/KRS conversion failure.
	ENC_DECLSPEC const wchar_t* GetLastDecryptError(ENC* obj);

    // Read-only ENC route safety validation.
    ENC_DECLSPEC bool ValidateRoute(ENC* obj, const RouteWaypoint* waypoints, int waypointCount,
        const VesselSafetyProfile* vessel, const RouteValidationOptions* options,
        RouteValidationSummary* outSummary, RouteValidationIssue** outIssues, int* outIssueCount);
    ENC_DECLSPEC void FreeRouteValidationIssues(ENC* obj, RouteValidationIssue* issues, int issueCount);
    ENC_DECLSPEC const wchar_t* GetLastRouteValidationError(ENC* obj);

    // ---> ENC Lv Up Chart
    ENC_DECLSPEC void GetUpLvChart(ENC* obj, int levelIdx, CellData** outArray, int* outCount);
    ENC_DECLSPEC void FreeUpLvChart(ENC* obj, CellData* arr, int count);
    ENC_DECLSPEC void DrawUpLvChart(ENC* obj, const wchar_t* cellName);
    ENC_DECLSPEC void EraseUpLvChart(ENC* obj, const wchar_t* cellName);
    ENC_DECLSPEC void ClearUpLvChart(ENC* obj);
}
