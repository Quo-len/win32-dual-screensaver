#include "ConfigState.h"
#include "HostScreen.h"
#include "Clock.h"

namespace config {

void DestroyPreviewSurface(ConfigState& st) {
    if (st.pvDC) {
        SelectObject(st.pvDC, st.pvOld);
        DeleteDC(st.pvDC);
        st.pvDC = nullptr;
    }
    if (st.pvBmp) {
        DeleteBackBuffer(st.pvBmp);
        st.pvBmp = nullptr;
    }
    st.pvW = st.pvH = 0;
}

void DestroyPreviewData(ConfigState& st) {
    if (st.preview) {
        if (st.preview->hFont) DeleteObject(st.preview->hFont);
        st.preview->ReleaseBackBuffer();
        delete st.preview;
        st.preview = nullptr;
    }
}

void RestartPreview(ConfigState& st) {
    DestroyPreviewData(st);
    st.preview = new HostScreen();
    st.preview->isPrimary = true;
    st.preview->isPreview = true;
    st.preview->termFont = TerminalFont(st.S(10));
    st.preview->hFont = CreateGdiFont(st.preview->termFont);
    st.preview->startTime = NowMs();
    st.previewMode = st.selected;
    st.pvLast.QuadPart = 0;
}

void RenderPreviewFrame(ConfigState& st) {
    int w = st.pvRect.right - st.pvRect.left;
    int h = st.pvRect.bottom - st.pvRect.top;
    if (w <= 0 || h <= 0 || !st.preview) return;

    if (!st.pvDC || st.pvW != w || st.pvH != h) {
        DestroyPreviewSurface(st);
        HDC wdc = GetDC(st.hwnd);
        st.pvDC = CreateCompatibleDC(wdc);
        st.pvBmp = CreateBackBuffer(wdc, w, h);
        ReleaseDC(st.hwnd, wdc);
        st.pvOld = SelectObject(st.pvDC, st.pvBmp);
        st.pvW = w;
        st.pvH = h;
    }

    RECT rc = { 0, 0, w, h };
    FillRect(st.pvDC, &rc, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    int saved = SaveDC(st.pvDC);
    SetBkMode(st.pvDC, OPAQUE);
    SetBkColor(st.pvDC, RGB(0, 0, 0));

    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    float dt = st.pvLast.QuadPart ? static_cast<float>(now.QuadPart - st.pvLast.QuadPart) / freq.QuadPart : 0.033f;
    st.pvLast = now;

    RenderContext ctx;
    ctx.data = st.preview;
    ctx.width = w;
    ctx.height = h;
    ctx.frame = FrameFromDC(st.pvDC);
    TEXTMETRICW tm;
    HGDIOBJ oldFont = SelectObject(st.pvDC, st.preview->hFont);
    if (GetTextMetricsW(st.pvDC, &tm) && tm.tmAveCharWidth > 0 && tm.tmHeight > 0) {
        ctx.charWidth = tm.tmAveCharWidth;
        ctx.charHeight = tm.tmHeight;
        ctx.termCols = w / tm.tmAveCharWidth;
        ctx.termRows = h / tm.tmHeight;
    }
    SelectObject(st.pvDC, oldFont);
    ctx.deltaTime = dt;
    ctx.totalTime = static_cast<double>(NowMs() - st.preview->startTime) / 1000.0;
    ctx.frameIndex = st.preview->frameCounter++;

    ScreensaverRegistry::Execute(st.previewMode, ctx);
    RestoreDC(st.pvDC, saved);
}

void PresentPreview(ConfigState& st) {
    if (IsIconic(st.hwnd) || !st.pvDC) return;
    RECT viewport = { st.S(kSidebarW), 0, ClientWidth(st.hwnd), DetailViewportH(st) };
    RECT visible;
    if (!IntersectRect(&visible, &viewport, &st.pvRect)) return;
    HDC dc = GetDC(st.hwnd);
    IntersectClipRect(dc, viewport.left, viewport.top, viewport.right, viewport.bottom);
    BitBlt(dc, st.pvRect.left, st.pvRect.top, st.pvW, st.pvH, st.pvDC, 0, 0, SRCCOPY);
    ReleaseDC(st.hwnd, dc);
}

} // namespace config
