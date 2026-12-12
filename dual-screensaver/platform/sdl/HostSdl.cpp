// SDL3 host: runs the screensavers on Linux and macOS (and on Windows, for comparison with the
// Win32 host). One fullscreen window per display, rendered in parallel.
//
//   dualsaver [mode [mode2]] [--random] [--window] [--frames N]
//   dualsaver --xscreensaver          draw into $XSCREENSAVER_WINDOW (or -window-id ID)
//   dualsaver --xscreensaver-config [FILE]   write the XScreenSaver module description
//   dualsaver --config                settings screen
//   dualsaver --golden FILE [--update] | --benchmark [4k]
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
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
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

struct Screen {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    std::vector<uint32_t> pixels;
    int width = 0, height = 0;
    int mode = 0;
    bool needsPresent = false;
    bool redrawAll = true;
    ScreenData data;
    uint64_t lastFrameNs = 0;
    std::unique_ptr<RenderWorker> worker;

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
            if (hasValue && std::strcmp(argv[i + 1], "4k") == 0) {
                o.benchmark4k = true;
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
                "       dualsaver --golden FILE [--update] | --benchmark [4k] | --smoke [--shots DIR]\n");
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
    if (g_RandomMode) {
        std::vector<int> pool;
        const int count = ScreensaverRegistry::GetCount();
        for (int i = 0; i < count; ++i) {
            if (g_RandomPool & (1ULL << i)) pool.push_back(i);
        }
        if (pool.empty()) {
            for (int i = 0; i < count; ++i) pool.push_back(i);
        }
        g_ModePrimary = pool[Rand() % pool.size()];
        g_ModeSecondary = pool[Rand() % pool.size()];
    }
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
    SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (fullscreen) flags |= SDL_WINDOW_FULLSCREEN | SDL_WINDOW_BORDERLESS;
    else flags |= SDL_WINDOW_RESIZABLE;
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
    s.texture = SDL_CreateTexture(s.renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!s.texture) return false;
    SDL_SetTextureScaleMode(s.texture, SDL_SCALEMODE_NEAREST);
    s.width = w;
    s.height = h;
    s.pixels.assign(static_cast<size_t>(w) * h, 0xFF000000);
    s.data.fullRedraw = true;
    return true;
}

// Renders one frame into the screen's pixels. Touches only `s`, so screens render in parallel.
void DrawScreen(Screen& s) {
    const ScreensaverDef* def = ScreensaverRegistry::GetById(s.mode);
    const Frame frame{ s.pixels.data(), s.width, s.height, s.width };
    if (!def || !def->skipsClear) ClearFrame(frame, frame.Bounds());

    RenderContext ctx;
    ctx.data = &s.data;
    ctx.width = s.width;
    ctx.height = s.height;
    ctx.frame = frame;
    const FontMetrics fm = MeasureFont(s.data.termFont);
    if (fm.charWidth > 0 && fm.height > 0) {
        ctx.charWidth = fm.charWidth;
        ctx.charHeight = fm.height;
        ctx.termCols = s.width / fm.charWidth;
        ctx.termRows = s.height / fm.height;
    }
    const uint64_t now = SDL_GetTicksNS();
    ctx.deltaTime = s.lastFrameNs ? std::fmin(std::fmax(static_cast<float>(now - s.lastFrameNs) / 1e9f, 0.001f), 0.2f) : 0.033f;
    s.lastFrameNs = now;
    ctx.totalTime = static_cast<double>(NowMs() - s.data.startTime) / 1000.0;
    ctx.frameIndex = s.data.frameCounter;

    s.data.BeginFrameDamage();
    ScreensaverRegistry::Execute(s.mode, ctx);
    s.data.frameCounter++;
    s.redrawAll = s.data.dirtyAll || s.data.fullRedraw;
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
        int count = 0;
        SDL_DisplayID* displays = SDL_GetDisplays(&count);
        const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
        for (int i = 0; i < count; ++i) {
            SDL_Rect bounds{};
            if (!SDL_GetDisplayBounds(displays[i], &bounds)) continue;
            auto s = std::make_unique<Screen>();
            if (OpenScreen(*s, bounds, true, false, displays[i] == primary)) screens.push_back(std::move(s));
        }
        SDL_free(displays);
    }
    if (screens.empty()) {
        std::fprintf(stderr, "no window: %s\n", SDL_GetError());
        return 1;
    }
    // The first screen renders on this thread; every other one on its own worker.
    for (size_t i = 1; i < screens.size(); ++i) {
        const uint32_t seed = static_cast<uint32_t>(std::time(nullptr)) ^ (static_cast<uint32_t>(i) * 2654435761u);
        screens[i]->worker = std::make_unique<RenderWorker>(seed);
    }

    // Only a standalone screensaver exits on input; XScreenSaver stops its module itself.
    const bool exitOnInput = !opt.windowed && !embedded;
    bool running = true;
    bool haveMouse = false;
    float mouseX = 0, mouseY = 0;
    uint64_t next = SDL_GetTicksNS();
    for (long frame = 0; running && (opt.frames < 0 || frame < opt.frames); ++frame) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                running = false;
                break;
            case SDL_EVENT_KEY_DOWN:
                if (exitOnInput || e.key.key == SDLK_ESCAPE) running = false;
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

        std::vector<Screen*> ready;
        for (auto& s : screens) {
            if (Resize(*s)) ready.push_back(s.get());
        }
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
    if (opt.benchmark) return opt.benchmark4k ? RunBenchmark(3840, 2160, 25, 75) : RunBenchmark(1920, 1080, 25, 75);
    if (!opt.config && !ChooseModes(opt)) return 2;

    if (opt.xscreensaver) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    int result = 0;
    if (opt.smoke) result = RunSmoke(opt.shotsDir);
    else if (opt.config) result = RunConfigScreen();
    else result = RunScreens(opt);
    SDL_Quit();
    return result;
}
