#include "ConfigState.h"
#include "Settings.h"
#include <dwmapi.h>
#include <cwchar>

namespace config {

const wchar_t* const kCategoryNames[CatCount] = {
    L"SIMULATIONS", L"MATH & ALGORITHMS", L"ARCADE GAMES", L"RETRO & FUN", L"LEGACY"
};

namespace {

const SaverInfo kSaverInfo[] = {
    { "gol",             CatSimulations, L"Conway's Game of Life cellular automaton with adjustable cell size and speed." },
    { "matrix",          CatSimulations, L"Iconic digital rain with glowing green glyphs and fading trails." },
    { "perlin",          CatSimulations, L"Fluid particle trajectories driven by Perlin noise gradients." },
    { "fire",            CatSimulations, L"Classic Doom-style fire simulation drawn with ASCII density glyphs." },
    { "ant",             CatSimulations, L"Multi-agent Langton's Ant automaton weaving intricate tapestries." },
    { "brain",           CatSimulations, L"Brian's Brain: a 3-state automaton whose gliders never settle down." },
    { "curl",            CatSimulations, L"Incompressible, fluid-like particle flow with smooth fading trails." },
    { "donut",           CatMath,        L"Rotating 3D ASCII torus lit with real-time mathematical illumination." },
    { "earth",           CatMath,        L"Rotating ASCII globe rendered with true spherical projection." },
    { "julia",           CatMath,        L"Smooth, ever-changing Julia set fractal rendered in ASCII." },
    { "mandelbrot",      CatMath,        L"Endless zoom into curated Mandelbrot targets with a smooth palette." },
    { "clifford",        CatMath,        L"Clifford strange attractor with slowly morphing coefficients." },
    { "harmonograph",    CatMath,        L"Rotary harmonograph with interlaced glowing strands." },
    { "grid",            CatMath,        L"Synthwave perspective grid flowing toward the horizon." },
    { "sort",            CatMath,        L"Step-by-step visualizations of classic sorting algorithms." },
    { "maze",            CatMath,        L"Procedural labyrinth that generates in real time and solves itself." },
    { "pong",            CatArcade,      L"Autonomous ping pong match with ball physics and paddle AI." },
    { "snake",           CatArcade,      L"Self-playing snake following a Hamiltonian path with shortcuts." },
    { "invaders",        CatArcade,      L"Autonomous space defense against a marching alien armada." },
    { "pacman",          CatArcade,      L"Autonomous maze chase with distinct ghost personalities and fruit." },
    { "tetris",          CatArcade,      L"Self-playing Tetris driven by a classic placement heuristic." },
    { "arkanoid",        CatArcade,      L"Autonomous neon brick breaker with physics and glow effects." },
    { "asteroids",       CatArcade,      L"Vector-style asteroid field with an autonomous ship, saucer and particles." },
    { "dungeon",         CatArcade,      L"First-person walk through a procedural stone dungeon by torchlight." },
    { "blank",           CatRetro,       L"Clean black screen with a retro cowsay message and an away timer." },
    { "stars",           CatRetro,       L"Warp-speed travel through depth-projected stars." },
    { "dvd",             CatRetro,       L"The classic bouncing logo that changes color on every wall hit." },
    { "clock",           CatRetro,       L"Minimalist mechanical odometer-style digital clock." },
    { "memory",          CatRetro,       L"Cyberpunk-style animated memory buffer scanner." },
    { "pipes",           CatRetro,       L"Classic 3D-pipes look drawn with box-drawing characters." },
    { "badapple",        CatRetro,       L"Looped ASCII-art video player with RLE-compressed frames." },
    { "asciiquarium",    CatRetro,       L"Underwater scene with swimming fish, jellyfish, crabs and kelp." },
    { "cbonsai",         CatRetro,       L"Procedurally grown bonsai trees with several branching styles." },
    { "nyancat",         CatRetro,       L"A flying pixel cat with a rainbow trail and twinkling stars." },
    { "invaders-legacy", CatLegacy,      L"Original raster version of the alien defense game." },
    { "pong-legacy",     CatLegacy,      L"Minimalist classic two-player table tennis." },
    { "sort-legacy",     CatLegacy,      L"Traditional bar-chart comparison of sorting algorithms." },
    { "maze-legacy",     CatLegacy,      L"Classic depth-first labyrinth generation and traversal." },
};

} // namespace

const SaverInfo* FindSaverInfo(const ScreensaverDef& def) {
    for (const auto& info : kSaverInfo) {
        if (strcmp(info.code, def.codeName) == 0) return &info;
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// Theme
// ---------------------------------------------------------------------------

namespace {

bool ReadDword(const wchar_t* key, const wchar_t* value, DWORD& out) {
    DWORD size = sizeof(out);
    return RegGetValueW(HKEY_CURRENT_USER, key, value, RRF_RT_REG_DWORD, nullptr, &out, &size) == ERROR_SUCCESS;
}

COLORREF Mix(COLORREF a, COLORREF b, float t) {
    auto lerp = [t](int x, int y) { return static_cast<BYTE>(x + (y - x) * t + 0.5f); };
    return RGB(lerp(GetRValue(a), GetRValue(b)), lerp(GetGValue(a), GetGValue(b)), lerp(GetBValue(a), GetBValue(b)));
}

Theme LoadTheme() {
    Theme t;
    DWORD light = 1;
    ReadDword(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", light);
    t.dark = (light == 0);

    // AccentPalette holds 8 RGBA shades; Windows uses a lighter shade on dark and a darker one on light
    BYTE palette[32];
    DWORD size = sizeof(palette);
    bool havePalette = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
        L"AccentPalette", RRF_RT_REG_BINARY, nullptr, palette, &size) == ERROR_SUCCESS && size == sizeof(palette);
    if (havePalette) {
        int shade = t.dark ? 1 : 4;
        t.accent = RGB(palette[shade * 4], palette[shade * 4 + 1], palette[shade * 4 + 2]);
    }
    else {
        t.accent = t.dark ? RGB(96, 205, 255) : RGB(0, 95, 184);
    }

    if (t.dark) {
        t.bg = RGB(32, 32, 32);
        t.sidebar = RGB(26, 26, 26);
        t.card = RGB(43, 43, 43);
        t.hover = RGB(50, 50, 50);
        t.selected = RGB(45, 45, 45);
        t.border = RGB(56, 56, 56);
        t.text = RGB(255, 255, 255);
        t.muted = RGB(200, 200, 200);
        t.subtle = RGB(150, 150, 150);
        t.rail = RGB(110, 110, 110);
        t.accentHover = Mix(t.accent, RGB(0, 0, 0), 0.1f);
    }
    else {
        t.bg = RGB(249, 249, 249);
        t.sidebar = RGB(240, 240, 240);
        t.card = RGB(255, 255, 255);
        t.hover = RGB(234, 234, 234);
        t.selected = RGB(230, 230, 230);
        t.border = RGB(224, 224, 224);
        t.text = RGB(26, 26, 26);
        t.muted = RGB(90, 90, 90);
        t.subtle = RGB(135, 135, 135);
        t.rail = RGB(160, 160, 160);
        t.accentHover = Mix(t.accent, RGB(255, 255, 255), 0.1f);
    }
    float lum = (0.299f * GetRValue(t.accent) + 0.587f * GetGValue(t.accent) + 0.114f * GetBValue(t.accent)) / 255.0f;
    t.onAccent = lum > 0.55f ? RGB(0, 0, 0) : RGB(255, 255, 255);
    return t;
}

} // namespace

// ---------------------------------------------------------------------------
// Setting value helpers and the snapshot used for Cancel
// ---------------------------------------------------------------------------

double GetValue(const SettingItem& item) {
    switch (item.type) {
    case SettingType::Int: return *static_cast<int*>(item.valPtr);
    case SettingType::Float: return *static_cast<float*>(item.valPtr);
    case SettingType::Bool: return *static_cast<bool*>(item.valPtr) ? 1.0 : 0.0;
    }
    return 0.0;
}

void SetValue(const SettingItem& item, double v) {
    if (v < item.minVal) v = item.minVal;
    if (v > item.maxVal) v = item.maxVal;
    switch (item.type) {
    case SettingType::Int:
        *static_cast<int*>(item.valPtr) = static_cast<int>(std::lround(v));
        break;
    case SettingType::Float: {
        double scale = std::pow(10.0, item.precision);
        *static_cast<float*>(item.valPtr) = static_cast<float>(std::round(v * scale) / scale);
        break;
    }
    case SettingType::Bool:
        *static_cast<bool*>(item.valPtr) = (v != 0.0);
        break;
    }
}

std::wstring FormatValue(const SettingItem& item) {
    wchar_t buf[64];
    if (item.type == SettingType::Float) swprintf_s(buf, L"%.*f", item.precision, *static_cast<float*>(item.valPtr));
    else swprintf_s(buf, L"%d", *static_cast<int*>(item.valPtr));
    return buf;
}

std::wstring FormatDisplayValue(const SettingItem& item) {
    if (item.type == SettingType::Int && item.choiceNames && item.choiceCount > 0) {
        int v = *static_cast<int*>(item.valPtr);
        if (v >= 0 && v < item.choiceCount) return item.choiceNames[v];
    }
    return FormatValue(item);
}

std::wstring DisplayLabel(const SettingItem& item) {
    std::wstring s = item.label ? item.label : L"";
    while (!s.empty() && (s.back() == L':' || s.back() == L' ')) s.pop_back();
    return s;
}

double StepOf(const SettingItem& item) {
    return item.type == SettingType::Float ? std::pow(10.0, -item.precision) : 1.0;
}

Snapshot Snapshot::Capture() {
    Snapshot s;
    s.primary = g_ModePrimary;
    s.secondary = g_ModeSecondary;
    s.randomMode = g_RandomMode;
    s.pool = g_RandomPool;
    for (const auto& def : ScreensaverRegistry::GetAll())
        for (const auto& item : def.settings) s.values.push_back(GetValue(item));
    return s;
}

void Snapshot::Restore() const {
    g_ModePrimary = primary;
    g_ModeSecondary = secondary;
    g_RandomMode = randomMode;
    g_RandomPool = pool;
    size_t i = 0;
    for (const auto& def : ScreensaverRegistry::GetAll())
        for (const auto& item : def.settings) SetValue(item, values[i++]);
}

bool Snapshot::Matches(const Snapshot& o) const {
    return primary == o.primary && secondary == o.secondary && randomMode == o.randomMode &&
        pool == o.pool && values == o.values;
}

// ---------------------------------------------------------------------------
// Fonts, theme application and layout data
// ---------------------------------------------------------------------------

namespace {

int CALLBACK FontFoundProc(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM found) {
    *reinterpret_cast<bool*>(found) = true;
    return 0;
}

bool FontInstalled(const wchar_t* face) {
    LOGFONTW lf = {};
    lf.lfCharSet = DEFAULT_CHARSET;
    wcscpy_s(lf.lfFaceName, face);
    bool found = false;
    HDC dc = GetDC(nullptr);
    EnumFontFamiliesExW(dc, &lf, FontFoundProc, reinterpret_cast<LPARAM>(&found), 0);
    ReleaseDC(nullptr, dc);
    return found;
}

HFONT MakeFont(const wchar_t* face, int px, int weight) {
    return CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
}

} // namespace

void CreateFonts(ConfigState& st) {
    st.fonts.Destroy();
    static const bool variable = FontInstalled(L"Segoe UI Variable Text");
    const wchar_t* text = variable ? L"Segoe UI Variable Text" : L"Segoe UI";
    const wchar_t* display = variable ? L"Segoe UI Variable Display" : L"Segoe UI";
    st.fonts.title = MakeFont(display, st.S(28), FW_SEMIBOLD);
    st.fonts.section = MakeFont(display, st.S(18), FW_SEMIBOLD);
    st.fonts.body = MakeFont(text, st.S(14), FW_NORMAL);
    st.fonts.bodySemi = MakeFont(text, st.S(14), FW_SEMIBOLD);
    st.fonts.note = MakeFont(text, st.S(12), FW_NORMAL);
    st.fonts.caps = MakeFont(text, st.S(11), FW_SEMIBOLD);
}

void ApplyTheme(ConfigState& st) {
    st.theme = LoadTheme();
    BOOL dark = st.theme.dark ? TRUE : FALSE;
    DwmSetWindowAttribute(st.hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    COLORREF caption = st.theme.sidebar;
    DwmSetWindowAttribute(st.hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof(caption));
    if (st.editBrush) DeleteObject(st.editBrush);
    st.editBrush = CreateSolidBrush(st.theme.bg);
}

void BuildRows(ConfigState& st) {
    st.rows.clear();
    int y = 0;
    const int count = ScreensaverRegistry::GetCount();
    for (int cat = 0; cat < CatCount; ++cat) {
        bool headerAdded = false;
        for (int id = 0; id < count; ++id) {
            const auto* def = ScreensaverRegistry::GetById(id);
            if (!def) continue;
            const SaverInfo* info = FindSaverInfo(*def);
            int itemCat = info ? info->category : CatRetro;
            if (itemCat != cat) continue;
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

int ListViewportH(const ConfigState& st) {
    return ClientHeight(st.hwnd) - st.S(kFooterH) - st.S(kListTop);
}

int DetailViewportH(const ConfigState& st) {
    return ClientHeight(st.hwnd) - st.S(kFooterH);
}

void ClampScroll(ConfigState& st) {
    int maxList = st.listContentH - ListViewportH(st);
    if (st.listScroll > maxList) st.listScroll = maxList;
    if (st.listScroll < 0) st.listScroll = 0;
    int maxDetail = st.detailContentH - DetailViewportH(st);
    if (st.detailScroll > maxDetail) st.detailScroll = maxDetail;
    if (st.detailScroll < 0) st.detailScroll = 0;
}

} // namespace config
