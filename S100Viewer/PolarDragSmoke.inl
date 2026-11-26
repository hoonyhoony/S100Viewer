void CS100ViewerView::RunPolarDragSmoke()
{
    const auto log = m_settingsPath.parent_path() / L"polar-drag-smoke.txt";
    const auto finish = [&](const char* text) {
        std::ofstream output(log, std::ios::app); output << text << '\n'; output.close();
        KillTimer(30); GetParentFrame()->PostMessage(WM_CLOSE);
    };
    const auto check = [&](bool value, const char* text) {
        std::ofstream output(log, std::ios::app); output << (value ? "PASS " : "FAIL ") << text << '\n'; output.close();
        if (!value) finish("FAIL");
        return value;
    };
    const auto capture = [&](const wchar_t* name) {
        Invalidate(FALSE); UpdateWindow();
        CWnd* frame = GetParentFrame(); CRect rectangle; frame->GetWindowRect(&rectangle);
        CWindowDC windowDC(frame); BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth = rectangle.Width();
        info.bmiHeader.biHeight = -rectangle.Height(); info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
        void* bits = nullptr; HDC memory = CreateCompatibleDC(windowDC.GetSafeHdc());
        HBITMAP bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!memory || !bitmap || !bits) { if (bitmap) DeleteObject(bitmap); if (memory) DeleteDC(memory); return false; }
        const auto old = SelectObject(memory, bitmap);
        BitBlt(memory, 0, 0, rectangle.Width(), rectangle.Height(), windowDC.GetSafeHdc(), 0, 0, SRCCOPY);
        BITMAPFILEHEADER header{}; header.bfType = 0x4d42; header.bfOffBits = sizeof(header) + sizeof(info.bmiHeader);
        const DWORD bytes = DWORD(std::size_t(rectangle.Width()) * rectangle.Height() * 4); header.bfSize = header.bfOffBits + bytes;
        std::ofstream output(m_settingsPath.parent_path() / name, std::ios::binary);
        output.write(reinterpret_cast<const char*>(&header), sizeof(header));
        output.write(reinterpret_cast<const char*>(&info.bmiHeader), sizeof(info.bmiHeader));
        output.write(static_cast<const char*>(bits), bytes); const bool good = output.good();
        SelectObject(memory, old); DeleteObject(bitmap); DeleteDC(memory); return good;
    };

    if (!m_polarDragSmokeStep) {
        std::ofstream output(log); output << "Polar manual projection & pure-drag cell reload smoke (ARCHD -> ARCGD, no nxSetViewCenter after drag)\n"; output.close();
        m_polarDragSmokeDeadline = GetTickCount64() + 90000;
        if (!check(m_context != nullptr, "Context ready")) return;
        const fs::path nexoraRoot = LR"(C:\Projects\[Private]\NEXORA\NEXORA)";
        m_sources.s101Root = nexoraRoot / L"data" / L"S101" / L"S101_ROOT_US";
        m_sources.s101Feature = nexoraRoot / L"data" / L"FC" / L"101_Feature_Catalogue" / L"S-101" / L"CATALOGUES" / L"101_Feature_Catalogue_2.0.0.xml";
        m_sources.s101Portrayal = nexoraRoot / L"data" / L"PC" / L"101_Portrayal_Catalogue" / L"S-101" / L"CATALOGUES" / L"101_Portrayal_Catalogue_2.0.0" / L"PortrayalCatalog" / L"portrayal_catalogue.xml";
        m_sources.s101Permit.clear();
        m_sources.s101Signature.clear();
        m_sources.s101Sources.clear();
        m_s101Protected = false;

        // Render initial frame so viewport size is established
        Invalidate(FALSE); UpdateWindow();
        if (!check(nxSetPlanarProjection(m_context, NX_PROJECTION_POLAR_NORTH) == NX_OK, "Switch to Polar North (UPS)")) return;
        // Start deep inside 101US2ARCHD (76.8N..81.6N) at 79.2N, 1:700,000 so 101US2ARCGD is NOT yet loaded
        if (!check(nxSetViewCenter(m_context, -159.377, 79.2) == NX_OK, "Set initial center deep inside 101US2ARCHD (79.2N, -159.377E)")) return;
        if (!check(nxSetDisplayScale(m_context, 700000.0) == NX_OK, "Set display scale 1:700,000")) return;
        m_frameDirty = true;
        Invalidate(FALSE); UpdateWindow();
        m_polarDragSmokeStep = 1;
        ScheduleSceneReload(false, true);
        return;
    }

    if (GetTickCount64() > m_polarDragSmokeDeadline) {
        std::ofstream output(log, std::ios::app); output << "Timeout step=" << m_polarDragSmokeStep << " status=" << std::string(CT2A(m_status, CP_UTF8)) << '\n'; output.close();
        finish("FAIL timeout");
        return;
    }

    if (!m_sceneLoaded || m_scenePreparation || m_sceneReloadTimer) return;
    if (m_polarDragSmokeStep == 2 && m_traceSceneId <= m_polarDragSmokeScene) return;

    uint32_t size = 0;
    nxGetSceneInfo(m_context, nullptr, 0, &size);
    std::vector<char> info((std::max)(size, 1u), '\0');
    if (!check(nxGetSceneInfo(m_context, info.data(), uint32_t(info.size()), &size) == NX_OK, "nxGetSceneInfo succeeded")) return;
    const std::string infoStr(info.data());
    {
        std::ofstream out(m_settingsPath.parent_path() / (m_polarDragSmokeStep == 1 ? L"polar-scene-archd.json" : L"polar-scene-arcgd.json"));
        out << infoStr;
    }

    if (m_polarDragSmokeStep == 1) {
        if (!check(infoStr.find("101US2ARCHD") != std::string::npos && infoStr.find("101US2ARCGD") == std::string::npos,
                   "Initial Polar scene loaded ONLY 101US2ARCHD (101US2ARCGD not loaded yet)")) return;
        if (!check(capture(L"polar-viewer-archd.bmp"), "Captured Polar ARCHD Viewer frame")) return;
        m_polarDragSmokeScene = m_traceSceneId;

        // Compute screen vector toward adjacent cell 101US2ARCGD (south along -159.377E) and drag PURELY via mouse events!
        // No nxSetViewCenter and no manual ScheduleSceneReload call: OnLButtonUp alone must trigger auto-reload.
        CRect client;
        GetClientRect(&client);
        const int cx = client.Width() / 2;
        const int cy = client.Height() / 2;
        double sx0 = 0.0, sy0 = 0.0, sx1 = 0.0, sy1 = 0.0;
        if (!check(nxCameraGeoToScreen(m_context, -159.377, 79.2, &sx0, &sy0) == NX_OK &&
                   nxCameraGeoToScreen(m_context, -159.377, 78.9, &sx1, &sy1) == NX_OK,
                   "Compute screen drag direction toward 101US2ARCGD")) return;
        const double vx = sx1 - sx0, vy = sy1 - sy0;
        const double len = std::hypot(vx, vy);
        if (!check(len > 10.0, "Non-degenerate drag vector")) return;
        // Dragging the map opposite to (vx, vy) brings southern latitudes (101US2ARCGD) into view.
        const int stepPx = 220;
        const int dx = static_cast<int>(std::llround(-(vx / len) * stepPx));
        const int dy = static_cast<int>(std::llround(-(vy / len) * stepPx));

        // Perform 12 consecutive real mouse drags (LButtonDown -> MouseMove -> LButtonUp); ~2640 px (~4.4 deg south -> ~74.8N)
        for (int s = 0; s < 12; ++s) {
            const CPoint startPt(cx, cy);
            const CPoint midPt(cx + dx / 2, cy + dy / 2);
            const CPoint endPt(cx + dx, cy + dy);
            OnLButtonDown(MK_LBUTTON, startPt);
            OnMouseMove(MK_LBUTTON, midPt);
            OnMouseMove(MK_LBUTTON, endPt);
            OnLButtonUp(0, endPt);
        }

        NxPlanarCameraInfo camAfter{ sizeof(camAfter) };
        const bool camOk = nxGetPlanarCamera(m_context, &camAfter) == NX_OK && camAfter.projection_type == NX_PROJECTION_POLAR_NORTH;
        {
            std::ofstream out(log, std::ios::app);
            out << "INFO after_pure_drag center=(" << camAfter.center_longitude_degrees << ", " << camAfter.center_latitude_degrees << ")\n";
        }
        if (!check(camOk && camAfter.center_latitude_degrees < 76.5, "Pure mouse drag moved Polar camera across 76.8N into ARCGD")) return;
        if (!check(m_sceneReloadTimer != 0 || m_scenePreparation != nullptr, "OnLButtonUp automatically scheduled Polar scene reload")) return;
        m_polarDragSmokeStep = 2;
        m_polarDragSmokeDeadline = GetTickCount64() + 90000;
        return;
    }

    // Step 2: verify adjacent cell 101US2ARCGD automatically loaded and rendered via OnLButtonUp!
    if (!check(infoStr.find("101US2ARCGD") != std::string::npos, "Pure mouse drag + release auto-loaded adjacent cell 101US2ARCGD")) return;
    if (!check(capture(L"polar-viewer-arcgd.bmp"), "Captured Polar ARCGD Viewer frame after pure drag")) return;
    finish("PASS");
}
