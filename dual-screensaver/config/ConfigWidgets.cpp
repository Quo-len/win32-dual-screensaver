#include "ConfigState.h"
#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>

namespace config {

namespace {

Gdiplus::Color GC(COLORREF c, BYTE a = 255) {
    return Gdiplus::Color(a, GetRValue(c), GetGValue(c), GetBValue(c));
}

void RoundPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    float d = r * 2.0f;
    if (d > w) d = w;
    if (d > h) d = h;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void FillCircle(ConfigState& st, float cx, float cy, float radius, COLORREF c) {
    Gdiplus::SolidBrush brush(GC(c));
    st.g->FillEllipse(&brush, cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
}

} // namespace

void FillRound(ConfigState& st, const RECT& rc, float r, COLORREF c, BYTE alpha) {
    Gdiplus::GraphicsPath path;
    RoundPath(path, static_cast<float>(rc.left), static_cast<float>(rc.top),
        static_cast<float>(rc.right - rc.left), static_cast<float>(rc.bottom - rc.top), r);
    Gdiplus::SolidBrush brush(GC(c, alpha));
    st.g->FillPath(&brush, &path);
}

void StrokeRound(ConfigState& st, const RECT& rc, float r, COLORREF c, float width) {
    Gdiplus::GraphicsPath path;
    float inset = width / 2.0f;
    RoundPath(path, rc.left + inset, rc.top + inset, rc.right - rc.left - width, rc.bottom - rc.top - width, r);
    Gdiplus::Pen pen(GC(c), width);
    st.g->DrawPath(&pen, &path);
}

void FillRectSolid(HDC dc, const RECT& rc, COLORREF c) {
    SetDCBrushColor(dc, c);
    FillRect(dc, &rc, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

void DrawTextIn(ConfigState& st, HDC dc, const std::wstring& s, RECT rc, HFONT font, COLORREF color, UINT format) {
    st.g->Flush(Gdiplus::FlushIntentionSync);
    SelectObject(dc, font);
    SetTextColor(dc, color);
    DrawTextW(dc, s.c_str(), -1, &rc, format | DT_NOPREFIX);
}

int MeasureWrapped(HDC dc, const std::wstring& s, int width, HFONT font) {
    SelectObject(dc, font);
    RECT rc = { 0, 0, width, 0 };
    DrawTextW(dc, s.c_str(), -1, &rc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    return rc.bottom;
}

int MeasureWidth(HDC dc, const std::wstring& s, HFONT font) {
    SelectObject(dc, font);
    SIZE sz = {};
    GetTextExtentPoint32W(dc, s.c_str(), static_cast<int>(s.size()), &sz);
    return sz.cx;
}

void AddHit(ConfigState& st, const RECT& rc, HitKind kind, int index, const RECT& clip) {
    RECT visible;
    if (IntersectRect(&visible, &rc, &clip)) st.hits.push_back({ visible, kind, index });
}

bool IsHover(const ConfigState& st, HitKind kind, int index) {
    return st.hover.kind == kind && st.hover.index == index;
}

void DrawSwitch(ConfigState& st, const RECT& rc, bool on, bool hover, bool enabled) {
    const Theme& t = st.theme;
    float h = static_cast<float>(rc.bottom - rc.top);
    float radius = h / 2.0f;
    if (on) {
        FillRound(st, rc, radius, enabled ? (hover ? t.accentHover : t.accent) : t.subtle);
        float knob = h * (hover ? 0.36f : 0.32f);
        FillCircle(st, rc.right - radius, rc.top + radius, knob, enabled ? t.onAccent : t.bg);
    }
    else {
        if (hover && enabled) FillRound(st, rc, radius, t.hover);
        StrokeRound(st, rc, radius, enabled ? t.muted : t.subtle, (std::max)(1.0f, st.scale));
        float knob = h * (hover ? 0.28f : 0.24f);
        FillCircle(st, rc.left + radius, rc.top + radius, knob, enabled ? t.muted : t.subtle);
    }
}

void DrawCheckbox(ConfigState& st, const RECT& rc, bool on, bool hover) {
    const Theme& t = st.theme;
    float r = 4.0f * st.scale;
    if (on) {
        FillRound(st, rc, r, hover ? t.accentHover : t.accent);
        float w = static_cast<float>(rc.right - rc.left);
        Gdiplus::Pen pen(GC(t.onAccent), 1.8f * st.scale);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        Gdiplus::PointF pts[3] = {
            { rc.left + w * 0.26f, rc.top + w * 0.52f },
            { rc.left + w * 0.43f, rc.top + w * 0.68f },
            { rc.left + w * 0.75f, rc.top + w * 0.34f },
        };
        st.g->DrawLines(&pen, pts, 3);
    }
    else {
        FillRound(st, rc, r, hover ? t.hover : t.card);
        StrokeRound(st, rc, r, t.subtle, (std::max)(1.0f, st.scale));
    }
}

void DrawButton(ConfigState& st, HDC dc, const RECT& rc, const std::wstring& label, bool accent, bool hover, bool enabled) {
    const Theme& t = st.theme;
    float r = 5.0f * st.scale;
    COLORREF textColor;
    if (!enabled) {
        FillRound(st, rc, r, t.card);
        StrokeRound(st, rc, r, t.border);
        textColor = t.subtle;
    }
    else if (accent) {
        FillRound(st, rc, r, hover ? t.accentHover : t.accent);
        textColor = t.onAccent;
    }
    else {
        FillRound(st, rc, r, hover ? t.hover : t.card);
        StrokeRound(st, rc, r, t.border);
        textColor = t.text;
    }
    DrawTextIn(st, dc, label, rc, st.fonts.body, textColor, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

void DrawSlider(ConfigState& st, const RECT& track, double fraction, bool hover, bool dragging) {
    const Theme& t = st.theme;
    if (fraction < 0.0) fraction = 0.0;
    if (fraction > 1.0) fraction = 1.0;
    float cy = (track.top + track.bottom) / 2.0f;
    float railH = 4.0f * st.scale;
    float thumbX = track.left + static_cast<float>(fraction) * (track.right - track.left);

    RECT rail = { track.left, static_cast<LONG>(cy - railH / 2), track.right, static_cast<LONG>(cy + railH / 2) };
    FillRound(st, rail, railH / 2, t.rail);
    RECT filled = rail;
    filled.right = static_cast<LONG>(thumbX);
    if (filled.right > filled.left) FillRound(st, filled, railH / 2, t.accent);

    float outer = 10.0f * st.scale;
    FillCircle(st, thumbX, cy, outer, t.card);
    Gdiplus::Pen ring(GC(t.border), (std::max)(1.0f, st.scale));
    st.g->DrawEllipse(&ring, thumbX - outer, cy - outer, outer * 2, outer * 2);
    float inner = (dragging ? 4.5f : hover ? 7.0f : 6.0f) * st.scale;
    FillCircle(st, thumbX, cy, inner, hover || dragging ? t.accentHover : t.accent);
}

} // namespace config
