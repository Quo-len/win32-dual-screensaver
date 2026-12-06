// SDL3 host: runs the screensavers on Linux and macOS (and on Windows, for comparison with the
// Win32 host). One fullscreen window per display, or one window with --window.
//
//   dualsaver [mode [mode2]] [--window] [--frames N]
//   dualsaver --smoke [--shots DIR]   renders a few frames of every mode in a hidden window,
//                                     optionally saving each mode's last frame as DIR/<mode>.png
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
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr uint64_t FRAME_NS = 1'000'000'000ull / 30;

struct Options {
    const char* modes[2] = { nullptr, nullptr };
    int modeCount = 0;
    bool windowed = false;
    bool smoke = false;
    long frames = -1;  // < 0: run until input
    const char* shotsDir = nullptr;
};

struct Screen {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    std::vector<uint32_t> pixels;
    int width = 0, height = 0;
    int mode = 0;
    ScreenData data;
    uint64_t lastFrameNs = 0;

    ~Screen() {
        if (texture) SDL_DestroyTexture(texture);
        if (renderer) SDL_DestroyRenderer(renderer);
        if (window) SDL_DestroyWindow(window);
    }
};

bool ParseArgs(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--window") == 0) {
            o.windowed = true;
        } else if (std::strcmp(argv[i], "--smoke") == 0) {
            o.smoke = true;
        } else if (std::strcmp(argv[i], "--shots") == 0 && i + 1 < argc) {
            o.shotsDir = argv[++i];
        } else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            o.frames = std::strtol(argv[++i], nullptr, 10);
        } else if (argv[i][0] != '-' && o.modeCount < 2) {
            o.modes[o.modeCount++] = argv[i];
        } else {
            std::fprintf(stderr, "usage: dualsaver [mode [mode2]] [--window] [--frames N] | --smoke [--shots DIR]\n");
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

bool OpenScreen(Screen& s, const SDL_Rect& bounds, bool fullscreen, bool hidden, bool primary) {
    SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (fullscreen) flags |= SDL_WINDOW_FULLSCREEN | SDL_WINDOW_BORDERLESS;
    else flags |= SDL_WINDOW_RESIZABLE;
    if (hidden) flags |= SDL_WINDOW_HIDDEN;
    s.window = SDL_CreateWindow("DualSaver", bounds.w, bounds.h, flags);
    if (!s.window) return false;
    if (fullscreen) SDL_SetWindowPosition(s.window, bounds.x, bounds.y);
    s.renderer = SDL_CreateRenderer(s.window, nullptr);
    if (!s.renderer) return false;
    SDL_SetRenderVSync(s.renderer, 0);
    s.data.isPrimary = primary;
    s.data.startTime = NowMs();
    s.data.termFont = TerminalFont(g_TextSize);
    s.mode = primary ? g_ModePrimary : g_ModeSecondary;
    if (fullscreen) SDL_HideCursor();
    return true;
}

// Matches the back buffer and texture to the window's size in pixels.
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

void RenderScreen(Screen& s) {
    if (!Resize(s)) return;
    const ScreensaverDef* def = ScreensaverRegistry::GetById(s.mode);
    const Frame frame{ s.pixels.data(), s.width, s.height, s.width };
    if (!def || !def->skipsClear) ClearFrame(frame, IRect{ 0, 0, s.width, s.height });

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
    const bool redrawAll = s.data.dirtyAll || s.data.fullRedraw;
    s.data.fullRedraw = false;

    // Upload only what changed; when nothing did, skip presenting entirely.
    const int pitch = s.width * static_cast<int>(sizeof(uint32_t));
    if (redrawAll) {
        SDL_UpdateTexture(s.texture, nullptr, s.pixels.data(), pitch);
    } else {
        if (s.data.dirtyRects.empty()) return;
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

// Renders `frames` frames of every registered mode into one hidden window.
int RunSmoke(const char* shotsDir) {
    Screen s;
    if (!OpenScreen(s, SDL_Rect{ 0, 0, 640, 360 }, false, true, true)) {
        std::fprintf(stderr, "smoke: %s\n", SDL_GetError());
        return 1;
    }
    for (const ScreensaverDef& def : ScreensaverRegistry::GetAll()) {
        s.mode = def.id;
        s.data = ScreenData{};
        s.data.isPrimary = true;
        s.data.startTime = NowMs();
        s.data.termFont = TerminalFont(g_TextSize);
        s.lastFrameNs = 0;
        for (int i = 0; i < (shotsDir ? 45 : 8); ++i) RenderScreen(s);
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

} // namespace

int main(int argc, char** argv) {
    Options opt;
    if (!ParseArgs(argc, argv, opt)) return 2;
    SeedRand(static_cast<uint32_t>(std::time(nullptr)));
    LoadSettings();
    if (!ChooseModes(opt)) return 2;

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    if (opt.smoke) {
        const int result = RunSmoke(opt.shotsDir);
        SDL_Quit();
        return result;
    }

    std::vector<std::unique_ptr<Screen>> screens;
    if (opt.windowed) {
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
        SDL_Quit();
        return 1;
    }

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
                if (!opt.windowed || e.key.key == SDLK_ESCAPE) running = false;
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
                if (!opt.windowed) running = false;
                break;
            case SDL_EVENT_MOUSE_MOTION:
                // The first event only records where the pointer is; small jitter is ignored.
                if (opt.windowed) break;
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
        for (auto& s : screens) RenderScreen(*s);

        next += FRAME_NS;
        const uint64_t now = SDL_GetTicksNS();
        if (next > now) SDL_DelayNS(next - now);
        else next = now;
    }

    screens.clear();
    SDL_Quit();
    return 0;
}
