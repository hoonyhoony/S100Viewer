void CS100ViewerView::RunPolarAutoSmoke()
{
    const auto log = m_settingsPath.parent_path() / L"polar-auto-smoke.txt";
    const auto finish = [&](const char* text) {
        std::ofstream output(log, std::ios::app); output << text << '\n'; output.close();
        KillTimer(31); GetParentFrame()->PostMessage(WM_CLOSE);
    };
    const auto check = [&](bool value, const char* text) {
        std::ofstream output(log, std::ios::app); output << (value ? "PASS " : "FAIL ") << text << '\n'; output.close();
        if (!value) finish("FAIL");
        return value;
    };
    const auto appendInfo = [&](const std::string& line) {
        std::ofstream output(log, std::ios::app); output << "INFO " << line << '\n'; output.close();
    };
    const auto haversineMeters = [](double lon1, double lat1, double lon2, double lat2) -> double {
        constexpr double kRad = 3.14159265358979323846 / 180.0;
        constexpr double kR = 6371000.0;
        const double dlat = (lat2 - lat1) * kRad;
        const double dlon = (lon2 - lon1) * kRad;
        const double a = std::sin(dlat * 0.5) * std::sin(dlat * 0.5) +
            std::cos(lat1 * kRad) * std::cos(lat2 * kRad) * std::sin(dlon * 0.5) * std::sin(dlon * 0.5);
        return 2.0 * kR * std::atan2(std::sqrt(a), std::sqrt((std::max)(0.0, 1.0 - a)));
    };

    if (wcsstr(GetCommandLineW(), L"--globe-continuity-only")) {
        KillTimer(31);
        { std::ofstream output(log); output << "Viewer wheel round trips and anchor continuity\n"; }
        if (!check(m_context != nullptr, "Context ready")) return;
        Invalidate(FALSE); UpdateWindow();
        if (wcsstr(GetCommandLineW(), L"--check-date-line-restore")) {
            NxPlanarCameraInfo startup{sizeof(startup)};
            double scale = 0.0;
            if (!check(nxGetPlanarCamera(m_context, &startup) == NX_OK &&
                nxGetDisplayScale(m_context, &scale) == NX_OK &&
                haversineMeters(startup.center_longitude_degrees, startup.center_latitude_degrees, 179.99, 45.0) < 1.0 &&
                std::abs(scale - 700000.0) < 1.0, "Saved date-line view restored the exact camera")) return;
        }
        const auto zoom = [&](short delta, CPoint cursor) {
            ClientToScreen(&cursor);
            SendMessage(WM_MOUSEWHEEL, MAKEWPARAM(0, delta), MAKELPARAM(cursor.x, cursor.y));
            const auto deadline = GetTickCount64() + 5000;
            while (m_zoomAnimating && GetTickCount64() < deadline) {
                MSG msg{};
                while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&msg);
                    DispatchMessage(&msg);
                }
                Sleep(1);
            }
            return !m_zoomAnimating;
        };
        for (const auto& area : std::array<std::array<double, 3>, 4>{
            {{-79.92, 32.52, 0}, {-93.630359, 80.444256, 1}, {-159.377, 79.2, 1}, {140.0, -79.0, 2}}}) {
            m_projectionPolicy = ViewerProjectionPolicy::Auto;
            if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_MERCATOR) == NX_OK &&
                nxSetViewCenter(m_context, area[0], area[1]) == NX_OK, "Set test area")) return;
            NxPlanarCameraInfo cam{sizeof(cam)};
            if (!check(nxGetPlanarCamera(m_context, &cam) == NX_OK, "Read viewport")) return;
            const double scale = 6400000.0 / (0.76 * (std::min)(cam.viewport_width, cam.viewport_height)) * 96.0 / 0.0254;
            const CPoint anchor(static_cast<int>(cam.viewport_width * .72), static_cast<int>(cam.viewport_height * .33));
            uint32_t globe = 0;
            if (!check(nxSetDisplayScale(m_context, scale) == NX_OK &&
                nxIsGlobeActive(m_context, &globe) == NX_OK && globe, "Enter Globe at test scale")) return;
            for (int round = 0; round < 3; ++round) {
                double before = 0, after = 0;
                nxGetDisplayScale(m_context, &before);
                if (!check(zoom(120, anchor) && nxIsGlobeActive(m_context, &globe) == NX_OK && !globe &&
                    nxGetPlanarCamera(m_context, &cam) == NX_OK && cam.projection_type == area[2] &&
                    nxGetDisplayScale(m_context, &after) == NX_OK && std::abs(before / after - 1.25) < .001 &&
                    haversineMeters(cam.center_longitude_degrees, cam.center_latitude_degrees, area[0], area[1]) < 1.0,
                    "Off-center zoom enters plane at 1.25x with unchanged center")) return;
                if (!check(zoom(-120, anchor) && nxIsGlobeActive(m_context, &globe) == NX_OK && globe &&
                    nxGetPlanarCamera(m_context, &cam) == NX_OK &&
                    haversineMeters(cam.center_longitude_degrees, cam.center_latitude_degrees, area[0], area[1]) < 1.0 &&
                    nxGetDisplayScale(m_context, &after) == NX_OK && std::abs(before / after - 1.0) < .002,
                    "Off-center zoom returns to Globe at the original scale")) return;
            }
        }
        m_projectionPolicy = ViewerProjectionPolicy::ManualMercator;
        if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_MERCATOR) == NX_OK &&
            nxSetViewCenter(m_context, 179.99, 45.0) == NX_OK &&
            nxSetDisplayScale(m_context, 700000.0) == NX_OK &&
            nxSetRotationDegrees(m_context, 37.0) == NX_OK, "Set rotated Mercator near date line")) return;
        NxPlanarCameraInfo cam{sizeof(cam)};
        nxGetPlanarCamera(m_context, &cam);
        const CPoint edge(5, static_cast<int>(cam.viewport_height) - 6);
        double lon = 0, lat = 0, x = 0, y = 0;
        if (!check(nxCameraScreenToGeo(m_context, edge.x, edge.y, &lon, &lat) == NX_OK &&
            zoom(120, edge) && nxCameraGeoToScreen(m_context, lon, lat, &x, &y) == NX_OK &&
            std::hypot(x - edge.x, y - edge.y) <= 1.0,
            "Rotated date-line edge stays under cursor on zoom-in")) return;
        if (!check(zoom(-120, edge) && nxCameraGeoToScreen(m_context, lon, lat, &x, &y) == NX_OK &&
            std::hypot(x - edge.x, y - edge.y) <= 1.5,
            "Rotated date-line edge stays under cursor on reverse zoom")) return;
        finish("PASS"); return;
    }

    if (!m_polarAutoSmokeStep) {
        KillTimer(31);
        std::ofstream output(log); output << "Polar Phase 3 Auto Projection & Viewer Manipulation Smoke\n"; output.close();
        m_polarAutoSmokeDeadline = GetTickCount64() + 120000;
        if (!check(m_context != nullptr, "Context ready")) return;

        const fs::path nexoraRoot = LR"(C:\Projects\[Private]\NEXORA\NEXORA)";
        m_sources.s101Root = nexoraRoot / L"data" / L"S101" / L"S101_ROOT_US";
        m_sources.s101Feature = nexoraRoot / L"data" / L"FC" / L"101_Feature_Catalogue" / L"S-101" / L"CATALOGUES" / L"101_Feature_Catalogue_2.0.0.xml";
        m_sources.s101Portrayal = nexoraRoot / L"data" / L"PC" / L"101_Portrayal_Catalogue" / L"S-101" / L"CATALOGUES" / L"101_Portrayal_Catalogue_2.0.0" / L"PortrayalCatalog" / L"portrayal_catalogue.xml";
        m_sources.s101Permit.clear();
        m_sources.s101Signature.clear();
        m_sources.s101Sources.clear();
        m_s101Protected = false;

        // 1. Establish initial Mercator frame and verify Manual policy stays Manual at 79.2N
        m_projectionPolicy = ViewerProjectionPolicy::ManualMercator;
        Invalidate(FALSE); UpdateWindow();
        if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_MERCATOR) == NX_OK &&
            nxSetViewCenter(m_context, -159.377, 79.2) == NX_OK, "Set center 79.2N in ManualMercator")) return;
        if (!check(nxSetDisplayScale(m_context, 700000.0) == NX_OK, "Set scale 1:700,000")) return;
        (void)EvaluateAutoPlanarProjection();
        NxPlanarCameraInfo cam{ sizeof(cam) };
        if (!check(nxGetPlanarCamera(m_context, &cam) == NX_OK && cam.projection_type == NX_PROJECTION_MERCATOR,
                   "ManualMercator does NOT auto-switch at 79.2N")) return;

        // 2. Toggle Auto policy -> immediately switches to Polar North, inheriting center & scale
        m_autoTransitionCount = 0;
        m_maxSwitchUiStallMs = 0.0;
        ToggleAutoPlanarProjection();
        if (!check(m_projectionPolicy == ViewerProjectionPolicy::Auto, "Policy switched to Auto")) return;
        if (!check(nxGetPlanarCamera(m_context, &cam) == NX_OK && cam.projection_type == NX_PROJECTION_POLAR_NORTH,
                   "Auto policy switches Mercator(79.2N) -> Polar North")) return;
        const double centerErrM = haversineMeters(-159.377, 79.2, cam.center_longitude_degrees, cam.center_latitude_degrees);
        double scaleNow = 0.0;
        (void)nxGetDisplayScale(m_context, &scaleNow);
        if (!check(centerErrM < 50.0 && std::abs(scaleNow - 700000.0) < 100.0,
                   "Center & ground scale preserved across Auto switch")) return;
        Invalidate(FALSE); UpdateWindow();
        appendInfo("auto_enter_polar center_err_m=" + std::to_string(centerErrM) +
            " switch_fn_ms=" + std::to_string(m_lastSwitchFnMs) +
            " first_frame_ms=" + std::to_string(m_lastSwitchToFirstFrameMs));

        // 3. Hysteresis boundary round-trip drag test (enter 75N, exit 70N)
        // Drag south into hysteresis band [70N..75N] (~73N) and oscillate 6 times -> zero ping-pong!
        if (!check(nxSetDisplayScale(m_context, 3000000.0) == NX_OK, "Set 1:3,000,000 for boundary drag")) return;
        if (!check(nxSetViewCenter(m_context, -159.377, 73.0) == NX_OK, "Move to 73.0N (hysteresis band)")) return;
        (void)EvaluateAutoPlanarProjection();
        const uint32_t transBeforeOsc = m_autoTransitionCount;
        CRect client; GetClientRect(&client);
        const int cx = client.Width() / 2, cy = client.Height() / 2;
        for (int i = 0; i < 6; ++i) {
            const int dy = (i % 2 == 0) ? -40 : 40;
            OnLButtonDown(MK_LBUTTON, CPoint(cx, cy));
            OnMouseMove(MK_LBUTTON, CPoint(cx, cy + dy));
            OnLButtonUp(0, CPoint(cx, cy + dy));
        }
        if (!check(nxGetPlanarCamera(m_context, &cam) == NX_OK && cam.projection_type == NX_PROJECTION_POLAR_NORTH &&
                   m_autoTransitionCount == transBeforeOsc,
                   "Hysteresis band [70N..75N] boundary oscillation causes 0 ping-pong transitions")) return;

        // Drag/move south below 70.0N -> exits to Mercator (1 transition)
        if (!check(nxSetViewCenter(m_context, -159.377, 67.5) == NX_OK, "Move south to 67.5N (<= 70N exit)")) return;
        (void)EvaluateAutoPlanarProjection();
        if (!check(nxGetPlanarCamera(m_context, &cam) == NX_OK && cam.projection_type == NX_PROJECTION_MERCATOR &&
                   m_autoTransitionCount == transBeforeOsc + 1,
                   "Below 70N exits Polar -> Mercator (1 transition)")) return;

        // Move back north into hysteresis band (73.0N) -> stays Mercator (0 transitions)
        if (!check(nxSetViewCenter(m_context, -159.377, 73.0) == NX_OK, "Move north to 73.0N (hysteresis band)")) return;
        (void)EvaluateAutoPlanarProjection();
        if (!check(nxGetPlanarCamera(m_context, &cam) == NX_OK && cam.projection_type == NX_PROJECTION_MERCATOR &&
                   m_autoTransitionCount == transBeforeOsc + 1,
                   "Hysteresis band from Mercator stays Mercator (0 transitions)")) return;

        // Move north to 76.0N -> enters Polar North
        if (!check(nxSetViewCenter(m_context, -159.377, 76.0) == NX_OK, "Move north to 76.0N (>= 75N enter)")) return;
        (void)EvaluateAutoPlanarProjection();
        if (!check(nxGetPlanarCamera(m_context, &cam) == NX_OK && cam.projection_type == NX_PROJECTION_POLAR_NORTH,
                   "Above 75N enters Polar North")) return;

        // South hemisphere check (-76.0S -> Polar South, -67.5S -> Mercator)
        if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_MERCATOR) == NX_OK, "Reset Mercator for South test")) return;
        if (!check(nxSetViewCenter(m_context, 120.0, -76.0) == NX_OK &&
                   nxSetDisplayScale(m_context, 700000.0) == NX_OK, "Move to -76.0S at 1:700,000")) return;
        (void)EvaluateAutoPlanarProjection();
        if (!check(nxGetPlanarCamera(m_context, &cam) == NX_OK && cam.projection_type == NX_PROJECTION_POLAR_SOUTH,
                   "South -76.0S enters Polar South")) return;
        if (!check(nxSetViewCenter(m_context, 120.0, -67.5) == NX_OK, "Move to -67.5S")) return;
        (void)EvaluateAutoPlanarProjection();
        if (!check(nxGetPlanarCamera(m_context, &cam) == NX_OK && cam.projection_type == NX_PROJECTION_MERCATOR,
                   "South -67.5S exits to Mercator")) return;

        // 4. Rapid wheel zoom + direction reversal + cursor geo preservation across Mercator -> Polar switch
        //    Start at 74.6N, 1:3,000,000 (maxAbsLat < 76N, safely in Mercator)
        //    Also queue an async Mercator frame right before switching and verify stale frame is NOT adopted!
        if (!check(nxSetViewCenter(m_context, -159.377, 74.6) == NX_OK, "Set 74.6N in Mercator")) return;
        if (!check(nxSetDisplayScale(m_context, 3000000.0) == NX_OK, "Set 1:3,000,000 in Mercator")) return;
        Invalidate(FALSE); UpdateWindow();
        (void)QueueAsyncFrame(client.Width(), client.Height()); // queue Mercator async frame
        const uint64_t acceptedBefore = m_asyncAccepted;

        const CPoint wheelPt(cx - 80, (std::max)(20, cy - 220));
        CPoint wheelScreenPt = wheelPt;
        ClientToScreen(&wheelScreenPt);
        double anchorLon0 = 0.0, anchorLat0 = 0.0;
        if (!check(nxCameraScreenToGeo(m_context, wheelPt.x, wheelPt.y, &anchorLon0, &anchorLat0) == NX_OK,
                   "Read pre-wheel cursor geo")) return;

        // Rapid wheel zoom with direction reversal: zoom out -> reverse in toward northern cursor (~76.1N)
        // Let real intermediate timer ticks advance the animation: switch happens mid-animation, then continues to targetScale!
        OnMouseWheel(0, -120, wheelScreenPt);
        OnMouseWheel(0, 360, wheelScreenPt);
        OnMouseWheel(0, 360, wheelScreenPt);
        OnMouseWheel(0, 360, wheelScreenPt);
        const double expectedTargetScale = m_zoomTargetScale;
        bool switchedMidAnim = false;
        uint64_t acceptedAtSwitch = acceptedBefore;
        const ULONGLONG animWaitStart = GetTickCount64();
        while (m_zoomAnimating && GetTickCount64() - animWaitStart < 3000) {
            MSG wmsg{};
            if (PeekMessage(&wmsg, GetSafeHwnd(), 0, 0, PM_REMOVE)) {
                TranslateMessage(&wmsg);
                DispatchMessage(&wmsg);
            } else {
                Sleep(10);
            }
            if (m_zoomAnimating && IsPolarProjectionActive() && !switchedMidAnim) {
                switchedMidAnim = true;
                acceptedAtSwitch = m_asyncAccepted;
            }
        }
        (void)nxGetPlanarCamera(m_context, &cam);
        double finalWheelScale = 0.0;
        (void)nxGetDisplayScale(m_context, &finalWheelScale);
        double axDbg = 0.0, ayDbg = 0.0;
        const NxResult dbgRc = nxCameraGeoToScreen(m_context, anchorLon0, anchorLat0, &axDbg, &ayDbg);
        appendInfo("after_wheel proj=" + std::to_string(cam.projection_type) +
            " mid_switch=" + std::to_string(switchedMidAnim ? 1 : 0) +
            " target_scale=" + std::to_string(expectedTargetScale) +
            " final_scale=" + std::to_string(finalWheelScale) +
            " center_lat=" + std::to_string(cam.center_latitude_degrees) +
            " wheelPt=(" + std::to_string(wheelPt.x) + "," + std::to_string(wheelPt.y) + ")" +
            " axDbg=(" + std::to_string(axDbg) + "," + std::to_string(ayDbg) + ") rc=" + std::to_string(dbgRc));

        if (!check(cam.projection_type == NX_PROJECTION_POLAR_NORTH && switchedMidAnim,
                   "Rapid wheel zoom reversal triggers Mercator -> Polar North mid-animation")) return;
        if (!check(std::abs(finalWheelScale - expectedTargetScale) <= expectedTargetScale * 1e-3,
                   "Wheel animation continues after Polar switch and reaches original target scale")) return;
        double anchorLon1 = 0.0, anchorLat1 = 0.0;
        if (!check(nxCameraScreenToGeo(m_context, wheelPt.x, wheelPt.y, &anchorLon1, &anchorLat1) == NX_OK,
                   "Read post-switch cursor geo")) return;
        const double cursorErrM = haversineMeters(anchorLon0, anchorLat0, anchorLon1, anchorLat1);
        double curScalePost = 0.0;
        (void)nxGetDisplayScale(m_context, &curScalePost);
        const double onePxMeters = curScalePost * 0.0254 / 96.0;
        appendInfo("wheel_switch cursor_err_m=" + std::to_string(cursorErrM) +
            " one_px_m=" + std::to_string(onePxMeters));
        if (!check(cursorErrM <= onePxMeters * 2.5,
                   "Cursor geo location preserved within ~2 px across wheel projection switch")) return;

        // Pump pending messages briefly so any prior Mercator async completion arrives and is rejected
        MSG msg{};
        while (PeekMessage(&msg, GetSafeHwnd(), WM_S101_FRAME_READY, WM_S101_FRAME_READY, PM_REMOVE)) {
            DispatchMessage(&msg);
        }
        if (!check(m_asyncAccepted == acceptedAtSwitch && IsPolarProjectionActive() && !m_lastFrameWasGpu,
                   "Prior Mercator async frame NOT adopted in Polar mode")) return;

        // 5. Large zoom-out in Chart View stays Polar (EXPLICIT_PLANAR); explicit Globe Overview open/close recovers Polar North
        if (!check(nxSetViewCenter(m_context, -159.377, 79.0) == NX_OK, "Center 79.0N for Globe test")) return;
        CPoint globeWheelPoint(cx, cy);
        ClientToScreen(&globeWheelPoint);
        for (int z = 0; z < 16; ++z) {
            OnMouseWheel(0, -360, globeWheelPoint);
            m_zoomAnimStartTick = 0;
            OnZoomAnimTimer();
        }
        uint32_t globeEntered = 0;
        if (!check(nxIsGlobeActive(m_context, &globeEntered) == NX_OK && globeEntered == 0 &&
                   nxGetPlanarCamera(m_context, &cam) == NX_OK && cam.projection_type == NX_PROJECTION_POLAR_NORTH,
                   "Large zoom-out from Polar stays planar Polar North under EXPLICIT_PLANAR")) return;
        if (!check(OpenGlobeOverview() && nxIsGlobeActive(m_context, &globeEntered) == NX_OK && globeEntered != 0,
                   "Explicit OpenGlobeOverview enters Globe overview")) return;
        Invalidate(FALSE); UpdateWindow();
        if (!check(CloseGlobeOverview() && nxIsGlobeActive(m_context, &globeEntered) == NX_OK && globeEntered == 0,
                   "CloseGlobeOverview exits Globe overview")) return;
        if (!check(nxGetPlanarCamera(m_context, &cam) == NX_OK && cam.projection_type == NX_PROJECTION_POLAR_NORTH,
                   "CloseGlobeOverview at 79N recovers Polar North")) return;

        // 6. Rotation (45 deg) + Resize (820x620 -> 1100x800) in Polar Auto mode
        if (!check(nxSetRotationDegrees(m_context, 45.0) == NX_OK, "Set rotation 45 deg in Polar")) return;
        m_currentRotationDegrees = 45.0;
        OnSize(SIZE_RESTORED, 820, 620);
        Invalidate(FALSE); UpdateWindow();
        OnSize(SIZE_RESTORED, 1100, 800);
        Invalidate(FALSE); UpdateWindow();
        double rotCheck = 0.0;
        if (!check(nxGetPlanarCamera(m_context, &cam) == NX_OK && cam.projection_type == NX_PROJECTION_POLAR_NORTH &&
                   nxGetRotationDegrees(m_context, &rotCheck) == NX_OK && std::abs(rotCheck - 45.0) < 1e-6,
                   "Rotation 45 deg + Resize preserved in Polar Auto mode")) return;

        // 7. Dual Fuel <-> Polar mutual exclusion verification
        // (A) In Polar North, OnDualFuel() must be blocked and remain S101_Only
        m_displayModeState = ViewerDisplayMode::S101_Only;
        OnDualFuel();
        if (!check(m_displayModeState == ViewerDisplayMode::S101_Only && IsPolarProjectionActive(),
                   "Polar mode blocks Dual Fuel entry")) return;
        // (B) In Dual Fuel mode, neither Auto nor Manual selection may enter Polar
        if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_MERCATOR) == NX_OK, "Reset Mercator for Dual Fuel check")) return;
        m_displayModeState = ViewerDisplayMode::DualFuel;
        m_projectionPolicy = ViewerProjectionPolicy::Auto;
        if (!check(nxSetViewCenter(m_context, -159.377, 79.0) == NX_OK, "Move to 79.0N while Dual Fuel active")) return;
        (void)EvaluateAutoPlanarProjection();
        if (!check(nxGetPlanarCamera(m_context, &cam) == NX_OK && cam.projection_type == NX_PROJECTION_MERCATOR,
                   "Auto policy does NOT enter Polar during Dual Fuel")) return;
        CycleManualPlanarProjection();
        if (!check(nxGetPlanarCamera(m_context, &cam) == NX_OK && cam.projection_type == NX_PROJECTION_MERCATOR,
                   "Manual selection does NOT enter Polar during Dual Fuel")) return;
        m_displayModeState = ViewerDisplayMode::S101_Only;
        m_projectionPolicy = ViewerProjectionPolicy::Auto;
        (void)EvaluateAutoPlanarProjection();

        appendInfo("summary auto_transitions=" + std::to_string(m_autoTransitionCount) +
            " last_switch_fn_ms=" + std::to_string(m_lastSwitchFnMs) +
            " max_ui_stall_ms=" + std::to_string(m_maxSwitchUiStallMs) +
            " last_first_frame_ms=" + std::to_string(m_lastSwitchToFirstFrameMs));

        // 8. Also load real ARCHD cell in Auto Polar mode before finishing
        if (!check(nxSetRotationDegrees(m_context, 0.0) == NX_OK, "Reset rotation 0 deg")) return;
        m_currentRotationDegrees = 0.0;
        if (!check(nxSetViewCenter(m_context, -159.377, 79.0) == NX_OK, "Center ARCHD 79.0N")) return;
        if (!check(nxSetDisplayScale(m_context, 700000.0) == NX_OK, "Scale 1:700,000")) return;
        m_polarAutoSmokeStep = 1;
        ScheduleSceneReload(false, true);
        SetTimer(31, 150, nullptr);
        return;
    }

    if (GetTickCount64() > m_polarAutoSmokeDeadline) {
        appendInfo("Timeout status=" + std::string(CT2A(m_status, CP_UTF8)));
        finish("FAIL timeout");
        return;
    }

    if (!m_sceneLoaded || m_scenePreparation || m_sceneReloadTimer) return;
    uint32_t size = 0;
    nxGetSceneInfo(m_context, nullptr, 0, &size);
    std::vector<char> info((std::max)(size, 1u), '\0');
    if (!check(nxGetSceneInfo(m_context, info.data(), uint32_t(info.size()), &size) == NX_OK, "nxGetSceneInfo succeeded")) return;
    if (!check(std::string(info.data()).find("101US2ARCHD") != std::string::npos, "Auto Polar mode loaded 101US2ARCHD")) return;
    Invalidate(FALSE); UpdateWindow();
    finish("PASS");
}
