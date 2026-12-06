# Cross-Platform Port: Windows, macOS, Linux

This document is the plan and the requirements for making DualSaver run on macOS and Linux
while Windows keeps working, performing and looking exactly as it does today.

It is written for developers and AI agents working on the repository. Read `AGENTS.md` first
for the current architecture.

---

## 1. Goals and non-goals

### Goals
1. **Windows unchanged.** Same savers, same look (pixel-identical frames for a fixed seed),
   same or better frame time and CPU use, same `/s` `/c` `/p` screensaver behavior.
2. **macOS and Linux** run every saver, at the same frame rate, from one shared code base.
3. **Real screensaver integration** on each OS where the OS allows it.
4. **Automated proof** on every commit: build, benchmark and golden-frame tests on all three OSes.

### Non-goals
- Pixel-identical text on macOS and Linux. Consolas is not available there (see §4.3).
- GPU usage in System Monitor on platforms without a public API for it.
- A screensaver plugin for GNOME, KDE or Wayland: those desktops offer no plugin hook (see §7.3).

---

## 2. Current state (what is Windows-only)

Measured on the code base as of the Rubik's cube commit (`d6defb5`).

| Area | Files | Size | Windows dependency |
|---|---|---|---|
| App shell | `dual-screensaver.cpp` | 731 lines | Window classes, message loop, timers, monitor enumeration, thread pool, `/s /c /p` handling |
| Config dialog | `ConfigUI.cpp`, `dual-screensaver.rc` | 1,557 lines | Win32 dialog controls |
| Settings | `Settings.cpp` | 89 lines | Registry `HKCU\Software\DualSaver` |
| Drawing utilities | `utils/PixelCanvas.cpp`, `utils/GlyphAtlas.cpp` | 580 lines | DIB sections, GDI font rasterization |
| Resources | `dual-screensaver.rc`, `Resource.h` | n/a | RCDATA (Bad Apple, embedded sources) |
| System Monitor | `renderers/RenderMonitor.cpp` | 431 lines | `NtQuerySystemInformation`, PDH, DXGI |
| Benchmark | `Benchmark.cpp` | 395 lines | GDI object counting, `HDC` back buffers |
| Heavy-GDI renderers | Tetris, Pac-Man, Space Invaders (+Legacy), Snake, Arkanoid, Asteroids, Pong, Sorting (+Legacy), Graph Algorithms, Bad Apple, Donut, DVD, Blank | ~11,000 lines | ~120 calls to `TextOut`, `DrawText`, pens, brushes, `Ellipse`, `Polygon` |
| Light-GDI renderers | Monitor, Nyan Cat, Source, Clock, Rubik, Grid, Matrix, Memory Dump, Pong (Legacy) | n/a | 1 call each: creating a font for `GlyphAtlas` |
| Portable already | ~19 other renderers, `utils/RubikCube.*`, `settings/*` | ~6,000+ lines | None beyond the `HDC` parameter |

**Estimate:** about 3,500 lines rewritten or new, about 150 small edits across 24 renderers,
and no change to game or simulation logic.

---

## 3. Target architecture

```text
+-------------------------------------------------------------+
|  Renderers (renderers/*.cpp)  - portable, draw into Frame   |
|  Simulation / solver code     - portable C++20              |
+-------------------------------------------------------------+
|  Core (portable)                                            |
|   Frame, Canvas, TextRenderer, ScreenData, Registry,        |
|   Settings store, Benchmark, damage tracking                |
+-------------------------------------------------------------+
|  Platform layer (one implementation per OS)                 |
|   Window/monitor/timer   Font backend   Resources   SysInfo |
+---------------+------------------+--------------------------+
| Windows host  | macOS host       | Linux host               |
| .scr / .exe   | .saver bundle    | XScreenSaver module      |
| (Win32 or     | (ScreenSaverView)| + standalone SDL app     |
|  SDL3)        | + SDL3 app       |                          |
+---------------+------------------+--------------------------+
```

Rules:
- Renderers never include `<windows.h>` and never receive an `HDC`.
- Everything OS-specific lives under `platform/<os>/`.
- The Windows host keeps the Win32 text backend (GDI + ClearType + Consolas), so Windows
  output stays pixel-identical.

### 3.1 Proposed directory layout

```text
dual-screensaver/
├── core/            Frame, Canvas, TextRenderer interface, ScreenData, Registry, settings store
├── renderers/       unchanged location, now portable
├── settings/        unchanged
├── utils/           portable helpers (Perlin, RubikCube, ...)
├── platform/
│   ├── win32/       Win32 host, GDI font backend, registry settings, RCDATA, PDH/NtQuery sysinfo
│   ├── sdl/         SDL3 host shared by macOS and Linux standalone apps
│   ├── macos/       ScreenSaverView wrapper, sysctl/host_statistics sysinfo
│   └── linux/       XScreenSaver wrapper, /proc sysinfo
├── assets/fonts/    bundled open-licensed monospace font (non-Windows)
└── tests/           golden frames, solver tests
CMakeLists.txt       replaces the vcxproj as the source of truth (VS opens it natively)
```

---

## 4. Core interfaces

### 4.1 Frame (replaces `HDC` for renderers)

```cpp
struct Frame {
    uint32_t* px;     // 0xAARRGGBB, top-down
    int width, height;
    int stride;       // in pixels
    bool persistent;  // true when last frame's pixels are still there (skipsClear savers)
};

// New renderer signature
void RenderX(Frame& frame, ScreenData* data);
```

- `PixelCanvas` becomes a thin view over `Frame` with the same methods (`Row`, `FillRect`, `Clear`, `IsDirect`).
- `TrailBuffer` keeps its tile logic; `PresentAndFade` copies into `Frame` instead of an `HDC`.
- Damage tracking (`BeginFrameDamage`, `MarkClean`, `MarkDirty`) stays exactly as it is. Hosts
  must honor it (§6.2).

### 4.2 Canvas drawing primitives (replace GDI shapes)

Implement in `core/Canvas.cpp`, in software, matching GDI's rasterization rules so Windows
golden frames stay identical:

| GDI call today | Canvas replacement | Exactness requirement |
|---|---|---|
| `FillRect` | `canvas.FillRect` | exact |
| `MoveToEx` / `LineTo` with pen width 1 | `canvas.Line` (Bresenham, end point excluded like GDI) | exact |
| Pen width > 1 | `canvas.ThickLine` | ±1 px allowed, record in golden tolerances |
| `Ellipse` | `canvas.Ellipse` (GDI's bounding-box convention, right/bottom exclusive) | ±1 px on the edge |
| `Polygon` | `canvas.FillPolygon` (scanline, same as `FillConvex` in `RenderRubik.cpp`) | ±1 px on the edge |
| `Rectangle` with pen | `canvas.Rect` | exact |

### 4.3 Text rendering

```cpp
class TextRenderer {
public:
    virtual void SetFont(int pixelHeight, bool bold) = 0;
    virtual int CharWidth() const = 0;
    virtual int CharHeight() const = 0;
    virtual void Draw(Frame& f, int x, int y, std::string_view text, uint32_t rgb) = 0;
};
```

Backends:

| Backend | Used on | Font | Look |
|---|---|---|---|
| `GdiTextRenderer` (current `GlyphAtlas` path) | Windows | Consolas, ClearType | **identical to today** |
| `TrueTypeTextRenderer` (stb_truetype, cached glyph atlas) | macOS, Linux; optional on Windows | Bundled Cascadia Mono (SIL OFL 1.1) | grayscale antialiasing, glyph shapes differ slightly from Consolas |

Requirements:
- Consolas must **not** be bundled: its license does not allow redistribution.
- The bundled font must cover ASCII 32–126, the box-drawing block U+2500–U+257F (Pipes) and
  block elements U+2580–U+259F.
- Glyphs are rasterized once per size into an atlas; never rasterize per frame.
- Cell width/height ratio must stay close to Consolas (≈0.55) so ASCII art keeps its shape.
  Cascadia Mono is ≈0.55, JetBrains Mono ≈0.60 (fallback choice).
- A setting `TextBackend = auto | gdi | truetype` lets Windows users opt into the portable look.

### 4.4 Settings store

- Interface `ISettingsStore { bool Load(name, value&); void Save(name, value); }`.
- Windows: registry (unchanged keys, so existing users keep their settings).
- macOS: `~/Library/Preferences/com.dualsaver.plist` through `NSUserDefaults`, or JSON in
  `~/Library/Application Support/DualSaver/settings.json`.
- Linux: `$XDG_CONFIG_HOME/dualsaver/settings.ini` (default `~/.config/dualsaver/settings.ini`).
- `SettingItem` definitions in `settings/*.cpp` do not change.

### 4.5 Resources

- Replace RCDATA with a CMake step that turns files into C++ byte arrays (`cmake/embed.cmake`),
  or C++23 `#embed` once all three compilers support it.
- Applies to `assets/bad_apple.bin` and the 43 embedded renderer sources used by Scrolling Source Code.

### 4.6 System information (System Monitor)

```cpp
struct SysSnapshot { std::vector<float> corePct; uint64_t memUsed, memTotal;
                     std::optional<float> gpuPct; std::optional<uint64_t> vramUsed, vramTotal;
                     std::string gpuName; std::vector<ProcInfo> top; double uptimeSec; };
bool ReadSysSnapshot(SysSnapshot& out);
```

| Data | Windows (today) | Linux | macOS |
|---|---|---|---|
| Per-core CPU | `NtQuerySystemInformation` | `/proc/stat` | `host_processor_info` |
| Memory | `GlobalMemoryStatusEx` | `/proc/meminfo` | `host_statistics64` + `sysctl hw.memsize` |
| Processes | `SystemProcessInformation` | `/proc/<pid>/stat`, `/proc/<pid>/status` | `proc_listpids` + `proc_pidinfo` |
| GPU % | PDH GPU Engine counters | `/sys/class/drm/card*/device/gpu_busy_percent` (AMD), else hidden | hidden (no public API) |
| VRAM / GPU name | DXGI | `/sys/class/drm` where available | `IOKit` name only |

Rows the platform cannot provide are hidden, not shown as zero.

---

## 5. Migration steps

Every step ends with: Windows build green, `--benchmark` 100% PASS with 0 GDI leaks, golden
frames unchanged (or changed only within the documented tolerance).

### Step 0: Safety net (Windows only) — done
1. `utils/Random.h`: `Rand()`, `SeedRand()`, `RandSeed()` and `DS_RAND_MAX` replace `rand()`,
   `srand()` and `RAND_MAX`. Same algorithm and range as the MSVC runtime, one state per thread
   like the MSVC runtime, so live behavior on Windows is unchanged, and identical on every OS.
   Every `std::random_device` seed was replaced with `RandSeed()`.
2. `utils/Clock.h`: `NowMs()` / `NowMs32()` replace `GetTickCount64()` / `GetTickCount()` in
   renderers. `SetTestClock()` freezes it for tests (live it is still `GetTickCount64` on Windows).
3. `--golden <file> [--update]`: every saver renders 90 frames at 1280x720 with seed 1 and the
   clock advancing exactly 33 ms per frame; frames 1, 30 and 90 are hashed (FNV-1a of RGB).
   Hashes live in `tests/golden/windows.txt` (a few KB instead of hundreds of MB of PNGs).
   A mismatching frame is written to `golden_diff/<mode>_<frame>.bmp` for inspection.
   `just golden` checks, `just golden-update` regenerates.
4. Odometer Clock (11) and System Monitor (41) are skipped: they show wall-clock time and live
   system data, so they cannot have fixed frames.
5. Still to add: `tests/rubik_solver_test.cpp` as a CTest target (comes with the CMake step).

### Step 1: CMake build — done
1. `CMakeLists.txt` + `CMakePresets.json` (Ninja; presets `windows-release`, `windows-debug`,
   `linux-release`, `macos-release`). The Windows target uses the same flags, source order and
   linker settings as the vcxproj (`/O2 /Oi /Gy /fp:fast /GL /Zc:inline`, `/LTCG:incremental
   /OPT:REF /OPT:ICF`, static runtime, delay-loaded gdiplus/dwmapi). Source and link order
   matter: with `/fp:fast` and LTCG they changed Perlin Flow Field and Curl Noise frames until
   they matched the vcxproj.
2. The CMake executable passes `--golden tests/golden/windows.txt` (pixel-identical) and the
   benchmark at the same speed as the vcxproj build.
3. CTest runs `rubik_solver` (2,000 scrambles) and `golden_frames`. Portable code
   (`RubikCube`, `Clock`) builds as the `dualsaver_portable` library on every OS.
4. `just cmake-build` / `just cmake-test`. The vcxproj stays for now; remove it once all work
   happens through CMake (Visual Studio opens the CMake folder directly).

### Step 2: Frame and Canvas (Windows only) — done
1. `utils/Frame.h` defines `Frame` and `IRect`. `PixelCanvas`, `TrailBuffer` and the present/fade
   helpers in `utils/PixelCanvas.*` work on a `Frame` and no longer include `windows.h`.
2. Windows-only back-buffer code moved to `utils/BackBuffer.*` (`CreateBackBuffer`,
   `FrameFromDC`). Hosts put the frame in `RenderContext::frame`; `ScreensaverRegistry::Execute`
   calls `GdiFlush()` first so queued GDI fills land before pixels are written.
3. Portable signature `void Render(const Frame&, ScreenData*)` registered with `WRAP_FRAME`.
   22 pixel renderers use it, plus Graph Algorithms through `ctx.frame`. Renderers that still
   draw text with GDI call `FrameFromDC(memDC)` at the point where they start writing pixels.
4. Golden frames unchanged, benchmark 44/44 PASS with 0 GDI leaks.

### Step 3: Replace GDI shapes and text in renderers (Windows only) — done
1. Fonts are described by `FontSpec` (`utils/Font.h`), which maps one to one onto `CreateFont`
   in `utils/FontGdi.cpp`. `MeasureFont`, `MeasureText`, `MeasureTextBlock` and
   `GlyphAtlas::Build(FontSpec)` are the only text functions with a GDI backend; drawing
   (`GlyphAtlas::Draw/DrawString`) is portable. `ScreenData::termFont` is the shared terminal font.
2. All 44 renderers use `WRAP_FRAME`; `WRAP_LEGACY` is gone. No renderer calls GDI.
3. Atlas text matches GDI's except where GDI blends a whole string at once. Five golden hashes
   changed on purpose:
   - DVD (7) and Sorting Legacy (33): ±1 rounding on a few hundred edge pixels.
   - Blank (4): ±1 rounding, plus a ClearType fringe on 61 underscore pixels where neighbouring
     glyphs overlap (the atlas keeps the brighter value).
   - Donut (0): the golden harness never set the DC background to black, so the old opaque
     `TextOut` drew white cells. The new frame matches what the real host shows.
   - Scrolling Source Code (40): it displays the renderer sources, which changed.
4. Still to do in Step 4: `framework.h` and `ScreenData.h` still pull in `windows.h`
   (`HFONT`, back-buffer handles), so renderers do not compile without it yet. The CI grep
   check for `windows.h` in `renderers/` comes with that split.

### Step 4: Portable services — done
Done so far:
- `ScreenData.h` is portable. Window handles, the back buffer, Direct3D and HUD state moved to
  `HostScreen` (`HostScreen.h`, derived from `ScreenData`), which only the hosts use.
  `RenderContext` no longer carries an `HDC` or `RECT`.
- Renderers and settings no longer include `framework.h`. Win32 types became standard ones
  (`uint32_t`, `uint64_t`, `IPoint`), `min`/`max` macros became `std::min`/`std::max`,
  `sprintf_s`/`strcpy_s` became `snprintf`, and palettes written with `RGB()` use
  `ColorRef`/`RgbRef` from `utils/Color.h` (same `0x00BBGGRR` layout). `RgbRef` is a function, so
  calls with several `Rand()` arguments draw them into locals first to keep MSVC's old
  left-to-right order (see Bonsai's `RandomRef`).
- Local time comes from `NowLocal()` in `utils/Clock.h`.
- Resources: `utils/Assets.h` (`BadAppleAsset`, `RendererSourceAsset`, `ExecutableDir`). On
  Windows `utils/AssetsWin32.cpp` still reads the RCDATA resources, so the Visual Studio build is
  unchanged; other platforms will supply the same functions from CMake-generated arrays (§4.5).
- System Monitor: `utils/SysInfo.h` (`SysSampler`, `SysReadings`) with the Windows code in
  `utils/SysInfoWin32.cpp`. Linux and macOS backends follow §4.6.
- CMake target `dualsaver_core_check` compiles every renderer, every setting and the portable
  utils. On Windows it force-includes `tests/no_windows.h`, which turns `<windows.h>` into
  nothing, so any Win32 use in portable code is a compile error.

- Settings: `utils/SettingsStore.h`. `Settings.cpp` is portable and reads and writes raw 32/64-bit
  values through it. Windows uses the registry (`utils/SettingsStoreWin32.cpp`, same key and
  value layout, so existing settings keep working); `utils/SettingsStoreIni.cpp` is the file
  store for Linux and macOS, covered by the `settings_store` CTest test.

- Linux and macOS backends (CMake target `dualsaver_platform`, built only off Windows):
  - Assets: `cmake/EmbedAssets.cmake` generates `AssetsEmbedded.h/.cpp`, which pull in
    `bad_apple.bin` and the renderer sources with `.incbin`. The source list is read from
    `RenderSource.cpp`, so indices match the Windows resources. `utils/AssetsPosix.cpp` serves them.
  - Settings: `utils/SettingsStorePosix.cpp` opens the INI file at
    `$XDG_CONFIG_HOME/dualsaver/settings.ini` (Linux) or
    `~/Library/Application Support/DualSaver/settings.ini` (macOS).
  - System Monitor: `utils/SysInfoLinux.cpp` (`/proc`, amdgpu sysfs for GPU load) and
    `utils/SysInfoMac.cpp` (Mach host statistics, libproc; no GPU load).
  - CTest test `platform_services` checks all three.
  - The Visual Studio project and the Windows CMake build skip `*Posix.cpp`, `*Linux.cpp`, `*Mac.cpp`.

### Step 5: SDL3 host — done
- `platform/sdl/HostSdl.cpp` builds as `dualsaver` (CMake option `DUALSAVER_SDL`: on by default
  off Windows; on Windows it builds `DualSaver-sdl.exe` for comparison). It uses an installed SDL3,
  otherwise fetches `release-3.4.22`.
  - `dualsaver [mode [mode2]] [--random] [--window] [--frames N]`: one fullscreen window per
    display (primary gets `mode`, others `mode2`), or one 1280x720 window. Without modes it uses the
    saved settings and random pool. Paced to 30 FPS; key, click or mouse movement exits.
  - Every display after the first renders on its own worker thread (per-thread `Rand()` state is
    kept between frames); uploads and presents stay on the main thread.
  - Only dirty rects are uploaded with `SDL_UpdateTexture`; nothing is presented when a
    `skipsClear` saver left nothing dirty.
  - `--golden FILE [--update]` and `--benchmark [4k]` (`platform/sdl/Harness.cpp`) render headless
    exactly like `Benchmark.cpp`. `--smoke [--shots DIR]` renders every mode in a hidden window.
- Text: `utils/FontPosix.cpp` implements `Font.h` and `GlyphAtlas::Build` with stb_truetype over
  the bundled DejaVu Sans Mono (`assets/fonts`, Bitstream Vera license), embedded like the other
  assets. `DUALSAVER_FONT` / `DUALSAVER_FONT_BOLD` override the files.
- Tests: `sdl_smoke` everywhere; `sdl_golden` on Windows checks `DualSaver-sdl` against
  `tests/golden/windows.txt` (it matches the Win32 host exactly), on Linux against
  `tests/golden/linux.txt`. macOS has no golden file (different libm), only the smoke test.

### Step 6: Linux — done (AppImage pending)
1. Text, sysinfo and the standalone app (`dualsaver <alias>`, `--benchmark`, `--golden`) come from
   Steps 4 and 5.
2. XScreenSaver: the same binary is the module. With `--xscreensaver` it draws into
   `$XSCREENSAVER_WINDOW` (or `-window-id ID`) through SDL's X11 driver, ignores input and accepts
   the standard module options (`-root`, `-visual`, `-fps`, ...). `--xscreensaver-config [FILE]`
   writes the module description (`dualsaver.xml`) from the registry, so the mode list in
   `xscreensaver-settings` always matches the build. Checked under Xvfb with both ways of passing
   the window.
3. Packages: `cpack` builds `.deb`, `.rpm` and `.tar.gz` installing `/usr/bin/dualsaver`, the module
   link `/usr/libexec/xscreensaver/dualsaver`, `/usr/share/xscreensaver/config/dualsaver.xml`,
   desktop entries for the app and its settings, and the icon (`packaging/dualsaver.png`).
4. Still to do: AppImage (linuxdeploy) for distributions without packages.
5. Wayland desktops without XScreenSaver run the standalone app from an idle tool, e.g.
   `swayidle -w timeout 300 'dualsaver'`.

### Step 7: macOS — written, first built by CI
1. Sysinfo: `utils/SysInfoMac.cpp` (Step 4).
2. `DualSaver.app`: the SDL app as a bundle (`MACOSX_BUNDLE`, icon `packaging/macos/DualSaver.icns`).
   CI builds it universal (`CMAKE_OSX_ARCHITECTURES=arm64;x86_64`, macOS 12+).
3. `DualSaver.saver` (target `DualSaverSaver`): `platform/macos/DualSaverView.mm`, a
   `ScreenSaverView` per display that renders at the view's logical size and draws the frame as a
   `CGImage` (nearest-neighbor scaling on Retina). It redraws only when the saver changed something,
   frees its state in `stopAnimation` (legacyScreenSaver keeps views alive), and shares settings with
   the app. `configureSheet` picks the main/other display savers and random mode.
4. CI ad-hoc signs both bundles and ships them in `DualSaver-macOS.dmg`. Still to do: Developer ID
   signing and notarization (`notarytool`), which need Apple credentials as repository secrets;
   per-saver settings inside the sheet (today they are changed with `open -a DualSaver --args --config`).

### Step 8: Config UI — done
1. Windows keeps its Win32 dialog. Linux (and `DualSaver-sdl` on Windows) use `dualsaver --config`
   (`platform/sdl/ConfigScreen.cpp`): a keyboard-driven window drawn with the glyph atlas, built
   from the same `SettingItem` lists. It picks the primary and other-screen modes, toggles random
   mode and edits the settings of the chosen savers; Enter saves through `SaveSettings()`.
   No extra UI library is needed.
2. On macOS the `.saver` shows a native settings sheet (Step 7).

---

## 6. Requirements per OS

### 6.1 Windows (must not regress)
| Requirement | How it is checked |
|---|---|
| Golden frames pixel-identical to the Step 0 baseline (text savers included) | `--golden` in CI |
| Frame time per saver within +5% of baseline at 1080p and 4K | benchmark diff in CI |
| 0 GDI leaks | benchmark |
| `/s`, `/c`, `/p <hwnd>` behave as today | manual checklist before release |
| Existing registry settings still load | unit test reading a fixture `.reg` |
| Idle savers (Blank, Clock) stay under 1% of one core on two monitors | manual check with Task Manager |

### 6.2 All hosts
- Honor damage tracking: when a frame is marked clean, upload and present nothing.
- 30 FPS pacing with a high-resolution timer; no busy waiting.
- Exit on mouse move beyond a small threshold, key press or click (screensaver mode only).
- Per-monitor state isolation exactly as `ScreenData::GetCustomState` provides today.

### 6.3 macOS
- macOS 12+; universal binary.
- `.saver` installs to `~/Library/Screen Savers` and works in System Settings preview and on idle.
- Signed and notarized builds for release.
- Known risk: since macOS 14, third-party savers run inside `legacyScreenSaver`, which has bugs
  (instances not released, stale previews). Each `ScreenSaverView` must stop its timers in
  `stopAnimation` and release all state, and the release checklist includes a 30-minute idle soak test.

### 6.4 Linux
- X11 with XScreenSaver: module listed in `xscreensaver-settings`, preview and fullscreen both work.
- Wayland and GNOME/KDE without XScreenSaver: standalone fullscreen app, started manually or by an
  idle tool (`swayidle -w timeout 300 'dualsaver --screensaver'`). Document this, do not fake integration.
- No root needed for the standalone app; packages may install the module system-wide.

---

## 7. Testing

### 7.1 Test types
| Test | What it proves | Runs on |
|---|---|---|
| **Build** | compiles with MSVC, clang (macOS), gcc + clang (Linux) | all |
| **Benchmark** (`--benchmark`, `--benchmark 4k`) | no crash, frame time, memory, GDI leaks (Windows) | all, headless |
| **Golden frames** (`--golden`) | look is unchanged | all, headless |
| **Solver test** | Rubik solver always solves | all |
| **Unit tests** (settings store, resource embedding, sysinfo parsers with fixture files) | services work per OS | all |
| **Header check** | no `windows.h` in `renderers/`, `core/`, `utils/` | Linux job |
| **Manual release checklist** | real screensaver integration | per OS before release |

### 7.2 Golden-frame rules
- Baseline is generated on Windows with the GDI text backend: `tests/golden/windows.txt`.
- Windows-vs-Windows comparison is an exact hash match.
- macOS and Linux use the TrueType backend, so text savers get their own baseline:
  `tests/golden/truetype.txt`. Pixel savers must hash-match the Windows baseline on every OS.
- If cross-OS floating-point differences make exact hashes impossible for some pixel savers,
  store downscaled PNGs for those savers only and compare with a tolerance (per-pixel max
  channel difference ≤ 2, ≤ 0.1% of pixels differing).
- `--golden --update` regenerates; a PR that changes goldens must say why in its description.

### 7.3 Testing without owning every OS
| OS | Local option | Automated option |
|---|---|---|
| Windows | your PC | GitHub Actions `windows-latest` |
| Linux | WSL2 with WSLg (Windows 11 shows Linux GUI windows); VirtualBox/Hyper-V Ubuntu for XScreenSaver | GitHub Actions `ubuntu-latest` (headless with `xvfb-run` for SDL smoke tests) |
| macOS | a real Mac, or a rented cloud Mac (MacinCloud, AWS EC2 Mac) for visual checks | GitHub Actions `macos-latest` (Apple Silicon) |

macOS cannot legally run in a VM on non-Apple hardware, so CI is the main macOS test bed.

### 7.4 Manual release checklist
- [ ] Windows: install `.scr`, preview in Screen Saver Settings, `/c` dialog, idle start, two monitors with different savers.
- [ ] macOS: install `.saver`, System Settings preview, idle start, settings sheet, 30-minute soak, sleep/wake.
- [ ] Linux X11: module shows in `xscreensaver-settings`, preview, idle start, lock screen.
- [ ] Linux Wayland: standalone fullscreen app on all monitors, exit on input.
- [ ] System Monitor shows real numbers on each OS and hides unsupported rows.
- [ ] CPU check: Blank and Clock under 1% of one core on each OS.

---

## 8. CI/CD (GitHub Actions)

`.github/workflows/ci.yml`:

```yaml
name: ci
on: [push, pull_request]

jobs:
  build-test:
    strategy:
      fail-fast: false
      matrix:
        include:
          - os: windows-latest
            preset: windows-release
            golden: windows
          - os: ubuntu-latest
            preset: linux-release
            golden: truetype
          - os: macos-latest
            preset: macos-release
            golden: truetype
    runs-on: ${{ matrix.os }}
    steps:
      - uses: actions/checkout@v4

      - name: Install Linux dependencies
        if: runner.os == 'Linux'
        run: sudo apt-get update && sudo apt-get install -y libx11-dev libxext-dev libgl1-mesa-dev xvfb ninja-build

      - name: Configure
        run: cmake --preset ${{ matrix.preset }}

      - name: Build
        run: cmake --build --preset ${{ matrix.preset }}

      - name: Unit and solver tests
        run: ctest --preset ${{ matrix.preset }} --output-on-failure

      - name: Benchmark 1080p
        run: ./build/${{ matrix.preset }}/dualsaver --benchmark

      - name: Benchmark 4K
        run: ./build/${{ matrix.preset }}/dualsaver --benchmark 4k

      - name: Golden frames
        run: ./build/${{ matrix.preset }}/dualsaver --golden tests/golden/${{ matrix.golden }}.txt

      - name: No Windows headers in portable code
        if: runner.os == 'Linux'
        run: "! grep -rl 'windows.h' dual-screensaver/renderers dual-screensaver/core dual-screensaver/utils"

      - uses: actions/upload-artifact@v4
        if: always()
        with:
          name: reports-${{ matrix.os }}
          path: |
            benchmark_report.txt
            golden_diff/
```

Performance regression gate: a small script compares each saver's average frame time with the
last `main` run (stored as an artifact) and fails the job when any saver is more than 10% slower
on the same runner type. Shared runners are noisy, so use the median of three benchmark runs.

`.github/workflows/release.yml` (on tag `v*`):

| Job | Output |
|---|---|
| Windows | `DualScreenSaver.scr`, `DualScreenSaver.exe`, optional MSI; Authenticode signing if a certificate is available |
| macOS | `DualSaver.saver` + `DualSaver.app` in a signed, notarized `.dmg` |
| Linux | `DualSaver-x86_64.AppImage`, `.deb`, `.rpm` with the XScreenSaver module |

Secrets needed: Apple Developer ID certificate + notarization credentials, optional Windows
code-signing certificate. Store them as GitHub encrypted secrets, never in the repository.

---

## 9. Performance requirements

| Rule | Why |
|---|---|
| Upload only dirty rects; skip present on clean frames | keeps idle savers near 0% CPU |
| GPU nearest-neighbor scaling of virtual-resolution savers | cheaper than `StretchDIBits`, same chunky look |
| Glyph atlas per font size, never per-frame rasterization | text savers stay as fast as today |
| macOS renders at logical resolution | Retina would quadruple pixel work |
| Linux XScreenSaver blits through XShm or GL | plain `XPutImage` costs milliseconds at 4K |
| One render job per monitor on a thread pool | matches today's parallel multi-monitor rendering |

Expected outcome: Windows same or slightly faster, Linux about equal, macOS equal on Apple Silicon.

---

## 10. Definition of done

- [ ] All 44 savers run on Windows, macOS and Linux from one code base.
- [ ] Windows golden frames are identical to the Step 0 baseline; Windows benchmark within +5%.
- [ ] macOS and Linux pass benchmark and golden tests in CI.
- [ ] `.scr`, `.saver` and XScreenSaver module install and work per the release checklist.
- [ ] No `windows.h` outside `platform/win32/`.
- [ ] `README.md` documents installation per OS; `AGENTS.md` documents the new renderer signature
      and the rule that renderers draw only through `Frame`, `Canvas` and `TextRenderer`.
