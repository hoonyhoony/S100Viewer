void CS100ViewerView::RunPolarS102Smoke()
{
    const auto log = m_settingsPath.parent_path() / L"polar-s102-smoke.txt";
    const auto finish = [&](const char* text) {
        std::ofstream output(log, std::ios::app); output << text << '\n'; output.close();
        KillTimer(32); GetParentFrame()->PostMessage(WM_CLOSE);
    };
    const auto check = [&](bool value, const char* text) {
        std::ofstream output(log, std::ios::app); output << (value ? "PASS " : "FAIL ") << text << '\n'; output.close();
        if (!value) finish("FAIL");
        return value;
    };

    if (!m_polarS102SmokeStep) {
        std::ofstream output(log);
        output << "Polar S-102 isolated Viewer smoke (synthetic EPSG:5041 tile over ARCHD)\n";
        output.close();
        m_polarS102SmokeDeadline = GetTickCount64() + 15000;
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
        m_sources.gridSources.erase("S102");
        m_sources.s102Root = m_settingsPath.parent_path() / L"polar-s102-cat" / L"catalogue";
        m_sources.s102Portrayal = nexoraRoot / L"data" / L"PC" / L"102_Portrayal_Catalogue" / L"S-102" / L"CATALOGUES" / L"102_Portrayal_Catalogue_3.0.0" / L"PortrayalCatalog" / L"portrayal_catalogue.xml";
        m_sources.projectionRoot = nexoraRoot / L"data" / L"proj";

        Invalidate(FALSE); UpdateWindow();
        if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_POLAR_NORTH) == NX_OK, "Switch to Polar North")) return;
        if (!check(nxSetViewCenter(m_context, -159.377, 79.2) == NX_OK, "Set center inside 101US2ARCHD (79.2N, -159.377E)")) return;
        if (!check(nxSetDisplayScale(m_context, 700000.0) == NX_OK, "Set display scale 1:700,000")) return;
        m_frameDirty = true;
        Invalidate(FALSE); UpdateWindow();
        m_polarS102SmokeStep = 1;
        ScheduleSceneReload(false, true);
        return;
    }

    if (GetTickCount64() > m_polarS102SmokeDeadline) {
        std::ofstream output(log, std::ios::app);
        output << "Timeout step=" << m_polarS102SmokeStep << " s102=" << std::string(CT2A(m_s102Status, CP_UTF8))
               << " comp=" << std::string(CT2A(m_s102CompositionStatus, CP_UTF8)) << '\n';
        output.close();
        finish("FAIL timeout");
        return;
    }

    if (m_polarS102SmokeStep == 1) {
        if (!m_sceneLoaded || m_scenePreparation || m_frameDirty || !m_presentBits || m_presentWidth == 0) return;
        m_polarS102BaseSnapshot.assign(m_presentBits, m_presentBits + size_t(m_presentWidth) * m_presentHeight * 4);
        OnToggleS102();
        if (!check(m_s102Enabled && m_s102Worker != nullptr, "Polar S-102 toggle ON enables worker")) return;
        RedrawMap(); Invalidate(FALSE); UpdateWindow();
        m_polarS102SmokeStep = 2;
        return;
    }

    if (m_polarS102SmokeStep == 2) {
        if (!m_s102Frame || m_s102Frame->request.epoch != m_s102Epoch || m_s102Frame->request.view.projection_type != 1) return;
        Invalidate(FALSE); UpdateWindow();
        if (!m_s102CompositeValid) {
            std::ofstream output(log, std::ios::app);
            output << "Step2 wait: status=" << m_s102Frame->status << " painted=" << m_s102Frame->report.painted_pixels
                   << " comp=" << std::string(CT2A(m_s102CompositionStatus, CP_UTF8)) << '\n';
            return;
        }
        const bool changed = (m_polarS102BaseSnapshot.size() == size_t(m_presentWidth) * m_presentHeight * 4) &&
            (std::memcmp(m_polarS102BaseSnapshot.data(), m_presentBits, m_polarS102BaseSnapshot.size()) != 0);
        if (!check(m_s102Frame->report.painted_pixels > 0 && changed, "Polar S-102 rendered and composited onto Polar S-101")) return;
        OnToggleS102();
        Invalidate(FALSE); UpdateWindow();
        if (!check(!m_s102Enabled && !m_s102Frame && !m_s102CompositeValid, "Polar S-102 toggle OFF clears presentation")) return;
        OnToggleS102();
        if (!check(m_s102Enabled && m_s102Worker != nullptr, "Polar S-102 toggle ON re-enables worker")) return;
        RedrawMap();
        m_polarS102SmokeStep = 3;
        return;
    }

    if (m_polarS102SmokeStep == 3) {
        if (!m_s102Frame || m_s102Frame->request.epoch != m_s102Epoch || m_s102Frame->request.view.projection_type != 1) return;
        Invalidate(FALSE); UpdateWindow();
        if (!m_s102CompositeValid) return;
        if (!check(nxPanChart(m_context, 40, -30) == NX_OK, "Polar pan after S-102 composite")) return;
        RedrawMap();
        m_polarS102SmokeStep = 4;
        return;
    }

    if (m_polarS102SmokeStep == 4) {
        NxPlanarCameraInfo cam{sizeof(cam)};
        if (nxGetPlanarCamera(m_context, &cam) != NX_OK || cam.projection_type != 1) return;
        if (!m_s102Frame || m_s102Frame->request.view.projection_type != 1 ||
            std::abs(m_s102Frame->request.view.projected_center_x - cam.projected_center_x) > 1e-2 ||
            std::abs(m_s102Frame->request.view.projected_center_y - cam.projected_center_y) > 1e-2) return;
        Invalidate(FALSE); UpdateWindow();
        if (!m_s102CompositeValid) return;
        if (!check(m_s102Frame->report.painted_pixels > 0, "Dragged Polar S-102 aligns and composites with S-101")) return;
        if (!check(nxSetRotationDegrees(m_context, 30.0) == NX_OK, "Set Polar rotation 30 deg")) return;
        RedrawMap();
        m_polarS102SmokeStep = 5;
        return;
    }

    if (m_polarS102SmokeStep == 5) {
        if (!m_s102Frame || m_s102Frame->request.view.projection_type != 1 ||
            std::abs(m_s102Frame->request.view.clockwise_rotation_degrees - 30.0) > 1e-6) return;
        Invalidate(FALSE); UpdateWindow();
        if (!m_s102CompositeValid) return;
        if (!check(m_s102Frame->report.painted_pixels > 0, "Rotated Polar S-102 aligns and composites with S-101")) return;

        // Stale camera rejection test: zoom without waiting for new worker result, verify BlendS102 does NOT compose stale Polar frame
        const auto missesBefore = m_s102CompositeMisses;
        if (!check(nxZoomChart(m_context, 1.5) == NX_OK, "Zoom Polar chart to invalidate old S-102 camera")) return;
        m_s102CompositeValid = false;
        BlendS102(m_presentWidth, m_presentHeight);
        if (!check(m_s102CompositeMisses == missesBefore && !m_s102CompositeValid, "Stale Polar camera S-102 result rejected by BlendS102")) return;

        // Switch back to Mercator and verify stale Polar S-102 result is rejected immediately, then Mercator S-102 settles
        if (!check(nxSetRotationDegrees(m_context, 0.0) == NX_OK, "Reset rotation 0 deg")) return;
        if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_MERCATOR) == NX_OK, "Return to Mercator projection")) return;
        m_s102CompositeValid = false;
        BlendS102(m_presentWidth, m_presentHeight);
        if (!check(m_s102CompositeMisses == missesBefore && !m_s102CompositeValid, "Stale Polar S-102 result rejected after Mercator switch")) return;
        m_frameDirty = true;
        RedrawMap(); ScheduleSceneReload(false, true);
        m_polarS102SmokeStep = 6;
        return;
    }

    if (m_polarS102SmokeStep == 6) {
        if (!m_sceneLoaded || m_scenePreparation || m_frameDirty) return;
        if (!m_s102Frame || m_s102Frame->request.view.projection_type != 0) return;
        Invalidate(FALSE); UpdateWindow();
        if (!m_s102CompositeValid) return;
        if (!check(m_s102Frame->report.painted_pixels > 0, "Mercator return renders and composites S-102 cleanly")) return;
        finish("PASS");
    }
}
