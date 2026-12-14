// Switches, checkboxes, buttons and sliders of the SDL settings window, drawn with UiDraw.
#include "ConfigScreenState.h"
#include <algorithm>

namespace config::sdl {

namespace {

void DrawCheck(State& st, float x, float y, float size, uint32_t color) {
    const float pts[6] = {
        x + size * 0.26f, y + size * 0.52f,
        x + size * 0.43f, y + size * 0.68f,
        x + size * 0.75f, y + size * 0.34f,
    };
    st.painter.Polyline(pts, 3, 1.8f * st.scale, color);
}

} // namespace

void AddHit(State& st, const Rect& rc, HitKind kind, int index, const Rect& clip) {
    const Rect visible = ui::Intersect(rc, clip);
    if (!visible.Empty()) st.hits.push_back({ visible, kind, index });
}

bool IsHover(const State& st, HitKind kind, int index) {
    return st.hover.kind == kind && st.hover.index == index;
}

void DrawSwitch(State& st, const Rect& rc, bool on, bool hover) {
    const Theme& t = st.theme;
    ui::Painter& p = st.painter;
    const float h = static_cast<float>(rc.H());
    const float radius = h / 2.0f;
    if (on) {
        p.FillRound(rc, radius, hover ? t.accentHover : t.accent);
        p.FillCircle(rc.x1 - radius, rc.y0 + radius, h * (hover ? 0.36f : 0.32f), t.onAccent);
    } else {
        if (hover) p.FillRound(rc, radius, t.hover);
        p.StrokeRound(rc, radius, t.muted, std::max(1.0f, st.scale));
        p.FillCircle(rc.x0 + radius, rc.y0 + radius, h * (hover ? 0.28f : 0.24f), t.muted);
    }
}

void DrawCheckbox(State& st, const Rect& rc, bool on, bool hover) {
    const Theme& t = st.theme;
    const float r = 4.0f * st.scale;
    if (on) {
        st.painter.FillRound(rc, r, hover ? t.accentHover : t.accent);
        DrawCheck(st, static_cast<float>(rc.x0), static_cast<float>(rc.y0), static_cast<float>(rc.W()), t.onAccent);
    } else {
        st.painter.FillRound(rc, r, hover ? t.hover : t.card);
        st.painter.StrokeRound(rc, r, t.subtle, std::max(1.0f, st.scale));
    }
}

void DrawButton(State& st, const Rect& rc, const std::wstring& label, bool accent, bool hover, bool enabled,
                bool checked) {
    const Theme& t = st.theme;
    ui::Painter& p = st.painter;
    const float r = 5.0f * st.scale;
    uint32_t textColor;
    if (!enabled) {
        p.FillRound(rc, r, t.card);
        p.StrokeRound(rc, r, t.border);
        textColor = t.subtle;
    } else if (accent) {
        p.FillRound(rc, r, hover ? t.accentHover : t.accent);
        textColor = t.onAccent;
    } else {
        p.FillRound(rc, r, hover ? t.hover : t.card);
        p.StrokeRound(rc, r, t.border);
        textColor = t.text;
    }
    if (!checked) {
        st.fonts.body.Draw(p, label, rc, textColor, ui::kCenter | ui::kVCenter);
        return;
    }
    const int check = st.S(14);
    const int gap = st.S(8);
    const int x = rc.x0 + (rc.W() - check - gap - st.fonts.body.Width(label)) / 2;
    DrawCheck(st, static_cast<float>(x), static_cast<float>((rc.y0 + rc.y1 - check) / 2), static_cast<float>(check), textColor);
    st.fonts.body.Draw(p, label, { x + check + gap, rc.y0, rc.x1, rc.y1 }, textColor, ui::kVCenter);
}

void DrawSlider(State& st, const Rect& track, double fraction, bool hover, bool dragging) {
    const Theme& t = st.theme;
    ui::Painter& p = st.painter;
    fraction = std::clamp(fraction, 0.0, 1.0);
    const float cy = (track.y0 + track.y1) / 2.0f;
    const float railH = 4.0f * st.scale;
    const float thumbX = track.x0 + static_cast<float>(fraction) * track.W();

    const Rect rail = { track.x0, static_cast<int>(cy - railH / 2), track.x1, static_cast<int>(cy + railH / 2) };
    p.FillRound(rail, railH / 2, t.rail);
    Rect filled = rail;
    filled.x1 = static_cast<int>(thumbX);
    if (filled.x1 > filled.x0) p.FillRound(filled, railH / 2, t.accent);

    const float outer = 10.0f * st.scale;
    p.FillCircle(thumbX, cy, outer, t.card);
    p.StrokeCircle(thumbX, cy, outer, t.border, std::max(1.0f, st.scale));
    const float inner = (dragging ? 4.5f : hover ? 7.0f : 6.0f) * st.scale;
    p.FillCircle(thumbX, cy, inner, hover || dragging ? t.accentHover : t.accent);
}

} // namespace config::sdl
