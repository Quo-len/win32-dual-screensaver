// SDL3 host: runs the screensavers on Linux and macOS (and on Windows, for comparison with the
// Win32 host). One fullscreen window per display, rendered in parallel.
//
//   dualsaver [mode [mode2]] [--random] [--window] [--frames N]   F5 toggles the performance HUD
//   dualsaver --xscreensaver          draw into $XSCREENSAVER_WINDOW (or -window-id ID)
//   dualsaver --xscreensaver-config [FILE]   write the XScreenSaver module description
//   dualsaver --config                settings screen
//   dualsaver --golden FILE [--update] | --benchmark [visual] [4k]
//   dualsaver --smoke [--shots DIR]   render every mode in a hidden window, optionally saving
//                                     each mode's last frame as DIR/<mode>.png
#include "ConfigScreen.h"
#include "Harness.h"
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "Settings.h"
#include "settings/ClockSettings.h"
#include "Clock.h"
#include "PixelCanvas.h"
#include "Random.h"
#include "SysInfo.h"
#include "UiDraw.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr uint64_t FRAME_NS = 1'000'000'000ull / 30;

struct Options {
    const char* modes[2] = { nullptr, nullptr };
    int modeCount = 0;
    bool random = false;
    bool windowed = false;
    bool smoke = false;
    bool config = false;
    bool xscreensaver = false;
    bool xscreensaverConfig = false;
    const char* xscreensaverConfigFile = nullptr;
    bool benchmark = false;
    bool benchmark4k = false;
    bool benchmarkVisual = false;
    bool update = false;
    const char* golden = nullptr;
    const char* shotsDir = nullptr;
    long long windowId = 0;
    long frames = -1;  // < 0: run until input
};

// Runs jobs on its own thread. Rand() state is per thread, so the thread lives as long as
// the screen it renders and keeps its random sequence going between frames.
class RenderWorker {
public:
    explicit RenderWorker(uint32_t seed) : thread([this, seed] { Loop(seed); }) {}
    ~RenderWorker() {
        {
            std::lock_guard<std::mutex> lock(m);
            quit = true;
        }
        cv.notify_all();
        thread.join();
    }
    void Start(std::function<void()> next) {
        {
            std::lock_guard<std::mutex> lock(m);
            job = std::move(next);
            busy = true;
        }
        cv.notify_all();
    }
    void Wait() {
        std::unique_lock<std::mutex> lock(m);
        cv.wait(lock, [this] { return !busy; });
    }

private:
    void Loop(uint32_t seed) {
        SeedRand(seed);
        std::unique_lock<std::mutex> lock(m);
        for (;;) {
            cv.wait(lock, [this] { return busy || quit; });
            if (quit) return;
            lock.unlock();
            job();
            lock.lock();
            busy = false;
            cv.notify_all();
        }
    }

    std::mutex m;
    std::condition_variable cv;
    std::function<void()> job;
    bool busy = false;
    bool quit = false;
    std::thread thread;
};

constexpr uint32_t Rgb(int r, int g, int b) {
    return (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
}

// The F5 performance HUD. The main thread updates it between frames, while no screen renders.
struct HudState {
    bool visible = false;
    double cpuPercent = 0.0;  // this process, share of the whole machine
    double ramMB = 0.0;
    int screens = 0;
    uint64_t lastSampleNs = 0;
    double lastCpuSeconds = 0.0;
};

HudState g_hud;

// Main thread: refreshes the process figures every half second.
void UpdateHud(int screens) {
    g_hud.screens = screens;
    const uint64_t now = SDL_GetTicksNS();
    if (g_hud.lastSampleNs && now - g_hud.lastSampleNs < 500'000'000) return;
    const ProcessUsage usage = ReadProcessUsage();
    if (g_hud.lastSampleNs) {
        const double wall = static_cast<double>(now - g_hud.lastSampleNs) / 1e9;
        const int cores = std::max(1, SDL_GetNumLogicalCPUCores());
        g_hud.cpuPercent = 100.0 * (usage.cpuSeconds - g_hud.lastCpuSeconds) / wall / cores;
    }
    g_hud.ramMB = usage.ramMB;
    g_hud.lastCpuSeconds = usage.cpuSeconds;
    g_hud.lastSampleNs = now;
}

struct Screen {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    SDL_DisplayID display = 0;  // fullscreen screens: the display they cover
    std::vector<uint32_t> pixels;
    int width = 0, height = 0;
    int mode = 0;
    bool needsPresent = false;
    bool redrawAll = true;
    bool transparent = false;
    int workBottom = 0;         // fullscreen screens: pixel row where the display's usable area ends
    ScreenData data;
    uint64_t lastFrameNs = 0;
    std::unique_ptr<RenderWorker> worker;

    // F5 HUD figures and font, scaled with the display
    float scale = 1.0f;
    double lastRenderMs = 0.0, avgRenderMs = 0.0, fps = 0.0;
    uint64_t fpsStartNs = 0;
    int fpsFrames = 0;
    bool hudShown = false;
    ui::TextFont hudFont;
    float hudFontScale = 0.0f;

    ~Screen() {
        worker.reset();
        if (texture) SDL_DestroyTexture(texture);
        if (renderer) SDL_DestroyRenderer(renderer);
        if (window) SDL_DestroyWindow(window);
    }
};

bool ParseArgs(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const char* a = argv[i];
        auto is = [a](const char* name) { return std::strcmp(a, name) == 0; };
        const bool hasValue = i + 1 < argc;
        if (is("--window")) o.windowed = true;
        else if (is("--random")) o.random = true;
        else if (is("--smoke")) o.smoke = true;
        else if (is("--config")) o.config = true;
        else if (is("--update")) o.update = true;
        else if (is("--xscreensaver")) o.xscreensaver = true;
        else if (is("--xscreensaver-config")) {
            o.xscreensaverConfig = true;
            if (hasValue && argv[i + 1][0] != '-') o.xscreensaverConfigFile = argv[++i];
        }
        else if (is("--benchmark")) {
            o.benchmark = true;
            for (int extra = 0; extra < 2 && i + 1 < argc; ++extra) {
                if (std::strcmp(argv[i + 1], "4k") == 0) o.benchmark4k = true;
                else if (std::strcmp(argv[i + 1], "visual") == 0) o.benchmarkVisual = true;
                else break;
                ++i;
            }
        }
        else if (is("--golden") && hasValue) o.golden = argv[++i];
        else if (is("--shots") && hasValue) o.shotsDir = argv[++i];
        else if (is("--frames") && hasValue) o.frames = std::strtol(argv[++i], nullptr, 10);
        // Options XScreenSaver passes to every module.
        else if (is("-window-id") && hasValue) {
            o.windowId = std::strtoll(argv[++i], nullptr, 0);
            o.xscreensaver = true;
        }
        else if (is("-visual") && hasValue) ++i;
        else if (is("-root") || is("-window") || is("-install") || is("-fps") || is("-no-fps") || is("-pair")) {}
        else if (a[0] != '-' && o.modeCount < 2) o.modes[o.modeCount++] = a;
        else {
            std::fprintf(stderr,
                "usage: dualsaver [mode [mode2]] [--random] [--window] [--frames N]\n"
                "       dualsaver --config | --xscreensaver | --xscreensaver-config [FILE]\n"
                "       dualsaver --golden FILE [--update] | --benchmark [visual] [4k] | --smoke [--shots DIR]\n");
            return false;
        }
    }
    return true;
}

// Applies modes named on the command line, else picks from the random pool when enabled.
bool ChooseModes(const Options& o) {
    if (o.modeCount > 0) {
        const ScreensaverDef* first = ScreensaverRegistry::FindByAlias(o.modes[0]);
        const ScreensaverDef* second = o.modeCount > 1 ? ScreensaverRegistry::FindByAlias(o.modes[1]) : first;
        if (!first || !second) {
            std::fprintf(stderr, "unknown mode: %s\n", first ? o.modes[1] : o.modes[0]);
            return false;
        }
        g_ModePrimary = first->id;
        g_ModeSecondary = second->id;
        g_RandomMode = 0;
    }
    if (o.random) {
        g_RandomMode = 1;
        g_RandomPool = ~0ULL;
    }
    PickRandomModes();
    return true;
}

std::string Narrow(const wchar_t* text) {
    std::string out;
    for (; text && *text; ++text) out += (*text < 128) ? static_cast<char>(*text) : '?';
    return out;
}

std::string XmlEscape(const std::string& text) {
    std::string out;
    for (char c : text) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += c;
        }
    }
    return out;
}

// The module description XScreenSaver reads from its config directory.
std::string XScreenSaverConfig() {
    std::string xml =
        "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?>\n\n"
        "<screensaver name=\"dualsaver\" _label=\"DualSaver\">\n"
        "  <command arg=\"--xscreensaver\"/>\n\n"
        "  <select id=\"mode\">\n"
        "    <option id=\"saved\" _label=\"Saved settings (dualsaver --config)\"/>\n"
        "    <option id=\"random\" _label=\"Random\" arg-set=\"--random\"/>\n";
    for (const ScreensaverDef& def : ScreensaverRegistry::GetAll()) {
        xml += std::string("    <option id=\"") + def.codeName + "\" _label=\"" + XmlEscape(Narrow(def.name)) +
               "\" arg-set=\"" + def.codeName + "\"/>\n";
    }
    xml += "  </select>\n\n"
           "  <_description>\n"
           "44 screensavers in one: simulations, fractals, retro games and ASCII art.\n"
           "Settings for each saver are changed with \"dualsaver --config\".\n"
           "  </_description>\n"
           "</screensaver>\n";
    return xml;
}

void InitScreenData(Screen& s, bool primary) {
    s.data = ScreenData{};
    s.data.isPrimary = primary;
    s.data.startTime = NowMs();
    s.data.termFont = TerminalFont(g_TextSize);
    s.lastFrameNs = 0;
    s.avgRenderMs = 0.0;
}

bool FinishScreen(Screen& s, bool primary) {
    if (!s.window) return false;
    s.renderer = SDL_CreateRenderer(s.window, nullptr);
    if (!s.renderer) return false;
    SDL_SetRenderVSync(s.renderer, 0);
    InitScreenData(s, primary);
    s.mode = primary ? g_ModePrimary : g_ModeSecondary;
    return true;
}

bool OpenScreen(Screen& s, const SDL_Rect& bounds, bool fullscreen, bool hidden, bool primary) {
    const int mode = primary ? g_ModePrimary : g_ModeSecondary;
    const ScreensaverDef* def = ScreensaverRegistry::GetById(mode);
    s.transparent = def && def->IsTransparent() && !hidden;

    SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (s.transparent) {
        flags |= SDL_WINDOW_TRANSPARENT;
        if (fullscreen) flags |= SDL_WINDOW_BORDERLESS | SDL_WINDOW_ALWAYS_ON_TOP;
        else flags |= SDL_WINDOW_RESIZABLE;
    } else if (fullscreen) {
        flags |= SDL_WINDOW_FULLSCREEN | SDL_WINDOW_BORDERLESS;
    } else {
        flags |= SDL_WINDOW_RESIZABLE;
    }
    if (hidden) flags |= SDL_WINDOW_HIDDEN;
    s.window = SDL_CreateWindow("DualSaver", bounds.w, bounds.h, flags);
    if (s.window && fullscreen) {
        SDL_SetWindowPosition(s.window, bounds.x, bounds.y);
        SDL_HideCursor();
    }
    return FinishScreen(s, primary);
}

// Wraps a window created by someone else (XScreenSaver's).
bool AdoptX11Window(Screen& s, long long windowId) {
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X11_WINDOW_NUMBER, windowId);
    s.window = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);
    return FinishScreen(s, true);
}

// Matches the back buffer and texture to the window's size in pixels. Main thread only.
bool Resize(Screen& s) {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(s.window, &w, &h);
    if (w <= 0 || h <= 0) return false;
    if (w == s.width && h == s.height && s.texture) return true;
    if (s.texture) SDL_DestroyTexture(s.texture);
    const SDL_PixelFormat fmt = s.transparent ? SDL_PIXELFORMAT_ARGB8888 : SDL_PIXELFORMAT_XRGB8888;
    s.texture = SDL_CreateTexture(s.renderer, fmt, SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!s.texture) return false;
    if (s.transparent) SDL_SetTextureBlendMode(s.texture, SDL_BLENDMODE_NONE);
    SDL_SetTextureScaleMode(s.texture, SDL_SCALEMODE_NEAREST);
    const float scale = SDL_GetWindowDisplayScale(s.window);
    s.scale = scale > 0.0f ? scale : 1.0f;
    s.width = w;
    s.height = h;
    s.workBottom = 0;
    SDL_Rect bounds{}, usable{};
    if (s.display && SDL_GetDisplayBounds(s.display, &bounds) && SDL_GetDisplayUsableBounds(s.display, &usable) &&
        bounds.h > 0) {
        const int bottom = (usable.y + usable.h - bounds.y) * h / bounds.h;
        if (bottom > 0 && bottom <= h) s.workBottom = bottom;
    }
    s.pixels.assign(static_cast<size_t>(w) * h, s.transparent ? 0x00000000 : 0xFF000000);
    s.data.fullRedraw = true;
    return true;
}

// Draws the F5 HUD card over the frame, as the Win32 host's DrawDebugHUD does.
void DrawHud(Screen& s) {
    const auto S = [&](int v) { return static_cast<int>(std::lround(v * s.scale)); };
    if (s.hudFontScale != s.scale) {
        FontSpec spec = TerminalFont(S(14));
        spec.weight = 600;
        s.hudFont.Build(spec);
        s.hudFontScale = s.scale;
    }
    constexpr int kLines = 6;
    const int lineH = S(20);
    const ui::Rect box = { s.width - S(330), S(20), s.width - S(20), S(20) + S(18) + kLines * lineH };
    ui::Painter p;
    p.Begin({ s.pixels.data(), s.width, s.height, s.width });
    p.FillRound(box, 4.0f * s.scale, Rgb(15, 20, 28));
    p.StrokeRound(box, 4.0f * s.scale, Rgb(55, 75, 110), std::max(1.0f, s.scale));

    int y = box.y0 + S(10);
    const auto line = [&](uint32_t color, const wchar_t* text) {
        s.hudFont.Draw(p, text, { box.x0 + S(12), y, box.x1 - S(6), y + lineH }, color, ui::kLeft);
        y += lineH;
    };
    const ScreensaverDef* def = ScreensaverRegistry::GetById(s.mode);
    const double avg = s.avgRenderMs;
    const uint32_t perf = avg > 16.67 ? Rgb(255, 90, 90) : (avg > 8.0 ? Rgb(255, 180, 50) : Rgb(80, 230, 120));
    wchar_t buf[128];
    line(Rgb(255, 205, 50), L"[F5] PERFORMANCE HUD");
    std::swprintf(buf, 128, L"Mode: %ls (#%02d)", def ? def->name : L"?", s.mode);
    line(Rgb(220, 230, 245), buf);
    std::swprintf(buf, 128, L"Render: %.2f ms (Avg: %.2f ms)", s.lastRenderMs, avg);
    line(perf, buf);
    std::swprintf(buf, 128, L"FPS: %.0f / 30 (Max: %.0f)", s.fps, avg > 0.001 ? 1000.0 / avg : 9999.0);
    line(Rgb(180, 200, 220), buf);
    std::swprintf(buf, 128, L"CPU: %.1f%% | RAM: %.1f MB", g_hud.cpuPercent, g_hud.ramMB);
    line(Rgb(130, 210, 255), buf);
    std::swprintf(buf, 128, L"Res: %dx%d | Screens: %d", s.width, s.height, g_hud.screens);
    line(Rgb(140, 170, 200), buf);
}

// Renders one frame into the screen's pixels. Touches only `s`, so screens render in parallel.
void DrawScreen(Screen& s) {
    const ScreensaverDef* def = ScreensaverRegistry::GetById(s.mode);
    const bool showHud = g_hud.visible;
    // The HUD is drawn into the saver's pixels; a full redraw paints over it once it is hidden.
    if (s.hudShown && !showHud) s.data.fullRedraw = true;
    const Frame frame{ s.pixels.data(), s.width, s.height, s.width };
    if (!def || !def->skipsClear) ClearFrame(frame, frame.Bounds());

    RenderContext ctx;
    ctx.data = &s.data;
    ctx.width = s.width;
    ctx.height = s.height;
    ctx.frame = frame;
    const FontMetrics fm = MeasureFont(s.data.termFont);
    ctx.SetCell(fm.charWidth, fm.height);
    const uint64_t now = SDL_GetTicksNS();
    ctx.deltaTime = s.lastFrameNs ? FrameDelta(static_cast<double>(now - s.lastFrameNs) / 1e9) : 0.033f;
    s.lastFrameNs = now;
    ctx.totalTime = static_cast<double>(NowMs() - s.data.startTime) / 1000.0;
    ctx.frameIndex = s.data.frameCounter;

    s.data.workBottom = s.workBottom;
    s.data.BeginFrameDamage();
    ScreensaverRegistry::Execute(s.mode, ctx);
    if (s.transparent) ScreensaverRegistry::KeyOptionalTransparency(def, frame, s.data);
    s.data.frameCounter++;

    const uint64_t done = SDL_GetTicksNS();
    s.lastRenderMs = static_cast<double>(done - now) / 1e6;
    s.avgRenderMs = s.avgRenderMs > 0.0 ? s.avgRenderMs * 0.9 + s.lastRenderMs * 0.1 : s.lastRenderMs;
    ++s.fpsFrames;
    if (!s.fpsStartNs) s.fpsStartNs = done;
    if (done - s.fpsStartNs >= 500'000'000) {
        s.fps = s.fpsFrames * 1e9 / static_cast<double>(done - s.fpsStartNs);
        s.fpsFrames = 0;
        s.fpsStartNs = done;
    }
    if (showHud) DrawHud(s);

    s.redrawAll = s.data.dirtyAll || s.data.fullRedraw || showHud;
    s.hudShown = showHud;
    s.data.fullRedraw = false;
    s.needsPresent = s.redrawAll || !s.data.dirtyRects.empty();
}

// Uploads what changed and shows it; when nothing changed, presents nothing. Main thread only.
void PresentScreen(Screen& s) {
    if (!s.needsPresent) return;
    const int pitch = s.width * static_cast<int>(sizeof(uint32_t));
    if (s.redrawAll) {
        SDL_UpdateTexture(s.texture, nullptr, s.pixels.data(), pitch);
    } else {
        const IRect full{ 0, 0, s.width, s.height };
        for (const IRect& d : s.data.dirtyRects) {
            const IRect r = IntersectRects(d, full);
            if (r.Empty()) continue;
            const SDL_Rect sr{ r.left, r.top, r.right - r.left, r.bottom - r.top };
            SDL_UpdateTexture(s.texture, &sr, s.pixels.data() + static_cast<size_t>(r.top) * s.width + r.left, pitch);
        }
    }
    if (s.transparent) {
        SDL_SetRenderDrawColor(s.renderer, 0, 0, 0, 0);
        SDL_RenderClear(s.renderer);
    }
    SDL_RenderTexture(s.renderer, s.texture, nullptr, nullptr);
    SDL_RenderPresent(s.renderer);
}

// Renders a few frames of every registered mode into one hidden window.
int RunSmoke(const char* shotsDir) {
    Screen s;
    if (!OpenScreen(s, SDL_Rect{ 0, 0, 640, 360 }, false, true, true) || !Resize(s)) {
        std::fprintf(stderr, "smoke: %s\n", SDL_GetError());
        return 1;
    }
    for (const ScreensaverDef& def : ScreensaverRegistry::GetAll()) {
        s.mode = def.id;
        InitScreenData(s, true);
        for (int i = 0; i < (shotsDir ? 45 : 8); ++i) {
            DrawScreen(s);
            PresentScreen(s);
        }
        if (shotsDir) {
            SDL_Surface* shot = SDL_CreateSurfaceFrom(s.width, s.height, SDL_PIXELFORMAT_XRGB8888, s.pixels.data(), s.width * 4);
            const std::string file = std::string(shotsDir) + "/" + def.codeName + ".png";
            if (!shot || !SDL_SavePNG(shot, file.c_str())) std::fprintf(stderr, "%s: %s\n", file.c_str(), SDL_GetError());
            SDL_DestroySurface(shot);
        }
        std::printf("ok  %2d %s\n", def.id, def.codeName);
    }
    return 0;
}

// The first screen renders on the main thread; every other one on its own worker.
void AssignWorkers(std::vector<std::unique_ptr<Screen>>& screens) {
    for (size_t i = 0; i < screens.size(); ++i) {
        if (i == 0) {
            screens[i]->worker.reset();
        } else if (!screens[i]->worker) {
            const uint32_t seed = static_cast<uint32_t>(std::time(nullptr)) ^ (static_cast<uint32_t>(i) * 2654435761u);
            screens[i]->worker = std::make_unique<RenderWorker>(seed);
        }
    }
}

// Keeps one fullscreen screen per display, as displays are plugged in, removed or rearranged:
// closes screens whose display is gone, opens screens on new displays, moves the others onto
// their display, and gives the primary display the primary mode. Main thread, between frames.
void ReconcileDisplays(std::vector<std::unique_ptr<Screen>>& screens) {
    int count = 0;
    SDL_DisplayID* list = SDL_GetDisplays(&count);
    if (!list) return;
    const std::vector<SDL_DisplayID> displays(list, list + count);
    SDL_free(list);
    if (displays.empty()) return;
    const SDL_DisplayID primary = SDL_GetPrimaryDisplay();

    std::erase_if(screens, [&](const std::unique_ptr<Screen>& s) {
        return std::find(displays.begin(), displays.end(), s->display) == displays.end();
    });
    for (const SDL_DisplayID id : displays) {
        SDL_Rect bounds{};
        if (!SDL_GetDisplayBounds(id, &bounds)) continue;
        const bool isPrimary = id == primary;
        const auto it = std::find_if(screens.begin(), screens.end(),
                                     [id](const std::unique_ptr<Screen>& s) { return s->display == id; });
        if (it == screens.end()) {
            auto s = std::make_unique<Screen>();
            s->display = id;
            if (OpenScreen(*s, bounds, true, false, isPrimary)) screens.push_back(std::move(s));
            continue;
        }
        Screen& s = **it;
        SDL_SetWindowPosition(s.window, bounds.x, bounds.y);
        if (s.data.isPrimary != isPrimary) {
            InitScreenData(s, isPrimary);
            s.mode = isPrimary ? g_ModePrimary : g_ModeSecondary;
            s.data.fullRedraw = true;
        }
    }
    AssignWorkers(screens);
}

// The benchmark with every frame shown in a window, scaled to fit the display. Esc stops it.
int RunVisualBenchmark(int width, int height) {
    float fit = 1.0f;
    SDL_Rect usable;
    if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable)) {
        fit = std::min({ 1.0f, usable.w * 0.9f / width, usable.h * 0.9f / height });
    }
    SDL_Window* window = SDL_CreateWindow("DualSaver - Visual Benchmark (Esc to exit)", static_cast<int>(width * fit),
                                          static_cast<int>(height * fit), 0);
    SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, nullptr) : nullptr;
    SDL_Texture* texture = renderer ? SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING,
                                                        width, height) : nullptr;
    if (!texture) {
        std::fprintf(stderr, "visual benchmark: %s\n", SDL_GetError());
        if (renderer) SDL_DestroyRenderer(renderer);
        if (window) SDL_DestroyWindow(window);
        return 1;
    }
    SDL_SetRenderVSync(renderer, 0);

    const auto show = [&](const uint32_t* pixels, int w, int, const std::string& caption) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return false;
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE) return false;
        }
        SDL_UpdateTexture(texture, nullptr, pixels, w * static_cast<int>(sizeof(uint32_t)));
        SDL_RenderTexture(renderer, texture, nullptr, nullptr);
        // Caption card in the top-left corner, in SDL's built-in 8x8 font drawn at twice its size.
        const float textScale = 2.0f;
        const float cardW = static_cast<float>(SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE * caption.size() + 24) * textScale;
        const SDL_FRect card{ 20, 20, cardW, (SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE + 12) * textScale };
        SDL_SetRenderDrawColor(renderer, 15, 22, 32, 255);
        SDL_RenderFillRect(renderer, &card);
        SDL_SetRenderScale(renderer, textScale, textScale);
        SDL_SetRenderDrawColor(renderer, 100, 230, 140, 255);
        SDL_RenderDebugText(renderer, card.x / textScale + 12, card.y / textScale + 6, caption.c_str());
        SDL_SetRenderScale(renderer, 1.0f, 1.0f);
        SDL_RenderPresent(renderer);
        return true;
    };
    const int result = RunBenchmark(width, height, 25, 75, show);
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    return result;
}

int RunScreens(const Options& opt) {
    std::vector<std::unique_ptr<Screen>> screens;
    const char* envWindow = SDL_getenv("XSCREENSAVER_WINDOW");
    const long long windowId = opt.windowId ? opt.windowId : (envWindow ? std::strtoll(envWindow, nullptr, 0) : 0);
    const bool embedded = opt.xscreensaver && windowId != 0;
    if (embedded) {
        auto s = std::make_unique<Screen>();
        if (AdoptX11Window(*s, windowId)) screens.push_back(std::move(s));
    } else if (opt.windowed) {
        auto s = std::make_unique<Screen>();
        if (OpenScreen(*s, SDL_Rect{ 0, 0, 1280, 720 }, false, false, true)) screens.push_back(std::move(s));
    } else {
        ReconcileDisplays(screens);
    }
    if (screens.empty()) {
        std::fprintf(stderr, "no window: %s\n", SDL_GetError());
        return 1;
    }
    AssignWorkers(screens);
    const bool followDisplays = !embedded && !opt.windowed;

    // Only a standalone screensaver exits on input; XScreenSaver stops its module itself.
    const bool exitOnInput = !opt.windowed && !embedded;
    bool running = true;
    bool haveMouse = false;
    float mouseX = 0, mouseY = 0;
    uint64_t next = SDL_GetTicksNS();
    for (long frame = 0; running && (opt.frames < 0 || frame < opt.frames); ++frame) {
        SDL_Event e;
        bool displaysChanged = false;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_EVENT_DISPLAY_ADDED:
            case SDL_EVENT_DISPLAY_REMOVED:
            case SDL_EVENT_DISPLAY_MOVED:
            case SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED:
                displaysChanged = true;
                break;
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                running = false;
                break;
            case SDL_EVENT_KEY_DOWN:
                if (e.key.key == SDLK_F5) g_hud.visible = !g_hud.visible;
                else if (exitOnInput || e.key.key == SDLK_ESCAPE) running = false;
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
                if (exitOnInput) running = false;
                break;
            case SDL_EVENT_MOUSE_MOTION:
                // The first event only records where the pointer is; small jitter is ignored.
                if (!exitOnInput) break;
                if (!haveMouse) {
                    haveMouse = true;
                    mouseX = e.motion.x;
                    mouseY = e.motion.y;
                } else if (std::fabs(e.motion.x - mouseX) + std::fabs(e.motion.y - mouseY) > 10.0f) {
                    running = false;
                }
                break;
            default:
                break;
            }
        }

        if (displaysChanged && followDisplays) {
            ReconcileDisplays(screens);
            if (screens.empty()) break;
            haveMouse = false;  // windows moved under the pointer; that is not the user moving it
        }

        std::vector<Screen*> ready;
        for (auto& s : screens) {
            if (Resize(*s)) ready.push_back(s.get());
        }
        if (g_hud.visible) UpdateHud(static_cast<int>(screens.size()));
        for (Screen* s : ready) {
            if (s->worker) s->worker->Start([s] { DrawScreen(*s); });
        }
        for (Screen* s : ready) {
            if (!s->worker) DrawScreen(*s);
        }
        for (Screen* s : ready) {
            if (s->worker) s->worker->Wait();
            PresentScreen(*s);
        }

        next += FRAME_NS;
        const uint64_t now = SDL_GetTicksNS();
        if (next > now) SDL_DelayNS(next - now);
        else next = now;
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    Options opt;
    if (!ParseArgs(argc, argv, opt)) return 2;
    SeedRand(static_cast<uint32_t>(std::time(nullptr)));
    // Golden frames use the built-in defaults, never this machine's saved settings.
    if (opt.golden) return RunGolden(opt.golden, opt.update);
    LoadSettings();

    if (opt.xscreensaverConfig) {
        const std::string xml = XScreenSaverConfig();
        if (!opt.xscreensaverConfigFile) {
            std::fputs(xml.c_str(), stdout);
            return 0;
        }
        std::ofstream out(opt.xscreensaverConfigFile, std::ios::trunc);
        out << xml;
        return out ? 0 : 1;
    }
    const int benchW = opt.benchmark4k ? 3840 : 1920;
    const int benchH = opt.benchmark4k ? 2160 : 1080;
    if (opt.benchmark && !opt.benchmarkVisual) return RunBenchmark(benchW, benchH, 25, 75);
    if (!opt.config && !opt.benchmark && !ChooseModes(opt)) return 2;

    // Outside a Wayland session (X11 desktops, ssh -X, containers) go straight to X11: probing
    // Wayland there prints "XDG_RUNTIME_DIR is invalid" when that variable is unset. A
    // SDL_VIDEO_DRIVER environment variable still overrides this hint.
#ifdef __linux__
    const char* waylandDisplay = SDL_getenv("WAYLAND_DISPLAY");
    const char* x11Display = SDL_getenv("DISPLAY");
    const bool x11Only = x11Display && *x11Display && !(waylandDisplay && *waylandDisplay);
#else
    const bool x11Only = false;
#endif
    if (opt.xscreensaver || x11Only) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    int result = 0;
    if (opt.benchmark) result = RunVisualBenchmark(benchW, benchH);
    else if (opt.smoke) result = RunSmoke(opt.shotsDir);
    else if (opt.config) result = RunConfigScreen();
    else result = RunScreens(opt);
    SDL_Quit();
    return result;
}
