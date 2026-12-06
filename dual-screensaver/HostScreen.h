#pragma once
#include <windows.h>
#include "ScreenData.h"
#include "utils/BackBuffer.h"
#include "utils/FontGdi.h"

struct ID3D11Device;
struct ID3D11DeviceContext;
struct IDXGISwapChain;
struct ID3D11Texture2D;
struct IDXGISurface1;

// A window's ScreenData plus the Win32 resources the host keeps for it.
struct HostScreen : ScreenData {
    // termFont as a GDI handle, for host-side text
    HFONT hFont = NULL;

    // Persistent off-screen back buffer, recreated only when the window size changes
    HDC backDC = NULL;
    HBITMAP backBmp = NULL;
    HGDIOBJ backOldBmp = NULL;
    int backW = 0;
    int backH = 0;

    void ReleaseBackBuffer() {
        if (backDC) {
            SelectObject(backDC, backOldBmp);
            DeleteDC(backDC);
            backDC = NULL;
        }
        if (backBmp) {
            DeleteBackBuffer(backBmp);
            backBmp = NULL;
        }
        backOldBmp = NULL;
        backW = backH = 0;
    }

    bool hudShown = false;

    // Direct3D 11 Interop context
    ID3D11Device* pDevice = nullptr;
    ID3D11DeviceContext* pContext = nullptr;
    IDXGISwapChain* pSwapChain = nullptr;
    ID3D11Texture2D* pBackBuffer = nullptr;
    IDXGISurface1* pSurface = nullptr;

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
