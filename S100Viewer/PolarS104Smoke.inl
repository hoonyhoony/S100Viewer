void CS100ViewerView::RunPolarS104Smoke()
{
    const auto log = m_settingsPath.parent_path() / L"polar-s104-smoke.txt";
    const auto finish = [&](const char* text) {
        std::ofstream output(log, std::ios::app); output << text << '\n'; output.close();
        KillTimer(33); GetParentFrame()->PostMessage(WM_CLOSE);
    };
    const auto check = [&](bool value, const char* text) {
        std::ofstream output(log, std::ios::app); output << (value ? "PASS " : "FAIL ") << text << '\n'; output.close();
        if (!value) finish("FAIL");
        return value;
    };
    const auto frameHash = [&]() {
        uint64_t h = 1469598103934665603ULL;
        if (m_s102Frame) for (auto v : m_s102Frame->pixels) { h ^= v; h *= 1099511628211ULL; }
        return h;
    };

    if (!m_polarS104SmokeStep) {
        std::ofstream output(log);
        output << "Polar S-104 WLA isolated Viewer smoke (synthetic EPSG:5041 S-102 + 2-timestep S-104 over ARCHD)\n";
        output.close();
        m_polarS104SmokeDeadline = GetTickCount64() + 30000;
        if (!check(m_context != nullptr, "Context ready")) return;
        m_renderBackend = "bgra";
        const fs::path nexoraRoot = LR"(C:\Projects\[Private]\NEXORA\NEXORA)";
        m_sources.s101Root = nexoraRoot / L"data" / L"S101" / L"S101_ROOT_US";
        m_sources.s101Feature = nexoraRoot / L"data" / L"FC" / L"101_Feature_Catalogue" / L"S-101" / L"CATALOGUES" / L"101_Feature_Catalogue_2.0.0.xml";
        m_sources.s101Portrayal = nexoraRoot / L"data" / L"PC" / L"101_Portrayal_Catalogue" / L"S-101" / L"CATALOGUES" / L"101_Portrayal_Catalogue_2.0.0" / L"PortrayalCatalog" / L"portrayal_catalogue.xml";
        m_sources.s101Permit.clear();
        m_sources.s101Signature.clear();
        m_sources.s101Sources.clear();
        m_s101Protected = false;

        CloseS102();
        CloseS104();
        m_sources.gridSources.erase("S102");
        m_sources.gridSources.erase("S104");
        m_sources.s102Root = m_settingsPath.parent_path() / L"polar-s102-cat" / L"catalogue";
        m_sources.s102Portrayal = nexoraRoot / L"data" / L"PC" / L"102_Portrayal_Catalogue" / L"S-102" / L"CATALOGUES" / L"102_Portrayal_Catalogue_3.0.0" / L"PortrayalCatalog" / L"portrayal_catalogue.xml";
        m_sources.s104Root = m_settingsPath.parent_path() / L"polar-s104-cat" / L"catalogue";
        m_sources.s104Feature = nexoraRoot / L"data" / L"FC" / L"104_Feature_Catalogue" / L"S-104" / L"CATALOGUES" / L"104_Feature Catalogue_2.0.0.xml";
        m_s104AllowUnsigned = true;
        m_sources.projectionRoot = nexoraRoot / L"data" / L"proj";

        NxDepthPortrayalSettings depth{sizeof(depth)};
        nxGetDepthPortrayalSettings(m_context, &depth);
        depth.four_shades = 1;
        depth.shallow_contour_meters = 8.0;
        depth.safety_contour_meters = 11.0;
        depth.deep_contour_meters = 20.0;
        nxSetDepthPortrayalSettings(m_context, &depth);

        Invalidate(FALSE); UpdateWindow();
        if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_POLAR_NORTH) == NX_OK, "Switch to Polar North")) return;
        if (!check(nxSetViewCenter(m_context, -159.377, 79.2) == NX_OK, "Set center inside ARCHD (79.2N, -159.377E)")) return;
        if (!check(nxSetDisplayScale(m_context, 700000.0) == NX_OK, "Set scale 1:700,000")) return;
        if (!check(nxSetRotationDegrees(m_context, 25.0) == NX_OK, "Set rotation 25 deg")) return;
        m_frameDirty = true;
        Invalidate(FALSE); UpdateWindow();
        m_polarS104SmokeStep = 1;
        ScheduleSceneReload(false, true);
        return;
    }

    if (GetTickCount64() > m_polarS104SmokeDeadline) {
        std::ofstream output(log, std::ios::app);
        output << "Timeout step=" << m_polarS104SmokeStep << " s104Ready=" << m_s104Ready
               << " s104Status=" << std::string(CT2A(m_s104Status, CP_UTF8))
               << " s102=" << std::string(CT2A(m_s102Status, CP_UTF8))
               << " comp=" << std::string(CT2A(m_s102CompositionStatus, CP_UTF8)) << '\n';
        output.close();
        finish("FAIL timeout");
        return;
    }

    if (m_polarS104SmokeStep == 1) {
        if (!m_sceneLoaded || m_scenePreparation || m_frameDirty || !m_presentBits || m_presentWidth == 0) return;
        OnToggleS102();
        ShowS104(false);
        if (!check(m_s102Enabled && m_s102Worker != nullptr, "Polar S-102 enabled")) return;
        m_polarS104SmokeStep = 2;
        return;
    }

    if (m_polarS104SmokeStep == 2) {
        if (m_s104Pending || !m_s104Ready || m_s104Times.size() < 2) return;
        m_s104Time = m_s104Times[0];
        m_s104Map = true;
        ResetS102Settings();
        RedrawMap(); Invalidate(FALSE); UpdateWindow();
        m_polarS104SmokeStep = 3;
        return;
    }

    if (m_polarS104SmokeStep == 3) {
        if (!m_s102Frame || m_s102Frame->request.epoch != m_s102Epoch || m_s102Frame->request.view.projection_type != 1 ||
            !m_s102Frame->request.adjustMap || m_s102Frame->request.waterTime != m_s104Times[0]) return;
        Invalidate(FALSE); UpdateWindow();
        if (!m_s102CompositeValid || !m_s102Frame->surface) return;

        const auto surf = m_s102Frame->surface;
        NxGeoPoint pt{-159.377, 79.2};
        uint32_t parts[]{0, 1};
        NxWaterLevelGeometry geom{sizeof(geom), 1, 1, 1, &pt, parts};
        NxWaterLevelValue val{sizeof(val)};
        const auto qst = surf->query(surf->handle, &geom, 0, 0, 0, surf->info.vertical_datum_reference, surf->info.vertical_datum_code, "", &val);
        if (!check(qst == NX_OK && (val.flags & 2u) && std::abs(val.substituted_value - 10.0) < 1e-6 &&
            std::abs(val.water_level_meters - 2.5) < 1e-6 && std::abs(val.adjusted_value - 12.5) < 1e-6,
            "Polar S-104 T1 (+2.5m) query matches reference (10.0 -> 12.5 m)")) return;

        m_polarS104T1Hash = frameHash();
        m_polarS104T1Snapshot.assign(m_presentBits, m_presentBits + size_t(m_presentWidth) * m_presentHeight * 4);
        m_s104Time = m_s104Times[1];
        ResetS102Settings();
        if (!check(!m_s102Frame && !m_s102CompositeValid, "Time change immediately clears old WLA frame/composite")) return;
        RedrawMap(); Invalidate(FALSE); UpdateWindow();
        m_polarS104SmokeStep = 4;
        return;
    }

    if (m_polarS104SmokeStep == 4) {
        if (!m_s102Frame || m_s102Frame->request.epoch != m_s102Epoch || m_s102Frame->request.view.projection_type != 1 ||
            !m_s102Frame->request.adjustMap || m_s102Frame->request.waterTime != m_s104Times[1]) return;
        Invalidate(FALSE); UpdateWindow();
        if (!m_s102CompositeValid || !m_s102Frame->surface) return;

        const auto surf = m_s102Frame->surface;
        NxGeoPoint pt{-159.377, 79.2};
        uint32_t parts[]{0, 1};
        NxWaterLevelGeometry geom{sizeof(geom), 1, 1, 1, &pt, parts};
        NxWaterLevelValue val{sizeof(val)};
        const auto qst = surf->query(surf->handle, &geom, 0, 0, 0, surf->info.vertical_datum_reference, surf->info.vertical_datum_code, "", &val);
        if (!check(qst == NX_OK && (val.flags & 2u) && std::abs(val.substituted_value - 10.0) < 1e-6 &&
            std::abs(val.water_level_meters - (-3.0)) < 1e-6 && std::abs(val.adjusted_value - 7.0) < 1e-6,
            "Polar S-104 T2 (-3.0m) query matches reference (10.0 -> 7.0 m)")) return;

        const bool screenChanged = (m_polarS104T1Snapshot.size() == size_t(m_presentWidth) * m_presentHeight * 4) &&
            (std::memcmp(m_polarS104T1Snapshot.data(), m_presentBits, m_polarS104T1Snapshot.size()) != 0);
        if (!check(frameHash() != m_polarS104T1Hash && screenChanged,
            "Polar S-104 T1 vs T2 updates both PC raster and composited screen")) return;

        // Return to Mercator and verify stale Polar WLA result is rejected before Mercator WLA settles
        const auto missesBefore = m_s102CompositeMisses;
        if (!check(nxSetRotationDegrees(m_context, 0.0) == NX_OK &&
            nxSetPlanarProjection(m_context, NX_PROJECTION_MERCATOR) == NX_OK, "Return to Mercator")) return;
        m_s102CompositeValid = false;
        BlendS102(m_presentWidth, m_presentHeight);
        if (!check(m_s102CompositeMisses == missesBefore && !m_s102CompositeValid,
            "Stale Polar WLA result rejected after Mercator switch")) return;
        m_frameDirty = true;
        RedrawMap(); ScheduleSceneReload(false, true);
        m_polarS104SmokeStep = 5;
        return;
    }

    if (m_polarS104SmokeStep == 5) {
        if (!m_sceneLoaded || m_scenePreparation || m_frameDirty) return;
        if (!m_s102Frame || m_s102Frame->request.view.projection_type != 0 || !m_s102Frame->request.adjustMap) return;
        Invalidate(FALSE); UpdateWindow();
        if (!m_s102CompositeValid) return;
        if (!check(m_s102Frame->report.painted_pixels > 0, "Mercator return renders and composites S-104 WLA cleanly")) return;
        finish("PASS");
    }
}
