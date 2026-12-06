#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "ColorTheme.h"
#include "../settings/PendulumSettings.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "Random.h"
#include "Clock.h"

namespace {

constexpr int PENDULUM_ID = 42;
constexpr double GRAVITY = 9.81;   // with unit-length arms and unit masses
constexpr double SUBSTEP = 0.002;  // physics step in simulated seconds

struct Pendulum {
    double t1, t2, w1, w2;  // arm angles from straight down, and their angular velocities
    float tipX, tipY;       // last drawn tip position in pixels
    uint32_t color;
};

struct PendulumState {
    std::vector<Pendulum> pendulums;
    TrailBuffer trail;
    double simAccum = 0.0;
    ULONGLONG lastTick = 0;
    ULONGLONG startTick = 0;
    int count = 0;
    int theme = -1;
    float spread = 0.0f;
};

// Equations of motion for two equal arms with equal masses.
static void Derivatives(const double s[4], double out[4]) {
    const double t1 = s[0], t2 = s[1], w1 = s[2], w2 = s[3];
    const double d = t1 - t2;
    const double sd = sin(d), cd = cos(d);
    const double den = 3.0 - cos(2.0 * d);
    out[0] = w1;
    out[1] = w2;
    out[2] = (-3.0 * GRAVITY * sin(t1) - GRAVITY * sin(t1 - 2.0 * t2) - 2.0 * sd * (w2 * w2 + w1 * w1 * cd)) / den;
    out[3] = (2.0 * sd * (2.0 * w1 * w1 + 2.0 * GRAVITY * cos(t1) + w2 * w2 * cd)) / den;
}

static void StepRk4(Pendulum& p, double dt) {
    const double s[4] = { p.t1, p.t2, p.w1, p.w2 };
    double k1[4], k2[4], k3[4], k4[4], tmp[4];
    Derivatives(s, k1);
    for (int i = 0; i < 4; ++i) tmp[i] = s[i] + 0.5 * dt * k1[i];
    Derivatives(tmp, k2);
    for (int i = 0; i < 4; ++i) tmp[i] = s[i] + 0.5 * dt * k2[i];
    Derivatives(tmp, k3);
    for (int i = 0; i < 4; ++i) tmp[i] = s[i] + dt * k3[i];
    Derivatives(tmp, k4);
    p.t1 += dt / 6.0 * (k1[0] + 2.0 * k2[0] + 2.0 * k3[0] + k4[0]);
    p.t2 += dt / 6.0 * (k1[1] + 2.0 * k2[1] + 2.0 * k3[1] + k4[1]);
    p.w1 += dt / 6.0 * (k1[2] + 2.0 * k2[2] + 2.0 * k3[2] + k4[2]);
    p.w2 += dt / 6.0 * (k1[3] + 2.0 * k2[3] + 2.0 * k3[3] + k4[3]);
}

static uint32_t HueColor(float h) {
    const float r = 0.5f + 0.5f * cosf(6.2831853f * h);
    const float g = 0.5f + 0.5f * cosf(6.2831853f * (h - 0.3333f));
    const float b = 0.5f + 0.5f * cosf(6.2831853f * (h - 0.6667f));
    return (static_cast<uint32_t>(60 + r * 195) << 16) | (static_cast<uint32_t>(60 + g * 195) << 8) | static_cast<uint32_t>(60 + b * 195);
}

static uint32_t PendulumColor(int i, int count) {
    const float t = count > 1 ? static_cast<float>(i) / static_cast<float>(count - 1) : 0.0f;
    if (g_PendulumTheme == COLOR_THEME_DEFAULT) return HueColor(t * 0.85f);
    const uint32_t a = GetColorThemeBase(g_PendulumTheme, 0xFFFFFF);
    const uint32_t b = GetColorThemeHighlight(g_PendulumTheme, 0xFFFFFF);
    auto mix = [t](uint32_t x, uint32_t y, int sh) {
        const int cx = (x >> sh) & 0xFF, cy = (y >> sh) & 0xFF;
        return static_cast<uint32_t>(cx + (cy - cx) * t) << sh;
    };
    return mix(a, b, 16) | mix(a, b, 8) | mix(a, b, 0);
}

static void TipPosition(const Pendulum& p, float cx, float cy, float arm, float& x, float& y) {
    x = cx + arm * static_cast<float>(sin(p.t1) + sin(p.t2));
    y = cy + arm * static_cast<float>(cos(p.t1) + cos(p.t2));
}

static void Restart(PendulumState& s, float cx, float cy, float arm) {
    const int count = std::clamp(g_PendulumCount, 2, 60);
    const double spread = std::clamp(static_cast<double>(g_PendulumSpread), 0.00001, 0.01);
    const double base1 = (1.9 + (Rand() % 1000) * 0.001) * ((Rand() & 1) ? 1.0 : -1.0);
    const double base2 = (1.5 + (Rand() % 1000) * 0.0015) * ((Rand() & 1) ? 1.0 : -1.0);

    s.pendulums.resize(count);
    for (int i = 0; i < count; ++i) {
        Pendulum& p = s.pendulums[i];
        p.t1 = base1 + (i - count / 2) * spread;
        p.t2 = base2;
        p.w1 = 0.0;
        p.w2 = 0.0;
        p.color = PendulumColor(i, count);
        TipPosition(p, cx, cy, arm, p.tipX, p.tipY);
    }
    s.trail.Clear();
    s.simAccum = 0.0;
    s.startTick = NowMs();
    s.count = count;
    s.theme = g_PendulumTheme;
    s.spread = g_PendulumSpread;
}

static inline void AddPixel(uint32_t* px, int idx, uint32_t rgb, int alpha) {
    const uint32_t c = px[idx];
    int r = static_cast<int>((c >> 16) & 0xFF) + ((static_cast<int>((rgb >> 16) & 0xFF) * alpha) >> 8);
    int g = static_cast<int>((c >> 8) & 0xFF) + ((static_cast<int>((rgb >> 8) & 0xFF) * alpha) >> 8);
    int b = static_cast<int>(c & 0xFF) + ((static_cast<int>(rgb & 0xFF) * alpha) >> 8);
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    px[idx] = 0xFF000000u | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
}

// Additive 2-px wide line into the trail.
static void TrailLine(TrailBuffer& trail, float x0, float y0, float x1, float y1, uint32_t rgb) {
    const int w = trail.Width(), h = trail.Height();
    uint32_t* px = trail.Pixels();
    const float dx = x1 - x0, dy = y1 - y0;
    const int steps = (std::max)(1, static_cast<int>((std::max)(fabsf(dx), fabsf(dy))));
    for (int i = 0; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        const int x = static_cast<int>(x0 + dx * t);
        const int y = static_cast<int>(y0 + dy * t);
        if (x < 0 || y < 0 || x + 1 >= w || y + 1 >= h) continue;
        AddPixel(px, y * w + x, rgb, 150);
        AddPixel(px, y * w + x + 1, rgb, 70);
        AddPixel(px, (y + 1) * w + x, rgb, 70);
        trail.TouchRect(x, y, x + 1, y + 1);
    }
}

// Opaque line straight into the back buffer, for the arms drawn over the trails.
static void SolidLine(uint32_t* px, size_t stride, int w, int h, float x0, float y0, float x1, float y1, uint32_t rgb) {
    const float dx = x1 - x0, dy = y1 - y0;
    const int steps = (std::max)(1, static_cast<int>((std::max)(fabsf(dx), fabsf(dy))));
    for (int i = 0; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        const int x = static_cast<int>(x0 + dx * t);
        const int y = static_cast<int>(y0 + dy * t);
        if (x < 0 || y < 0 || x + 1 >= w || y + 1 >= h) continue;
        px[y * stride + x] = 0xFF000000u | rgb;
        px[y * stride + x + 1] = 0xFF000000u | rgb;
    }
}

static void SolidDot(uint32_t* px, size_t stride, int w, int h, float cx, float cy, int r, uint32_t rgb) {
    const int x0 = static_cast<int>(cx), y0 = static_cast<int>(cy);
    for (int y = y0 - r; y <= y0 + r; ++y) {
        for (int x = x0 - r; x <= x0 + r; ++x) {
            if (x < 0 || y < 0 || x >= w || y >= h) continue;
            if ((x - x0) * (x - x0) + (y - y0) * (y - y0) <= r * r) px[y * stride + x] = 0xFF000000u | rgb;
        }
    }
}

// Marks the tiles under an arm so the next frame's trail present paints over it.
static void TouchLine(TrailBuffer& trail, float x0, float y0, float x1, float y1) {
    const float dx = x1 - x0, dy = y1 - y0;
    const int steps = (std::max)(1, static_cast<int>((std::max)(fabsf(dx), fabsf(dy)) / 8.0f));
    for (int i = 0; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        const int x = static_cast<int>(x0 + dx * t), y = static_cast<int>(y0 + dy * t);
        trail.TouchRect(x - 7, y - 7, x + 7, y + 7);
    }
}

} // namespace

void RenderPendulum(HDC memDC, ScreenData* data, int width, int height, const RECT& rect) {
    if (width <= 0 || height <= 0) return;
    auto& s = data->GetCustomState<PendulumState>(PENDULUM_ID);

    static constexpr uint8_t FADE_FOR_TRAIL[10] = { 24, 16, 12, 9, 7, 5, 4, 3, 2, 1 };
    const uint8_t fade = FADE_FOR_TRAIL[std::clamp(g_PendulumTrail, 1, 10) - 1];

    const float arm = (std::min)(width, height) * 0.22f;
    const float cx = width * 0.5f;
    const float cy = height * 0.36f;

    const bool resized = s.trail.Resize(width, height, fade);
    const ULONGLONG now = NowMs();
    if (resized || s.pendulums.empty() || s.count != std::clamp(g_PendulumCount, 2, 60) || s.theme != g_PendulumTheme ||
        s.spread != g_PendulumSpread || now - s.startTick >= static_cast<ULONGLONG>(std::clamp(g_PendulumRestart, 10, 300)) * 1000) {
        Restart(s, cx, cy, arm);
        s.lastTick = now;
    }

    const double dt = std::clamp(static_cast<double>(now - s.lastTick) / 1000.0, 0.0, 0.1);
    s.lastTick = now;
    s.simAccum += dt * std::clamp(static_cast<double>(g_PendulumSpeed), 0.25, 3.0);

    // Advance in fixed substeps, drawing each pendulum's tip path as it goes.
    while (s.simAccum >= SUBSTEP * 4) {
        for (Pendulum& p : s.pendulums) {
            for (int k = 0; k < 4; ++k) StepRk4(p, SUBSTEP);
            float x, y;
            TipPosition(p, cx, cy, arm, x, y);
            TrailLine(s.trail, p.tipX, p.tipY, x, y, p.color);
            p.tipX = x;
            p.tipY = y;
        }
        s.simAccum -= SUBSTEP * 4;
    }

    if (g_PendulumShowArms) {
        for (const Pendulum& p : s.pendulums) {
            const float ex = cx + arm * static_cast<float>(sin(p.t1));
            const float ey = cy + arm * static_cast<float>(cos(p.t1));
            TouchLine(s.trail, cx, cy, ex, ey);
            TouchLine(s.trail, ex, ey, p.tipX, p.tipY);
        }
    }

    RECT shown = s.trail.PresentAndFade(memDC, rect.left, rect.top, data->fullRedraw);

    int bw = 0, bh = 0;
    uint32_t* back = g_PendulumShowArms ? GetBackBufferPixels(memDC, bw, bh) : nullptr;
    if (back) {
        const size_t stride = static_cast<size_t>(bw);
        const float ox = static_cast<float>(rect.left), oy = static_cast<float>(rect.top);
        // Draw only every few pendulums' arms; with dozens of them the rods would hide the trails.
        const int every = (std::max)(1, static_cast<int>(s.pendulums.size()) / 5);
        for (size_t i = 0; i < s.pendulums.size(); i += every) {
            const Pendulum& p = s.pendulums[i];
            const float ex = cx + arm * static_cast<float>(sin(p.t1));
            const float ey = cy + arm * static_cast<float>(cos(p.t1));
            SolidLine(back, stride, bw, bh, ox + cx, oy + cy, ox + ex, oy + ey, 0xB4B9C8);
            SolidLine(back, stride, bw, bh, ox + ex, oy + ey, ox + p.tipX, oy + p.tipY, 0xB4B9C8);
            SolidDot(back, stride, bw, bh, ox + ex, oy + ey, 3, 0xE6E8F0);
            SolidDot(back, stride, bw, bh, ox + p.tipX, oy + p.tipY, 4, p.color);
        }
        SolidDot(back, stride, bw, bh, ox + cx, oy + cy, 4, 0xFFFFFF);
        const RECT armRect = {
            rect.left + static_cast<LONG>(cx - 2 * arm - 8), rect.top + static_cast<LONG>(cy - 2 * arm - 8),
            rect.left + static_cast<LONG>(cx + 2 * arm + 8), rect.top + static_cast<LONG>(cy + 2 * arm + 8)
        };
        UnionRect(&shown, &shown, &armRect);
        IntersectRect(&shown, &shown, &rect);
    }

    if (!data->fullRedraw) {
        data->MarkClean();
        data->MarkDirty(shown);
    }
}

REGISTER_SCREENSAVER(
    PENDULUM_ID,
    L"Double Pendulum Chaos",
    "pendulum",
    { "pendulum", "chaos" },
    WRAP_LEGACY(RenderPendulum),
    GetPendulumSettings(),
    true
);
