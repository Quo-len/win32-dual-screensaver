#include "ConfigState.h"
#include "Clock.h"

namespace config {

void RestartPreview(ConfigState& st) {
    st.preview = std::make_unique<HostScreen>();
    st.preview->isPrimary = true;
    st.preview->isPreview = true;
    st.preview->SetTerminalFont(TerminalFont(st.S(10)));
    st.preview->startTime = NowMs();
    st.previewMode = st.selected;
    st.pvLast.QuadPart = 0;
}

void RenderPreviewFrame(ConfigState& st) {
    int w = st.pvRect.right - st.pvRect.left;
    int h = st.pvRect.bottom - st.pvRect.top;
    if (w <= 0 || h <= 0 || !st.preview) return;

    if (!st.pv.Matches(w, h)) {
        HDC wdc = GetDC(st.hwnd);
        st.pv.Ensure(wdc, w, h);
        ReleaseDC(st.hwnd, wdc);
    }

    RECT rc = { 0, 0, w, h };
    FillRect(st.pv.dc, &rc, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    int saved = SaveDC(st.pv.dc);
    SetBkMode(st.pv.dc, OPAQUE);
    SetBkColor(st.pv.dc, RGB(0, 0, 0));

    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    float dt = st.pvLast.QuadPart ? FrameDelta(static_cast<double>(now.QuadPart - st.pvLast.QuadPart) / freq.QuadPart) : 0.033f;
    st.pvLast = now;

    RenderContext ctx;
    ctx.data = st.preview.get();
    ctx.width = w;
    ctx.height = h;
    ctx.frame = FrameFromDC(st.pv.dc);
    int cellW = 0, cellH = 0;
    if (GdiCellSize(st.pv.dc, st.preview->hFont, cellW, cellH)) ctx.SetCell(cellW, cellH);
    ctx.deltaTime = dt;
    ctx.totalTime = static_cast<double>(NowMs() - st.preview->startTime) / 1000.0;
    ctx.frameIndex = st.preview->frameCounter++;

    ScreensaverRegistry::Execute(st.previewMode, ctx);
    RestoreDC(st.pv.dc, saved);
}

void PresentPreview(ConfigState& st) {
    if (IsIconic(st.hwnd) || !st.pv.dc) return;
    RECT viewport = { st.S(kSidebarW), 0, ClientWidth(st.hwnd), DetailViewportH(st) };
    RECT visible;
    if (!IntersectRect(&visible, &viewport, &st.pvRect)) return;
    HDC dc = GetDC(st.hwnd);
    IntersectClipRect(dc, viewport.left, viewport.top, viewport.right, viewport.bottom);
    BitBlt(dc, st.pvRect.left, st.pvRect.top, st.pv.w, st.pv.h, st.pv.dc, 0, 0, SRCCOPY);
    ReleaseDC(st.hwnd, dc);
}

} // namespace config
