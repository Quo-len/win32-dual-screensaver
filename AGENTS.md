# AGENTS.md — Guide for AI Agents and Developers Working on DualSaver

DualSaver is a multi-monitor screensaver with 44 modes. It runs on Windows (Win32 app) and on
Linux and macOS (SDL3 app, XScreenSaver module, macOS `.saver`). This file says
where code goes, which rules it must follow, and how to prove a change works.

---

## 1. Hard Rules

Break any of these and the change is wrong, even if it builds.

1. **Renderers are portable.** Nothing under `renderers/`, `settings/` or the portable `utils/`
   files may include `<windows.h>` or call Win32, GDI, GDI+ or D3D. The CMake target
   `dualsaver_core_check` enforces this: on Windows it force-includes `tests/no_windows.h`,
   which empties `<windows.h>`, and on Linux/macOS it simply has no Windows headers.
2. **Windows output must stay pixel-identical.** The golden test hashes frames for every mode.
   Change hashes only for an intended visual change, and say so in the commit.
3. **Randomness and time go through the project helpers:** `Rand()` / `SeedRand()`
   (`utils/Random.h`), `NowMs()` and `NowLocal()` (`utils/Clock.h`). Never `rand()`,
   `std::random_device`, `GetTickCount` or `time()`; they break golden determinism.
4. **Never put two `Rand()` calls in one function call's arguments**, e.g.
   `Make(Rand() % 4, Rand() % 4)`. Argument evaluation order is unspecified (MSVC goes
   right to left, GCC/Clang may differ), so frames change by compiler. Draw into named
   locals first, or use a helper that draws in a fixed order (like `RandomRef` in
   `RenderBonsai.cpp`).
5. **No mutable global state in renderers.** Keep per-monitor state in a struct fetched with
   `data->GetCustomState<T>(ID)` (see §3.2).
6. **Aspect-ratio independence.** Compute layout from the runtime `width` / `height`; never
   assume 1920x1080 or 16:9.
7. **Performance:** benchmark avg frame time < 10 ms at 1080p, 0 GDI leaks, RAM typically < 25 MB.
8. **No dead code:** no unused includes, commented-out blocks or debug prints.
9. **Never commit `temp/`** (local previews) or build output (`x64/`, `build/`, `golden_diff/`,
   `benchmark_report.txt`).

---

## 2. Repository Layout

```text
dual-screensaver/                 # app sources
├── renderers/Render*.cpp         # one file per screensaver (portable)
├── settings/*Settings.h/.cpp     # per-saver settings tables (portable)
├── settings/SettingsModel.h/.cpp # what both settings windows show: catalog, value helpers, Cancel snapshot
├── utils/                        # shared code, see §3.4 for which files are portable
├── assets/                       # embedded data (bad_apple.bin, headers, icons)
├── dual-screensaver.cpp          # Win32 entry point: command line, picks what to run
├── host/                         # Win32 host: monitor windows, frame loop, window proc, F5 HUD
├── platform/sdl/HostSdl.cpp      # SDL3 host: the Linux/macOS app `dualsaver`, displays, F5 HUD, visual benchmark
├── platform/sdl/ConfigScreen*.cpp # SDL settings window, same layout and split as config/; painted with UiDraw.*
├── HostScreen.h                  # Win32-only per-monitor state (HostScreen : ScreenData)
├── ScreenData.h                  # portable per-monitor state + custom state cache
├── ScreensaverRegistry.h/.cpp    # REGISTER_SCREENSAVER, aliases, dispatch (portable)
├── Settings.h/.cpp               # loads/saves all settings through SettingsStore (portable)
├── ConfigUI.h                    # Win32 settings window entry point
├── config/                       # Win32 settings window: theme, preview, widgets, paint, window proc
├── Benchmark.h/.cpp              # headless benchmark and golden-frame harness (Win32)
├── dual-screensaver.rc           # Win32 resources (UTF-16 LE!): dialogs, icons, RCDATA
└── dual-screensaver.vcxproj      # MSBuild project, wildcard includes
cmake/EmbedAssets.cmake           # non-Windows asset embedding (.incbin)
tests/                            # CTest tests, golden hashes, no_windows.h
.github/workflows/build.yml       # Windows app build, benchmark, release artifacts
.github/workflows/portable.yml    # CMake build + CTest on Windows, Linux, macOS
CMakeLists.txt, CMakePresets.json # CMake build (Windows app + portable targets + tests)
justfile                          # task runner (PowerShell)
```

The vcxproj compiles `renderers\*.cpp`, `settings\*.cpp`, `utils\*.cpp`, `config\*.cpp` and
`host\*.cpp` by wildcard, so new files there need no project edit. It excludes
`utils\*Posix.cpp`, `*Linux.cpp` and `*Mac.cpp`; the Windows CMake build filters the same names.

---

## 3. Architecture

### 3.1 Registration
Savers register themselves at static-init time; nothing else needs editing to dispatch them:

```cpp
REGISTER_SCREENSAVER(
    44,                              // unique ID, 0..63
    L"Display Name",                 // shown in the config UI
    "codename",                      // primary CLI name
    { "alias1", "alias2" },          // extra CLI aliases
    WRAP_FRAME(RenderMySaver),       // void RenderMySaver(const Frame&, ScreenData*)
    GetMySaverSettings()             // std::vector<SettingItem>, or {}
);
```

A saver that draws on black can also offer to run over the desktop: add
`TransparentSetting(L"MySaverTransparent", &g_MySaverTransparent)` (`settings/TransparentSetting.h`)
to its settings and pass `false, false, &g_MySaverTransparent` after them, plus
`OverlayKey::Solid` for solid shapes or `OverlayKey::Outline` for colored text that must read on
any wallpaper (opaque colors with a dark 1 px halo; the default `Glow` suits glowing text). The hosts then open
a see-through window and key out black after each frame; the renderer needs no changes.
Savers that are always transparent pass `skipsClear, true` and draw premultiplied colors
with `utils/Overlay.h`.

### 3.2 Per-monitor state
The same saver can run on several monitors at once. Keep all state in a struct:

```cpp
auto& s = data->GetCustomState<MySaverState>(44);  // same ID as the registration
```

It is created on first use, reset on mode switch and separate per monitor.
`ScreenData` is portable (flags, `startTime`, grids, `termFont`, damage rects, `frameCounter`).
Win32 handles live only in `HostScreen` (`HostScreen.h`) and are never visible to renderers.

### 3.3 Drawing
A renderer receives a `Frame` (`utils/Frame.h`): top-down `0xAARRGGBB` pixels with
`width`, `height` and `stride`. The host clears it to black before each call unless the saver
registers with `skipsClear`. Two patterns cover every saver:

1. **Pixel buffers** (simulations, 3D, retro games): keep `std::vector<uint32_t> fb` at a low
   virtual resolution that follows the aspect ratio (`vH = 270; vW = 270 * width / height`),
   draw into it, then `PresentScaledPixels(frame, 0, 0, width, height, fb.data(), vW, vH)`
   (`utils/PixelCanvas.h`). Examples: `RenderMaze.cpp`, `RenderTetris.cpp`, `RenderSand.cpp`.
2. **Text grids** (ASCII art): describe the font with `FontSpec` (`utils/Font.h`; the shared
   terminal font is `data->termFont`), get cell size with `MeasureFont(spec)`, build a
   `GlyphAtlas` once with `atlas.Build(spec, L' ', 95)`, and draw with `atlas.Draw` /
   `atlas.DrawString` into a `PixelCanvas` opened with `canvas.Begin(frame, 0, 0, width, height)`.
   Examples: `RenderMatrix.cpp`, `RenderASCIIQuarium.cpp`, `RenderFire.cpp`.

Colors in settings and themes use the COLORREF layout `0x00BBGGRR`; build them with `RgbRef` from
`utils/Color.h`, never the Win32 `RGB()` macro.

### 3.4 Platform services
Portable code calls an interface header; each OS provides its own `.cpp`:

| Interface | Purpose | Windows | Linux / macOS |
|---|---|---|---|
| `utils/Assets.h` | built-in data, exe folder | `AssetsWin32.cpp` (RCDATA) | `AssetsPosix.cpp` + generated `AssetsEmbedded.cpp` |
| `utils/SettingsStore.h` | key/value settings | `SettingsStoreWin32.cpp` (HKCU registry) | `SettingsStorePosix.cpp` → `SettingsStoreIni.cpp` |
| `utils/SysInfo.h` | CPU, memory, GPU, processes | `SysInfoWin32.cpp` | `SysInfoLinux.cpp`, `SysInfoMac.cpp` |
| `utils/Font.h` | font metrics, atlas build | `FontGdi.cpp` (GDI) | `FontPosix.cpp` (stb_truetype, system font) |

Win32-only helpers: `utils/BackBuffer.*`, `utils/FontGdi.*`, `utils/SystemMetrics.*`.
When adding a new OS dependency, add an interface header plus one backend per OS, and name
backends `*Win32.cpp`, `*Posix.cpp`, `*Linux.cpp` or `*Mac.cpp` so the build filters work.

---

## 4. Adding a Screensaver

1. **Pick an ID:** search `REGISTER_SCREENSAVER` and take the next unused one (< 64).
2. **Write `dual-screensaver/renderers/Render<Name>.cpp`:**

   ```cpp
   #include "ScreensaverRegistry.h"
   #include "ScreenData.h"
   #include "PixelCanvas.h"
   #include "Clock.h"
   #include "Random.h"
   #include <cstdint>
   #include <vector>

   struct MySaverState {
       int vW = 0, vH = 0;
       std::vector<uint32_t> fb;
       uint64_t lastTick = 0;
   };

   void RenderMySaver(const Frame& frame, ScreenData* data) {
       if (frame.width <= 0 || frame.height <= 0) return;
       auto& s = data->GetCustomState<MySaverState>(44);

       const int vH = 270;
       const int vW = (270 * frame.width / frame.height + 1) & ~1;
       if (s.vW != vW || s.vH != vH) {
           s.vW = vW;
           s.vH = vH;
           s.fb.assign(static_cast<size_t>(vW) * vH, 0xFF000000);
           s.lastTick = NowMs();
       }

       const uint64_t now = NowMs();
       const float dt = static_cast<float>(std::min<uint64_t>(now - s.lastTick, 200)) / 1000.0f;
       s.lastTick = now;

       // update the simulation with dt, draw into s.fb

       PresentScaledPixels(frame, 0, 0, frame.width, frame.height, s.fb.data(), s.vW, s.vH);
   }

   REGISTER_SCREENSAVER(44, L"My Saver", "mysaver", { "alias" }, WRAP_FRAME(RenderMySaver), {});
   ```

3. **Settings (optional):** add `settings/<Name>Settings.h/.cpp` returning a
   `std::vector<SettingItem>`, e.g.
   `{ L"MySaverSpeed", L"Speed:", SettingType::Float, &g_MySaverSpeed, DEFAULT_SPEED, 0.5, 5.0, 1 }`,
   and pass `GetMySaverSettings()` to the registration. The key is the stored value name on every OS.
4. **Source saver:** the Source saver displays the renderer sources. To include the new file:
   - append its name to the list in `renderers/RenderSource.cpp` (index = position);
   - add `IDR_SOURCE_<n>` to `Resource.h` and a matching `RCDATA` line to
     `dual-screensaver.rc`. **The .rc file is UTF-16 LE with CRLF**; keep that encoding.
   - Non-Windows builds read the list from `RenderSource.cpp` automatically.
   This changes the Source saver's golden hash (mode 40); update it.
5. **Settings window:** add the code name, category and one-line description to `kSaverInfo` in
   `settings/SettingsModel.cpp`; both settings windows read it.
6. **Docs:** add the alias to `modes:` in `justfile` and a row to the table in `README.md`.
7. **Golden:** run `just golden-update` to add hashes for the new mode, then `just golden`.

---

## 5. Build and Test

| Task | Command |
|---|---|
| Build: MSBuild on Windows, the OS's CMake preset on Linux/macOS | `just build` |
| CTest on Linux/macOS | `just test` |
| CMake build / CMake build + CTest on Windows | `just cmake-build` / `just cmake-test` |
| Golden-frame check / accept intended changes (Windows, Linux) | `just golden` / `just golden-update` |
| Release files into `dist/` for this OS (.scr + zip, deb/rpm/tgz, dmg) | `just package` |
| Linux app build + tests / Linux packages, in Docker from any OS | `just linux-test` / `just linux-package` |
| Copy-paste check (jscpd via npx, settings in `.jscpd.json`) / static analysis in Docker (cppcheck, clang-tidy) | `just dupes` / `just lint` |
| Static analysis of the Win32-only code (Visual Studio's clang-tidy, MSVC compile database) | `just lint-windows` |
| Linux/macOS: run one mode in a window | `dualsaver <alias> --window` |
| Linux/macOS: render every mode, save PNGs | `dualsaver --smoke --shots DIR` |
| Benchmark 1080p / 4K / on screen | `DualScreenSaver.exe --benchmark` / `--benchmark 4k` / `--benchmark visual` (same flags for `dualsaver`) |
| Benchmark the Transparent option (Windows): time with keying, share of the screen changed | `DualScreenSaver.exe --benchmark transparent [4k]` |
| Run one mode in a window | `DualScreenSaver.exe <alias>` |

MSBuild directly:

```powershell
$msbuild = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -prerelease -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe | Select-Object -First 1
& $msbuild dual-screensaver.slnx /p:Configuration=Release /p:Platform=x64 /v:minimal /nologo > msb.log
```

Redirect MSBuild output to a file. Piping it into `Select-Object -First N` can hang the build
and leave `cl.exe` holding file locks.

CMake presets: `windows-release`, `windows-debug`, `linux-release`, `macos-release`. On Windows,
run CMake from a `vcvars64.bat` environment, as the `just cmake-*` recipes do.

CTest tests:
- `rubik_solver`: the Rubik saver's solver returns a solved cube for many scrambles.
- `settings_store`: INI settings round trip.
- `retro_canvas`: arcade drawing helpers (clipping, glyphs, neon border, sparkles, popups) and `CatchUpSteps`.
- `overlay`: transparent saver helpers (keying out black in all three looks, premultiplied blending, `OverlayDamage`).
- `settings_model`: settings window model (value clamp and rounding, labels, Cancel snapshot, sidebar rows).
- `platform_services` (Linux/macOS): assets, settings path, system readings.
- `sdl_smoke` (Linux/macOS): every mode renders 8 frames in a hidden SDL window.
- `golden_frames` (Windows): renders 1280x720, 90 frames per mode, compares hashes of frames
  1, 30 and 90 with `tests/golden/windows.txt`; mismatching frames are dumped to `golden_diff/`.

### Verifying a change
Run these before calling anything done:

1. Windows build succeeds without new warnings.
2. `just golden` passes, or the hash changes are intended and explained.
3. `--benchmark`: every mode `PASS`, 0 GDI leaks; check `benchmark_report.txt`.
4. If portable code changed: `just cmake-test`, plus `just linux-test` when Docker is available.
5. If Win32 code changed (`host/`, `config/`, `*Win32.cpp`, `Benchmark.cpp`): `just lint-windows`.

Don't take over the user's screens to test (no `/s` fullscreen runs) unless asked; use the
headless benchmark and golden checks.

---

## 6. Commits

- Conventional commits, no scope: `feat: add falling sand screensaver`, not `feat(sand): ...`.
  Types: `feat`, `fix`, `docs`, `refactor`, `perf`, `test`, `ci`, `chore`.
- Short imperative subject, lower case.
- Commit straight to `main`, one verified step per commit.
- Don't add AI co-author trailers.
- Don't push unless asked.
- Text files are stored with LF in git, except `dual-screensaver.rc` (UTF-16 LE, CRLF).
