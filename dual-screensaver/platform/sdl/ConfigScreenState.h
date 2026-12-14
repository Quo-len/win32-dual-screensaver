#pragma once
// Shared state and helpers of the SDL settings window (ConfigScreen.h is its entry point),
// split like the Win32 one in config/: model, preview, widgets, painting and the window.
#include "UiDraw.h"
#include "ScreenData.h"
#include "settings/SettingsModel.h"
#include <SDL3/SDL.h>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace config::sdl {

using ui::Rect;

constexpr int kSidebarW = 300;
constexpr int kFooterH = 68;
constexpr int kListTop = 76;
constexpr int kRowH = 36;
constexpr int kCategoryH = 34;
constexpr int kPad = 32;

// Follows the system light/dark setting; the accent is the Windows default blue.
struct Theme {
    bool dark = false;
    uint32_t bg, sidebar, card, hover, selected, border, text, muted, subtle, rail, accent, accentHover, onAccent;
};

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

// Model (ConfigScreenModel.cpp)
Theme LoadTheme();
void CreateFonts(State& st);
void BuildRows(State& st);
int ListViewportH(const State& st);
int DetailViewportH(const State& st);
void ClampScroll(State& st);
const SettingItem* SelectedItem(const State& st, int index);

// Preview (ConfigScreenPreview.cpp)
void RestartPreview(State& st);
void RenderPreviewFrame(State& st);
Rect VisiblePreview(const State& st);
void BlitPreview(State& st);

// Widgets (ConfigScreenWidgets.cpp)
void AddHit(State& st, const Rect& rc, HitKind kind, int index, const Rect& clip);
bool IsHover(const State& st, HitKind kind, int index = -1);
void DrawSwitch(State& st, const Rect& rc, bool on, bool hover);
void DrawCheckbox(State& st, const Rect& rc, bool on, bool hover);
// A button; `checked` puts a check mark before the label, as the Win32 window's "✓  " prefix.
void DrawButton(State& st, const Rect& rc, const std::wstring& label, bool accent, bool hover, bool enabled,
                bool checked = false);
void DrawSlider(State& st, const Rect& track, double fraction, bool hover, bool dragging);

// Painting (ConfigScreenPaint.cpp): repaints the whole window and collects the hit areas.
void Paint(State& st);

} // namespace config::sdl
