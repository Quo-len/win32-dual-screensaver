// Settings window of the SDL app, with the layout and behavior of the Win32 one in config/:
// the saver list with random pool checkboxes on the left; the selected saver's live preview,
// pool switch, display assignment and settings on the right; Randomize, Cancel and Save below.
// It is painted in software with UiDraw, so it needs nothing beyond SDL.
#include "ConfigScreen.h"
#include "ConfigScreenState.h"
#include "ScreensaverRegistry.h"
#include "Settings.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace {

using namespace config;
using namespace config::sdl;

constexpr int kClientW = 1020;
constexpr int kClientH = 700;
constexpr int kMinW = 760;
constexpr int kMinH = 540;
constexpr uint64_t kPreviewFrameNs = 33'000'000;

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
