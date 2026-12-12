#include "BackBuffer.h"
#include <algorithm>
#include <vector>

// GetObject reports every DIB section as bottom-up, so the top-down ones made by
// CreateBackBuffer are remembered by handle.
static std::vector<HBITMAP> s_backBuffers;

HBITMAP CreateBackBuffer(HDC refDC, int w, int h) {
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(refDC, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bmp) return CreateCompatibleBitmap(refDC, w, h);
    s_backBuffers.push_back(bmp);
    return bmp;
}

void DeleteBackBuffer(HBITMAP bmp) {
    if (!bmp) return;
    s_backBuffers.erase(std::remove(s_backBuffers.begin(), s_backBuffers.end(), bmp), s_backBuffers.end());
    DeleteObject(bmp);
}

bool DibSurface::Ensure(HDC refDC, int width, int height) {
    if (Matches(width, height)) return false;
    Release();
    dc = CreateCompatibleDC(refDC);
    bmp = CreateBackBuffer(refDC, width, height);
    oldBmp = SelectObject(dc, bmp);
    w = width;
    h = height;
    return true;
}

void DibSurface::Release() {
    if (dc) {
        SelectObject(dc, oldBmp);
        DeleteDC(dc);
        dc = NULL;
    }
    DeleteBackBuffer(bmp);
    bmp = NULL;
    oldBmp = NULL;
    w = h = 0;
}

uint32_t* GetBackBufferPixels(HDC dc, int& w, int& h) {
    HGDIOBJ bmp = GetCurrentObject(dc, OBJ_BITMAP);
    if (!bmp || std::find(s_backBuffers.begin(), s_backBuffers.end(), bmp) == s_backBuffers.end()) return nullptr;
    DIBSECTION ds;
    if (GetObject(bmp, sizeof(ds), &ds) != sizeof(ds) || !ds.dsBm.bmBits) return nullptr;
    GdiFlush();
    w = ds.dsBm.bmWidth;
    h = ds.dsBm.bmHeight;
    return static_cast<uint32_t*>(ds.dsBm.bmBits);
}

Frame FrameFromDC(HDC dc) {
    Frame f;
    int w = 0, h = 0;
    if (uint32_t* px = GetBackBufferPixels(dc, w, h)) {
        f.px = px;
        f.width = w;
        f.height = h;
        f.stride = w;
    }
    return f;
}
