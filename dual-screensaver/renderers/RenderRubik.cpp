#include "framework.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "PixelCanvas.h"
#include "GlyphAtlas.h"
#include "RubikCube.h"
#include "../settings/RubikSettings.h"
#include <algorithm>
#include <cmath>
#include <random>
#include <string>
#include <vector>
#include "Clock.h"
#include "Random.h"

namespace {

constexpr int RUBIK_ID = 43;
constexpr float HALF_PI = 1.57079633f;
constexpr float CAMERA_DIST = 10.0f;
constexpr int STAGE_SCRAMBLE = -1;

// U R F D L B in the standard scheme with yellow on top and white below.
const uint32_t FACE_COLORS[rubik::FACE_COUNT] = { 0xFFD500, 0xC41E3A, 0x009E60, 0xF4F4F4, 0xFF5800, 0x0051BA };
const uint32_t BODY_COLOR = 0x141414;

struct Vec3 { float x, y, z; };

Vec3 ToVec(rubik::Int3 v) { return { float(v.x), float(v.y), float(v.z) }; }
Vec3 Add(Vec3 a, Vec3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
Vec3 Scale(Vec3 a, float s) { return { a.x * s, a.y * s, a.z * s }; }
float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// Rotation about a unit coordinate axis by `angle` (radians).
Vec3 RotateAxis(Vec3 v, Vec3 axis, float angle) {
    const float c = std::cos(angle), s = std::sin(angle);
    const Vec3 cr = { axis.y * v.z - axis.z * v.y, axis.z * v.x - axis.x * v.z, axis.x * v.y - axis.y * v.x };
    const float d = Dot(axis, v) * (1 - c);
    return { v.x * c + cr.x * s + axis.x * d, v.y * c + cr.y * s + axis.y * d, v.z * c + cr.z * s + axis.z * d };
}

enum class Phase { Solved, Scrambling, Thinking, Solving, Done };

struct RubikState {
    std::mt19937 rng{ RandSeed() };
    rubik::Colors colors = rubik::SolvedColors();
    std::vector<int> scramble;
    std::vector<rubik::SolveStep> queue;
    size_t step = 0;
    float progress = 0.0f;
    Phase phase = Phase::Solved;
    float phaseLeft = 1.5f;
    float yaw = -0.6f;
    float clock = 0.0f;
    ULONGLONG lastTick = 0;

    PixelCanvas canvas;
    GlyphAtlas atlas;
    int fontPx = 0;
    int charW = 8;
    int charH = 16;
    RECT lastBox = { 0, 0, 0, 0 };
};

struct Camera {
    float yaw, pitch, cx, cy, focal;

    Vec3 View(Vec3 p) const {
        const float cyw = std::cos(yaw), syw = std::sin(yaw);
        const Vec3 a = { p.x * cyw + p.z * syw, p.y, -p.x * syw + p.z * cyw };
        const float cp = std::cos(pitch), sp = std::sin(pitch);
        return { a.x, a.y * cp - a.z * sp, a.y * sp + a.z * cp };
    }
    void Project(Vec3 v, float& sx, float& sy) const {
        const float k = focal / (CAMERA_DIST - v.z);
        sx = cx + v.x * k;
        sy = cy - v.y * k;
    }
};

uint32_t Shade(uint32_t rgb, float k) {
    auto ch = [&](int shift) { return static_cast<uint32_t>((std::min)(255.0f, ((rgb >> shift) & 0xFF) * k)); };
    return (ch(16) << 16) | (ch(8) << 8) | ch(0);
}

// Scanline fill of a convex polygon, clipped to the canvas.
void FillConvex(PixelCanvas& canvas, const float* xs, const float* ys, int n, uint32_t rgb) {
    float minY = ys[0], maxY = ys[0];
    for (int i = 1; i < n; ++i) { minY = (std::min)(minY, ys[i]); maxY = (std::max)(maxY, ys[i]); }
    const int y0 = (std::max)(0, static_cast<int>(std::ceil(minY - 0.5f)));
    const int y1 = (std::min)(canvas.Height() - 1, static_cast<int>(std::floor(maxY - 0.5f)));
    for (int y = y0; y <= y1; ++y) {
        const float fy = y + 0.5f;
        float left = 1e9f, right = -1e9f;
        for (int i = 0; i < n; ++i) {
            const int j = (i + 1) % n;
            const float ya = ys[i], yb = ys[j];
            if ((fy < ya) == (fy < yb)) continue;
            const float x = xs[i] + (fy - ya) / (yb - ya) * (xs[j] - xs[i]);
            left = (std::min)(left, x);
            right = (std::max)(right, x);
        }
        const int xa = (std::max)(0, static_cast<int>(std::ceil(left - 0.5f)));
        const int xb = (std::min)(canvas.Width() - 1, static_cast<int>(std::floor(right - 0.5f)));
        if (xa > xb) continue;
        uint32_t* row = canvas.Row(y);
        std::fill(row + xa, row + xb + 1, 0xFF000000 | rgb);
    }
}

struct CubieDraw {
    rubik::Int3 pos;
    float depth;
    bool moving;
};

void DrawCube(RubikState& s, const Camera& cam, int animFace, float animAngle, RECT& box) {
    static std::vector<int> stickersOf[27];
    static bool built = false;
    if (!built) {
        for (int i = 0; i < rubik::STICKER_COUNT; ++i) {
            const rubik::Int3 p = rubik::StickerAt(i).cubie;
            stickersOf[(p.x + 1) * 9 + (p.y + 1) * 3 + (p.z + 1)].push_back(i);
        }
        built = true;
    }
    const Vec3 animAxis = animFace >= 0 ? ToVec(rubik::FaceNormal(animFace)) : Vec3{ 0, 1, 0 };
    auto place = [&](Vec3 p, bool moving) { return cam.View(moving ? RotateAxis(p, animAxis, animAngle) : p); };

    std::vector<CubieDraw> cubies;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            for (int z = -1; z <= 1; ++z) {
                if (x == 0 && y == 0 && z == 0) continue;
                const rubik::Int3 p = { x, y, z };
                const bool moving = animFace >= 0 && Dot(ToVec(p), animAxis) > 0.5f;
                cubies.push_back({ p, place(ToVec(p), moving).z, moving });
            }
        }
    }
    std::sort(cubies.begin(), cubies.end(), [](const CubieDraw& a, const CubieDraw& b) { return a.depth < b.depth; });

    const Vec3 light = { -0.35f, 0.65f, 0.67f };
    const Vec3 camPos = { 0, 0, CAMERA_DIST };
    for (const CubieDraw& c : cubies) {
        const Vec3 center = ToVec(c.pos);
        const auto& list = stickersOf[(c.pos.x + 1) * 9 + (c.pos.y + 1) * 3 + (c.pos.z + 1)];
        for (int f = 0; f < rubik::FACE_COUNT; ++f) {
            const Vec3 n = ToVec(rubik::FaceNormal(f));
            const Vec3 u = { n.y != 0 ? 1.0f : 0.0f, n.y == 0 ? 1.0f : 0.0f, 0 };  // any axis other than n
            const Vec3 t1 = { u.y * n.z - u.z * n.y, u.z * n.x - u.x * n.z, u.x * n.y - u.y * n.x };
            const Vec3 t2 = { n.y * t1.z - n.z * t1.y, n.z * t1.x - n.x * t1.z, n.x * t1.y - n.y * t1.x };
            const Vec3 faceCenter = place(Add(center, Scale(n, 0.48f)), c.moving);
            const Vec3 nv = cam.View(c.moving ? RotateAxis(n, animAxis, animAngle) : n);
            const Vec3 toCam = { camPos.x - faceCenter.x, camPos.y - faceCenter.y, camPos.z - faceCenter.z };
            if (Dot(nv, toCam) <= 0) continue;
            const float lit = 0.55f + 0.45f * (std::max)(0.0f, Dot(nv, light));

            auto quad = [&](float offset, float half, uint32_t rgb) {
                float xs[4], ys[4];
                const float sx[4] = { -1, 1, 1, -1 }, sy[4] = { -1, -1, 1, 1 };
                for (int k = 0; k < 4; ++k) {
                    const Vec3 p = Add(Add(center, Scale(n, offset)), Add(Scale(t1, sx[k] * half), Scale(t2, sy[k] * half)));
                    cam.Project(place(p, c.moving), xs[k], ys[k]);
                    box.left = (std::min)(box.left, static_cast<LONG>(xs[k]) - 2);
                    box.top = (std::min)(box.top, static_cast<LONG>(ys[k]) - 2);
                    box.right = (std::max)(box.right, static_cast<LONG>(xs[k]) + 3);
                    box.bottom = (std::max)(box.bottom, static_cast<LONG>(ys[k]) + 3);
                }
                FillConvex(s.canvas, xs, ys, 4, Shade(rgb, lit));
            };
            quad(0.48f, 0.48f, BODY_COLOR);
            for (int i : list) {
                if (rubik::StickerAt(i).face == f) quad(0.485f, 0.40f, FACE_COLORS[s.colors[i]]);
            }
        }
    }
}

void DrawString(RubikState& s, int x, int y, const std::string& text, uint32_t rgb) {
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        const int cx = x + static_cast<int>(i) * s.charW;
        if (c > ' ' && c < 127 && cx >= 0 && cx + s.charW <= s.canvas.Width() && y >= 0 && y + s.charH <= s.canvas.Height()) {
            s.atlas.Draw(s.canvas, cx, y, c - ' ', rgb);
        }
    }
}

void StartPhase(RubikState& s, Phase p) {
    s.phase = p;
    s.step = 0;
    s.progress = 0.0f;
    switch (p) {
    case Phase::Solved: s.phaseLeft = 1.5f; break;
    case Phase::Scrambling:
        s.scramble = rubik::RandomScramble(s.rng, std::clamp(g_RubikScramble, 10, 40));
        s.queue.clear();
        for (int m : s.scramble) s.queue.push_back({ m, STAGE_SCRAMBLE });
        break;
    case Phase::Thinking: s.phaseLeft = 1.2f; break;
    case Phase::Solving: s.queue = rubik::Solve(s.colors, s.scramble); break;
    case Phase::Done: s.phaseLeft = 3.0f; break;
    }
}

void Advance(RubikState& s, float dt) {
    if (s.phase == Phase::Solved || s.phase == Phase::Thinking || s.phase == Phase::Done) {
        s.phaseLeft -= dt;
        if (s.phaseLeft > 0) return;
        StartPhase(s, s.phase == Phase::Thinking ? Phase::Solving : Phase::Scrambling);
        return;
    }
    const float speed = std::clamp(g_RubikSpeed, 0.5f, 10.0f) * (s.phase == Phase::Scrambling ? 3.0f : 1.0f);
    float left = dt;
    while (left > 0 && s.step < s.queue.size()) {
        const float duration = (rubik::MoveTurns(s.queue[s.step].move) == 2 ? 1.5f : 1.0f) / speed;
        const float need = (1.0f - s.progress) * duration;
        if (left < need) {
            s.progress += left / duration;
            break;
        }
        left -= need;
        rubik::ApplyMove(s.colors, s.queue[s.step].move);
        ++s.step;
        s.progress = 0.0f;
    }
    if (s.step >= s.queue.size()) StartPhase(s, s.phase == Phase::Scrambling ? Phase::Thinking : Phase::Done);
}

std::string StatusLine(const RubikState& s) {
    switch (s.phase) {
    case Phase::Solved: return "Solved";
    case Phase::Scrambling: return "Scrambling  " + std::to_string(s.step) + " / " + std::to_string(s.queue.size());
    case Phase::Thinking: return "Scrambled - finding a solution";
    case Phase::Done: return "Solved in " + std::to_string(s.queue.size()) + " moves";
    case Phase::Solving: {
        if (s.queue.empty()) return "Solved";
        const int stage = s.step < s.queue.size() ? s.queue[s.step].stage : s.queue.back().stage;
        return std::string(rubik::StageName(stage)) + "  -  move " + std::to_string(s.step + 1) + " / " + std::to_string(s.queue.size());
    }
    }
    return {};
}

}  // namespace

void RenderRubik(HDC memDC, ScreenData* data, int width, int height, const RECT& rect) {
    if (width <= 0 || height <= 0) return;
    auto& s = data->GetCustomState<RubikState>(RUBIK_ID);

    const ULONGLONG now = NowMs();
    const float dt = s.lastTick ? (std::min)(0.2f, (now - s.lastTick) / 1000.0f) : 0.0f;
    s.lastTick = now;
    s.clock += dt;
    Advance(s, dt);
    if (g_RubikSpin) s.yaw += dt * 0.25f;

    const int fontPx = data->isPreview ? 9 : (std::max)(12, height / 40);
    if (fontPx != s.fontPx) {
        HFONT font = CreateFontA(fontPx, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas");
        HGDIOBJ old = SelectObject(memDC, font);
        TEXTMETRICA tm = {};
        GetTextMetricsA(memDC, &tm);
        SelectObject(memDC, old);
        s.charW = (std::max)(4, static_cast<int>(tm.tmAveCharWidth));
        s.charH = (std::max)(8, static_cast<int>(tm.tmHeight));
        s.atlas.Build(memDC, font, L' ', 95);
        DeleteObject(font);
        s.fontPx = fontPx;
    }

    s.canvas.Begin(memDC, rect.left, rect.top, width, height);
    const bool full = data->fullRedraw || !s.canvas.IsDirect();

    const float shortSide = static_cast<float>((std::min)(width, height));
    Camera cam;
    cam.yaw = s.yaw;
    cam.pitch = 0.5f + 0.08f * std::sin(s.clock * 0.3f);
    cam.cx = width * 0.5f;
    cam.cy = height * (g_RubikShowMoves ? 0.45f : 0.5f);
    cam.focal = std::clamp(g_RubikSize, 30, 90) / 100.0f * shortSide * 0.5f / 2.6f * (CAMERA_DIST - 2.0f);

    // Clear what the previous frame drew (the cube can shrink or move) plus the text rows.
    const int textTop = static_cast<int>(height * 0.86f);
    const RECT screen = { 0, 0, width, height };
    const RECT textRows = { 0, textTop, width, (std::min)(height, textTop + s.charH * 3) };
    RECT clear = s.lastBox;
    if (g_RubikShowMoves) UnionRect(&clear, &clear, &textRows);
    if (full) s.canvas.Clear(0x000000);
    else if (!IsRectEmpty(&clear)) {
        RECT c;
        IntersectRect(&c, &clear, &screen);
        s.canvas.FillRect(c.left, c.top, c.right - c.left, c.bottom - c.top, 0x000000);
    }

    int animFace = -1;
    float animAngle = 0.0f;
    if ((s.phase == Phase::Scrambling || s.phase == Phase::Solving) && s.step < s.queue.size()) {
        const int m = s.queue[s.step].move;
        const float t = s.progress * s.progress * (3 - 2 * s.progress);
        const int turns = rubik::MoveTurns(m);
        animFace = rubik::MoveFace(m);
        animAngle = (turns == 3 ? HALF_PI : -HALF_PI * turns) * t;
    }
    RECT box = { width, height, 0, 0 };
    DrawCube(s, cam, animFace, animAngle, box);

    if (g_RubikShowMoves && !data->isPreview) {
        const std::string status = StatusLine(s);
        DrawString(s, (width - static_cast<int>(status.size()) * s.charW) / 2, textTop, status, 0xC8C8D2);
        if (s.phase == Phase::Scrambling || s.phase == Phase::Solving) {
            const int cols = width / s.charW - 4;
            const int slot = 4;  // "R2  "
            const int count = (std::max)(1, cols / slot);
            const int first = (std::max)(0, static_cast<int>(s.step) - count / 2);
            const int x0 = (width - count * slot * s.charW) / 2;
            for (int i = 0; i < count && first + i < static_cast<int>(s.queue.size()); ++i) {
                const int k = first + i;
                const uint32_t rgb = k == static_cast<int>(s.step) ? 0xFFD500 : (k < static_cast<int>(s.step) ? 0x50505A : 0x9696A0);
                DrawString(s, x0 + i * slot * s.charW, textTop + s.charH * 2, rubik::MoveName(s.queue[k].move), rgb);
            }
        }
    }

    s.canvas.End(memDC);

    RECT dirty;
    UnionRect(&dirty, &clear, &box);
    s.lastBox = box;
    if (!full) {
        IntersectRect(&dirty, &dirty, &screen);
        OffsetRect(&dirty, rect.left, rect.top);
        data->MarkClean();
        if (!IsRectEmpty(&dirty)) data->MarkDirty(dirty);
    }
}

REGISTER_SCREENSAVER(
    RUBIK_ID,
    L"Rubik's Cube Solver",
    "rubik",
    { "rubik", "cube" },
    WRAP_LEGACY(RenderRubik),
    GetRubikSettings(),
    true
);
