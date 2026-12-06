#pragma once
#include <vector>
#include <memory>
#include <windows.h>
#include "utils/BackBuffer.h"
#include "utils/FontGdi.h"

struct ID3D11Device;
struct ID3D11DeviceContext;
struct IDXGISwapChain;
struct ID3D11Texture2D;
struct IDXGISurface1;

struct ScreenData {
    // Window & Display context
    bool isPrimary = false;
    bool isPreview = false;
    ULONGLONG startTime = 0;

    // Shared GDI scratch & frame buffers
    int cols = 0;
    int rows = 0;
    int stride = 0;
    std::vector<unsigned char> grid;
    std::vector<unsigned char> nextGrid;
    std::vector<uint32_t> pixels;
    // Terminal font: the spec renderers use, and the same font as a GDI handle for the host.
    FontSpec termFont;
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

    // Frame damage. Before each render the whole window is marked dirty. A renderer that
    // registers with skipsClear and changes only part of the back buffer calls MarkClean()
    // and then MarkDirty() for each part it changed; only those parts reach the screen.
    // fullRedraw is set when the back buffer does not hold the renderer's previous frame
    // (new buffer, debug HUD removed), so such a renderer must draw everything that frame.
    bool fullRedraw = true;
    bool dirtyAll = true;
    std::vector<RECT> dirtyRects;
    bool hudShown = false;

    void BeginFrameDamage() {
        dirtyAll = true;
        dirtyRects.clear();
    }
    void MarkClean() {
        dirtyAll = false;
        dirtyRects.clear();
    }
    void MarkDirty(const IRect& r) { MarkDirty(ToRECT(r)); }
    void MarkDirty(const RECT& r) {
        if (!dirtyAll && r.right > r.left && r.bottom > r.top) dirtyRects.push_back(r);
    }

    // Type-safe per-screensaver isolated state cache
    std::shared_ptr<void> customState = nullptr;
    int customStateMode = -1;

    template <typename T>
    T& GetCustomState(int mode) {
        if (!customState || customStateMode != mode) {
            customState = std::make_shared<T>();
            customStateMode = mode;
        }
        return *static_cast<T*>(customState.get());
    }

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
    int frameCounter = 0;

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