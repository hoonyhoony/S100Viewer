void CS100ViewerView::RunPolarS111Smoke()
{
    const auto log = m_settingsPath.parent_path() / L"polar-s111-smoke.txt";
    const auto finish = [&](const char* text) {
        std::ofstream output(log, std::ios::app); output << text << '\n'; output.close();
        KillTimer(34); GetParentFrame()->PostMessage(WM_CLOSE);
    };
    const auto check = [&](bool value, const char* text) {
        std::ofstream output(log, std::ios::app); output << (value ? "PASS " : "FAIL ") << text << '\n'; output.close();
        if (!value) finish("FAIL");
        return value;
    };

    auto verifyArrowsAgainstReference = [&](const char* label, double expMps, double expDirDeg,
                                            bool requireBothDatelineSides, double& outMaxAngleErrDeg) -> bool {
        if (m_s111Drawn == 0 || m_s111ArrowSegments.size() < 6 || m_s111Values.empty()) return false;
        NxPlanarCameraInfo cam{ sizeof(cam) };
        if (nxGetPlanarCamera(m_context, &cam) != NX_OK) return false;

        constexpr double kPi = 3.14159265358979323846;
        constexpr double kDegToRad = kPi / 180.0;
        const double stepDeg = 0.01;
        outMaxAngleErrDeg = 0.0;
        bool sawPosLon = false, sawNegLon = false;
        size_t checked = 0;

        std::set<std::pair<int, int>> drawn;
        size_t segIdx = 0;
        for (const auto& v : m_s111Values) {
            if (!v.speed.flags || !v.direction.flags || v.meta.time.sample_begin_time_unix_seconds != m_s111Times[m_s111TimeIndex]) continue;
            double x0 = 0, y0 = 0;
            if (nxCameraGeoToScreen(m_context, v.meta.sampled_longitude_degrees, v.meta.sampled_latitude_degrees, &x0, &y0) != NX_OK) continue;
            CPoint p(int(std::lround(x0)), int(std::lround(y0)));
            if (!drawn.insert({ p.x / 16, p.y / 16 }).second) continue;
            if (segIdx + 1 >= m_s111ArrowSegments.size()) break;

            if (std::abs(v.speed.value - expMps) > 1e-3 || std::abs(v.direction.value - expDirDeg) > 1e-3 ||
                v.direction.reference != NXQ_REFERENCE_TRUE_NORTH_CLOCKWISE_TO) {
                std::ofstream output(log, std::ios::app);
                output << "  value mismatch at " << label << ": mps=" << v.speed.value << " dir=" << v.direction.value << '\n';
                return false;
            }
            if (v.meta.sampled_longitude_degrees > 170.0) sawPosLon = true;
            if (v.meta.sampled_longitude_degrees < -170.0) sawNegLon = true;

            const CPoint& segP = m_s111ArrowSegments[segIdx];
            const CPoint& segTip = m_s111ArrowSegments[segIdx + 1];
            segIdx += 6;

            const double azRad = v.direction.value * kDegToRad;
            const double latRad = v.meta.sampled_latitude_degrees * kDegToRad;
            const double cosLat = (std::max)(0.05, std::cos(latRad));
            const double dLat = stepDeg * std::cos(azRad);
            const double dLon = stepDeg * std::sin(azRad) / cosLat;
            double x1 = 0, y1 = 0;
            if (nxCameraGeoToScreen(m_context, v.meta.sampled_longitude_degrees + dLon, v.meta.sampled_latitude_degrees + dLat, &x1, &y1) != NX_OK) {
                continue;
            }
            const double refDx = x1 - x0;
            const double refDy = y1 - y0;
            const double actDx = double(segTip.x - segP.x);
            const double actDy = double(segTip.y - segP.y);
            if (std::hypot(refDx, refDy) < 1e-9 || std::hypot(actDx, actDy) < 1.0) continue;

            const double refAng = std::atan2(refDx, -refDy);
            const double actAng = std::atan2(actDx, -actDy);
            double diff = std::abs(actAng - refAng) * 180.0 / kPi;
            if (diff > 180.0) diff = 360.0 - diff;
            outMaxAngleErrDeg = (std::max)(outMaxAngleErrDeg, diff);
            ++checked;
        }
        if (checked == 0) return false;
        if (requireBothDatelineSides && (!sawPosLon || !sawNegLon)) return false;

        std::ofstream output(log, std::ios::app);
        output << "  [" << label << "] checked=" << checked << " maxAngleErrDeg=" << outMaxAngleErrDeg
               << " proj=" << cam.projection_type << " rot=" << cam.clockwise_rotation_degrees;
        if (requireBothDatelineSides) output << " datelineBoth=" << (sawPosLon && sawNegLon);
        output << '\n';
        return outMaxAngleErrDeg < 3.5;
    };

    if (!m_polarS111SmokeStep) {
        std::ofstream output(log);
        output << "Polar S-111 isolated Viewer smoke (North/South Polar, Dateline, Rotation, Time switch, Mercator return)\n";
        output.close();
        m_polarS111SmokeDeadline = GetTickCount64() + 45000;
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

        m_sources.gridSources.erase("S111");
        m_sources.s111Root = m_settingsPath.parent_path() / L"polar-s111-fixtures";
        m_sources.s111Feature = nexoraRoot / L"data" / L"FC" / L"111_Feature_Catalogue" / L"S-111" / L"CATALOGUES" / L"111_Feature_Catalogue_2.0.0.xml";
        m_s111Flags = NX_S111_OPEN_ALLOW_UNSIGNED_PLAINTEXT;
        m_sources.projectionRoot = nexoraRoot / L"data" / L"proj";

        if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_POLAR_NORTH) == NX_OK, "Switch to Polar North")) return;
        if (!check(nxSetViewCenter(m_context, -159.5, 79.0) == NX_OK, "Set center (-159.5, 79.0)")) return;
        if (!check(nxSetDisplayScale(m_context, 1000000.0) == NX_OK, "Set scale 1:1,000,000")) return;
        if (!check(nxSetRotationDegrees(m_context, 25.0) == NX_OK, "Set rotation +25 deg")) return;
        m_frameDirty = true;
        Invalidate(FALSE); UpdateWindow();
        ScheduleSceneReload(false, true);
        m_polarS111SmokeStep = 1;
        return;
    }

    if (GetTickCount64() > m_polarS111SmokeDeadline) {
        std::ofstream output(log, std::ios::app);
        uint32_t dbgGlobe = 99;
        NxResult rGlobe = nxIsGlobeActive(m_context, &dbgGlobe);
        NxPlanarCameraInfo dbgCam{ sizeof(dbgCam) };
        NxResult rCam = nxGetPlanarCamera(m_context, &dbgCam);
        double dbgLon = 0, dbgLat = 0;
        NxResult rGeo = nxCameraScreenToGeo(m_context, 500.0, 400.0, &dbgLon, &dbgLat);
        output << "Timeout at step=" << m_polarS111SmokeStep << " drawn=" << m_s111Drawn
               << " times=" << m_s111Times.size() << " vals=" << m_s111Values.size()
               << " serial=" << m_s111Serial << " camKey=" << m_s111QueryCameraKey.size()
               << " sig=" << m_s111Signature.size()
               << " rGlobe=" << rGlobe << "(" << dbgGlobe << ") rCam=" << rCam << " rGeo=" << rGeo
               << " dirty=" << m_frameDirty << " presentW=" << m_presentWidth
               << " status=" << std::string(CT2A(m_s111Status, CP_UTF8)) << '\n';
        finish("FAIL timeout");
        return;
    }

    if (m_polarS111SmokeStep == 1) {
        if (m_frameDirty || !m_presentBits || m_presentWidth == 0) return;
        OnS111Toggle();
        if (!check(m_s111Enabled, "S-111 enabled")) return;
        m_polarS111SmokeStep = 2;
        return;
    }

    if (m_polarS111SmokeStep == 2) {
        if (m_s111Times.empty() || !m_s111Drawn) return;
        double err = 0.0;
        if (!check(verifyArrowsAgainstReference("PolarNorth_Rot25_T1", 2.0 * 1852.0 / 3600.0, 45.0, false, err),
            "Polar North (+25 deg rot) T1 arrows match independent reference vector")) return;

        // Test point query in-flight -> time switch -> stale point response discarded -> new time arrows re-appear
        CRect ptRect; GetClientRect(&ptRect);
        QueueS111(ptRect, true, CPoint(ptRect.Width() / 2, ptRect.Height() / 2));
        if (!check(m_s111PointPending, "Point query submitted (m_s111PointPending=true)")) return;
        OnS111Next();
        if (!check(!m_s111PointPending && m_s111Drawn == 0 && m_s111ArrowSegments.empty() && m_s111Values.empty(),
            "Time switch while point query pending clears m_s111PointPending and stale T1 arrows")) return;
        Invalidate(FALSE); UpdateWindow();
        m_polarS111SmokeStep = 3;
        return;
    }

    if (m_polarS111SmokeStep == 3) {
        if (!m_s111Drawn) return;
        double err = 0.0;
        if (!check(verifyArrowsAgainstReference("PolarNorth_Rot25_T2", 3.5 * 1852.0 / 3600.0, 225.0, false, err),
            "Polar North (+25 deg rot) T2 arrows updated & match independent reference vector")) return;

        OnS111Previous();
        if (!check(m_s111Drawn == 0 && m_s111ArrowSegments.empty() && m_s111Values.empty(),
            "Time switch back to T1 clears stale T2 arrows")) return;
        if (!check(nxSetViewCenter(m_context, 180.0, 78.0) == NX_OK, "Center at dateline (180.0, 78.0)")) return;
        if (!check(nxSetRotationDegrees(m_context, 345.0) == NX_OK, "Set rotation 345 deg (-15 deg)")) return;
        RedrawMap();
        m_polarS111SmokeStep = 4;
        return;
    }

    if (m_polarS111SmokeStep == 4) {
        if (m_frameDirty || !m_s111Drawn) return;
        double err = 0.0;
        if (!check(verifyArrowsAgainstReference("PolarNorth_Dateline_RotMinus15_T1", 1.8 * 1852.0 / 3600.0, 90.0, true, err),
            "Polar North Dateline both sides (-15 deg rot) arrows match independent reference vector")) return;

        if (!check(SwitchPlanarProjection(NX_PROJECTION_POLAR_SOUTH, true), "Switch to Polar South")) return;
        if (!check(m_s111Drawn == 0 && m_s111ArrowSegments.empty() && m_s111Values.empty(),
            "Projection switch to Polar South immediately clears stale Polar North arrows")) return;
        if (!check(nxSetViewCenter(m_context, 140.0, -79.0) == NX_OK, "Center Polar South (140.0, -79.0)")) return;
        if (!check(nxSetDisplayScale(m_context, 1000000.0) == NX_OK, "Set scale 1:1,000,000")) return;
        if (!check(nxSetRotationDegrees(m_context, 335.0) == NX_OK, "Set rotation 335 deg (-25 deg)")) return;
        RedrawMap();
        m_polarS111SmokeStep = 5;
        return;
    }

    if (m_polarS111SmokeStep == 5) {
        if (m_frameDirty || !m_s111Drawn) return;
        double err = 0.0;
        if (!check(verifyArrowsAgainstReference("PolarSouth_RotMinus25_T1", 2.5 * 1852.0 / 3600.0, 120.0, false, err),
            "Polar South (-25 deg rot) T1 arrows match independent reference vector")) return;

        if (!check(SwitchPlanarProjection(NX_PROJECTION_MERCATOR, true), "Switch back to Mercator")) return;
        if (!check(m_s111Drawn == 0 && m_s111ArrowSegments.empty() && m_s111Values.empty(),
            "Mercator return immediately clears stale Polar South arrows")) return;
        if (!check(nxSetViewCenter(m_context, -122.0, 37.0) == NX_OK, "Center Mercator (-122.0, 37.0)")) return;
        if (!check(nxSetDisplayScale(m_context, 1000000.0) == NX_OK, "Set scale 1:1,000,000")) return;
        if (!check(nxSetRotationDegrees(m_context, 15.0) == NX_OK, "Set rotation +15 deg")) return;
        RedrawMap();
        m_polarS111SmokeStep = 6;
        return;
    }

    if (m_polarS111SmokeStep == 6) {
        if (m_frameDirty || !m_s111Drawn) return;
        double err = 0.0;
        if (!check(verifyArrowsAgainstReference("MercatorReturn_Rot15_T1", 1.5 * 1852.0 / 3600.0, 60.0, false, err),
            "Mercator return (+15 deg rot) T1 arrows match independent reference vector")) return;

        finish("ALL_PASS");
    }
}
