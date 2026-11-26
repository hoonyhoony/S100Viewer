#pragma once

#include <filesystem>
#include <cstdint>
#include <vector>
#include <map>
#include <string>
#include <nexora.h>
#include "S102ViewerLayer.h"
#include "S101ViewerRenderWorker.h"
#include "S104ViewerLayer.h"
#include "S111ViewerLayer.h"
#include "S104ViewerDialog.h"
#include "ViewerSourcePaths.h"
#include "ViewerChrome.h"
#include <deque>
#include "ViewerNavigationIntegration.h"
#include "ViewerWaterLevelPreparation.h"
#include "StrRuntimeAdapter.h"
#include "CDisplayRotate.h"

enum class ViewerDisplayMode {
    S101_Only = 0,
    DualFuel = 1,
    S57_Only = 2
};
#include <nexora_navigation.h>

class CS100ViewerDoc;

class CS100ViewerView : public CView
{
protected:
    CS100ViewerView() noexcept;
    DECLARE_DYNCREATE(CS100ViewerView)

public:
    virtual ~CS100ViewerView();
    virtual void OnDraw(CDC* pDC);
    virtual void OnInitialUpdate();
    virtual BOOL PreCreateWindow(CREATESTRUCT& cs);
    CS100ViewerDoc* GetDocument() const;
#ifdef _DEBUG
    virtual void AssertValid() const;
    virtual void Dump(CDumpContext& dc) const;
#endif

protected:
    std::unique_ptr<S101ViewerRenderWorker> m_asyncRender;
    NxRenderSnapshotInfo m_asyncSubmitted{sizeof(m_asyncSubmitted)};
    bool m_asyncRequestValid=false,m_asyncSubmittedFull=false,m_asyncSubmittedGpu=false;
    uint32_t m_asyncSubmittedCanvasW=0,m_asyncSubmittedCanvasH=0;
    uint64_t m_asyncSerial=0,m_asyncAccepted=0,m_asyncDiscarded=0,m_asyncInputJank=0,m_asyncPublishJank=0;
    double m_asyncMaximumInputMs=0,m_asyncMaximumPublishMs=0;
    bool QueueAsyncFrame(uint32_t width,uint32_t height);
    afx_msg LRESULT OnAsyncFrameReady(WPARAM,LPARAM);
    void RunAsyncDragSmoke();
    std::unique_ptr<S111ViewerLayer> m_s111Worker;
    bool m_s111Enabled=false,m_s111HasFocus=false,m_s111PointPending=false;
    uint32_t m_s111Flags=0,m_s111Drawn=0;uint64_t m_s111Serial=0;size_t m_s111TimeIndex=0;
    double m_s111FocusX=0,m_s111FocusY=0;CString m_s111Status;
    std::vector<int64_t> m_s111Times;std::vector<double> m_s111Signature;
    std::vector<NxS111Current> m_s111Values;
    std::vector<double> m_s111QueryCameraKey,m_s111ArrowView;
    std::vector<CPoint> m_s111ArrowSegments;
    uint64_t m_s111ValuesRevision=0,m_s111ArrowRevision=0,m_s111ProjectionBuilds=0;
    CRect ViewerCurrentPanelRect(const CRect&) const;
    uint64_t m_s102CompositionDeferred=0;
    double m_s102MaximumGateWait=0,m_s111MaximumGateWait=0,m_s111MaximumWork=0;
    afx_msg void OnS111Toggle();afx_msg void OnS111Previous();afx_msg void OnS111Next();afx_msg void OnS111Move();
    afx_msg LRESULT OnS111Ready(WPARAM,LPARAM);
    void RunS111Smoke();
    void QueueS111(const CRect&,bool point=false,CPoint cursor=CPoint());void DrawS111(CDC*,const CRect&);
    std::unique_ptr<S104ViewerLayer> m_s104Worker;
    std::unique_ptr<CS104ViewerDialog> m_s104Dialog;
    std::vector<S104ViewerDataset> m_s104Datasets;
    std::vector<int64_t> m_s104Times;
    uint64_t m_s104Serial=0;
    int64_t m_s104Time=0,m_savedS104Time=0;
    bool m_s104CurrentTime=false;
    uint32_t m_s104RangeHours=0;
    bool m_s104Adjust=false,m_s104Strict=false,m_s104Map=false;
    uint64_t m_s104ForecastGeneration=0;
    NxResult m_s104AdjustmentStatus=NX_ERROR_NOT_READY;
    NxS104DepthAdjustment m_s104Adjustment{sizeof(NxS104DepthAdjustment)};
    bool m_s104AllowUnsigned=false,m_s104Ready=false,m_s104Pending=false,m_s104HasPoint=false;
    double m_s104Longitude=0,m_s104Latitude=0;
    int m_s104DatasetChoice=0,m_s104SmokeStep=0;
    int m_gpuSmokeStep=0;
    ULONGLONG m_gpuSmokeDeadline=0;
    ULONGLONG m_s104SmokeDeadline=0;
    bool m_s104SmokeSave=false;
    std::filesystem::path m_s104SmokeRoot;
    CString m_s104Status;
    NxResult m_s104LastStatus=NX_ERROR_NOT_READY;
    NxS104WaterLevel m_s104LastValue{sizeof(NxS104WaterLevel)};
    afx_msg void OnS104Window();
    void ShowS104(bool toggle=true);
    void ReloadS104();
    void RebuildS104Times();
    void QueueS104(double longitude,double latitude);
    void QueryS104Point(CPoint point);
    void CloseS104();
    void RunS104Smoke();
    afx_msg LRESULT OnS104Ready(WPARAM,LPARAM);
    afx_msg LRESULT OnS104Action(WPARAM,LPARAM);

    int m_s102SmokeStep = 0;
    ULONGLONG m_s102SmokeDeadline = 0;
    std::vector<unsigned char> m_s102SmokeReference;
    void RunS102Smoke();
    void RunAlaskaSmoke();
    int m_alaskaSmokeStep=0;
    ULONGLONG m_alaskaSmokeDeadline=0,m_alaskaSmokeScene=0;
    bool m_s102Enabled = false;
    uint64_t m_s102Epoch = 1, m_s102Serial = 0;
    bool m_s102RequestValid = false;
    NxS102PlanarRenderView m_s102Submitted{sizeof(NxS102PlanarRenderView)};
    std::unique_ptr<S102ViewerLayer> m_s102Worker;
    std::unique_ptr<S102ViewerLayer::Result> m_s102Frame;
    CString m_s102Status;
    CString m_s102CompositionStatus;
    uint64_t m_s102BaseRevision=0,m_s102CachedBaseRevision=0,m_s102CachedScene=0;
    uint64_t m_s102CachedEpoch=0,m_s102CachedSerial=0;
    uint64_t m_s102CompositeHits=0,m_s102CompositeMisses=0;
    bool m_s102CompositeValid=false;
    std::unique_ptr<ViewerWaterLevelPreparation> m_wlaWorker;
    std::shared_ptr<ViewerWaterLevelPreparation::Job> m_wlaJob;
    bool m_wlaCommitted=false,m_wlaFailed=false;NxWaterLevelPortrayalReport m_wlaReport{sizeof(m_wlaReport)};
    uint64_t m_wlaScene=0,m_wlaEpoch=0,m_wlaLow=0,m_wlaHigh=0;
    NxWaterLevelPreparationInfo m_wlaLastInfo{sizeof(m_wlaLastInfo)};
    double m_wlaMaxCaptureMs=0,m_wlaMaxCommitMs=0,m_wlaMaxWorkMs=0;
    bool EnsureWaterLevelPortrayal(const std::shared_ptr<S102ViewerSurface>&,NxWaterLevelPortrayalReport&);
    void PollWaterLevelPreparation();void CancelWaterLevelPreparation();
    NxS102PlanarRenderView m_s102CompositeView{sizeof(NxS102PlanarRenderView)};
    std::vector<unsigned char> m_s102CompositePixels;
    CString m_s102CompositeStatus;
    uint64_t m_depthQuerySerial=0;
    UINT m_depthSource=0;
    bool m_depthPanelVisible=false,m_s102DepthPending=false;
    double m_depthLongitude=0,m_depthLatitude=0;
    CString m_s101DepthStatus,m_s102DepthStatus;
    NxResult m_lastS102DepthStatus=NX_ERROR_NOT_READY;
    NxS102DepthInfo m_lastS102Depth{sizeof(NxS102DepthInfo)};
    bool EnsureS102Worker();
    void QueueS102Depth(double longitude,double latitude);
    CString WaterLevelDepthText(double longitude,double latitude) const;
    void DrawDepthPanel(CDC* dc,const CRect& viewport);
    void CloseS102();
    void ResetS102Settings();
    void QueueS102(uint32_t viewportWidth,uint32_t viewportHeight,uint32_t canvasWidth,uint32_t canvasHeight);
    void BlendS102(uint32_t width,uint32_t height);
    void DrawS102Panel(CDC* dc,const CRect& viewport);
    afx_msg void OnToggleS102();
    afx_msg void OnS102Alaska();
    afx_msg void OnUpdateS102(CCmdUI* command);
    afx_msg LRESULT OnS102Ready(WPARAM,LPARAM);

    NxContext m_context = nullptr;
    ViewerSourcePaths m_sources;
    bool m_s101Protected=true;
    NxResult RegisterS101Sources();
    void ConfigureRegisteredRequest(NxExchangeSceneOptions& options) const;
    static NxResult NX_CALL SourceCredentialCallback(void*,uint32_t,char*,uint32_t,uint32_t*);
    uint32_t S101SourceFlags() const;
    std::filesystem::path m_worldShp;
    std::filesystem::path m_settingsPath;
    std::filesystem::path m_preparedCacheDirectory;
    double m_savedLatitude = 0.0, m_savedLongitude = 0.0, m_savedScale = 0.0;
    bool m_hasSavedView = false;
    NxDepthPortrayalSettings m_savedDepthSettings{ sizeof(NxDepthPortrayalSettings) };
    bool m_hasSavedDepthSettings = false;
    bool m_initialViewPending = false;
    uint32_t m_preparedCacheMaximumMebibytes = 2048;
    bool m_preparedCacheEnabled = true;
    // The worker also retains this immutable result for strip reuse. Never move
    // pixels out of it or remove const to steal a buffer still read by the worker.
    std::shared_ptr<const S101ViewerRenderWorker::Result> m_asyncFront;
    const std::vector<unsigned char>& FramePixels() const noexcept {return m_asyncFront?m_asyncFront->pixels:m_pixels;}
    HWND m_mapGpuHwnd = nullptr;
    std::string m_renderBackend = "bgra";
    bool m_lastFrameWasGpu = false;
    HWND EnsureGpuChildWindow();
    bool GpuPresentationRequested() const noexcept;
    bool HasActiveFrame() const noexcept { return !FramePixels().empty() || (m_asyncFront && m_asyncFront->gpu_presented); }
    struct UiSamples {std::vector<double> milliseconds;uint64_t calls=0,jank=0;double maximum=0;};
    std::map<std::wstring,UiSamples> m_uiSamples;
    void RecordUiPhase(const wchar_t* name,double milliseconds) noexcept;
    struct UiScope {
        CS100ViewerView& view;const wchar_t* name;std::chrono::steady_clock::time_point start=std::chrono::steady_clock::now();
        ~UiScope(){view.RecordUiPhase(name,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());}
    };
    template<class Action> auto MeasureUi(const wchar_t* name,Action action)->decltype(action()) {UiScope scope{*this,name};return action();}
    std::vector<unsigned char> m_pixels;
    std::vector<unsigned char> m_refillScratch;
    int m_benchmarkRefillCount = 0;
    double m_benchmarkRefillAllocMs = 0.0;
    double m_benchmarkRefillCopyMs = 0.0;
    double m_benchmarkRefillPatchMs = 0.0;
    double m_benchmarkRefillTotalMs = 0.0;
    std::vector<std::chrono::steady_clock::time_point> m_benchmarkPresentTimes;
    std::vector<double> m_benchmarkPresentDurations;
    std::vector<double> m_benchmarkRefillDurations;
    HDC m_presentDC = nullptr;
    HBITMAP m_presentBitmap = nullptr;
    HGDIOBJ m_presentOldBitmap = nullptr;
    unsigned char* m_presentBits = nullptr;
    uint32_t m_presentWidth = 0, m_presentHeight = 0;
    HDC m_canvasDC = nullptr;
    HBITMAP m_canvasBitmap = nullptr;
    HGDIOBJ m_canvasOldBitmap = nullptr;
    unsigned char* m_canvasBits = nullptr;
    uint32_t m_canvasWidth = 0, m_canvasHeight = 0;
    uint64_t m_canvasRevision=0,m_canvasUploads=0,m_canvasUploadBytes=0;
    bool UpdateCanvasBitmap(uint32_t width, uint32_t height, const unsigned char* pixels);
    ULONGLONG m_lastInputPaintAt=0;
    uint64_t m_zoomFlashCount = 0;
    uint64_t m_zoomPreviewPresents = 0;
    bool m_zoomAnimating = false;
    double m_zoomStartScale = 0.0;
    double m_zoomTargetScale = 0.0;
    ULONGLONG m_zoomAnimStartTick = 0;
    ULONGLONG m_zoomAnimDurationMs = 150;
    bool m_zoomHasAnchor = false;
    CPoint m_zoomAnchorClient{ 0, 0 };
    double m_zoomAnchorLon = 0.0, m_zoomAnchorLat = 0.0;
    void StartZoomAnimation(short delta, CPoint clientPoint);
    void OnZoomAnimTimer();
    void StopZoomAnimation();
    uint32_t m_renderedWidth = 0, m_renderedHeight = 0;
    uint32_t m_viewWidth = 0, m_viewHeight = 0;
    NxGeoBounds m_frameBounds{ sizeof(NxGeoBounds) };
    bool m_frameGlobeActive = false;
    double m_frameRotation = 0.0;
    double m_lastRenderMilliseconds = 0.0;
    CPoint m_frameOffset{};
    CPoint m_lastPoint{};
    ULONGLONG m_lastDragMoveAt = 0;
    bool m_frameDirty = true;
    bool m_forceNominalRender = false;
    bool m_expandFrameDue = false;
    UINT_PTR m_expandFrameTimer = 0;
    UINT_PTR m_exposedFrameTimer = 0;
    ULONGLONG m_lastExposedFrameRenderAt = 0;
    bool m_exposedFrameRenderDue = false;
    bool m_dragging = false;
    bool m_sceneLoaded = false;
    uint32_t m_displayMode = 0;
    uint32_t m_palette = 0;
    uint32_t m_preparationPalette = 0;
    bool m_sceneProgressive = false;
    bool m_preparationHadProgressiveCommit = false;
    uint32_t m_sceneCellLimit = 32;
    bool m_expandScenePending = false;
    UINT_PTR m_sceneReloadTimer = 0;
    UINT_PTR m_scenePollTimer = 0;
    NxScenePreparation m_scenePreparation = nullptr;
    NxGeoBounds m_preparingSceneView{ sizeof(NxGeoBounds) };
    double m_preparingSceneScale = 0.0;
    bool m_preparingPolarActive = false;
    NxPlanarCameraInfo m_preparingPolarCamera{ sizeof(NxPlanarCameraInfo) };
    NxGeoBounds m_loadedSceneView{ sizeof(NxGeoBounds) };
    double m_loadedSceneScale = 0.0;
    bool m_loadedPolarActive = false;
    NxPlanarCameraInfo m_loadedPolarCamera{ sizeof(NxPlanarCameraInfo) };
    enum class ViewerProjectionPolicy { Auto = 0, ManualMercator = 1, ManualPolarNorth = 2, ManualPolarSouth = 3 };
    ViewerProjectionPolicy m_projectionPolicy = ViewerProjectionPolicy::ManualMercator;
    bool IsPolarProjectionActive(NxPlanarCameraInfo* outCamera = nullptr) const;
    bool SwitchPlanarProjection(uint32_t targetProjection, bool skipReload = false);
    bool EvaluateAutoPlanarProjection(bool deferReload = false);
    void ResetProjectionPresentation();
    void CycleManualPlanarProjection();
    void ToggleAutoPlanarProjection();
    uint32_t m_autoTransitionCount = 0;
    ULONGLONG m_lastProjectionSwitchAt = 0;
    bool m_firstFrameAfterSwitchPending = false;
    double m_lastSwitchFnMs = 0.0;
    double m_lastSwitchToFirstFrameMs = 0.0;
    double m_maxSwitchUiStallMs = 0.0;
    int m_polarDragSmokeStep = 0;
    ULONGLONG m_polarDragSmokeDeadline = 0;
    uint64_t m_polarDragSmokeScene = 0;
    void RunPolarDragSmoke();
    int m_polarAutoSmokeStep = 0;
    ULONGLONG m_polarAutoSmokeDeadline = 0;
    void RunPolarAutoSmoke();
    int m_polarS102SmokeStep = 0;
    ULONGLONG m_polarS102SmokeDeadline = 0;
    std::vector<unsigned char> m_polarS102BaseSnapshot;
    void RunPolarS102Smoke();
    int m_polarS104SmokeStep = 0;
    ULONGLONG m_polarS104SmokeDeadline = 0;
    uint64_t m_polarS104T1Hash = 0;
    std::vector<unsigned char> m_polarS104T1Snapshot;
    void RunPolarS104Smoke();
    int m_polarS111SmokeStep = 0;
    ULONGLONG m_polarS111SmokeDeadline = 0;
    void RunPolarS111Smoke();

    // Explicit Globe Overview state (separated from flat Chart View)
    struct SavedPlanarCamera {
        bool valid = false;
        uint32_t projection_type = NX_PROJECTION_MERCATOR;
        double center_longitude_degrees = 0.0;
        double center_latitude_degrees = 0.0;
        double display_scale = 0.0;
        double rotation_degrees = 0.0;
    };
    bool m_globeOverviewMode = false;
    bool m_globeSmokeAllowSave = false;
    SavedPlanarCamera m_preGlobeCamera{};
    bool m_globeHasSelection = false;
    double m_globeSelectedLon = 0.0;
    double m_globeSelectedLat = 0.0;
    CPoint m_lbuttonDownPoint{ 0, 0 };
    bool m_lbuttonMoved = false;
    bool OpenGlobeOverview();
    bool CloseGlobeOverview();
    bool OpenChartHere(double requestedScale = 700000.0);
    double ComputeOpenChartHereRotation(double globeCenterLonDeg, double globeCenterLatDeg,
        double globeRotationDeg, double targetLonDeg, double targetLatDeg, uint32_t targetProjection) const;
    void DrawGlobeOverviewHud(CDC* dc, const CRect& viewport);
    void RunGlobeViewModeSmoke();
    afx_msg void OnGlobeOverview();
    afx_msg void OnUpdateGlobeOverview(CCmdUI* command);
    afx_msg void OnOpenChartHere();
    afx_msg void OnUpdateOpenChartHere(CCmdUI* command);
    afx_msg void OnCloseGlobe();
    afx_msg void OnUpdateCloseGlobe(CCmdUI* command);
    ULONGLONG m_sceneScheduledAt = 0;
    ULONGLONG m_sceneFlowStartedAt = 0;
    ULONGLONG m_sceneWorkerStartedAt = 0;
    ULONGLONG m_sceneProcessCpuStarted100ns = 0;
    ULONGLONG m_sceneWaitMs = 0, m_sceneBeginMs = 0, m_sceneWorkerMs = 0, m_sceneCommitMs = 0, m_sceneCancelMs = 0;
    bool m_sceneFirstPaintPending = false;
    bool m_progressFirstPaintPending = false;
    ULONGLONG m_progressFirstPaintMs = 0;
    ULONGLONG m_lastProgressRenderAt = 0;
    UINT_PTR m_progressRenderTimer = 0;
    ULONGLONG m_cancelledWorkerMs = 0;
    uint32_t m_cancelledJobs = 0;
    uint64_t m_traceGestureId = 0;
    uint64_t m_traceSceneId = 0;
    uint64_t m_traceSceneGestureId = 0;
    uint64_t m_traceScheduledGestureId = 0;
    ULONGLONG m_traceGestureStartedAt = 0;
    uint32_t m_tracePanMoves = 0;
    uint32_t m_traceFramePresents = 0;
    uint32_t m_traceClippedPresents = 0;
    uint32_t m_traceRenders = 0;
    uint64_t m_tracePresentUs = 0;
    uint64_t m_traceRenderUs = 0;
    uint32_t m_traceSceneSchedules = 0;
    CString m_status;
    ViewerFonts m_uiFonts;
    ViewerShortcutHud m_shortcutHud;
    bool m_showShortcutGuide=true;
    uint32_t m_hudCellCount=0;
    uint64_t m_currentShortcutQueries=0,m_routeEvidenceShortcutOpens=0;
    std::deque<CString> m_activityLog;
    void RefreshViewerChrome();int ViewerPanelRight(const CRect&) const;
    int ViewerUiRow() const;int ViewerRouteRows(const CRect&) const;int ViewerRouteHeight(const CRect&) const;int ViewerProductHeight() const;
    void ShowViewerText(const CString&,const CString&);void ShowViewerActivity();
    bool HandleViewerShortcut(UINT,UINT);void RunViewerChromeSmoke();void RunLayerProfileSmoke();
    std::unique_ptr<ViewerNavigationIntegration> m_combinedRouteWorker;
    NxRenderSnapshot m_combinedRouteSnapshot=nullptr;
    std::vector<NxRouteWaypoint> m_routeWaypoints;
    std::vector<uint32_t> m_combinedRouteOverlayIds;
    std::string m_combinedRouteJson;
    uint64_t m_combinedRouteSerial=0,m_combinedRouteScene=0,m_combinedRouteEpoch=0;
    int64_t m_combinedRouteTime=0;
    bool m_combinedRoutePending=false,m_combinedRouteApplied=false;
    size_t m_routePage=0;
    void ShowRouteEvidence();void RunNavigationIntegrationSmoke();
    void StartCombinedRoute();void CancelCombinedRoute();void PollCombinedRoute();void InvalidateCombinedRoute();
    bool m_routeEditing = false;
    NxRouteValidation m_routeValidation = nullptr;
    UINT_PTR m_routePollTimer = 0;
    std::vector<NxGeoPoint> m_routePoints;
    std::vector<uint32_t> m_routeOverlayIds;
    CString m_routeStatus;
    std::vector<CString> m_routeDetails;

    bool LoadViewerSettings();
    bool SaveViewerView();
    void InitializeViewerView(uint32_t width, uint32_t height);
    bool OpenWorldMap();
    NxResult BeginExchangeScenePreparation(bool progressive = true);
    void PollExchangeScenePreparation();
    bool ReportLoadedScene(const NxSceneReport& report);
    void SetStatus(const CString& status);
    void RedrawMap();
    bool NeedsSceneReload() const;
    void ScheduleSceneReload(bool after_drag_release = false, bool immediate = false);
    bool ApplyDragPosition(CPoint point);
    bool RefillExposedCanvas(uint32_t viewWidth, uint32_t viewHeight);
    void RunDragBenchmark();
    void RunGpuPresentationSmoke();
    void RunWipeInteractionSmoke();
    void UpdateNavigation();
    void UpdatePointerCoordinates(CPoint point);
    void OnScaleSelection();
    void ClearRouteOverlays();
    void CancelRouteValidation();
    void AddRoutePoint(CPoint point);
    void StartRouteValidation();
    void PollRouteValidation();
    void ShowSounding(CPoint point);
    bool HandleDepthKey(UINT character,UINT flags,CPoint point);
    void DrawRoutePanel(CDC* dc, const CRect& viewport);
    static NxResult NX_CALL CredentialCallback(void* user_data, uint32_t request,
        char* output, uint32_t output_capacity, uint32_t* required_bytes);

    ViewerDisplayMode m_displayModeState{ ViewerDisplayMode::S101_Only };
    uint64_t m_layoutGeneration{ 0 };
    void GetActiveS101Viewport(CRect& outRect, uint32_t& outW, uint32_t& outH) const;
    HWND m_strClipHostHwnd = nullptr;
    StrRuntimeAdapter m_strAdapter;
    bool m_strAdapterInitialized = false;
    bool m_syncingCamera = false;
    double m_currentRotationDegrees = 0.0;
    bool m_gpuPresentFailed = false;
    int m_paneLayoutWidth = -1, m_paneLayoutHeight = -1, m_paneLayoutMode = -1;
    bool m_paneLayoutGpu = false;
    double m_frameCenterLon = 0.0;
    double m_frameCenterLat = 0.0;
    std::filesystem::path m_s57DllPath;
    std::filesystem::path m_s57EncDataDir;
    std::filesystem::path m_s57ProgramDataDir;

    void EnsureStrClipHost();
    bool EnsureStrAdapter(CString& outErrorMessage);
    void SyncCameraToS57(bool invalidate = true);
    void SyncCameraToS101();
    void UpdatePaneLayout();
    static LRESULT CALLBACK StrChildSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);

    afx_msg void OnDualFuel();
    afx_msg void OnDisplayRotate();
    afx_msg void OnUpdateDisplayRotate(CCmdUI* command);
    afx_msg LRESULT OnStrCameraChanged(WPARAM, LPARAM);
    afx_msg LRESULT OnAsyncGpuPresented(WPARAM, LPARAM);

    afx_msg void OnCaptureChanged(CWnd* window);
    afx_msg void OnCancelMode();
    afx_msg void OnDestroy();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg void OnSize(UINT type, int cx, int cy);
    afx_msg BOOL OnMouseWheel(UINT flags, short delta, CPoint point);
    afx_msg void OnLButtonDown(UINT flags, CPoint point);
    afx_msg void OnLButtonUp(UINT flags, CPoint point);
    afx_msg void OnRButtonUp(UINT flags, CPoint point);
    afx_msg void OnMouseMove(UINT flags, CPoint point);
    afx_msg void OnKeyDown(UINT character, UINT repeat_count, UINT flags);
    afx_msg void OnTimer(UINT_PTR event_id);
    afx_msg void OnShowKorea();
    afx_msg void OnLoadScene();
    afx_msg void OnFitMap();
    afx_msg void OnDisplayMode();
    afx_msg void OnDisplayColor();
    afx_msg void OnMainSetting();
    afx_msg void OnUpdateMainSetting(CCmdUI* command);
    afx_msg void OnRouteCheck();
    afx_msg void OnUpdateRouteCheck(CCmdUI* command);
    DECLARE_MESSAGE_MAP()
};

#ifndef _DEBUG
inline CS100ViewerDoc* CS100ViewerView::GetDocument() const
{ return reinterpret_cast<CS100ViewerDoc*>(m_pDocument); }
#endif
