// Keyboard-driven settings window drawn with the same glyph atlas the text savers use, so it
// needs nothing beyond SDL. Up/Down picks a row, Left/Right changes it (Shift: ten steps),
// Enter saves, Esc leaves without saving, D resets the row to its default.
#include "ConfigScreen.h"
#include "ScreensaverRegistry.h"
#include "Settings.h"
#include "GlyphAtlas.h"
#include "PixelCanvas.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

constexpr uint32_t COLOR_BG = 0x101820;
constexpr uint32_t COLOR_TEXT = 0xC8D2DC;
constexpr uint32_t COLOR_DIM = 0x6E7C8A;
constexpr uint32_t COLOR_TITLE = 0x64E68C;
constexpr uint32_t COLOR_SELECTED = 0xFFD24A;
constexpr uint32_t COLOR_BAR = 0x22303E;

std::string Narrow(const wchar_t* text) {
    std::string out;
    for (; text && *text; ++text) out += (*text < 128) ? static_cast<char>(*text) : '?';
    return out;
}

// One editable line: a mode picker, the random switch, or a saver setting.
struct Row {
    enum class Kind { ModePrimary, ModeSecondary, RandomMode, Setting } kind;
    const SettingItem* item = nullptr;
};

std::vector<Row> BuildRows() {
    std::vector<Row> rows = { { Row::Kind::ModePrimary }, { Row::Kind::ModeSecondary }, { Row::Kind::RandomMode } };
    std::vector<const void*> seen;
    for (int mode : { g_ModePrimary, g_ModeSecondary }) {
        const ScreensaverDef* def = ScreensaverRegistry::GetById(mode);
        if (!def) continue;
        for (const SettingItem& item : def->settings) {
            if (std::find(seen.begin(), seen.end(), item.valPtr) != seen.end()) continue;
            seen.push_back(item.valPtr);
            rows.push_back({ Row::Kind::Setting, &item });
        }
    }
    return rows;
}

int StepMode(int mode, int delta) {
    const int count = ScreensaverRegistry::GetCount();
    return count > 0 ? ((mode + delta) % count + count) % count : 0;
}

std::string ModeName(int mode) {
    const ScreensaverDef* def = ScreensaverRegistry::GetById(mode);
    return def ? Narrow(def->name) : "?";
}

std::string Label(const Row& row) {
    switch (row.kind) {
    case Row::Kind::ModePrimary: return "Primary screen:";
    case Row::Kind::ModeSecondary: return "Other screens:";
    case Row::Kind::RandomMode: return "Random mode:";
    case Row::Kind::Setting: return Narrow(row.item->label);
    }
    return {};
}

std::string Value(const Row& row) {
    switch (row.kind) {
    case Row::Kind::ModePrimary: return ModeName(g_ModePrimary);
    case Row::Kind::ModeSecondary: return ModeName(g_ModeSecondary);
    case Row::Kind::RandomMode: return g_RandomMode ? "On (new modes each start)" : "Off";
    case Row::Kind::Setting: break;
    }
    const SettingItem& it = *row.item;
    char buf[64];
    if (it.type == SettingType::Bool) return *static_cast<bool*>(it.valPtr) ? "On" : "Off";
    if (it.type == SettingType::Int) {
        const int v = *static_cast<int*>(it.valPtr);
        if (it.choiceNames && v >= 0 && v < it.choiceCount) return Narrow(it.choiceNames[v]);
        std::snprintf(buf, sizeof(buf), "%d", v);
        return buf;
    }
    std::snprintf(buf, sizeof(buf), "%.*f", std::max(0, it.precision), static_cast<double>(*static_cast<float*>(it.valPtr)));
    return buf;
}

void Change(const Row& row, int delta) {
    switch (row.kind) {
    case Row::Kind::ModePrimary: g_ModePrimary = StepMode(g_ModePrimary, delta); return;
    case Row::Kind::ModeSecondary: g_ModeSecondary = StepMode(g_ModeSecondary, delta); return;
    case Row::Kind::RandomMode: g_RandomMode = !g_RandomMode; return;
    case Row::Kind::Setting: break;
    }
    const SettingItem& it = *row.item;
    if (it.type == SettingType::Bool) {
        bool& v = *static_cast<bool*>(it.valPtr);
        v = !v;
    } else if (it.type == SettingType::Int) {
        int& v = *static_cast<int*>(it.valPtr);
        v = std::clamp(v + delta, static_cast<int>(it.minVal), static_cast<int>(it.maxVal));
    } else {
        float& v = *static_cast<float*>(it.valPtr);
        const double step = std::pow(10.0, -std::max(0, it.precision));
        v = static_cast<float>(std::clamp(v + delta * step, it.minVal, it.maxVal));
    }
}

void Reset(const Row& row) {
    if (row.kind != Row::Kind::Setting) return;
    const SettingItem& it = *row.item;
    if (it.type == SettingType::Bool) *static_cast<bool*>(it.valPtr) = it.defVal != 0.0;
    else if (it.type == SettingType::Int) *static_cast<int*>(it.valPtr) = static_cast<int>(it.defVal);
    else *static_cast<float*>(it.valPtr) = static_cast<float>(it.defVal);
}

} // namespace

int RunConfigScreen() {
    SDL_Window* window = SDL_CreateWindow("DualSaver Settings", 960, 640, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, nullptr) : nullptr;
    if (!renderer) {
        std::fprintf(stderr, "config: %s\n", SDL_GetError());
        if (window) SDL_DestroyWindow(window);
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);

    std::vector<Row> rows = BuildRows();
    int selected = 0, scroll = 0;
    int fontHeight = 0;
    GlyphAtlas atlas;
    std::vector<uint32_t> pixels;
    SDL_Texture* texture = nullptr;
    int texW = 0, texH = 0;
    bool running = true, dirty = true;

    while (running) {
        SDL_Event e;
        if (!dirty) SDL_WaitEventTimeout(nullptr, 250);
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) running = false;
            if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || e.type == SDL_EVENT_WINDOW_EXPOSED) dirty = true;
            if (e.type != SDL_EVENT_KEY_DOWN) continue;
            const int steps = (e.key.mod & SDL_KMOD_SHIFT) ? 10 : 1;
            const Row& row = rows[static_cast<size_t>(selected)];
            switch (e.key.key) {
            case SDLK_ESCAPE: running = false; break;
            case SDLK_RETURN:
            case SDLK_KP_ENTER:
                SaveSettings();
                running = false;
                break;
            case SDLK_UP: selected = std::max(0, selected - 1); break;
            case SDLK_DOWN: selected = std::min(static_cast<int>(rows.size()) - 1, selected + 1); break;
            case SDLK_LEFT: Change(row, -steps); break;
            case SDLK_RIGHT: Change(row, steps); break;
            case SDLK_SPACE: Change(row, 1); break;
            case SDLK_D: Reset(row); break;
            default: break;
            }
            // A different mode brings different settings rows.
            if (row.kind == Row::Kind::ModePrimary || row.kind == Row::Kind::ModeSecondary) rows = BuildRows();
            dirty = true;
        }
        if (!running || !dirty) continue;
        dirty = false;

        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window, &w, &h);
        if (w <= 0 || h <= 0) continue;
        if (w != texW || h != texH) {
            if (texture) SDL_DestroyTexture(texture);
            texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
            pixels.assign(static_cast<size_t>(w) * h, 0);
            texW = w;
            texH = h;
        }
        const int wantFont = std::clamp(h / 30, 14, 40);
        if (wantFont != fontHeight) {
            fontHeight = wantFont;
            atlas.Build(TerminalFont(fontHeight), L' ', 95);
        }

        const Frame frame{ pixels.data(), w, h, w };
        PixelCanvas canvas;
        canvas.Begin(frame, 0, 0, w, h);
        canvas.Clear(COLOR_BG);
        const int lineH = fontHeight + fontHeight / 2;
        const int margin = fontHeight;
        int y = margin;
        atlas.DrawString(canvas, margin, y, "DualSaver Settings", COLOR_TITLE);
        y += lineH * 2;

        const int listTop = y;
        const int visible = std::max(1, (h - listTop - lineH * 2) / lineH);
        if (selected < scroll) scroll = selected;
        if (selected >= scroll + visible) scroll = selected - visible + 1;
        const int valueX = margin + atlas.Advance(0) * 30;
        for (int i = scroll; i < static_cast<int>(rows.size()) && i < scroll + visible; ++i) {
            const Row& row = rows[static_cast<size_t>(i)];
            const bool sel = i == selected;
            if (sel) canvas.FillRect(0, y - lineH / 6, w, lineH, COLOR_BAR);
            if (i == 3) {
                canvas.FillRect(margin, y - lineH / 3, w - margin * 2, 1, COLOR_DIM);
            }
            atlas.DrawString(canvas, margin, y, Label(row), sel ? COLOR_SELECTED : COLOR_TEXT);
            const std::string value = row.kind == Row::Kind::Setting || row.kind == Row::Kind::RandomMode
                ? Value(row) : "< " + Value(row) + " >";
            atlas.DrawString(canvas, valueX, y, value, sel ? COLOR_SELECTED : COLOR_TEXT);
            y += lineH;
        }
        atlas.DrawString(canvas, margin, h - lineH - margin / 2,
                         "Up/Down select  Left/Right change (Shift x10)  D default  Enter save  Esc cancel", COLOR_DIM);

        SDL_UpdateTexture(texture, nullptr, pixels.data(), w * 4);
        SDL_RenderTexture(renderer, texture, nullptr, nullptr);
        SDL_RenderPresent(renderer);
    }

    if (texture) SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    return 0;
}
