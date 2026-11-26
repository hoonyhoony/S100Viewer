// Explicit Globe Overview mode separated from flat Chart View (Stage 2).

double CS100ViewerView::ComputeOpenChartHereRotation(
    double globeCenterLonDeg, double globeCenterLatDeg, double globeRotationDeg,
    double targetLonDeg, double targetLatDeg, uint32_t targetProjection) const
{
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kDeg2Rad = kPi / 180.0;
    constexpr double kRad2Deg = 180.0 / kPi;

    auto norm360 = [](double deg) {
        double r = std::fmod(deg, 360.0);
        if (r < 0.0) r += 360.0;
        if (std::abs(r - 360.0) < 1e-9 || std::abs(r) < 1e-9) r = 0.0;
        return r;
    };

    const double cLon = globeCenterLonDeg * kDeg2Rad;
    const double cLat = globeCenterLatDeg * kDeg2Rad;
    const double sinCLon = std::sin(cLon), cosCLon = std::cos(cLon);
    const double sinCLat = std::sin(cLat), cosCLat = std::cos(cLat);

    // Match nexora::globe::MakeCamera basis exactly
    const double rotRad = globeRotationDeg * kDeg2Rad;
    const double cr = std::cos(rotRad), sr = std::sin(rotRad);
    const double beX = -sinCLon, beY = cosCLon, beZ = 0.0;
    const double bnX = -sinCLat * cosCLon, bnY = -sinCLat * sinCLon, bnZ = cosCLat;

    const double eastX = cr * beX + sr * bnX;
    const double eastY = cr * beY + sr * bnY;
    const double eastZ = cr * beZ + sr * bnZ;
    const double northX = -sr * beX + cr * bnX;
    const double northY = -sr * beY + cr * bnY;
    const double northZ = -sr * beZ + cr * bnZ;

    // Exact pole case: True North is not unique. Align 0 deg prime meridian
    // consistently with EPSG:5041 (Polar North) / EPSG:5042 (Polar South).
    if (std::abs(targetLatDeg) >= 89.9999) {
        // Tangent vector from pole moving along 0 deg prime meridian is (+1, 0, 0).
        const double pmX = 1.0, pmY = 0.0, pmZ = 0.0;
        const double dx = eastX * pmX + eastY * pmY + eastZ * pmZ;
        const double dy = -(northX * pmX + northY * pmY + northZ * pmZ);
        if (std::hypot(dx, dy) < 1e-12) return norm360(globeRotationDeg);
        if (targetProjection == NX_PROJECTION_POLAR_NORTH) {
            // In Polar North at R=0, 0 deg meridian goes screen-down (0, +1).
            // Rotating CW by R maps (0, +1) -> (-sin R, cos R).
            return norm360(std::atan2(-dx, dy) * kRad2Deg);
        }
        // In Polar South at R=0, 0 deg meridian goes screen-up (0, -1).
        // Rotating CW by R maps (0, -1) -> (sin R, -cos R).
        return norm360(std::atan2(dx, -dy) * kRad2Deg);
    }

    const double tLon = targetLonDeg * kDeg2Rad;
    const double tLat = targetLatDeg * kDeg2Rad;
    const double vnX = -std::sin(tLat) * std::cos(tLon);
    const double vnY = -std::sin(tLat) * std::sin(tLon);
    const double vnZ = std::cos(tLat);

    // Projected screen-space True North vector (+x right, +y down)
    const double dx = eastX * vnX + eastY * vnY + eastZ * vnZ;
    const double dy = -(northX * vnX + northY * vnY + northZ * vnZ);
    if (std::hypot(dx, dy) < 1e-12) return norm360(globeRotationDeg);

    // Clockwise screen angle from screen-up (0, -1) to True North
    const double alphaNorthDeg = std::atan2(dx, -dy) * kRad2Deg;

    if (targetProjection == NX_PROJECTION_POLAR_NORTH) {
        // In EPSG:5041, True North screen angle at lon with CW rotation R is (R - lon).
        return norm360(alphaNorthDeg + targetLonDeg);
    }
    if (targetProjection == NX_PROJECTION_POLAR_SOUTH) {
        // In EPSG:5042, True North screen angle at lon with CW rotation R is (R + lon).
        return norm360(alphaNorthDeg - targetLonDeg);
    }
    // Mercator: True North is screen-up at R=0, so screen angle is R.
    return norm360(alphaNorthDeg);
}

bool CS100ViewerView::OpenGlobeOverview()
{
    if (!m_context) return false;
    if (m_displayModeState != ViewerDisplayMode::S101_Only) {
        SetStatus(L"Dual Fuel / S-57 모드에서는 Globe Overview를 열 수 없습니다. S-101 전용 모드로 전환해 주세요.");
        return false;
    }
    if (m_globeOverviewMode) return true;

    StopZoomAnimation();

    SavedPlanarCamera snap{};
    NxPlanarCameraInfo cam{ sizeof(cam) };
    double scale = 0.0, rot = 0.0;
    if (nxGetPlanarCamera(m_context, &cam) == NX_OK &&
        nxGetDisplayScale(m_context, &scale) == NX_OK) {
        (void)nxGetRotationDegrees(m_context, &rot);
        snap.valid = true;
        snap.projection_type = cam.projection_type;
        snap.center_longitude_degrees = cam.center_longitude_degrees;
        snap.center_latitude_degrees = cam.center_latitude_degrees;
        snap.display_scale = scale;
        snap.rotation_degrees = rot;
    }

    // Cancel pending planar scene / overlay / water-level / route work before switching mode.
    if (m_sceneReloadTimer) { KillTimer(m_sceneReloadTimer); m_sceneReloadTimer = 0; }
    if (m_scenePollTimer) { KillTimer(m_scenePollTimer); m_scenePollTimer = 0; }
    if (m_progressRenderTimer) { KillTimer(m_progressRenderTimer); m_progressRenderTimer = 0; }
    if (m_scenePreparation) {
        MeasureUi(L"scene_cancel", [&] { return nxCancelExchangeScenePreparation(m_context, m_scenePreparation); });
        m_scenePreparation = nullptr;
    }
    CancelWaterLevelPreparation();
    CancelRouteValidation();
    CancelCombinedRoute();

    const NxResult res = nxSetViewModePolicy(m_context, NX_VIEW_MODE_EXPLICIT_GLOBE);
    if (res != NX_OK) {
        SetStatus(L"Globe Overview 전환 실패: " + Diagnostic(m_context, res));
        return false;
    }

    m_preGlobeCamera = snap;
    m_globeOverviewMode = true;
    m_globeHasSelection = false;
    m_globeSelectedLon = 0.0;
    m_globeSelectedLat = 0.0;

    // Show full hemisphere overview scale if coming from a detailed chart scale
    if (scale > 0.0 && scale < 35000000.0) {
        (void)nxSetDisplayScale(m_context, 60000000.0);
    }

    // Invalidate all planar frames & S-102/S-104/S-111/GPU caches
    ++m_s102Epoch;
    ++m_s102Serial;
    m_s102Frame.reset();
    m_s102CompositeValid = false;
    ++m_s104Serial;
    ResetProjectionPresentation();

    SetStatus(L"Globe Overview: 지점을 클릭한 뒤 'Open Chart' (Enter)로 이동하거나 'Close Globe' (Esc)로 복귀하세요.");
    UpdateNavigation();
    RedrawMap();
    return true;
}

bool CS100ViewerView::CloseGlobeOverview()
{
    if (!m_context || !m_globeOverviewMode) return false;
    StopZoomAnimation();

    if (!m_preGlobeCamera.valid || !std::isfinite(m_preGlobeCamera.display_scale) ||
        m_preGlobeCamera.display_scale <= 0.0) {
        SetStatus(L"Globe Overview 종료 실패: 복원할 직전 평면 카메라 정보가 유효하지 않습니다.");
        return false;
    }

    // Atomic SDK transition: restores policy, projection, center, scale, and rotation as one unit.
    // On any failure, active Globe mode, camera, selection, and screen remain untouched.
    NxPlanarTransitionTarget target{};
    target.struct_size = sizeof(target);
    target.projection_type = m_preGlobeCamera.projection_type;
    target.view_mode_policy = NX_VIEW_MODE_EXPLICIT_PLANAR;
    target.center_longitude_degrees = m_preGlobeCamera.center_longitude_degrees;
    target.center_latitude_degrees = m_preGlobeCamera.center_latitude_degrees;
    target.display_scale = m_preGlobeCamera.display_scale;
    target.clockwise_rotation_degrees = m_preGlobeCamera.rotation_degrees;

    const NxResult res = nxTransitionToPlanarView(m_context, &target);
    if (res != NX_OK) {
        SetStatus(L"Globe Overview 종료 실패(직전 지구본 유지): " + Diagnostic(m_context, res));
        return false;
    }

    // Commit Viewer state ONLY after atomic SDK transition succeeded.
    m_globeOverviewMode = false;
    m_globeHasSelection = false;
    m_currentRotationDegrees = (target.clockwise_rotation_degrees == 360.0) ? 0.0 : target.clockwise_rotation_degrees;

    ++m_s102Epoch;
    ++m_s102Serial;
    m_s102Frame.reset();
    m_s102CompositeValid = false;
    ++m_s104Serial;
    ResetProjectionPresentation();

    SetStatus(L"Globe Overview 종료: 이전 평면 해도 위치로 복귀했습니다.");
    ScheduleSceneReload(false, true);
    UpdateNavigation();
    RedrawMap();
    return true;
}

bool CS100ViewerView::OpenChartHere(double requestedScale)
{
    if (!m_context || !m_globeOverviewMode) return false;
    StopZoomAnimation();

    CRect activeRect;
    uint32_t vw = 0, vh = 0;
    GetActiveS101Viewport(activeRect, vw, vh);
    if (vw == 0 || vh == 0) {
        vw = m_viewWidth ? m_viewWidth : 800;
        vh = m_viewHeight ? m_viewHeight : 600;
    }

    double globeCenterLon = 0.0, globeCenterLat = 0.0;
    if (nxScreenToGeo(m_context, double(vw) * 0.5, double(vh) * 0.5, &globeCenterLon, &globeCenterLat) != NX_OK) {
        NxPlanarCameraInfo gcam{ sizeof(gcam) };
        if (nxGetPlanarCamera(m_context, &gcam) == NX_OK) {
            globeCenterLon = gcam.center_longitude_degrees;
            globeCenterLat = gcam.center_latitude_degrees;
        }
    }
    double globeRotDeg = 0.0;
    (void)nxGetRotationDegrees(m_context, &globeRotDeg);

    double targetLon = globeCenterLon;
    double targetLat = globeCenterLat;
    if (m_globeHasSelection) {
        targetLon = m_globeSelectedLon;
        targetLat = m_globeSelectedLat;
    }
    if (!std::isfinite(targetLon) || !std::isfinite(targetLat) ||
        targetLon < -180.0 || targetLon > 180.0 ||
        targetLat < -90.0 || targetLat > 90.0) {
        SetStatus(L"Open Chart Here 실패: 선택 좌표가 유효하지 않습니다.");
        return false;
    }

    // Choose target planar projection strictly from latitude — NO fallback to a different latitude/projection.
    uint32_t targetProj = NX_PROJECTION_MERCATOR;
    if (std::abs(targetLat) >= 75.0) {
        targetProj = (targetLat >= 0.0) ? NX_PROJECTION_POLAR_NORTH : NX_PROJECTION_POLAR_SOUTH;
    }

    const double targetRot = ComputeOpenChartHereRotation(
        globeCenterLon, globeCenterLat, globeRotDeg, targetLon, targetLat, targetProj);
    const double targetScale = (std::isfinite(requestedScale) && requestedScale >= 1000.0)
        ? requestedScale : 700000.0;

    // Atomic SDK transition: validates coordinates, scale, rotation, and prepares Polar/occlusion
    // resources before mutating live view/policy. Failure preserves Globe & selection intact.
    NxPlanarTransitionTarget target{};
    target.struct_size = sizeof(target);
    target.projection_type = targetProj;
    target.view_mode_policy = NX_VIEW_MODE_EXPLICIT_PLANAR;
    target.center_longitude_degrees = targetLon;
    target.center_latitude_degrees = targetLat;
    target.display_scale = targetScale;
    target.clockwise_rotation_degrees = targetRot;

    const NxResult res = nxTransitionToPlanarView(m_context, &target);
    if (res != NX_OK) {
        SetStatus(L"Open Chart Here 실패(지구본 및 선택점 유지): " + Diagnostic(m_context, res));
        return false;
    }

    // Commit Viewer state ONLY after atomic SDK transition succeeded.
    m_globeOverviewMode = false;
    m_globeHasSelection = false;
    m_currentRotationDegrees = (targetRot == 360.0) ? 0.0 : targetRot;

    if (m_projectionPolicy != ViewerProjectionPolicy::Auto) {
        m_projectionPolicy = (targetProj == NX_PROJECTION_POLAR_NORTH) ? ViewerProjectionPolicy::ManualPolarNorth
            : (targetProj == NX_PROJECTION_POLAR_SOUTH) ? ViewerProjectionPolicy::ManualPolarSouth
            : ViewerProjectionPolicy::ManualMercator;
    }

    ++m_s102Epoch;
    ++m_s102Serial;
    m_s102Frame.reset();
    m_s102CompositeValid = false;
    ++m_s104Serial;
    ResetProjectionPresentation();

    const wchar_t* projName = (targetProj == NX_PROJECTION_POLAR_NORTH) ? L"Polar North"
        : (targetProj == NX_PROJECTION_POLAR_SOUTH) ? L"Polar South" : L"Mercator";
    CString status;
    status.Format(L"Open Chart Here: LAT %.4f, LON %.4f (%s, Rot %.1f°, 1:%.0f)",
        targetLat, targetLon, projName, targetRot, targetScale);
    SetStatus(status);

    ScheduleSceneReload(false, true);
    UpdateNavigation();
    RedrawMap();
    return true;
}

void CS100ViewerView::DrawGlobeOverviewHud(CDC* dc, const CRect& viewport)
{
    if (!m_globeOverviewMode || !m_context || viewport.Width() < 120 || viewport.Height() < 80) return;

    // Draw selected target crosshair or center crosshair
    if (m_globeHasSelection) {
        double px = 0.0, py = 0.0;
        if (nxGeoToScreen(m_context, m_globeSelectedLon, m_globeSelectedLat, &px, &py) == NX_OK) {
            const int ix = static_cast<int>(std::lround(px));
            const int iy = static_cast<int>(std::lround(py));
            CPen pen(PS_SOLID, 2, RGB(255, 210, 60));
            auto* oldPen = dc->SelectObject(&pen);
            auto* oldBrush = dc->SelectStockObject(NULL_BRUSH);
            dc->Ellipse(ix - 10, iy - 10, ix + 11, iy + 11);
            dc->MoveTo(ix - 16, iy); dc->LineTo(ix - 5, iy);
            dc->MoveTo(ix + 6, iy);  dc->LineTo(ix + 17, iy);
            dc->MoveTo(ix, iy - 16); dc->LineTo(ix, iy - 5);
            dc->MoveTo(ix, iy + 6);  dc->LineTo(ix, iy + 17);
            dc->SelectObject(oldBrush);
            dc->SelectObject(oldPen);
        }
    } else {
        const int cx = viewport.Width() / 2;
        const int cy = viewport.Height() / 2;
        CPen pen(PS_SOLID, 1, RGB(140, 210, 245));
        auto* oldPen = dc->SelectObject(&pen);
        dc->MoveTo(cx - 10, cy); dc->LineTo(cx + 11, cy);
        dc->MoveTo(cx, cy - 10); dc->LineTo(cx, cy + 11);
        dc->SelectObject(oldPen);
    }

    // Top-left Globe Overview banner
    const int width = (std::min)(ViewerPanelRight(viewport) - 10, 640);
    const int rowH = ViewerUiRow();
    CRect panel(10, 10, 10 + width, 10 + rowH * 2 + 12);
    dc->FillSolidRect(panel, RGB(19, 35, 54));
    dc->FillSolidRect(panel.left, panel.top, 4, panel.Height(), RGB(88, 185, 240));
    const int oldBk = dc->SetBkMode(TRANSPARENT);
    const COLORREF oldText = dc->SetTextColor(RGB(238, 246, 255));
    CRect line = panel;
    line.DeflateRect(12, 6);
    line.bottom = line.top + rowH;
    dc->DrawText(L"GLOBE OVERVIEW  |  Click target · Enter: Open Chart Here · Esc: Close",
        line, DT_SINGLELINE | DT_END_ELLIPSIS | DT_VCENTER);
    line.OffsetRect(0, rowH);
    CString detail;
    if (m_globeHasSelection) {
        const wchar_t* targetProj = std::abs(m_globeSelectedLat) >= 75.0
            ? (m_globeSelectedLat >= 0.0 ? L"Polar North" : L"Polar South") : L"Mercator";
        detail.Format(L"Selected: LAT %.4f, LON %.4f  ->  %s", m_globeSelectedLat, m_globeSelectedLon, targetProj);
    } else {
        detail = L"No point selected (Open Chart Here uses globe center)";
    }
    dc->SetTextColor(RGB(170, 215, 245));
    dc->DrawText(detail, line, DT_SINGLELINE | DT_END_ELLIPSIS | DT_VCENTER);
    dc->SetTextColor(oldText);
    dc->SetBkMode(oldBk);
}

void CS100ViewerView::OnGlobeOverview()
{
    if (m_globeOverviewMode) {
        CloseGlobeOverview();
    } else {
        OpenGlobeOverview();
    }
}

void CS100ViewerView::OnUpdateGlobeOverview(CCmdUI* command)
{
    if (!command) return;
    command->Enable(m_context != nullptr && m_displayModeState == ViewerDisplayMode::S101_Only);
    command->SetCheck(m_globeOverviewMode ? 1 : 0);
}

void CS100ViewerView::OnOpenChartHere()
{
    OpenChartHere();
}

void CS100ViewerView::OnUpdateOpenChartHere(CCmdUI* command)
{
    if (!command) return;
    command->Enable(m_context != nullptr && m_globeOverviewMode);
}

void CS100ViewerView::OnCloseGlobe()
{
    CloseGlobeOverview();
}

void CS100ViewerView::OnUpdateCloseGlobe(CCmdUI* command)
{
    if (!command) return;
    command->Enable(m_context != nullptr && m_globeOverviewMode);
}
