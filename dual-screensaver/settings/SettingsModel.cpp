#include "SettingsModel.h"
#include "Settings.h"
#include <cmath>
#include <cstring>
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
    { "sand",            CatSimulations, L"Sand, water and fire pour from drifting emitters and pile up on stone ledges." },
    { "pendulum",        CatSimulations, L"Nearly identical double pendulums drift apart into chaotic glowing trails." },
    { "donut",           CatMath,        L"Rotating 3D ASCII torus lit with real-time mathematical illumination." },
    { "earth",           CatMath,        L"Rotating ASCII globe rendered with true spherical projection." },
    { "julia",           CatMath,        L"Smooth, ever-changing Julia set fractal rendered in ASCII." },
    { "mandelbrot",      CatMath,        L"Endless zoom into curated Mandelbrot targets with a smooth palette." },
    { "clifford",        CatMath,        L"Clifford strange attractor with slowly morphing coefficients." },
    { "harmonograph",    CatMath,        L"Rotary harmonograph with interlaced glowing strands." },
    { "grid",            CatMath,        L"Synthwave perspective grid flowing toward the horizon." },
    { "sort",            CatMath,        L"Step-by-step visualizations of classic sorting algorithms." },
    { "maze",            CatMath,        L"Procedural labyrinth that generates in real time and solves itself." },
    { "graph",           CatMath,        L"Random graphs animate BFS, DFS, Dijkstra, A* and Kruskal in turn." },
    { "rubik",           CatMath,        L"A 3D cube scrambles itself, then solves layer by layer with the moves shown." },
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
    { "source",          CatRetro,       L"Types out the screensaver's own renderers with syntax colors and the odd typo." },
    { "monitor",         CatRetro,       L"Live htop-style system monitor with per-core CPU, memory, GPU and processes." },
    { "glitch",          CatRetro,       L"Transparent monitor signal artifacts, RGB tears and VRAM glitches over your live desktop." },
    { "pcb",             CatRetro,       L"Transparent PCB auto-router that weaves 45-degree circuit traces and pulses around desktop windows." },
    { "walkers",         CatRetro,       L"Transparent ASCII creatures that walk along real window titlebars, jump, nap and wave." },
    { "shells",          CatRetro,       L"Transparent pop-up terminal windows rapidly scrolling logs, hex dumps and packets over your desktop." },
    { "melt",            CatRetro,       L"Transparent melting screen that drips pixels and bright streaks downward from windows." },
    { "snow",            CatRetro,       L"Transparent snowfall of unique generated 6-fold ice crystals that pile onto windows and spill off edges." },
    { "fifteen",         CatRetro,       L"Transparent sliding-tile puzzle that splits your screen (or a region) into tiles, shuffles and solves itself." },
    { "invaders-legacy", CatLegacy,      L"Original raster version of the alien defense game." },
    { "pong-legacy",     CatLegacy,      L"Minimalist classic two-player table tennis." },
    { "sort-legacy",     CatLegacy,      L"Traditional bar-chart comparison of sorting algorithms." },
    { "maze-legacy",     CatLegacy,      L"Classic depth-first labyrinth generation and traversal." },
};

} // namespace

const SaverInfo* FindSaverInfo(const ScreensaverDef& def) {
    for (const auto& info : kSaverInfo) {
        if (std::strcmp(info.code, def.codeName) == 0) return &info;
    }
    return nullptr;
}

Category CategoryOf(const ScreensaverDef& def) {
    const SaverInfo* info = FindSaverInfo(def);
    return info ? info->category : CatRetro;
}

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
        const double scale = std::pow(10.0, item.precision);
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
    if (item.type == SettingType::Float) {
        std::swprintf(buf, 64, L"%.*f", item.precision, static_cast<double>(*static_cast<float*>(item.valPtr)));
    } else {
        std::swprintf(buf, 64, L"%d", *static_cast<int*>(item.valPtr));
    }
    return buf;
}

std::wstring FormatDisplayValue(const SettingItem& item) {
    if (item.type == SettingType::Int && item.choiceNames && item.choiceCount > 0) {
        const int v = *static_cast<int*>(item.valPtr);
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

int BuildSaverRows(std::vector<ListRow>& rows, int headerH, int rowH) {
    rows.clear();
    int y = 0;
    const int count = ScreensaverRegistry::GetCount();
    for (int cat = 0; cat < CatCount; ++cat) {
        bool headerAdded = false;
        for (int id = 0; id < count; ++id) {
            const ScreensaverDef* def = ScreensaverRegistry::GetById(id);
            if (!def || CategoryOf(*def) != cat) continue;
            if (!headerAdded) {
                rows.push_back({ true, cat, -1, y, headerH });
                y += headerH;
                headerAdded = true;
            }
            rows.push_back({ false, cat, id, y, rowH });
            y += rowH;
        }
    }
    return y;
}

} // namespace config
