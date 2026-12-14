// Live preview of the selected saver in the SDL settings window.
#include "ConfigScreenState.h"
#include "ScreensaverRegistry.h"
#include "Clock.h"
#include "PixelCanvas.h"
#include <algorithm>

namespace config::sdl {

void RestartPreview(State& st) {
    st.pv.data = ScreenData{};
    st.pv.data.isPrimary = true;
    st.pv.data.isPreview = true;
    st.pv.data.termFont = TerminalFont(st.S(10));
    st.pv.data.startTime = NowMs();
    st.pv.mode = st.selected;
    st.pv.lastNs = 0;
    std::fill(st.pv.pixels.begin(), st.pv.pixels.end(), 0xFF000000u);
}

void RenderPreviewFrame(State& st) {
    const int w = st.pvRect.W(), h = st.pvRect.H();
    if (w <= 0 || h <= 0) return;
    if (w != st.pv.w || h != st.pv.h) {
        st.pv.pixels.assign(static_cast<size_t>(w) * h, 0xFF000000u);
        st.pv.w = w;
        st.pv.h = h;
        RestartPreview(st);
    }
    const Frame frame{ st.pv.pixels.data(), w, h, w };
    const ScreensaverDef* def = ScreensaverRegistry::GetById(st.pv.mode);
    if (!def || !def->skipsClear) ClearFrame(frame, frame.Bounds());

    RenderContext ctx;
    ctx.data = &st.pv.data;
    ctx.width = w;
    ctx.height = h;
    ctx.frame = frame;
    const FontMetrics fm = MeasureFont(st.pv.data.termFont);
    ctx.SetCell(fm.charWidth, fm.height);
    const uint64_t now = SDL_GetTicksNS();
    ctx.deltaTime = st.pv.lastNs ? FrameDelta(static_cast<double>(now - st.pv.lastNs) / 1e9) : 0.033f;
    st.pv.lastNs = now;
    ctx.totalTime = static_cast<double>(NowMs() - st.pv.data.startTime) / 1000.0;
    ctx.frameIndex = st.pv.data.frameCounter;

    st.pv.data.BeginFrameDamage();
    ScreensaverRegistry::Execute(st.pv.mode, ctx);
    st.pv.data.frameCounter++;
}

// The part of the preview inside the detail pane, in window pixels.
Rect VisiblePreview(const State& st) {
    return ui::Intersect(st.pvRect, { st.S(kSidebarW), 0, st.width, DetailViewportH(st) });
}

void BlitPreview(State& st) {
    if (st.pv.w != st.pvRect.W() || st.pv.h != st.pvRect.H()) return;
    const Rect v = VisiblePreview(st);
    for (int y = v.y0; y < v.y1; ++y) {
        const uint32_t* src = st.pv.pixels.data() + static_cast<size_t>(y - st.pvRect.y0) * st.pv.w + (v.x0 - st.pvRect.x0);
        std::copy(src, src + v.W(), st.pixels.data() + static_cast<size_t>(y) * st.width + v.x0);
    }
}

} // namespace config::sdl
