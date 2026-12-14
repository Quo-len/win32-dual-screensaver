// Theme, fonts, the sidebar list and scrolling of the SDL settings window.
#include "ConfigScreenState.h"
#include "ScreensaverRegistry.h"
#include <algorithm>

namespace config::sdl {

namespace {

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

} // namespace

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

void CreateFonts(State& st) {
    st.fonts.title.Build(UiFont(st.S(28), 600));
    st.fonts.section.Build(UiFont(st.S(18), 600));
    st.fonts.body.Build(UiFont(st.S(14)));
    st.fonts.bodySemi.Build(UiFont(st.S(14), 600));
    st.fonts.note.Build(UiFont(st.S(12)));
    st.fonts.caps.Build(UiFont(st.S(11), 600));
}

void BuildRows(State& st) {
    st.listContentH = BuildSaverRows(st.rows, st.S(kCategoryH), st.S(kRowH)) + st.S(12);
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

} // namespace config::sdl
