// Settings window of the SDL app, with the layout and behavior of the Win32 one in config/:
// the saver list with random pool checkboxes on the left; the selected saver's live preview,
// pool switch, display assignment and settings on the right; Randomize, Cancel and Save below.
// It is painted in software with UiDraw, so it needs nothing beyond SDL.
#include "ConfigScreen.h"
#include "UiDraw.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "Settings.h"
#include "settings/SettingsModel.h"
#include "Clock.h"
#include "PixelCanvas.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>
#include <vector>

namespace {

using namespace config;
using ui::Rect;

constexpr int kClientW = 1020;
constexpr int kClientH = 700;
constexpr int kMinW = 760;
constexpr int kMinH = 540;
constexpr int kSidebarW = 300;
constexpr int kFooterH = 68;
constexpr int kListTop = 76;
constexpr int kRowH = 36;
constexpr int kCategoryH = 34;
constexpr int kPad = 32;
constexpr uint64_t kPreviewFrameNs = 33'000'000;

constexpr uint32_t Rgb(int r, int g, int b) {
    return (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
}

uint32_t Mix(uint32_t a, uint32_t b, float t) {
    const auto channel = [&](int shift) {
        const float x = static_cast<float>((a >> shift) & 0xFF);
        const float y = static_cast<float>((b >> shift) & 0xFF);
        return static_cast<uint32_t>(std::lround(x + (y - x) * t)) << shift;
    };
    return channel(16) | channel(8) | channel(0);
}

// Follows the system light/dark setting; the accent is the Windows default blue.
struct Theme {
    bool dark = false;
    uint32_t bg, sidebar, card, hover, selected, border, text, muted, subtle, rail, accent, accentHover, onAccent;
};

Theme LoadTheme() {
    Theme t;
    t.dark = SDL_GetSystemTheme() == SDL_SYSTEM_THEME_DARK;
    t.accent = t.dark ? Rgb(96, 205, 255) : Rgb(0, 95, 184);
    if (t.dark) {
        t.bg = Rgb(32, 32, 32);
        t.sidebar = Rgb(26, 26, 26);
        t.card = Rgb(43, 43, 43);
        t.hover = Rgb(50, 50, 50);
        t.selected = Rgb(45, 45, 45);
        t.border = Rgb(56, 56, 56);
        t.text = Rgb(255, 255, 255);
        t.muted = Rgb(200, 200, 200);
        t.subtle = Rgb(150, 150, 150);
        t.rail = Rgb(110, 110, 110);
        t.accentHover = Mix(t.accent, 0, 0.1f);
    } else {
        t.bg = Rgb(249, 249, 249);
        t.sidebar = Rgb(240, 240, 240);
        t.card = Rgb(255, 255, 255);
        t.hover = Rgb(234, 234, 234);
        t.selected = Rgb(230, 230, 230);
        t.border = Rgb(224, 224, 224);
        t.text = Rgb(26, 26, 26);
        t.muted = Rgb(90, 90, 90);
        t.subtle = Rgb(135, 135, 135);
        t.rail = Rgb(160, 160, 160);
        t.accentHover = Mix(t.accent, Rgb(255, 255, 255), 0.1f);
    }
    const float lum = (0.299f * ((t.accent >> 16) & 0xFF) + 0.587f * ((t.accent >> 8) & 0xFF) +
                       0.114f * (t.accent & 0xFF)) / 255.0f;
    t.onAccent = lum > 0.55f ? Rgb(0, 0, 0) : Rgb(255, 255, 255);
    return t;
}

enum class HitKind {
    None, ListRow, ListCheck, PoolAll, PoolNone, PoolSwitch, AssignPrimary, AssignSecondary,
    ResetDefaults, Slider, ValueBox, BoolSwitch, Randomize, Cancel, Save
};

struct Hit {
    Rect rc;
    HitKind kind = HitKind::None;
    int index = -1;
    bool operator==(const Hit& o) const { return kind == o.kind && index == o.index; }
};

struct ListRow {
    bool isHeader = false;
    int category = 0;
    int id = -1;
    int y = 0;
    int h = 0;
};

struct Fonts {
    ui::TextFont title, section, body, bodySemi, note, caps;
};

// Live preview of the selected saver, rendered into its own buffer.
struct Preview {
    ScreenData data;
    int mode = -1;
    std::vector<uint32_t> pixels;
    int w = 0, h = 0;
    uint64_t lastNs = 0;
};

// The value box being typed into; `selectAll` until the first edit, as the Win32 edit control starts.
struct ValueEdit {
    int item = -1;
    std::string text;
    bool selectAll = false;
};

struct State {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    std::vector<uint32_t> pixels;
    int width = 0, height = 0;  // in pixels
    float scale = 1.0f;         // layout pixels per 96-dpi unit
    float density = 1.0f;       // pixels per window coordinate (mouse events)
    bool running = true;
    bool dirty = true;

    Theme theme;
    Fonts fonts;
    ui::Painter painter;

    std::vector<ListRow> rows;
    int listContentH = 0;
    int listScroll = 0;
    int selected = 0;
    int detailScroll = 0;
    int detailContentH = 0;

    std::vector<Hit> hits;
    Hit hover;
    Hit pressed;
    int dragItem = -1;
    int activeSlider = -1;
    ValueEdit edit;

    Snapshot saved;
    Preview pv;
    Rect pvRect;

    int S(float v) const { return static_cast<int>(std::lround(v * scale)); }
};

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

void CreateFonts(State& st) {
    st.fonts.title.Build(UiFont(st.S(28), 600));
    st.fonts.section.Build(UiFont(st.S(18), 600));
    st.fonts.body.Build(UiFont(st.S(14)));
    st.fonts.bodySemi.Build(UiFont(st.S(14), 600));
    st.fonts.note.Build(UiFont(st.S(12)));
    st.fonts.caps.Build(UiFont(st.S(11), 600));
}

void BuildRows(State& st) {
    st.rows.clear();
    int y = 0;
    const int count = ScreensaverRegistry::GetCount();
    for (int cat = 0; cat < CatCount; ++cat) {
        bool headerAdded = false;
        for (int id = 0; id < count; ++id) {
            const ScreensaverDef* def = ScreensaverRegistry::GetById(id);
            if (!def || CategoryOf(*def) != cat) continue;
            if (!headerAdded) {
                st.rows.push_back({ true, cat, -1, y, st.S(kCategoryH) });
                y += st.S(kCategoryH);
                headerAdded = true;
            }
            st.rows.push_back({ false, cat, id, y, st.S(kRowH) });
            y += st.S(kRowH);
        }
    }
    st.listContentH = y + st.S(12);
}

int ListViewportH(const State& st) {
    return st.height - st.S(kFooterH) - st.S(kListTop);
}

int DetailViewportH(const State& st) {
    return st.height - st.S(kFooterH);
}

void ClampScroll(State& st) {
    st.listScroll = std::max(0, std::min(st.listScroll, st.listContentH - ListViewportH(st)));
    st.detailScroll = std::max(0, std::min(st.detailScroll, st.detailContentH - DetailViewportH(st)));
}

const SettingItem* SelectedItem(const State& st, int index) {
    const ScreensaverDef* def = ScreensaverRegistry::GetById(st.selected);
    if (!def || index < 0 || index >= static_cast<int>(def->settings.size())) return nullptr;
    return &def->settings[static_cast<size_t>(index)];
}

// ---------------------------------------------------------------------------
// Preview
// ---------------------------------------------------------------------------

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

// ---------------------------------------------------------------------------
// Controls
// ---------------------------------------------------------------------------

void AddHit(State& st, const Rect& rc, HitKind kind, int index, const Rect& clip) {
    const Rect visible = ui::Intersect(rc, clip);
    if (!visible.Empty()) st.hits.push_back({ visible, kind, index });
}

bool IsHover(const State& st, HitKind kind, int index = -1) {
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

void DrawCheck(State& st, float x, float y, float size, uint32_t color) {
    const float pts[6] = {
        x + size * 0.26f, y + size * 0.52f,
        x + size * 0.43f, y + size * 0.68f,
        x + size * 0.75f, y + size * 0.34f,
    };
    st.painter.Polyline(pts, 3, 1.8f * st.scale, color);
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

// A button; `checked` puts a check mark before the label, as the Win32 window's "✓  " prefix.
void DrawButton(State& st, const Rect& rc, const std::wstring& label, bool accent, bool hover, bool enabled,
                bool checked = false) {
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

// ---------------------------------------------------------------------------
// Painting
// ---------------------------------------------------------------------------

void PaintSidebar(State& st) {
    const Theme& t = st.theme;
    ui::Painter& p = st.painter;
    const Fonts& f = st.fonts;
    const int sw = st.S(kSidebarW);
    const int footerTop = st.height - st.S(kFooterH);
    p.FillRect({ 0, 0, sw, footerTop }, t.sidebar);

    const int count = ScreensaverRegistry::GetCount();
    int inPool = 0;
    for (int i = 0; i < count; ++i) {
        if (InRandomPool(i)) inPool++;
    }

    f.section.Draw(p, L"Screensavers", { st.S(20), st.S(18), sw - st.S(110), st.S(40) }, t.text, ui::kVCenter);
    wchar_t sub[96];
    if ((g_RandomPool & AllSaversMask()) == 0) std::swprintf(sub, 96, L"Random pool empty: all %d are used", count);
    else std::swprintf(sub, 96, L"%d of %d in the random pool", inPool, count);
    f.note.Draw(p, sub, { st.S(20), st.S(42), sw - st.S(16), st.S(60) }, t.muted, ui::kVCenter | ui::kEllipsis);

    const Rect full = { 0, 0, sw, footerTop };
    const int noneW = f.bodySemi.Width(L"None") + st.S(16);
    const int allW = f.bodySemi.Width(L"All") + st.S(16);
    const Rect none = { sw - st.S(12) - noneW, st.S(16), sw - st.S(12), st.S(42) };
    const Rect all = { none.x0 - allW, none.y0, none.x0, none.y1 };
    if (IsHover(st, HitKind::PoolAll)) p.FillRound(all, 4.0f * st.scale, t.hover);
    if (IsHover(st, HitKind::PoolNone)) p.FillRound(none, 4.0f * st.scale, t.hover);
    f.bodySemi.Draw(p, L"All", all, t.accent, ui::kCenter | ui::kVCenter);
    f.bodySemi.Draw(p, L"None", none, t.accent, ui::kCenter | ui::kVCenter);
    AddHit(st, all, HitKind::PoolAll, -1, full);
    AddHit(st, none, HitKind::PoolNone, -1, full);

    // Scrollable list
    const Rect viewport = { 0, st.S(kListTop), sw, footerTop };
    p.PushClip(viewport);
    for (const ListRow& row : st.rows) {
        const int y = viewport.y0 + row.y - st.listScroll;
        if (y + row.h < viewport.y0 || y > viewport.y1) continue;
        if (row.isHeader) {
            f.caps.Draw(p, kCategoryNames[row.category], { st.S(20), y + st.S(10), sw - st.S(16), y + row.h },
                        t.subtle, ui::kVCenter);
            continue;
        }
        const ScreensaverDef* def = ScreensaverRegistry::GetById(row.id);
        const bool isSelected = row.id == st.selected;
        const Rect item = { st.S(8), y + st.S(2), sw - st.S(10), y + row.h - st.S(2) };
        if (isSelected) {
            p.FillRound(item, 5.0f * st.scale, t.selected);
            const int barH = st.S(16);
            const int barTop = (item.y0 + item.y1 - barH) / 2;
            p.FillRound({ item.x0, barTop, item.x0 + st.S(3), barTop + barH }, 1.5f * st.scale, t.accent);
        } else if (IsHover(st, HitKind::ListRow, row.id) || IsHover(st, HitKind::ListCheck, row.id)) {
            p.FillRound(item, 5.0f * st.scale, t.hover);
        }

        const int box = st.S(18);
        const int boxTop = (item.y0 + item.y1 - box) / 2;
        const Rect check = { st.S(20), boxTop, st.S(20) + box, boxTop + box };
        DrawCheckbox(st, check, InRandomPool(row.id), IsHover(st, HitKind::ListCheck, row.id));

        int right = item.x1 - st.S(8);
        if (!g_RandomMode) {
            const auto badge = [&](const wchar_t* text) {
                const int mid = (item.y0 + item.y1) / 2;
                const Rect b = { right - st.S(20), mid - st.S(10), right, mid + st.S(10) };
                p.FillRound(b, 4.0f * st.scale, t.accent);
                f.caps.Draw(p, text, b, t.onAccent, ui::kCenter | ui::kVCenter);
                right = b.x0 - st.S(4);
            };
            if (g_ModeSecondary == row.id) badge(L"2");
            if (g_ModePrimary == row.id) badge(L"1");
        }

        const Rect name = { check.x1 + st.S(12), item.y0, right - st.S(4), item.y1 };
        (isSelected ? f.bodySemi : f.body).Draw(p, def ? def->name : L"", name, t.text, ui::kVCenter | ui::kEllipsis);

        AddHit(st, { st.S(12), item.y0, check.x1 + st.S(6), item.y1 }, HitKind::ListCheck, row.id, viewport);
        AddHit(st, item, HitKind::ListRow, row.id, viewport);
    }

    const int viewH = viewport.H();
    if (st.listContentH > viewH) {
        const int thumbH = std::max(st.S(32), viewH * viewH / st.listContentH);
        const int thumbY = viewport.y0 + (viewH - thumbH) * st.listScroll / (st.listContentH - viewH);
        p.FillRound({ sw - st.S(6), thumbY + st.S(2), sw - st.S(3), thumbY + thumbH - st.S(2) }, 1.5f * st.scale, t.subtle, 160);
    }
    p.PopClip();

    p.FillRect({ sw - 1, 0, sw, footerTop }, t.border);
}

void PaintValueEdit(State& st, const Rect& box) {
    const Theme& t = st.theme;
    const ui::TextFont& font = st.fonts.body;
    const std::wstring text(st.edit.text.begin(), st.edit.text.end());
    const int w = font.Width(text);
    const int x = box.x0 + (box.W() - w) / 2;
    const int y = (box.y0 + box.y1 - font.Height()) / 2;
    st.painter.PushClip({ box.x0 + st.S(4), box.y0, box.x1 - st.S(4), box.y1 });
    if (st.edit.selectAll && w > 0) {
        st.painter.FillRect({ x, y, x + w, y + font.Height() }, t.accent);
        font.Draw(st.painter, text, { x, y, x + w, y + font.Height() }, t.onAccent, ui::kLeft);
    } else {
        font.Draw(st.painter, text, { x, y, x + w, y + font.Height() }, t.text, ui::kLeft);
        st.painter.FillRect({ x + w, y, x + w + std::max(1, st.S(1)), y + font.Height() }, t.text);
    }
    st.painter.PopClip();
}

void PaintDetail(State& st) {
    const Theme& t = st.theme;
    ui::Painter& p = st.painter;
    const Fonts& f = st.fonts;
    const int sw = st.S(kSidebarW);
    const int cw = st.width;
    const int footerTop = DetailViewportH(st);
    const Rect viewport = { sw, 0, cw, footerTop };
    p.FillRect(viewport, t.bg);

    const ScreensaverDef* def = ScreensaverRegistry::GetById(st.selected);
    if (!def) return;
    const SaverInfo* info = FindSaverInfo(*def);

    p.PushClip(viewport);
    const int x0 = sw + st.S(kPad);
    const int contentW = cw - x0 - st.S(kPad);
    int y = st.S(28) - st.detailScroll;

    // Header
    f.caps.Draw(p, kCategoryNames[CategoryOf(*def)], { x0, y, x0 + contentW, y + st.S(16) }, t.accent, ui::kVCenter);
    y += st.S(20);
    f.title.Draw(p, def->name, { x0, y, x0 + contentW, y + st.S(38) }, t.text, ui::kVCenter | ui::kEllipsis);
    y += st.S(42);
    if (info) {
        const int h = f.body.WrappedHeight(info->description, contentW);
        f.body.Draw(p, info->description, { x0, y, x0 + contentW, y + h }, t.muted, ui::kWrap);
        y += h;
    }
    y += st.S(22);

    // Preview and the options column beside it (stacked when the window is narrow)
    int pvW = std::min(st.S(400), contentW * 62 / 100);
    int colW = contentW - pvW - st.S(24);
    const bool stacked = colW < st.S(200);
    if (stacked) {
        pvW = std::min(contentW, st.S(400));
        colW = contentW;
    }
    const int pvH = pvW * 9 / 16;
    const Rect frame = { x0, y, x0 + pvW, y + pvH };
    p.FillRound(frame, 8.0f * st.scale, 0);
    p.StrokeRound(frame, 8.0f * st.scale, t.border);
    const int inset = st.S(6);
    st.pvRect = { frame.x0 + inset, frame.y0 + inset, frame.x1 - inset, frame.y1 - inset };

    const int cx = stacked ? x0 : frame.x1 + st.S(24);
    int cy = stacked ? frame.y1 + st.S(20) : frame.y0;

    // Random pool card
    const bool inPool = InRandomPool(st.selected);
    const Rect poolCard = { cx, cy, cx + colW, cy + st.S(64) };
    p.FillRound(poolCard, 8.0f * st.scale, t.card);
    p.StrokeRound(poolCard, 8.0f * st.scale, t.border);
    f.bodySemi.Draw(p, L"Random pool", { cx + st.S(16), cy + st.S(12), poolCard.x1 - st.S(64), cy + st.S(32) }, t.text, ui::kVCenter);
    f.note.Draw(p, inPool ? L"Can be picked at random" : L"Never picked at random",
                { cx + st.S(16), cy + st.S(32), poolCard.x1 - st.S(64), cy + st.S(52) }, t.muted, ui::kVCenter | ui::kEllipsis);
    DrawSwitch(st, { poolCard.x1 - st.S(56), cy + st.S(22), poolCard.x1 - st.S(16), cy + st.S(42) }, inPool,
               IsHover(st, HitKind::PoolSwitch));
    AddHit(st, poolCard, HitKind::PoolSwitch, -1, viewport);
    cy = poolCard.y1 + st.S(20);

    // Display assignment
    f.caps.Draw(p, L"SHOW ON", { cx, cy, cx + colW, cy + st.S(16) }, t.subtle, ui::kVCenter);
    cy += st.S(22);
    const bool assignEnabled = !g_RandomMode;
    const auto assignButton = [&](HitKind kind, const wchar_t* label, bool assigned) {
        const Rect b = { cx, cy, cx + colW, cy + st.S(36) };
        DrawButton(st, b, label, assigned && assignEnabled, IsHover(st, kind), assignEnabled, assigned);
        if (assignEnabled) AddHit(st, b, kind, -1, viewport);
        cy = b.y1 + st.S(8);
    };
    assignButton(HitKind::AssignPrimary, L"Primary display", g_ModePrimary == st.selected);
    assignButton(HitKind::AssignSecondary, L"Secondary display", g_ModeSecondary == st.selected);
    if (!assignEnabled) {
        const wchar_t* note = L"Randomize is on, so each display picks from the random pool.";
        const int h = f.note.WrappedHeight(note, colW);
        f.note.Draw(p, note, { cx, cy, cx + colW, cy + h }, t.muted, ui::kWrap);
        cy += h;
    }

    y = std::max(frame.y1, cy) + st.S(32);

    // Settings
    f.section.Draw(p, L"Settings", { x0, y, x0 + contentW, y + st.S(28) }, t.text, ui::kVCenter);
    if (!def->settings.empty()) {
        const int resetW = f.bodySemi.Width(L"Reset to defaults") + st.S(16);
        const Rect reset = { x0 + contentW - resetW, y, x0 + contentW, y + st.S(28) };
        if (IsHover(st, HitKind::ResetDefaults)) p.FillRound(reset, 4.0f * st.scale, t.hover);
        f.bodySemi.Draw(p, L"Reset to defaults", reset, t.accent, ui::kCenter | ui::kVCenter);
        AddHit(st, reset, HitKind::ResetDefaults, -1, viewport);
    }
    y += st.S(40);

    const int rowPadX = st.S(18);
    const int innerW = contentW - rowPadX * 2;
    std::vector<int> rowHeights;
    int cardH = 0;
    for (const SettingItem& item : def->settings) {
        int h = st.S(44);
        if (item.description && item.description[0]) h += f.note.WrappedHeight(item.description, innerW) + st.S(2);
        rowHeights.push_back(h);
        cardH += h;
    }
    if (def->settings.empty()) cardH = st.S(56);

    const Rect card = { x0, y, x0 + contentW, y + cardH + st.S(8) };
    p.FillRound(card, 8.0f * st.scale, t.card);
    p.StrokeRound(card, 8.0f * st.scale, t.border);
    if (def->settings.empty()) {
        f.body.Draw(p, L"This screensaver has no adjustable settings.", { x0 + rowPadX, y, card.x1 - rowPadX, card.y1 },
                    t.muted, ui::kVCenter);
    }

    int ry = y + st.S(4);
    for (size_t i = 0; i < def->settings.size(); ++i) {
        const SettingItem& item = def->settings[i];
        const int idx = static_cast<int>(i);
        const int rowTop = ry;
        if (i > 0) p.FillRect({ x0 + rowPadX, rowTop, card.x1 - rowPadX, rowTop + 1 }, t.border);
        const int lineMid = rowTop + st.S(22);
        const int labelW = std::min(st.S(220), innerW * 38 / 100);
        const Rect label = { x0 + rowPadX, rowTop, x0 + rowPadX + labelW, rowTop + st.S(44) };
        f.body.Draw(p, DisplayLabel(item), label, t.text, ui::kVCenter | ui::kEllipsis);

        if (item.type == SettingType::Bool) {
            const bool on = *static_cast<bool*>(item.valPtr);
            const Rect sw2 = { card.x1 - rowPadX - st.S(40), lineMid - st.S(10), card.x1 - rowPadX, lineMid + st.S(10) };
            f.body.Draw(p, on ? L"On" : L"Off", { sw2.x0 - st.S(60), rowTop, sw2.x0 - st.S(12), rowTop + st.S(44) }, t.muted,
                        ui::kVCenter | ui::kRight);
            DrawSwitch(st, sw2, on, IsHover(st, HitKind::BoolSwitch, idx));
            AddHit(st, { label.x0, rowTop, card.x1 - rowPadX, rowTop + st.S(44) }, HitKind::BoolSwitch, idx, viewport);
        } else {
            const Rect box = { card.x1 - rowPadX - st.S(76), lineMid - st.S(15), card.x1 - rowPadX, lineMid + st.S(15) };
            const bool editing = st.edit.item == idx;
            const bool boxHover = IsHover(st, HitKind::ValueBox, idx);
            p.FillRound(box, 4.0f * st.scale, boxHover && !editing ? t.hover : t.bg);
            p.StrokeRound(box, 4.0f * st.scale, editing ? t.accent : (boxHover ? t.subtle : t.border));
            if (editing) PaintValueEdit(st, box);
            else f.body.Draw(p, FormatDisplayValue(item), box, t.text, ui::kCenter | ui::kVCenter);
            AddHit(st, box, HitKind::ValueBox, idx, viewport);

            const Rect track = { label.x1 + st.S(16), lineMid - st.S(12), box.x0 - st.S(22), lineMid + st.S(12) };
            if (track.W() > st.S(40)) {
                const double range = item.maxVal - item.minVal;
                const double fraction = range > 0 ? (GetValue(item) - item.minVal) / range : 0.0;
                const bool sliderHover = IsHover(st, HitKind::Slider, idx) || st.activeSlider == idx;
                DrawSlider(st, track, fraction, sliderHover, st.dragItem == idx);
                AddHit(st, { track.x0 - st.S(10), track.y0, track.x1 + st.S(10), track.y1 }, HitKind::Slider, idx, viewport);
            }
        }

        if (item.description && item.description[0]) {
            const int h = rowHeights[i] - st.S(44) - st.S(2);
            f.note.Draw(p, item.description, { x0 + rowPadX, rowTop + st.S(40), card.x1 - rowPadX, rowTop + st.S(40) + h },
                        t.subtle, ui::kWrap);
        }
        ry += rowHeights[i];
    }

    y = card.y1 + st.S(kPad);
    st.detailContentH = y + st.detailScroll;

    const int viewH = footerTop;
    if (st.detailContentH > viewH) {
        const int thumbH = std::max(st.S(32), viewH * viewH / st.detailContentH);
        const int thumbY = (viewH - thumbH) * st.detailScroll / (st.detailContentH - viewH);
        p.FillRound({ cw - st.S(6), thumbY + st.S(2), cw - st.S(3), thumbY + thumbH - st.S(2) }, 1.5f * st.scale, t.subtle, 160);
    }
    p.PopClip();
}

void PaintFooter(State& st) {
    const Theme& t = st.theme;
    ui::Painter& p = st.painter;
    const int cw = st.width;
    const Rect footer = { 0, st.height - st.S(kFooterH), cw, st.height };
    p.FillRect(footer, t.sidebar);
    p.FillRect({ 0, footer.y0, cw, footer.y0 + 1 }, t.border);

    const int mid = (footer.y0 + footer.y1) / 2;
    const Rect sw = { st.S(20), mid - st.S(10), st.S(60), mid + st.S(10) };
    DrawSwitch(st, sw, g_RandomMode != 0, IsHover(st, HitKind::Randomize));
    const wchar_t* label = L"Randomize on every launch";
    const Rect labelRc = { sw.x1 + st.S(12), footer.y0, sw.x1 + st.S(12) + st.fonts.body.Width(label), footer.y1 };
    st.fonts.body.Draw(p, label, labelRc, t.text, ui::kVCenter);
    AddHit(st, { sw.x0 - st.S(6), mid - st.S(16), labelRc.x1 + st.S(6), mid + st.S(16) }, HitKind::Randomize, -1, footer);

    const int bw = st.S(104), bh = st.S(34);
    const Rect save = { cw - st.S(20) - bw, mid - bh / 2, cw - st.S(20), mid + bh / 2 };
    const Rect cancel = { save.x0 - st.S(8) - bw, save.y0, save.x0 - st.S(8), save.y1 };
    DrawButton(st, cancel, L"Cancel", false, IsHover(st, HitKind::Cancel), true);
    DrawButton(st, save, L"Save", true, IsHover(st, HitKind::Save), true);
    AddHit(st, cancel, HitKind::Cancel, -1, footer);
    AddHit(st, save, HitKind::Save, -1, footer);

    if (!Snapshot::Capture().Matches(st.saved)) {
        st.fonts.note.Draw(p, L"Unsaved changes", { labelRc.x1 + st.S(16), footer.y0, cancel.x0 - st.S(16), footer.y1 },
                           t.muted, ui::kVCenter | ui::kRight | ui::kEllipsis);
    }
}

void Paint(State& st) {
    st.painter.Begin({ st.pixels.data(), st.width, st.height, st.width });
    ClampScroll(st);
    st.hits.clear();
    PaintSidebar(st);
    PaintDetail(st);
    PaintFooter(st);
}

// ---------------------------------------------------------------------------
// Interaction
// ---------------------------------------------------------------------------

Hit HitTest(const State& st, int x, int y) {
    for (const Hit& h : st.hits) {
        if (h.rc.Contains(x, y)) return h;
    }
    return {};
}

void Redraw(State& st) {
    st.dirty = true;
}

void EndEdit(State& st, bool commit) {
    if (st.edit.item < 0) return;
    if (commit) {
        if (const SettingItem* item = SelectedItem(st, st.edit.item)) {
            const char* begin = st.edit.text.c_str();
            char* end = nullptr;
            const double v = std::strtod(begin, &end);
            if (end != begin) {
                SetValue(*item, v);
                RestartPreview(st);
            }
        }
    }
    st.edit = {};
    SDL_StopTextInput(st.window);
    Redraw(st);
}

void BeginEdit(State& st, const Hit& hit) {
    const SettingItem* item = SelectedItem(st, hit.index);
    if (!item) return;
    EndEdit(st, true);
    st.edit.item = hit.index;
    st.edit.text.clear();
    for (const wchar_t c : FormatValue(*item)) st.edit.text += static_cast<char>(c);  // digits, '.', '-'
    st.edit.selectAll = true;
    const SDL_Rect area = {
        static_cast<int>(hit.rc.x0 / st.density), static_cast<int>(hit.rc.y0 / st.density),
        static_cast<int>(hit.rc.W() / st.density), static_cast<int>(hit.rc.H() / st.density),
    };
    SDL_SetTextInputArea(st.window, &area, 0);
    SDL_StartTextInput(st.window);
    Redraw(st);
}

void TypeIntoEdit(State& st, const char* text) {
    for (; *text; ++text) {
        const char c = *text;
        if (!((c >= '0' && c <= '9') || c == '.' || c == '-')) continue;
        if (st.edit.selectAll) st.edit.text.clear();
        st.edit.selectAll = false;
        if (st.edit.text.size() < 24) st.edit.text += c;
    }
    Redraw(st);
}

void SetSliderFromX(State& st, int index, int x) {
    const SettingItem* item = SelectedItem(st, index);
    if (!item) return;
    for (const Hit& h : st.hits) {
        if (h.kind != HitKind::Slider || h.index != index) continue;
        const int left = h.rc.x0 + st.S(10);
        const int right = h.rc.x1 - st.S(10);
        if (right <= left) return;
        const double fraction = std::clamp(static_cast<double>(x - left) / (right - left), 0.0, 1.0);
        SetValue(*item, item->minVal + fraction * (item->maxVal - item->minVal));
        Redraw(st);
        return;
    }
}

void Select(State& st, int id) {
    if (id == st.selected || id < 0) return;
    EndEdit(st, true);
    st.selected = id;
    st.detailScroll = 0;
    st.activeSlider = -1;
    RestartPreview(st);
    Redraw(st);
}

void EnsureSelectedVisible(State& st) {
    for (const ListRow& row : st.rows) {
        if (row.isHeader || row.id != st.selected) continue;
        const int view = ListViewportH(st);
        if (row.y < st.listScroll || row.y + row.h > st.listScroll + view) st.listScroll = row.y - (view - row.h) / 2;
        ClampScroll(st);
        return;
    }
}

void MoveSelection(State& st, int direction) {
    int current = -1;
    for (int i = 0; i < static_cast<int>(st.rows.size()); ++i) {
        if (!st.rows[static_cast<size_t>(i)].isHeader && st.rows[static_cast<size_t>(i)].id == st.selected) current = i;
    }
    for (int i = current + direction; i >= 0 && i < static_cast<int>(st.rows.size()); i += direction) {
        if (!st.rows[static_cast<size_t>(i)].isHeader) {
            Select(st, st.rows[static_cast<size_t>(i)].id);
            EnsureSelectedVisible(st);
            return;
        }
    }
}

void ResetSelectedToDefaults(State& st) {
    const ScreensaverDef* def = ScreensaverRegistry::GetById(st.selected);
    if (!def) return;
    for (const SettingItem& item : def->settings) SetValue(item, item.defVal);
    RestartPreview(st);
}

void FinishAndClose(State& st, bool save) {
    EndEdit(st, true);
    if (save) SaveSettings();
    else st.saved.Restore();
    st.running = false;
}

// Asks whether to save before closing: 1 yes, 0 no, 2 cancel. Saves when no dialog can be
// shown, so closing never loses changes silently.
int AskSaveChanges(SDL_Window* window) {
    const SDL_MessageBoxButtonData buttons[] = {
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Yes" },
        { 0, 0, "No" },
        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 2, "Cancel" },
    };
    const SDL_MessageBoxData data = {
        SDL_MESSAGEBOX_INFORMATION, window, "DualSaver", "Save your changes before closing?",
        static_cast<int>(SDL_arraysize(buttons)), buttons, nullptr,
    };
    int answer = -1;
    if (!SDL_ShowMessageBox(&data, &answer)) return 1;
    return answer < 0 ? 2 : answer;  // closing the dialog cancels
}

void RequestClose(State& st) {
    EndEdit(st, true);
    if (Snapshot::Capture().Matches(st.saved)) {
        st.running = false;
        return;
    }
    const int answer = AskSaveChanges(st.window);
    if (answer != 2) FinishAndClose(st, answer == 1);
}

void Activate(State& st, const Hit& hit) {
    switch (hit.kind) {
    case HitKind::PoolAll: g_RandomPool = AllSaversMask(); break;
    case HitKind::PoolNone: g_RandomPool = 0; break;
    case HitKind::AssignPrimary: g_ModePrimary = st.selected; break;
    case HitKind::AssignSecondary: g_ModeSecondary = st.selected; break;
    case HitKind::ResetDefaults: ResetSelectedToDefaults(st); break;
    case HitKind::Cancel: FinishAndClose(st, false); return;
    case HitKind::Save: FinishAndClose(st, true); return;
    default: return;
    }
    Redraw(st);
}

void OnMouseDown(State& st, int x, int y) {
    EndEdit(st, true);
    const Hit hit = HitTest(st, x, y);
    st.pressed = hit;
    switch (hit.kind) {
    case HitKind::ListRow:
        Select(st, hit.index);
        break;
    case HitKind::ListCheck:
        g_RandomPool ^= (1ULL << hit.index);
        Redraw(st);
        break;
    case HitKind::PoolSwitch:
        g_RandomPool ^= (1ULL << st.selected);
        Redraw(st);
        break;
    case HitKind::Randomize:
        g_RandomMode = g_RandomMode ? 0 : 1;
        Redraw(st);
        break;
    case HitKind::BoolSwitch:
        if (const SettingItem* item = SelectedItem(st, hit.index)) {
            SetValue(*item, GetValue(*item) != 0.0 ? 0.0 : 1.0);
            RestartPreview(st);
            Redraw(st);
        }
        break;
    case HitKind::Slider:
        st.dragItem = hit.index;
        st.activeSlider = hit.index;
        SDL_CaptureMouse(true);
        SetSliderFromX(st, hit.index, x);
        break;
    case HitKind::ValueBox:
        st.activeSlider = hit.index;
        BeginEdit(st, hit);
        break;
    default:
        break;
    }
}

void OnMouseUp(State& st, int x, int y) {
    if (st.dragItem >= 0) {
        st.dragItem = -1;
        SDL_CaptureMouse(false);
        RestartPreview(st);
        Redraw(st);
        return;
    }
    const Hit hit = HitTest(st, x, y);
    if (hit.kind != HitKind::None && hit == st.pressed) Activate(st, hit);
    st.pressed = {};
}

void OnMouseMove(State& st, int x, int y) {
    if (st.dragItem >= 0) {
        SetSliderFromX(st, st.dragItem, x);
        return;
    }
    const Hit hit = HitTest(st, x, y);
    if (!(hit == st.hover)) {
        st.hover = hit;
        Redraw(st);
    }
}

void OnWheel(State& st, int x, float notches) {
    EndEdit(st, true);
    if (x < st.S(kSidebarW)) st.listScroll -= static_cast<int>(std::lround(notches * st.S(kRowH) * 3));
    else st.detailScroll -= static_cast<int>(std::lround(notches * st.S(80)));
    ClampScroll(st);
    Redraw(st);
}

void AdjustActiveSlider(State& st, int direction, bool coarse) {
    const SettingItem* item = SelectedItem(st, st.activeSlider);
    if (!item || item->type == SettingType::Bool) return;
    SetValue(*item, GetValue(*item) + direction * StepOf(*item) * (coarse ? 10.0 : 1.0));
    Redraw(st);
}

void OnKeyDown(State& st, const SDL_KeyboardEvent& key) {
    if (st.edit.item >= 0) {
        switch (key.key) {
        case SDLK_RETURN:
        case SDLK_KP_ENTER: EndEdit(st, true); break;
        case SDLK_ESCAPE: EndEdit(st, false); break;
        case SDLK_BACKSPACE:
            if (st.edit.selectAll) st.edit.text.clear();
            else if (!st.edit.text.empty()) st.edit.text.pop_back();
            st.edit.selectAll = false;
            Redraw(st);
            break;
        default: break;
        }
        return;
    }
    switch (key.key) {
    case SDLK_UP: MoveSelection(st, -1); break;
    case SDLK_DOWN: MoveSelection(st, 1); break;
    case SDLK_SPACE:
        g_RandomPool ^= (1ULL << st.selected);
        Redraw(st);
        break;
    case SDLK_LEFT:
    case SDLK_RIGHT:
        AdjustActiveSlider(st, key.key == SDLK_RIGHT ? 1 : -1, (key.mod & SDL_KMOD_SHIFT) != 0);
        break;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: FinishAndClose(st, true); break;
    case SDLK_ESCAPE: FinishAndClose(st, false); break;
    default: break;
    }
}

// Reads the window's scale and rebuilds what depends on it.
void UpdateScale(State& st) {
    const float scale = SDL_GetWindowDisplayScale(st.window);
    const float density = SDL_GetWindowPixelDensity(st.window);
    st.scale = scale > 0.0f ? scale : 1.0f;
    st.density = density > 0.0f ? density : 1.0f;
    CreateFonts(st);
    BuildRows(st);
    RestartPreview(st);
    const float points = st.scale / st.density;
    SDL_SetWindowMinimumSize(st.window, static_cast<int>(kMinW * points), static_cast<int>(kMinH * points));
}

void HandleEvent(State& st, const SDL_Event& e) {
    const auto px = [&](float v) { return static_cast<int>(std::floor(v * st.density)); };
    switch (e.type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        RequestClose(st);
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        EndEdit(st, true);
        Redraw(st);
        break;
    case SDL_EVENT_WINDOW_EXPOSED:
        Redraw(st);
        break;
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        EndEdit(st, true);
        UpdateScale(st);
        Redraw(st);
        break;
    case SDL_EVENT_SYSTEM_THEME_CHANGED:
        st.theme = LoadTheme();
        Redraw(st);
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        if (st.hover.kind != HitKind::None) {
            st.hover = {};
            Redraw(st);
        }
        break;
    case SDL_EVENT_MOUSE_MOTION:
        OnMouseMove(st, px(e.motion.x), px(e.motion.y));
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (e.button.button == SDL_BUTTON_LEFT) OnMouseDown(st, px(e.button.x), px(e.button.y));
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e.button.button == SDL_BUTTON_LEFT) OnMouseUp(st, px(e.button.x), px(e.button.y));
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        OnWheel(st, px(e.wheel.mouse_x), e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y);
        break;
    case SDL_EVENT_TEXT_INPUT:
        if (st.edit.item >= 0) TypeIntoEdit(st, e.text.text);
        break;
    case SDL_EVENT_KEY_DOWN:
        OnKeyDown(st, e.key);
        break;
    case SDL_EVENT_KEY_UP:
        if ((e.key.key == SDLK_LEFT || e.key.key == SDLK_RIGHT) && st.activeSlider >= 0 && st.edit.item < 0) RestartPreview(st);
        break;
    default:
        break;
    }
}

// Repaints when something changed and renders a preview frame on `tick`, then shows the result.
void Present(State& st, bool tick) {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(st.window, &w, &h);
    if (w <= 0 || h <= 0) return;
    if (w != st.width || h != st.height || !st.texture) {
        if (st.texture) SDL_DestroyTexture(st.texture);
        st.texture = SDL_CreateTexture(st.renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
        if (!st.texture) return;
        st.pixels.assign(static_cast<size_t>(w) * h, 0xFF000000u);
        st.width = w;
        st.height = h;
        st.dirty = true;
    }
    const bool full = st.dirty;
    if (full) Paint(st);
    st.dirty = false;
    if (tick) RenderPreviewFrame(st);
    if (!full && !tick) return;
    BlitPreview(st);

    const int pitch = st.width * static_cast<int>(sizeof(uint32_t));
    if (full) {
        SDL_UpdateTexture(st.texture, nullptr, st.pixels.data(), pitch);
    } else {
        const Rect v = VisiblePreview(st);
        if (v.Empty()) return;
        const SDL_Rect area = { v.x0, v.y0, v.W(), v.H() };
        SDL_UpdateTexture(st.texture, &area, st.pixels.data() + static_cast<size_t>(v.y0) * st.width + v.x0, pitch);
    }
    SDL_RenderTexture(st.renderer, st.texture, nullptr, nullptr);
    SDL_RenderPresent(st.renderer);
}

} // namespace

int RunConfigScreen() {
    // Closing the window asks about unsaved changes first, so it must not also quit the app.
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    State st;
    st.window = SDL_CreateWindow("DualSaver Settings", kClientW, kClientH,
                                 SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    st.renderer = st.window ? SDL_CreateRenderer(st.window, nullptr) : nullptr;
    if (!st.renderer) {
        std::fprintf(stderr, "config: %s\n", SDL_GetError());
        if (st.window) SDL_DestroyWindow(st.window);
        return 1;
    }
    SDL_SetRenderVSync(st.renderer, 1);

    st.theme = LoadTheme();
    st.saved = Snapshot::Capture();
    if (g_ModePrimary >= 0 && g_ModePrimary < ScreensaverRegistry::GetCount()) st.selected = g_ModePrimary;
    UpdateScale(st);

    // 1020 x 700 layout units, fitted to the usable area of the display.
    const float points = st.scale / st.density;
    int winW = static_cast<int>(kClientW * points);
    int winH = static_cast<int>(kClientH * points);
    SDL_Rect usable;
    if (SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(st.window), &usable)) {
        winW = std::min(winW, usable.w);
        winH = std::min(winH, usable.h);
    }
    SDL_SetWindowSize(st.window, winW, winH);
    SDL_SetWindowPosition(st.window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    SDL_GetWindowSizeInPixels(st.window, &st.width, &st.height);
    EnsureSelectedVisible(st);
    SDL_ShowWindow(st.window);

    uint64_t nextFrame = SDL_GetTicksNS();
    while (st.running) {
        const uint64_t now = SDL_GetTicksNS();
        const int waitMs = now >= nextFrame ? 0 : static_cast<int>((nextFrame - now) / 1'000'000) + 1;
        SDL_Event e;
        if (SDL_WaitEventTimeout(&e, waitMs)) {
            HandleEvent(st, e);
            while (st.running && SDL_PollEvent(&e)) HandleEvent(st, e);
        }
        if (!st.running) break;

        const bool tick = SDL_GetTicksNS() >= nextFrame;
        if (tick) nextFrame = SDL_GetTicksNS() + kPreviewFrameNs;
        const bool hidden = (SDL_GetWindowFlags(st.window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)) != 0;
        if (!hidden && (st.dirty || tick)) Present(st, tick);
    }

    SDL_StopTextInput(st.window);
    if (st.texture) SDL_DestroyTexture(st.texture);
    SDL_DestroyRenderer(st.renderer);
    SDL_DestroyWindow(st.window);
    return 0;
}
