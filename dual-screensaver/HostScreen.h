#pragma once
#include <windows.h>
#include "ScreenData.h"
#include "utils/BackBuffer.h"
#include "utils/FontGdi.h"

// Lines from the latest screen scan, and those two scans in a row agreed on.
struct StableLines {
    std::vector<IRect> seen;
    std::vector<IRect> kept;
};

// A window's ScreenData plus the Win32 resources the host keeps for it.
struct HostScreen : ScreenData {
    HostScreen() = default;
    HostScreen(const HostScreen&) = delete;
    HostScreen& operator=(const HostScreen&) = delete;
    ~HostScreen() {
        back.Release();
        ReleaseHudResources();
        if (hFont) DeleteObject(hFont);
    }

    // termFont as a GDI handle, for host-side text
    HFONT hFont = NULL;

    void SetTerminalFont(const FontSpec& spec) {
        if (hFont) DeleteObject(hFont);
        termFont = spec;
        hFont = CreateGdiFont(spec);
    }

    // Persistent off-screen back buffer, recreated only when the window size changes
    DibSurface back;

    bool hudShown = false;

    // Window Walkers: lines found in screen content, ledges to stand on and walls to climb
    StableLines contentLedges;
    StableLines contentWalls;

    // Live Diagnostics & Performance HUD
    double lastRenderTimeMs = 0.0;
    double avgRenderTimeMs = 0.0;
    double currentFps = 0.0;
    DWORD lastFpsUpdateTick = 0;

    // Cached font metrics, frame timing & HUD GDI objects
    int cachedCharWidth = 0;
    int cachedCharHeight = 0;
    LONGLONG lastFrameQpc = 0;
    HBRUSH hudBgBrush = NULL;
    HPEN hudBorderPen = NULL;
    HFONT hudFont = NULL;

    void ReleaseHudResources() {
        if (hudBgBrush) { DeleteObject(hudBgBrush); hudBgBrush = NULL; }
        if (hudBorderPen) { DeleteObject(hudBorderPen); hudBorderPen = NULL; }
        if (hudFont) { DeleteObject(hudFont); hudFont = NULL; }
    }
};
