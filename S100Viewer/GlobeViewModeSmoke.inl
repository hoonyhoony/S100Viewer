// Stage 2 automated isolated UI smoke: Chart View vs Globe Overview separation.

void CS100ViewerView::RunGlobeViewModeSmoke()
{
    KillTimer(35);
    const auto outDir = m_settingsPath.parent_path();
    const auto logPath = outDir / L"globe-viewmode-smoke.txt";
    { std::ofstream f(logPath); f << "S100Viewer Stage 2: Chart View vs Globe Overview Smoke\n"; }

    auto logLine = [&](const std::string& s) {
        std::ofstream f(logPath, std::ios::app);
        f << s << '\n';
    };
    auto failAndClose = [&](const char* msg) {
        logLine(std::string("FAIL ") + msg);
        GetParentFrame()->PostMessage(WM_CLOSE);
    };
    auto check = [&](bool cond, const char* msg) -> bool {
        logLine(std::string(cond ? "PASS " : "FAIL ") + msg);
        if (!cond) {
            GetParentFrame()->PostMessage(WM_CLOSE);
            return false;
        }
        return true;
    };
    auto writeBmp = [&](const std::wstring& name) {
        const auto& px = FramePixels();
        const uint32_t w = m_renderedWidth, h = m_renderedHeight;
        if (w == 0 || h == 0 || px.size() < size_t(w) * h * 4) return;
        BITMAPFILEHEADER bfh{};
        BITMAPINFOHEADER bih{};
        bfh.bfType = 0x4D42;
        bfh.bfOffBits = sizeof(bfh) + sizeof(bih);
        bfh.bfSize = bfh.bfOffBits + static_cast<DWORD>(size_t(w) * h * 4);
        bih.biSize = sizeof(bih);
        bih.biWidth = static_cast<LONG>(w);
        bih.biHeight = -static_cast<LONG>(h);
        bih.biPlanes = 1;
        bih.biBitCount = 32;
        bih.biCompression = BI_RGB;
        std::ofstream f(outDir / name, std::ios::binary);
        f.write(reinterpret_cast<const char*>(&bfh), sizeof(bfh));
        f.write(reinterpret_cast<const char*>(&bih), sizeof(bih));
        f.write(reinterpret_cast<const char*>(px.data()), static_cast<std::streamsize>(size_t(w) * h * 4));
    };
    auto haversineM = [](double lon1, double lat1, double lon2, double lat2) -> double {
        constexpr double kRad = 3.14159265358979323846 / 180.0;
        constexpr double kR = 6371000.0;
        const double dlat = (lat2 - lat1) * kRad;
        const double dlon = std::remainder(lon2 - lon1, 360.0) * kRad;
        const double a = std::sin(dlat * 0.5) * std::sin(dlat * 0.5) +
            std::cos(lat1 * kRad) * std::cos(lat2 * kRad) * std::sin(dlon * 0.5) * std::sin(dlon * 0.5);
        return 2.0 * kR * std::atan2(std::sqrt(a), std::sqrt((std::max)(0.0, 1.0 - a)));
    };
    auto angleDiffDeg = [](double a, double b) -> double {
        return std::abs(std::remainder(a - b, 360.0));
    };
    auto pumpZoom = [&](short delta, CPoint clientPt) -> bool {
        CPoint scr = clientPt;
        ClientToScreen(&scr);
        SendMessage(WM_MOUSEWHEEL, MAKEWPARAM(0, delta), MAKELPARAM(scr.x, scr.y));
        const ULONGLONG deadline = GetTickCount64() + 5000;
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
    auto measureTrueNorthScreenAngle = [&](double lon, double lat, bool isGlobe, double& outAngleDeg) -> bool {
        // Finite-difference screen direction of True North (or 0 deg meridian at exact pole)
        double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        double lon1 = lon, lat1 = lat + 0.05;
        bool usePrimeMeridianAtNorthPole = false;
        if (lat >= 89.99) {
            lon1 = 0.0; lat1 = 89.90;
            usePrimeMeridianAtNorthPole = true;
        } else if (lat <= -89.99) {
            lon1 = 0.0; lat1 = -89.90;
        }
        if (isGlobe) {
            if (nxGeoToScreen(m_context, lon, lat, &x0, &y0) != NX_OK ||
                nxGeoToScreen(m_context, lon1, lat1, &x1, &y1) != NX_OK) return false;
        } else {
            if (nxCameraGeoToScreen(m_context, lon, lat, &x0, &y0) != NX_OK ||
                nxCameraGeoToScreen(m_context, lon1, lat1, &x1, &y1) != NX_OK) return false;
        }
        double dx = x1 - x0, dy = y1 - y0;
        if (usePrimeMeridianAtNorthPole) {
            // Invert so vector points from 89.90N along 0 deg meridian -> North Pole
            // or measure angle of 0 deg meridian consistently in both views
            dx = x1 - x0; dy = y1 - y0;
        }
        if (std::hypot(dx, dy) < 1e-6) return false;
        outAngleDeg = std::atan2(dx, -dy) * (180.0 / 3.14159265358979323846);
        return true;
    };

    if (!check(m_context != nullptr, "Context created")) return;

    // Point S-101 sources to US data (includes Charleston + Alaska 101US2ARCHD / 101US2ARCGD)
    const fs::path nexoraRoot = LR"(C:\Projects\[Private]\NEXORA\NEXORA)";
    m_sources.s101Root = nexoraRoot / L"data" / L"S101" / L"S101_ROOT_US";
    m_sources.s101Feature = nexoraRoot / L"data" / L"FC" / L"101_Feature_Catalogue" / L"S-101" / L"CATALOGUES" / L"101_Feature_Catalogue_2.0.0.xml";
    m_sources.s101Portrayal = nexoraRoot / L"data" / L"PC" / L"101_Portrayal_Catalogue" / L"S-101" / L"CATALOGUES" / L"101_Portrayal_Catalogue_2.0.0" / L"PortrayalCatalog" / L"portrayal_catalogue.xml";
    m_sources.s101Permit.clear();
    m_sources.s101Signature.clear();
    m_sources.s101Sources.clear();
    m_s101Protected = false;

    // 1. Verify initial startup is flat Chart View (EXPLICIT_PLANAR, globe=0)
    Invalidate(FALSE); UpdateWindow();
    uint32_t policy = 999, globe = 999;
    if (!check(nxGetViewModePolicy(m_context, &policy) == NX_OK && policy == NX_VIEW_MODE_EXPLICIT_PLANAR,
               "Startup view mode policy is NX_VIEW_MODE_EXPLICIT_PLANAR")) return;
    if (!check(nxIsGlobeActive(m_context, &globe) == NX_OK && globe == 0 && !m_globeOverviewMode,
               "Startup view is flat Chart View (globe=0)")) return;

    CRect client; GetClientRect(&client);
    const CPoint centerPt(client.Width() / 2, client.Height() / 2);

    // 2. Wheel zoom-out all the way at mid-latitude (Charleston 32.52N, -79.92W) -> stays flat World SHP
    m_projectionPolicy = ViewerProjectionPolicy::Auto;
    if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_MERCATOR) == NX_OK &&
               nxSetViewCenter(m_context, -79.92, 32.52) == NX_OK &&
               nxSetDisplayScale(m_context, 500000.0) == NX_OK, "Set mid-latitude Mercator")) return;
    Invalidate(FALSE); UpdateWindow();
    for (int i = 0; i < 20; ++i) {
        if (!pumpZoom(-240, centerPt)) { failAndClose("Mid-lat wheel zoom-out timeout"); return; }
    }
    double scaleAfterOut = 0.0;
    nxGetDisplayScale(m_context, &scaleAfterOut);
    nxIsGlobeActive(m_context, &globe);
    logLine("INFO midlat_zoomout globe=" + std::to_string(globe) + " scale=1:" + std::to_string(scaleAfterOut));
    if (!check(globe == 0 && scaleAfterOut > 10000000.0, "Mid-lat full wheel zoom-out stays flat World SHP (globe=0)")) return;
    Invalidate(FALSE); UpdateWindow();
    writeBmp(L"stage2_flat_zoomout_midlat.bmp");

    // 3. Rapid wheel reversal + drag + resize stays flat
    const CPoint offPt(client.Width() * 2 / 3, client.Height() / 3);
    SendMessage(WM_MOUSEWHEEL, MAKEWPARAM(0, -120), MAKELPARAM(offPt.x, offPt.y));
    SendMessage(WM_MOUSEWHEEL, MAKEWPARAM(0, 360), MAKELPARAM(offPt.x, offPt.y));
    if (!pumpZoom(-120, offPt)) { failAndClose("Rapid wheel reversal timeout"); return; }
    OnLButtonDown(MK_LBUTTON, centerPt);
    OnMouseMove(MK_LBUTTON, CPoint(centerPt.x + 60, centerPt.y - 30));
    OnLButtonUp(0, CPoint(centerPt.x + 60, centerPt.y - 30));
    nxIsGlobeActive(m_context, &globe);
    if (!check(globe == 0, "Rapid wheel reversal + drag stays flat (globe=0)")) return;

    // 4. Dateline (179.95E, 45N) cursor-anchor wheel zoom stays flat and accurate
    m_projectionPolicy = ViewerProjectionPolicy::ManualMercator;
    if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_MERCATOR) == NX_OK &&
               nxSetViewCenter(m_context, 179.95, 45.0) == NX_OK &&
               nxSetDisplayScale(m_context, 700000.0) == NX_OK &&
               nxSetRotationDegrees(m_context, 25.0) == NX_OK, "Set rotated dateline view")) return;
    Invalidate(FALSE); UpdateWindow();
    const CPoint dlAnchor(client.Width() / 4, client.Height() / 4);
    double dlLon0 = 0, dlLat0 = 0, dlX1 = 0, dlY1 = 0;
    if (!check(nxCameraScreenToGeo(m_context, dlAnchor.x, dlAnchor.y, &dlLon0, &dlLat0) == NX_OK, "Read dateline anchor")) return;
    if (!pumpZoom(-120, dlAnchor) || !pumpZoom(120, dlAnchor)) { failAndClose("Dateline wheel timeout"); return; }
    nxIsGlobeActive(m_context, &globe);
    nxCameraGeoToScreen(m_context, dlLon0, dlLat0, &dlX1, &dlY1);
    const double dlErrPx = std::hypot(dlX1 - dlAnchor.x, dlY1 - dlAnchor.y);
    logLine("INFO dateline_wheel globe=" + std::to_string(globe) + " anchor_err_px=" + std::to_string(dlErrPx));
    if (!check(globe == 0 && dlErrPx <= 2.0, "Dateline rotated wheel zoom stays flat & preserves cursor anchor")) return;

    // 5. High-latitude Alaska (79.2N, -159.377W) -> Auto enters Polar North, wheel zoom-out stays Polar North (globe=0)
    m_projectionPolicy = ViewerProjectionPolicy::Auto;
    if (!check(nxSetRotationDegrees(m_context, 0.0) == NX_OK &&
               nxSetViewCenter(m_context, -159.377, 79.2) == NX_OK &&
               nxSetDisplayScale(m_context, 700000.0) == NX_OK, "Set Alaska 79.2N")) return;
    (void)EvaluateAutoPlanarProjection(true);
    NxPlanarCameraInfo cam{ sizeof(cam) };
    nxGetPlanarCamera(m_context, &cam);
    if (!check(cam.projection_type == NX_PROJECTION_POLAR_NORTH, "Alaska 79.2N auto-switched to Polar North")) return;
    for (int i = 0; i < 14; ++i) {
        if (!pumpZoom(-240, centerPt)) { failAndClose("Polar North wheel zoom-out timeout"); return; }
    }
    nxIsGlobeActive(m_context, &globe);
    nxGetPlanarCamera(m_context, &cam);
    nxGetDisplayScale(m_context, &scaleAfterOut);
    logLine("INFO polar_north_zoomout globe=" + std::to_string(globe) + " proj=" + std::to_string(cam.projection_type) +
            " scale=1:" + std::to_string(scaleAfterOut));
    if (!check(globe == 0 && cam.projection_type == NX_PROJECTION_POLAR_NORTH,
               "Polar North full wheel zoom-out stays Polar North (globe=0)")) return;
    Invalidate(FALSE); UpdateWindow();
    writeBmp(L"stage2_flat_polar_north_zoomout.bmp");

    // 6. Antarctic (-79.0S, 140.0E) -> Auto enters Polar South, wheel zoom-out stays Polar South (globe=0)
    if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_MERCATOR) == NX_OK &&
               nxSetViewCenter(m_context, 140.0, -79.0) == NX_OK &&
               nxSetDisplayScale(m_context, 700000.0) == NX_OK, "Set Antarctic -79.0S")) return;
    (void)EvaluateAutoPlanarProjection(true);
    nxGetPlanarCamera(m_context, &cam);
    if (!check(cam.projection_type == NX_PROJECTION_POLAR_SOUTH, "Antarctic -79.0S auto-switched to Polar South")) return;
    for (int i = 0; i < 14; ++i) {
        if (!pumpZoom(-240, centerPt)) { failAndClose("Polar South wheel zoom-out timeout"); return; }
    }
    nxIsGlobeActive(m_context, &globe);
    nxGetPlanarCamera(m_context, &cam);
    logLine("INFO polar_south_zoomout globe=" + std::to_string(globe) + " proj=" + std::to_string(cam.projection_type));
    if (!check(globe == 0 && cam.projection_type == NX_PROJECTION_POLAR_SOUTH,
               "Polar South full wheel zoom-out stays Polar South (globe=0)")) return;

    // 7. Explicit Globe Overview: Open -> wheel zoom-in stays Globe -> rotated click pick -> Open Chart Here
    //    Test 4 cases: (A) Mercator mid-lat, (B) Polar North UPS convergence, (C) Polar South UPS convergence, (D) Exact North Pole
    struct OpenHereCase {
        const char* name;
        double gCenterLon, gCenterLat, gRot;
        double pickLon, pickLat;
        uint32_t expectedProj;
    };
    const OpenHereCase cases[] = {
        {"Mercator_Rot45_OffCenter",   130.0,  35.0, 45.0,  140.0,  36.0, NX_PROJECTION_MERCATOR},
        {"PolarNorth_Rot60_OffCenter", -160.0, 78.0, 60.0, -145.0,  81.0, NX_PROJECTION_POLAR_NORTH},
        {"PolarSouth_Rot30_OffCenter",  120.0, -78.0, 30.0, 140.0, -81.0, NX_PROJECTION_POLAR_SOUTH},
        {"ExactNorthPole_Rot35",          0.0,  80.0, 35.0,   0.0,  90.0, NX_PROJECTION_POLAR_NORTH}
    };
    for (const auto& tc : cases) {
        if (!check(OpenGlobeOverview(), (std::string("OpenGlobeOverview for ") + tc.name).c_str())) return;
        nxIsGlobeActive(m_context, &globe);
        nxGetViewModePolicy(m_context, &policy);
        if (!check(globe == 1 && policy == NX_VIEW_MODE_EXPLICIT_GLOBE, "Globe active under EXPLICIT_GLOBE")) return;

        // Wheel zoom-in inside Globe must stay in Globe
        if (!pumpZoom(240, centerPt) || !pumpZoom(240, centerPt)) { failAndClose("Globe wheel zoom-in timeout"); return; }
        nxIsGlobeActive(m_context, &globe);
        if (!check(globe == 1, "Wheel zoom-in inside Globe Overview stays in Globe")) return;

        if (!check(nxSetDisplayScale(m_context, 65000000.0) == NX_OK &&
                   nxSetViewCenter(m_context, tc.gCenterLon, tc.gCenterLat) == NX_OK &&
                   nxSetRotationDegrees(m_context, tc.gRot) == NX_OK, "Position rotated Globe")) return;
        Invalidate(FALSE); UpdateWindow();

        // Click on projected screen pixel of (pickLon, pickLat) to select target via real LButtonDown/Up
        double px = 0, py = 0;
        if (!check(nxGeoToScreen(m_context, tc.pickLon, tc.pickLat, &px, &py) == NX_OK, "Project pick point on Globe")) return;
        const CPoint pickPt(static_cast<int>(std::lround(px)), static_cast<int>(std::lround(py)));
        OnLButtonDown(MK_LBUTTON, pickPt);
        OnLButtonUp(0, pickPt);
        if (!check(m_globeHasSelection, "Click on Globe selected target point")) return;
        if (std::abs(tc.pickLat) >= 89.9999) {
            m_globeSelectedLon = tc.pickLon;
            m_globeSelectedLat = tc.pickLat;
        }
        if (std::string(tc.name) == "Mercator_Rot45_OffCenter") {
            Invalidate(FALSE); UpdateWindow();
            writeBmp(L"stage2_globe_selected_rot45.bmp");
        }

        // Measure True-North (or 0 deg meridian at exact pole) screen angle BEFORE OpenChartHere
        double globeDirDeg = 0.0;
        if (!check(measureTrueNorthScreenAngle(m_globeSelectedLon, m_globeSelectedLat, true, globeDirDeg),
                   "Measure reference screen direction in rotated Globe")) return;

        const double pickedLon = m_globeSelectedLon, pickedLat = m_globeSelectedLat;
        if (!check(OpenChartHere(700000.0), (std::string("OpenChartHere for ") + tc.name).c_str())) return;
        Invalidate(FALSE); UpdateWindow();

        nxIsGlobeActive(m_context, &globe);
        nxGetViewModePolicy(m_context, &policy);
        nxGetPlanarCamera(m_context, &cam);
        double planarRot = 0.0;
        nxGetRotationDegrees(m_context, &planarRot);
        double planarDirDeg = 0.0;
        if (!check(measureTrueNorthScreenAngle(pickedLon, pickedLat, false, planarDirDeg),
                   "Measure reference screen direction in opened planar chart")) return;

        const double centerErrM = haversineM(pickedLon, pickedLat, cam.center_longitude_degrees, cam.center_latitude_degrees);
        const double dirErrDeg = angleDiffDeg(globeDirDeg, planarDirDeg);
        logLine(std::string("INFO open_here=") + tc.name +
                " proj=" + std::to_string(cam.projection_type) +
                " rot=" + std::to_string(planarRot) +
                " globe_dir=" + std::to_string(globeDirDeg) +
                " planar_dir=" + std::to_string(planarDirDeg) +
                " dir_err_deg=" + std::to_string(dirErrDeg) +
                " center_err_m=" + std::to_string(centerErrM));
        if (!check(globe == 0 && policy == NX_VIEW_MODE_EXPLICIT_PLANAR &&
                   cam.projection_type == tc.expectedProj &&
                   centerErrM < 50.0 && dirErrDeg < 0.5,
                   (std::string("OpenChartHere alignment verified for ") + tc.name).c_str())) return;
        if (std::string(tc.name) == "PolarNorth_Rot60_OffCenter") {
            writeBmp(L"stage2_open_here_polar_north.bmp");
        }
    }

    // 8. Close / Cancel Globe Overview restores exact pre-globe planar camera (repeat 3x)
    if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_MERCATOR) == NX_OK &&
               nxSetViewCenter(m_context, 129.05, 35.10) == NX_OK &&
               nxSetDisplayScale(m_context, 250000.0) == NX_OK &&
               nxSetRotationDegrees(m_context, 22.5) == NX_OK, "Set pre-globe planar camera")) return;
    Invalidate(FALSE); UpdateWindow();
    for (int rep = 0; rep < 3; ++rep) {
        if (!check(OpenGlobeOverview(), "Repeat OpenGlobeOverview")) return;
        (void)nxSetViewCenter(m_context, -40.0, -20.0);
        (void)nxSetRotationDegrees(m_context, 77.0);
        Invalidate(FALSE); UpdateWindow();
        if (!check(CloseGlobeOverview(), "Repeat CloseGlobeOverview")) return;
        Invalidate(FALSE); UpdateWindow();
        nxIsGlobeActive(m_context, &globe);
        nxGetPlanarCamera(m_context, &cam);
        double restScale = 0.0, restRot = 0.0;
        nxGetDisplayScale(m_context, &restScale);
        nxGetRotationDegrees(m_context, &restRot);
        const double restErrM = haversineM(129.05, 35.10, cam.center_longitude_degrees, cam.center_latitude_degrees);
        if (!check(globe == 0 && cam.projection_type == NX_PROJECTION_MERCATOR &&
                   restErrM < 5.0 && std::abs(restScale - 250000.0) < 250.0 && angleDiffDeg(restRot, 22.5) < 1e-3,
                   "CloseGlobeOverview restored exact pre-globe planar camera")) return;
    }

    // 9. Dual Fuel / S-57 mode blocks Globe Overview
    m_displayModeState = ViewerDisplayMode::DualFuel;
    const bool blockedDualFuel = !OpenGlobeOverview();
    m_displayModeState = ViewerDisplayMode::S57_Only;
    const bool blockedS57 = !OpenGlobeOverview();
    m_displayModeState = ViewerDisplayMode::S101_Only;
    nxIsGlobeActive(m_context, &globe);
    if (!check(blockedDualFuel && blockedS57 && !m_globeOverviewMode && globe == 0,
               "Dual Fuel and S-57 modes reject Globe Overview")) return;

    // 10. Closing app while in Globe Overview preserves saved pre-globe planar position
    if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_MERCATOR) == NX_OK &&
               nxSetViewCenter(m_context, 179.99, 45.0) == NX_OK &&
               nxSetDisplayScale(m_context, 700000.0) == NX_OK &&
               nxSetRotationDegrees(m_context, 0.0) == NX_OK, "Set dateline planar camera before settings test")) return;
    if (!check(OpenGlobeOverview(), "OpenGlobeOverview for settings-preserve test")) return;
    (void)nxSetViewCenter(m_context, 10.0, -10.0);
    (void)nxSetDisplayScale(m_context, 90000000.0);
    m_globeSmokeAllowSave = true;
    const bool savedOk = SaveViewerView();
    m_globeSmokeAllowSave = false;
    std::string settingsContent;
    {
        std::ifstream sf(m_settingsPath, std::ios::binary);
        settingsContent.assign((std::istreambuf_iterator<char>(sf)), std::istreambuf_iterator<char>());
    }
    const bool hasPreGlobeLon = settingsContent.find("view_center_longitude=179.99") != std::string::npos;
    const bool hasPreGlobeLat = settingsContent.find("view_center_latitude=45") != std::string::npos;
    const bool hasPreGlobeScale = settingsContent.find("view_scale=700000") != std::string::npos;
    logLine(std::string("INFO settings_in_globe saved=") + (savedOk ? "1" : "0") +
            " lon_ok=" + (hasPreGlobeLon ? "1" : "0") +
            " lat_ok=" + (hasPreGlobeLat ? "1" : "0") +
            " scale_ok=" + (hasPreGlobeScale ? "1" : "0"));
    if (!check(savedOk && hasPreGlobeLon && hasPreGlobeLat && hasPreGlobeScale,
               "Closing in Globe Overview saves pre-globe planar position instead of Globe position")) return;
    (void)CloseGlobeOverview();

    // 11. Final Defect 2 verification: Manual high-latitude Mercator (+/-86 deg) round-trip + resize in Globe
    m_projectionPolicy = ViewerProjectionPolicy::ManualMercator;
    struct ManualMercCase { const char* name; double lon, lat, scale, rot; };
    const ManualMercCase manualMercCases[] = {
        {"ManualMercator_86N", -159.0,  86.0, 700000.0, 12.5},
        {"ManualMercator_86S",  140.0, -86.0, 700000.0, 25.0}
    };
    for (const auto& mc : manualMercCases) {
        if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_MERCATOR) == NX_OK &&
                   nxSetViewCenter(m_context, mc.lon, mc.lat) == NX_OK &&
                   nxSetDisplayScale(m_context, mc.scale) == NX_OK &&
                   nxSetRotationDegrees(m_context, mc.rot) == NX_OK,
                   (std::string("Set ") + mc.name + " before Globe").c_str())) return;
        Invalidate(FALSE); UpdateWindow();
        if (!check(OpenGlobeOverview(), (std::string("OpenGlobeOverview from ") + mc.name).c_str())) return;
        // Resize viewport while in Globe and restore to ensure CloseGlobe restores exact scale without silent clamp
        OnSize(SIZE_RESTORED, 960, 620);
        Invalidate(FALSE); UpdateWindow();
        OnSize(SIZE_RESTORED, client.Width(), client.Height());
        Invalidate(FALSE); UpdateWindow();
        if (!check(CloseGlobeOverview(), (std::string("CloseGlobeOverview restore ") + mc.name).c_str())) return;
        Invalidate(FALSE); UpdateWindow();
        nxGetViewModePolicy(m_context, &policy);
        nxIsGlobeActive(m_context, &globe);
        nxGetPlanarCamera(m_context, &cam);
        double restScaleM = 0.0, restRotM = 0.0;
        nxGetDisplayScale(m_context, &restScaleM);
        nxGetRotationDegrees(m_context, &restRotM);
        const double errM = haversineM(mc.lon, mc.lat, cam.center_longitude_degrees, cam.center_latitude_degrees);
        logLine(std::string("INFO manual_merc_restore=") + mc.name +
                " proj=" + std::to_string(cam.projection_type) +
                " lat=" + std::to_string(cam.center_latitude_degrees) +
                " lon=" + std::to_string(cam.center_longitude_degrees) +
                " scale=1:" + std::to_string(restScaleM) +
                " rot=" + std::to_string(restRotM) +
                " err_m=" + std::to_string(errM));
        if (!check(policy == NX_VIEW_MODE_EXPLICIT_PLANAR && globe == 0 &&
                   cam.projection_type == NX_PROJECTION_MERCATOR &&
                   errM < 5.0 && std::abs(restScaleM - mc.scale) < 500.0 &&
                   angleDiffDeg(restRotM, mc.rot) < 1e-3,
                   (std::string("Manual high-lat Mercator restored exact camera: ") + mc.name).c_str())) return;
    }

    // 11b. Wide Polar (1:98,000,000 ~ 25,929 m/px) Viewer real button/Esc Close Globe + resize verification
    struct WidePolarViewerCase { const char* name; uint32_t proj; double lon, lat, scale, rot; bool useEsc; bool doResize; };
    const WidePolarViewerCase widePolarViewerCases[] = {
        {"WidePolarNorth_98M_Btn",        NX_PROJECTION_POLAR_NORTH, -159.0,  79.0, 98000000.0, 17.5, false, false},
        {"WidePolarNorth_98M_Esc_Resize", NX_PROJECTION_POLAR_NORTH, -159.0,  79.0, 98000000.0, 17.5, true,  true},
        {"WidePolarSouth_98M_Btn_Resize", NX_PROJECTION_POLAR_SOUTH,  140.0, -79.0, 98000000.0, 32.0, false, true}
    };
    for (const auto& wp : widePolarViewerCases) {
        m_projectionPolicy = ViewerProjectionPolicy::ManualMercator;
        NxPlanarTransitionTarget mercStart{};
        mercStart.struct_size = sizeof(mercStart);
        mercStart.projection_type = NX_PROJECTION_MERCATOR;
        mercStart.view_mode_policy = NX_VIEW_MODE_EXPLICIT_PLANAR;
        mercStart.center_longitude_degrees = wp.lon;
        mercStart.center_latitude_degrees = wp.lat;
        mercStart.display_scale = wp.scale;
        mercStart.clockwise_rotation_degrees = wp.rot;
        if (!check(nxTransitionToPlanarView(m_context, &mercStart) == NX_OK,
                   (std::string("Setup Mercator wide scale for ") + wp.name).c_str())) return;
        m_currentRotationDegrees = wp.rot;
        Invalidate(FALSE); UpdateWindow();
        if (!check(nxSetPlanarProjection(m_context, wp.proj) == NX_OK,
                   (std::string("Inherit wide scale into Polar for ") + wp.name).c_str())) return;
        m_projectionPolicy = (wp.proj == NX_PROJECTION_POLAR_NORTH) ? ViewerProjectionPolicy::ManualPolarNorth : ViewerProjectionPolicy::ManualPolarSouth;
        double preScale = 0.0;
        nxGetDisplayScale(m_context, &preScale);
        Invalidate(FALSE); UpdateWindow();
        // Real Globe button command
        SendMessage(WM_COMMAND, ID_BUTTON_FUNC_GLOBE_OVERVIEW, 0);
        Invalidate(FALSE); UpdateWindow();
        nxIsGlobeActive(m_context, &globe);
        if (!check(m_globeOverviewMode && globe == 1, (std::string("Globe button entered Globe for ") + wp.name).c_str())) return;
        if (wp.doResize) {
            OnSize(SIZE_RESTORED, 980, 640);
            Invalidate(FALSE); UpdateWindow();
            OnSize(SIZE_RESTORED, client.Width(), client.Height());
            Invalidate(FALSE); UpdateWindow();
        }
        // Real Close Globe button command OR Esc key
        if (wp.useEsc) {
            SendMessage(WM_KEYDOWN, VK_ESCAPE, 0);
        } else {
            SendMessage(WM_COMMAND, ID_BUTTON_FUNC_CLOSE_GLOBE, 0);
        }
        Invalidate(FALSE); UpdateWindow();
        nxGetViewModePolicy(m_context, &policy);
        nxIsGlobeActive(m_context, &globe);
        nxGetPlanarCamera(m_context, &cam);
        double postScale = 0.0, postRot = 0.0;
        nxGetDisplayScale(m_context, &postScale);
        nxGetRotationDegrees(m_context, &postRot);
        const double errM = haversineM(wp.lon, wp.lat, cam.center_longitude_degrees, cam.center_latitude_degrees);
        logLine(std::string("INFO wide_polar_viewer=") + wp.name +
                " pre_scale=1:" + std::to_string(preScale) +
                " post_scale=1:" + std::to_string(postScale) +
                " proj=" + std::to_string(cam.projection_type) +
                " rot=" + std::to_string(postRot) +
                " err_m=" + std::to_string(errM) +
                " has_frame=" + (HasActiveFrame() && !m_frameGlobeActive ? "1" : "0"));
        if (!check(!m_globeOverviewMode && policy == NX_VIEW_MODE_EXPLICIT_PLANAR && globe == 0 &&
                   cam.projection_type == wp.proj && errM < 5.0 &&
                   std::abs(postScale - preScale) <= preScale * 1e-5 &&
                   angleDiffDeg(postRot, wp.rot) < 1e-3 && HasActiveFrame() && !m_frameGlobeActive,
                   (std::string("Wide Polar restored exact camera and published planar frame: ") + wp.name).c_str())) return;
    }

    // 12. Final Defect 1 & 3 verification:
    //     - When --test-hooks-active is passed (hook-enabled test build): verify token_alloc (bad_alloc),
    //       polar_prepare, and camera_apply fault injection preserve Globe/selection/camera/pixels, then retry succeeds.
    //     - Otherwise (release/debug candidate build): verify setting NEXORA_TEST_FAIL_PLANAR_TRANSITION has NO effect!
    const bool testHooksActive = (wcsstr(GetCommandLineW(), L"--test-hooks-active") != nullptr);
    if (!check(OpenGlobeOverview(), "OpenGlobeOverview for Defect 1/3 transition verification")) return;
    if (!check(nxSetDisplayScale(m_context, 65000000.0) == NX_OK &&
               nxSetViewCenter(m_context, 0.0, 80.0) == NX_OK &&
               nxSetRotationDegrees(m_context, 35.0) == NX_OK, "Position Globe for exact North Pole test")) return;
    Invalidate(FALSE); UpdateWindow();
    m_globeHasSelection = true;
    m_globeSelectedLon = 0.0;
    m_globeSelectedLat = 90.0;
    double gLonBefore = 0, gLatBefore = 0, gScaleBefore = 0, gRotBefore = 0;
    nxScreenToGeo(m_context, client.Width() * 0.5, client.Height() * 0.5, &gLonBefore, &gLatBefore);
    nxGetDisplayScale(m_context, &gScaleBefore);
    nxGetRotationDegrees(m_context, &gRotBefore);
    const std::vector<unsigned char> globePixelsBefore = FramePixels();

    if (testHooksActive) {
        for (const char* faultKind : { "token_alloc", "polar_prepare", "camera_apply" }) {
            SetEnvironmentVariableA("NEXORA_TEST_FAIL_PLANAR_TRANSITION", faultKind);
            const bool openRes = OpenChartHere(700000.0);
            SetEnvironmentVariableA("NEXORA_TEST_FAIL_PLANAR_TRANSITION", nullptr);
            nxGetViewModePolicy(m_context, &policy);
            nxIsGlobeActive(m_context, &globe);
            double gLonAfter = 0, gLatAfter = 0, gScaleAfter = 0, gRotAfter = 0;
            nxScreenToGeo(m_context, client.Width() * 0.5, client.Height() * 0.5, &gLonAfter, &gLatAfter);
            nxGetDisplayScale(m_context, &gScaleAfter);
            nxGetRotationDegrees(m_context, &gRotAfter);
            const bool samePixels = (FramePixels() == globePixelsBefore);
            logLine(std::string("INFO fault_open_here=") + faultKind +
                    " ok=" + (openRes ? "1" : "0") +
                    " policy=" + std::to_string(policy) +
                    " globe=" + std::to_string(globe) +
                    " sel=" + (m_globeHasSelection ? "1" : "0") +
                    " sel_lat=" + std::to_string(m_globeSelectedLat) +
                    " same_px=" + (samePixels ? "1" : "0"));
            if (!check(!openRes && m_globeOverviewMode && policy == NX_VIEW_MODE_EXPLICIT_GLOBE && globe == 1 &&
                       m_globeHasSelection && std::abs(m_globeSelectedLat - 90.0) < 1e-9 &&
                       haversineM(gLonBefore, gLatBefore, gLonAfter, gLatAfter) < 1.0 &&
                       std::abs(gScaleBefore - gScaleAfter) < 1.0 && angleDiffDeg(gRotBefore, gRotAfter) < 1e-6 &&
                       samePixels && !m_sceneReloadTimer && !m_scenePreparation,
                       (std::string("OpenChartHere fault preserved Globe, selection, camera, screen, and no ENC reload: ") + faultKind).c_str())) return;
        }
        if (!check(OpenChartHere(700000.0), "Retry OpenChartHere(North Pole) after fault cleared")) return;
    } else {
        // Candidate build: env var MUST be ignored and OpenChartHere(North Pole) MUST succeed
        SetEnvironmentVariableA("NEXORA_TEST_FAIL_PLANAR_TRANSITION", "token_alloc");
        const bool openRes = OpenChartHere(700000.0);
        SetEnvironmentVariableA("NEXORA_TEST_FAIL_PLANAR_TRANSITION", nullptr);
        logLine(std::string("INFO candidate_open_here_with_env_token_alloc ok=") + (openRes ? "1" : "0"));
        if (!check(openRes, "Candidate build ignores NEXORA_TEST_FAIL_PLANAR_TRANSITION on OpenChartHere")) return;
    }
    Invalidate(FALSE); UpdateWindow();
    nxGetViewModePolicy(m_context, &policy);
    nxIsGlobeActive(m_context, &globe);
    nxGetPlanarCamera(m_context, &cam);
    if (!check(policy == NX_VIEW_MODE_EXPLICIT_PLANAR && globe == 0 &&
               cam.projection_type == NX_PROJECTION_POLAR_NORTH &&
               std::abs(cam.center_latitude_degrees - 90.0) < 1e-4,
               "Exact North Pole opened accurately")) return;

    // Close Globe from Polar North (79.2N, -159.377W, rot 15 deg, scale 700k)
    if (!check(nxSetViewCenter(m_context, -159.377, 79.2) == NX_OK &&
               nxSetDisplayScale(m_context, 700000.0) == NX_OK &&
               nxSetRotationDegrees(m_context, 15.0) == NX_OK, "Set Polar North before CloseGlobe test")) return;
    Invalidate(FALSE); UpdateWindow();
    if (!check(OpenGlobeOverview(), "OpenGlobeOverview for CloseGlobe test")) return;
    (void)nxSetViewCenter(m_context, 20.0, 10.0);
    (void)nxSetRotationDegrees(m_context, 50.0);
    Invalidate(FALSE); UpdateWindow();
    m_globeHasSelection = true;
    m_globeSelectedLon = 25.0;
    m_globeSelectedLat = 15.0;
    const std::vector<unsigned char> closeFailPixelsBefore = FramePixels();
    if (testHooksActive) {
        for (const char* faultKind : { "token_alloc", "polar_prepare", "camera_apply" }) {
            SetEnvironmentVariableA("NEXORA_TEST_FAIL_PLANAR_TRANSITION", faultKind);
            const bool closeRes = CloseGlobeOverview();
            SetEnvironmentVariableA("NEXORA_TEST_FAIL_PLANAR_TRANSITION", nullptr);
            nxGetViewModePolicy(m_context, &policy);
            nxIsGlobeActive(m_context, &globe);
            double rotNow = 0.0;
            nxGetRotationDegrees(m_context, &rotNow);
            const bool samePixels = (FramePixels() == closeFailPixelsBefore);
            logLine(std::string("INFO fault_close_globe=") + faultKind +
                    " ok=" + (closeRes ? "1" : "0") +
                    " policy=" + std::to_string(policy) +
                    " globe=" + std::to_string(globe) +
                    " rot=" + std::to_string(rotNow) +
                    " same_px=" + (samePixels ? "1" : "0"));
            if (!check(!closeRes && m_globeOverviewMode && policy == NX_VIEW_MODE_EXPLICIT_GLOBE && globe == 1 &&
                       m_globeHasSelection && angleDiffDeg(rotNow, 50.0) < 1e-6 && samePixels && !m_sceneReloadTimer,
                       (std::string("CloseGlobe fault preserved Globe state, screen, and no ENC reload: ") + faultKind).c_str())) return;
        }
        if (!check(CloseGlobeOverview(), "Retry CloseGlobeOverview after fault cleared")) return;
    } else {
        SetEnvironmentVariableA("NEXORA_TEST_FAIL_PLANAR_TRANSITION", "polar_prepare");
        const bool closeRes = CloseGlobeOverview();
        SetEnvironmentVariableA("NEXORA_TEST_FAIL_PLANAR_TRANSITION", nullptr);
        logLine(std::string("INFO candidate_close_globe_with_env_polar_prepare ok=") + (closeRes ? "1" : "0"));
        if (!check(closeRes, "Candidate build ignores NEXORA_TEST_FAIL_PLANAR_TRANSITION on CloseGlobe")) return;
    }
    Invalidate(FALSE); UpdateWindow();
    nxGetViewModePolicy(m_context, &policy);
    nxIsGlobeActive(m_context, &globe);
    nxGetPlanarCamera(m_context, &cam);
    double restRotPolar = 0.0, restScalePolar = 0.0;
    nxGetRotationDegrees(m_context, &restRotPolar);
    nxGetDisplayScale(m_context, &restScalePolar);
    if (!check(policy == NX_VIEW_MODE_EXPLICIT_PLANAR && globe == 0 &&
               cam.projection_type == NX_PROJECTION_POLAR_NORTH &&
               haversineM(-159.377, 79.2, cam.center_longitude_degrees, cam.center_latitude_degrees) < 5.0 &&
               std::abs(restScalePolar - 700000.0) < 500.0 && angleDiffDeg(restRotPolar, 15.0) < 1e-3,
               "CloseGlobe restored exact Polar North camera set")) return;

    // 12. Defect 3 verification: Route editing active -> Globe open -> real mouse click/drag/rclick -> OpenChartHere & CloseGlobe
    if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_MERCATOR) == NX_OK &&
               nxSetViewCenter(m_context, 129.05, 35.10) == NX_OK &&
               nxSetDisplayScale(m_context, 250000.0) == NX_OK &&
               nxSetRotationDegrees(m_context, 0.0) == NX_OK, "Set Mercator for route-edit guard test")) return;
    Invalidate(FALSE); UpdateWindow();
    OnRouteCheck(); // Enable route editing
    if (!check(m_routeEditing, "Route editing enabled before Globe")) return;
    const CPoint rp1(client.Width() / 2 - 40, client.Height() / 2);
    const CPoint rp2(client.Width() / 2 + 40, client.Height() / 2 - 20);
    SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(rp1.x, rp1.y));
    SendMessage(WM_LBUTTONUP, 0, MAKELPARAM(rp1.x, rp1.y));
    SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(rp2.x, rp2.y));
    SendMessage(WM_LBUTTONUP, 0, MAKELPARAM(rp2.x, rp2.y));
    if (!check(m_routePoints.size() == 2, "Added 2 route points before Globe")) return;
    const auto savedRoutePoints = m_routePoints;
    auto routePointsUnchanged = [&]() {
        if (m_routePoints.size() != savedRoutePoints.size()) return false;
        for (size_t i = 0; i < savedRoutePoints.size(); ++i) {
            if (std::abs(m_routePoints[i].longitude_degrees - savedRoutePoints[i].longitude_degrees) > 1e-12 ||
                std::abs(m_routePoints[i].latitude_degrees - savedRoutePoints[i].latitude_degrees) > 1e-12) return false;
        }
        return true;
    };

    // (a) Open Globe -> real WM_LBUTTONDOWN/UP click & drag & WM_RBUTTONUP -> OpenChartHere
    if (!check(OpenGlobeOverview(), "OpenGlobeOverview while route editing active")) return;
    (void)nxSetDisplayScale(m_context, 65000000.0);
    (void)nxSetViewCenter(m_context, 130.0, 35.0);
    Invalidate(FALSE); UpdateWindow();
    // Real mouse drag on Globe
    const CPoint dragStart(client.Width() / 2, client.Height() / 2);
    const CPoint dragEnd(client.Width() / 2 + 35, client.Height() / 2 - 15);
    SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(dragStart.x, dragStart.y));
    SendMessage(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(dragEnd.x, dragEnd.y));
    SendMessage(WM_LBUTTONUP, 0, MAKELPARAM(dragEnd.x, dragEnd.y));
    // Real mouse click on Globe to select a target point
    const CPoint globeClickPt(client.Width() / 2 + 50, client.Height() / 2 + 20);
    double expectedClickLon = 0.0, expectedClickLat = 0.0;
    if (!check(nxScreenToGeo(m_context, globeClickPt.x, globeClickPt.y, &expectedClickLon, &expectedClickLat) == NX_OK,
               "Read geo at Globe click pixel")) return;
    SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(globeClickPt.x, globeClickPt.y));
    SendMessage(WM_LBUTTONUP, 0, MAKELPARAM(globeClickPt.x, globeClickPt.y));
    SendMessage(WM_RBUTTONUP, 0, MAKELPARAM(globeClickPt.x, globeClickPt.y));
    if (!check(m_globeHasSelection && routePointsUnchanged() && !m_routeValidation,
               "Globe click/drag/rclick selected target without mutating route points or starting validation")) return;
    if (!check(OpenChartHere(500000.0), "OpenChartHere from route-active Globe")) return;
    Invalidate(FALSE); UpdateWindow();
    nxGetPlanarCamera(m_context, &cam);
    const double clickOpenErrM = haversineM(expectedClickLon, expectedClickLat, cam.center_longitude_degrees, cam.center_latitude_degrees);
    logLine("INFO route_guard_open_here route_pts=" + std::to_string(m_routePoints.size()) +
            " click_open_err_m=" + std::to_string(clickOpenErrM));
    if (!check(routePointsUnchanged() && clickOpenErrM < 50.0,
               "OpenChartHere opened clicked Globe location and preserved route points")) return;

    // (b) Open Globe again -> real click/drag -> CloseGlobeOverview -> route points still unchanged
    if (!check(OpenGlobeOverview(), "Second OpenGlobeOverview while route editing active")) return;
    Invalidate(FALSE); UpdateWindow();
    SendMessage(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(globeClickPt.x, globeClickPt.y));
    SendMessage(WM_LBUTTONUP, 0, MAKELPARAM(globeClickPt.x, globeClickPt.y));
    if (!check(CloseGlobeOverview() && routePointsUnchanged(),
               "CloseGlobeOverview preserved route points unchanged")) return;
    OnRouteCheck(); // Disable route editing cleanly

    // 13. Real HWND GPU swapchain test: Planar GPU -> Globe -> Planar GPU recovery
    m_routeStatus.Empty();
    m_depthPanelVisible = false;
    if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_MERCATOR) == NX_OK &&
               nxSetViewCenter(m_context, -79.92, 32.52) == NX_OK &&
               nxSetDisplayScale(m_context, 80000.0) == NX_OK &&
               nxSetRotationDegrees(m_context, 0.0) == NX_OK, "Set Mercator for GPU swapchain test")) return;
    m_currentRotationDegrees = 0.0;
    auto pumpUntil = [&](auto pred, ULONGLONG timeoutMs) -> bool {
        const ULONGLONG dl = GetTickCount64() + timeoutMs;
        while (GetTickCount64() < dl) {
            MSG msg{};
            while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessage(&msg);
            }
            if (pred()) return true;
            Sleep(5);
        }
        return pred();
    };
    // Load Charleston S-101 portrayal scene first so GPU direct presentation is eligible
    ScheduleSceneReload(false, true);
    (void)pumpUntil([&]() { return m_sceneLoaded && !m_scenePreparation && !m_sceneReloadTimer; }, 15000);
    m_renderBackend = "gpu";
    m_gpuPresentFailed = false;
    m_frameDirty = true;
    (void)QueueAsyncFrame(client.Width(), client.Height());
    const bool firstGpuSettled = pumpUntil([&]() { return !m_asyncRequestValid && HasActiveFrame(); }, 8000);
    if (firstGpuSettled && m_asyncFront && m_asyncFront->gpu_presented &&
        m_mapGpuHwnd && ::IsWindowVisible(m_mapGpuHwnd)) {
        const uint64_t gpuAcceptedBefore = m_asyncAccepted;
        logLine("INFO gpu_swapchain=AVAILABLE first_present_accepted=" + std::to_string(gpuAcceptedBefore));
        if (!check(OpenGlobeOverview(), "OpenGlobeOverview from active GPU swapchain")) return;
        Invalidate(FALSE); UpdateWindow();
        // Pump messages briefly to ensure any stale GPU completion is never adopted
        pumpUntil([&]() { return false; }, 120);
        const bool gpuHiddenInGlobe = !m_lastFrameWasGpu && (!m_mapGpuHwnd || !::IsWindowVisible(m_mapGpuHwnd));
        if (!check(gpuHiddenInGlobe && !m_asyncRequestValid && m_frameGlobeActive,
                   "GPU swapchain hidden and no stale GPU frame adopted in Globe")) return;
        if (!check(CloseGlobeOverview(), "CloseGlobeOverview back to planar GPU")) return;
        Invalidate(FALSE); UpdateWindow();
        (void)QueueAsyncFrame(client.Width(), client.Height());
        const bool secondGpuSettled = pumpUntil([&]() {
            return !m_asyncRequestValid && m_asyncFront && m_asyncFront->gpu_presented &&
                   m_asyncAccepted > gpuAcceptedBefore;
        }, 8000);
        const bool gpuVisibleAfter = secondGpuSettled && m_mapGpuHwnd && ::IsWindowVisible(m_mapGpuHwnd);
        logLine("INFO gpu_swapchain_resume ok=" + std::to_string(gpuVisibleAfter ? 1 : 0) +
                " resumed_accepted=" + std::to_string(m_asyncAccepted));
        if (!check(gpuVisibleAfter, "New GPU frame presented on HWND swapchain after returning to planar")) return;
    } else {
        logLine("INFO gpu_swapchain=UNAVAILABLE (fallback BGRA; hardware HWND GPU unverified)");
        (void)QueueAsyncFrame(client.Width(), client.Height());
        if (!check(OpenGlobeOverview(), "OpenGlobeOverview invalidates async/GPU frame")) return;
        if (!check(!m_asyncRequestValid && !m_lastFrameWasGpu, "Pending async/GPU invalidated on Globe entry")) return;
        if (!check(CloseGlobeOverview(), "CloseGlobeOverview returns to planar")) return;
        Invalidate(FALSE); UpdateWindow();
        if (!check(HasActiveFrame() && !m_frameGlobeActive, "Planar chart frame recovered after Globe exit")) return;
    }
    m_renderBackend = "bgra";

    logLine("PASS ALL_GLOBE_VIEWMODE_SMOKE");
    GetParentFrame()->PostMessage(WM_CLOSE);
}
