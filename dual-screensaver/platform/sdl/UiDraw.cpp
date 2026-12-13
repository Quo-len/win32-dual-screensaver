#include "UiDraw.h"
#include <algorithm>
#include <cmath>

namespace ui {

Rect Intersect(const Rect& a, const Rect& b) {
    return { std::max(a.x0, b.x0), std::max(a.y0, b.y0), std::min(a.x1, b.x1), std::min(a.y1, b.y1) };
}

namespace {

// Mixes `rgb` into `dst` by a / 256.
inline void Blend(uint32_t& dst, uint32_t rgb, int a) {
    const uint32_t inv = 256 - a;
    const uint32_t r = (((rgb >> 16) & 0xFF) * a + ((dst >> 16) & 0xFF) * inv) >> 8;
    const uint32_t g = (((rgb >> 8) & 0xFF) * a + ((dst >> 8) & 0xFF) * inv) >> 8;
    const uint32_t b = ((rgb & 0xFF) * a + (dst & 0xFF) * inv) >> 8;
    dst = 0xFF000000u | (r << 16) | (g << 8) | b;
}

float Clamp01(float v) {
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

// Signed distance from (px, py) to the rounded rectangle [x0, x1] x [y0, y1]; negative inside.
float RoundRectDistance(float px, float py, float x0, float y0, float x1, float y1, float r) {
    const float hw = (x1 - x0) * 0.5f;
    const float hh = (y1 - y0) * 0.5f;
    r = std::min(r, std::min(hw, hh));
    const float qx = std::fabs(px - (x0 + hw)) - (hw - r);
    const float qy = std::fabs(py - (y0 + hh)) - (hh - r);
    const float ox = std::max(qx, 0.0f);
    const float oy = std::max(qy, 0.0f);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - r;
}

float SegmentDistance(float px, float py, float ax, float ay, float bx, float by) {
    const float dx = bx - ax, dy = by - ay;
    const float len2 = dx * dx + dy * dy;
    const float t = len2 > 0.0f ? Clamp01(((px - ax) * dx + (py - ay) * dy) / len2) : 0.0f;
    const float ex = px - (ax + dx * t), ey = py - (ay + dy * t);
    return std::sqrt(ex * ex + ey * ey);
}

Rect Bounds(float x0, float y0, float x1, float y1) {
    return { static_cast<int>(std::floor(x0)), static_cast<int>(std::floor(y0)),
             static_cast<int>(std::ceil(x1)), static_cast<int>(std::ceil(y1)) };
}

} // namespace

void Painter::Begin(const Frame& f) {
    canvas.Begin(f, 0, 0, f.width, f.height);
    clips.assign(1, Rect{ 0, 0, f.width, f.height });
}

void Painter::PushClip(const Rect& r) {
    clips.push_back(Intersect(clips.back(), r));
}

void Painter::PopClip() {
    if (clips.size() > 1) clips.pop_back();
}

template <class Coverage>
void Painter::Shade(const Rect& area, uint32_t rgb, int alpha, Coverage coverage) {
    const Rect c = Intersect(area, Clip());
    const float scale = alpha * (256.0f / 255.0f);
    for (int y = c.y0; y < c.y1; ++y) {
        uint32_t* row = canvas.Row(y);
        const float py = y + 0.5f;
        for (int x = c.x0; x < c.x1; ++x) {
            const float cov = coverage(x + 0.5f, py);
            if (cov > 0.0f) Blend(row[x], rgb, static_cast<int>(cov * scale + 0.5f));
        }
    }
}

void Painter::FillRect(const Rect& r, uint32_t rgb, int alpha) {
    const Rect c = Intersect(r, Clip());
    if (c.Empty()) return;
    const int a = alpha * 256 / 255;
    for (int y = c.y0; y < c.y1; ++y) {
        uint32_t* row = canvas.Row(y);
        if (a >= 256) {
            std::fill(row + c.x0, row + c.x1, 0xFF000000u | rgb);
        } else {
            for (int x = c.x0; x < c.x1; ++x) Blend(row[x], rgb, a);
        }
    }
}

void Painter::FillRound(const Rect& r, float radius, uint32_t rgb, int alpha) {
    if (r.Empty()) return;
    radius = std::min(radius, std::min(r.W(), r.H()) * 0.5f);
    const auto cov = [&](float px, float py) {
        return Clamp01(0.5f - RoundRectDistance(px, py, static_cast<float>(r.x0), static_cast<float>(r.y0),
                                                static_cast<float>(r.x1), static_cast<float>(r.y1), radius));
    };
    // Only the rows holding the corners need coverage; the rows between are solid.
    const int band = static_cast<int>(std::ceil(radius));
    const int top = std::min(band, r.H() / 2);
    const int bottom = std::min(band, r.H() - top);
    Shade(Rect{ r.x0, r.y0, r.x1, r.y0 + top }, rgb, alpha, cov);
    Shade(Rect{ r.x0, r.y1 - bottom, r.x1, r.y1 }, rgb, alpha, cov);
    FillRect({ r.x0, r.y0 + top, r.x1, r.y1 - bottom }, rgb, alpha);
}

void Painter::StrokeRound(const Rect& r, float radius, uint32_t rgb, float width) {
    if (r.Empty()) return;
    radius = std::min(radius, std::min(r.W(), r.H()) * 0.5f);
    const float innerRadius = std::max(0.0f, radius - width);
    const bool hasInner = r.W() > 2.0f * width && r.H() > 2.0f * width;
    const auto cov = [&](float px, float py) {
        const float outer = Clamp01(0.5f - RoundRectDistance(px, py, static_cast<float>(r.x0), static_cast<float>(r.y0),
                                                              static_cast<float>(r.x1), static_cast<float>(r.y1), radius));
        const float inner = hasInner
            ? Clamp01(0.5f - RoundRectDistance(px, py, r.x0 + width, r.y0 + width, r.x1 - width, r.y1 - width, innerRadius))
            : 0.0f;
        return outer - inner;
    };
    // Corner rows plus the left and right edges; the inside of the outline stays untouched.
    const int band = static_cast<int>(std::ceil(std::max(radius, width))) + 1;
    const int top = std::min(band, r.H() / 2);
    const int bottom = std::min(band, r.H() - top);
    const int side = std::min(static_cast<int>(std::ceil(width)) + 1, r.W() / 2);
    Shade(Rect{ r.x0, r.y0, r.x1, r.y0 + top }, rgb, 255, cov);
    Shade(Rect{ r.x0, r.y1 - bottom, r.x1, r.y1 }, rgb, 255, cov);
    Shade(Rect{ r.x0, r.y0 + top, r.x0 + side, r.y1 - bottom }, rgb, 255, cov);
    Shade(Rect{ r.x1 - side, r.y0 + top, r.x1, r.y1 - bottom }, rgb, 255, cov);
}

void Painter::FillCircle(float cx, float cy, float radius, uint32_t rgb) {
    Shade(Bounds(cx - radius - 1, cy - radius - 1, cx + radius + 1, cy + radius + 1), rgb, 255,
          [&](float px, float py) { return Clamp01(radius + 0.5f - std::hypot(px - cx, py - cy)); });
}

void Painter::StrokeCircle(float cx, float cy, float radius, uint32_t rgb, float width) {
    const float outer = radius + width * 0.5f;
    Shade(Bounds(cx - outer - 1, cy - outer - 1, cx + outer + 1, cy + outer + 1), rgb, 255, [&](float px, float py) {
        return Clamp01(width * 0.5f + 0.5f - std::fabs(std::hypot(px - cx, py - cy) - radius));
    });
}

void Painter::Polyline(const float* xy, int count, float width, uint32_t rgb) {
    if (count < 2) return;
    float x0 = xy[0], y0 = xy[1], x1 = xy[0], y1 = xy[1];
    for (int i = 1; i < count; ++i) {
        x0 = std::min(x0, xy[i * 2]);
        x1 = std::max(x1, xy[i * 2]);
        y0 = std::min(y0, xy[i * 2 + 1]);
        y1 = std::max(y1, xy[i * 2 + 1]);
    }
    const float half = width * 0.5f;
    Shade(Bounds(x0 - half - 1, y0 - half - 1, x1 + half + 1, y1 + half + 1), rgb, 255, [&](float px, float py) {
        float d = SegmentDistance(px, py, xy[0], xy[1], xy[2], xy[3]);
        for (int i = 2; i < count; ++i) {
            d = std::min(d, SegmentDistance(px, py, xy[i * 2 - 2], xy[i * 2 - 1], xy[i * 2], xy[i * 2 + 1]));
        }
        return Clamp01(half + 0.5f - d);
    });
}

void TextFont::Build(const FontSpec& spec) {
    atlas.Build(spec, kFirst, kCount);
    metrics = MeasureFont(spec);
}

int TextFont::Glyph(wchar_t c) const {
    const int index = static_cast<int>(c) - kFirst;
    return index >= 0 && index < kCount ? index : '?' - kFirst;
}

int TextFont::Width(std::wstring_view s) const {
    int w = 0;
    for (const wchar_t c : s) w += atlas.Advance(Glyph(c));
    return w;
}

std::vector<std::wstring> TextFont::Lines(std::wstring_view s, int width) const {
    std::vector<std::wstring> lines;
    std::wstring line;
    size_t start = 0;
    while (start < s.size()) {
        size_t end = s.find(L' ', start);
        if (end == std::wstring_view::npos) end = s.size();
        const std::wstring_view word = s.substr(start, end - start);
        start = end + 1;
        if (word.empty()) continue;
        std::wstring joined = line.empty() ? std::wstring(word) : line + L' ' + std::wstring(word);
        if (!line.empty() && Width(joined) > width) {
            lines.push_back(line);
            line = std::wstring(word);
        } else {
            line = std::move(joined);
        }
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

int TextFont::WrappedHeight(std::wstring_view s, int width) const {
    return static_cast<int>(Lines(s, width).size()) * metrics.height;
}

void TextFont::DrawLine(Painter& p, std::wstring_view s, int x, int y, uint32_t rgb, const Rect& clip) const {
    for (const wchar_t c : s) {
        const int glyph = Glyph(c);
        atlas.DrawBlendClipped(p.Canvas(), x, y, glyph, rgb, clip.x0, clip.y0, clip.x1, clip.y1);
        x += atlas.Advance(glyph);
    }
}

void TextFont::Draw(Painter& p, std::wstring_view s, const Rect& r, uint32_t rgb, unsigned flags) const {
    const Rect clip = Intersect(r, p.Clip());
    if (clip.Empty()) return;
    const auto lineX = [&](int w) {
        if (flags & kCenter) return r.x0 + (r.W() - w) / 2;
        if (flags & kRight) return r.x1 - w;
        return r.x0;
    };
    if (flags & kWrap) {
        int y = r.y0;
        for (const std::wstring& line : Lines(s, r.W())) {
            DrawLine(p, line, lineX(Width(line)), y, rgb, clip);
            y += metrics.height;
        }
        return;
    }
    std::wstring text(s);
    if ((flags & kEllipsis) && Width(text) > r.W()) {
        const int dots = Width(L"...");
        while (!text.empty() && Width(text) + dots > r.W()) text.pop_back();
        while (!text.empty() && text.back() == L' ') text.pop_back();
        text += L"...";
    }
    const int y = (flags & kVCenter) ? r.y0 + (r.H() - metrics.height) / 2 : r.y0;
    DrawLine(p, text, lineX(Width(text)), y, rgb, clip);
}

} // namespace ui
