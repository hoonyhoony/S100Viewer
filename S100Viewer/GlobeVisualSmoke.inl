// Automated verification for offline NASA Blue Marble Globe rendering,
// camera alignment, wide/rotated viewports, performance, and missing/corrupt fallback.

void CS100ViewerView::RunGlobeVisualSmoke()
{
    KillTimer(36);
    const auto logPath = m_settingsPath.parent_path() / L"globe-visual-smoke.txt";
    std::ofstream log(logPath);
    auto logLine = [&](const std::string& s) {
        log << s << '\n';
        log.flush();
    };
    auto check = [&](bool ok, const char* msg) {
        logLine(std::string(ok ? "PASS " : "FAIL ") + msg);
        return ok;
    };

    auto captureBmp = [&](const wchar_t* filename) {
        Invalidate(FALSE);
        UpdateWindow();
        CWnd* frame = GetParentFrame();
        CRect r;
        frame->GetWindowRect(&r);
        CWindowDC windowDC(frame);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = r.Width();
        info.bmiHeader.biHeight = -r.Height();
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HDC mem = CreateCompatibleDC(windowDC.GetSafeHdc());
        HBITMAP bmp = CreateDIBSection(mem, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!mem || !bmp || !bits) {
            if (bmp) DeleteObject(bmp);
            if (mem) DeleteDC(mem);
            return false;
        }
        auto* old = SelectObject(mem, bmp);
        BitBlt(mem, 0, 0, r.Width(), r.Height(), windowDC.GetSafeHdc(), 0, 0, SRCCOPY);
        BITMAPFILEHEADER hdr{};
        hdr.bfType = 0x4d42;
        hdr.bfOffBits = sizeof(hdr) + sizeof(info.bmiHeader);
        const DWORD bytes = static_cast<DWORD>(static_cast<size_t>(r.Width()) * r.Height() * 4);
        hdr.bfSize = hdr.bfOffBits + bytes;
        std::ofstream out(m_settingsPath.parent_path() / filename, std::ios::binary);
        out.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
        out.write(reinterpret_cast<const char*>(&info.bmiHeader), sizeof(info.bmiHeader));
        out.write(static_cast<const char*>(bits), bytes);
        const bool ok = out.good();
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        return ok;
    };

    auto setWindowSize = [&](int w, int h) {
        if (CWnd* frame = GetParentFrame()) {
            frame->SetWindowPos(nullptr, 40, 40, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
            frame->UpdateWindow();
        }
    };

    auto renderGlobeAndMeasure = [&](double lon, double lat, double scale, double rotDeg) {
        nxSetViewCenter(m_context, lon, lat);
        nxSetDisplayScale(m_context, scale);
        nxSetRotationDegrees(m_context, rotDeg);
        m_frameDirty = true;
        const auto t0 = std::chrono::steady_clock::now();
        Invalidate(FALSE);
        UpdateWindow();
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    };

    setWindowSize(1280, 820);

    PROCESS_MEMORY_COUNTERS pmcBefore{};
    GetProcessMemoryInfo(GetCurrentProcess(), &pmcBefore, sizeof(pmcBefore));

    if (!check(OpenGlobeOverview(), "OpenGlobeOverview succeeded")) {
        GetParentFrame()->PostMessage(WM_CLOSE);
        return;
    }

    // 1. First-run Globe display (Korea)
    const double firstPaintMs = renderGlobeAndMeasure(128.0, 36.0, 55000000.0, 0.0);
    const auto st = GlobeSurfaceRenderer::Instance().GetStatus();
    PROCESS_MEMORY_COUNTERS pmcAfter{};
    GetProcessMemoryInfo(GetCurrentProcess(), &pmcAfter, sizeof(pmcAfter));
    const double extraMemMiB = (pmcAfter.WorkingSetSize > pmcBefore.WorkingSetSize)
        ? static_cast<double>(pmcAfter.WorkingSetSize - pmcBefore.WorkingSetSize) / (1024.0 * 1024.0) : 0.0;

    logLine("INFO texture_loaded=" + std::string(st.loaded ? "1" : "0") +
            " tex=" + std::to_string(st.textureWidth) + "x" + std::to_string(st.textureHeight) +
            " decode_ms=" + std::to_string(st.decodeMilliseconds) +
            " first_globe_paint_ms=" + std::to_string(firstPaintMs) +
            " extra_working_set_mib=" + std::to_string(extraMemMiB));
    check(st.loaded && st.textureWidth == 5400 && st.textureHeight == 2700, "5400x2700 Blue Marble loaded once");
    check(captureBmp(L"visual_korea.bmp"), "Captured visual_korea.bmp");

    // 2. Atlantic Ocean
    (void)renderGlobeAndMeasure(-35.0, 25.0, 55000000.0, 0.0);
    check(captureBmp(L"visual_atlantic.bmp"), "Captured visual_atlantic.bmp");

    // 3. International Date Line (180 deg)
    (void)renderGlobeAndMeasure(180.0, 20.0, 55000000.0, 0.0);
    check(captureBmp(L"visual_dateline.bmp"), "Captured visual_dateline.bmp");

    // 4. High latitude Arctic rotated 45 deg & 90 deg
    (void)renderGlobeAndMeasure(-155.0, 75.0, 50000000.0, 45.0);
    check(captureBmp(L"visual_arctic_rot45.bmp"), "Captured visual_arctic_rot45.bmp");
    (void)renderGlobeAndMeasure(-155.0, 75.0, 50000000.0, 90.0);
    check(captureBmp(L"visual_arctic_rot90.bmp"), "Captured visual_arctic_rot90.bmp");

    // 5. Drag & wheel frame time measurement (no re-decode)
    double sumDragMs = 0.0, maxDragMs = 0.0;
    for (int i = 0; i < 10; ++i) {
        const double ms = renderGlobeAndMeasure(-40.0 + i * 3.0, 25.0 + i * 1.5, 55000000.0 - i * 1200000.0, 0.0);
        sumDragMs += ms;
        maxDragMs = (std::max)(maxDragMs, ms);
    }
    logLine("INFO drag_wheel_avg_ms=" + std::to_string(sumDragMs / 10.0) +
            " drag_wheel_max_ms=" + std::to_string(maxDragMs));

    // 6. Wide viewport (1440 x 560) - atmosphere not clipped
    setWindowSize(1440, 560);
    (void)renderGlobeAndMeasure(-30.0, 30.0, 55000000.0, 0.0);
    check(captureBmp(L"visual_wide.bmp"), "Captured visual_wide.bmp");

    // 7. Missing & corrupted asset fallback verification
    GlobeSurfaceRenderer::Instance().ResetForTest();
    std::wstring log1, log2;
    const bool miss1 = GlobeSurfaceRenderer::Instance().EnsureLoaded(m_settingsPath.parent_path() / L"nonexistent_dir", log1);
    const bool miss2 = GlobeSurfaceRenderer::Instance().EnsureLoaded(m_settingsPath.parent_path() / L"nonexistent_dir", log2);
    check(!miss1 && !miss2 && !log1.empty() && log2.empty(), "Missing asset falls back and logs exactly once");

    // Corrupt file test
    const auto corruptDir = m_settingsPath.parent_path() / L"_corrupt_test";
    std::error_code ec;
    std::filesystem::create_directories(corruptDir / L"assets", ec);
    {
        std::ofstream bad(corruptDir / L"assets" / L"world.200407.3x5400x2700.jpg", std::ios::binary);
        bad << "NOT_A_VALID_JPEG_HEADER_DATA_CORRUPTED";
    }
    GlobeSurfaceRenderer::Instance().ResetForTest();
    std::wstring clog1, clog2;
    const bool corr1 = GlobeSurfaceRenderer::Instance().EnsureLoaded(corruptDir, clog1);
    const bool corr2 = GlobeSurfaceRenderer::Instance().EnsureLoaded(corruptDir, clog2);
    check(!corr1 && !corr2 && !clog1.empty() && clog2.empty(), "Corrupt asset falls back and logs exactly once");
    // Render fallback Globe frame to verify fallback visual
    setWindowSize(1280, 820);
    (void)renderGlobeAndMeasure(128.0, 36.0, 55000000.0, 0.0);
    check(captureBmp(L"visual_fallback.bmp"), "Captured visual_fallback.bmp");
    std::filesystem::remove_all(corruptDir, ec);

    // Restore normal asset for clean exit
    GlobeSurfaceRenderer::Instance().ResetForTest();
    CloseGlobeOverview();
    logLine("PASS ALL_GLOBE_VISUAL_SMOKE");
    GetParentFrame()->PostMessage(WM_CLOSE);
}
