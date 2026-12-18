# DualSaver

A multi-monitor screensaver in C++20 with 51 procedural, ASCII-art, transparent desktop and self-playing retro arcade modes. It runs natively on
**Windows** (a Win32 `.scr`), **Linux** (an SDL3 app and XScreenSaver module, packaged as `.deb`, `.rpm` and `.tar.gz`) and
**macOS** (a `.saver` bundle plus an app). Every display can show a different mode, and all drawing is done in software,
so it needs no GPU.

> 📚 **Navigation**: [Features](#features) • [Visual Modes](#visual-modes-51-built-in) • [Windows](#installation-windows) • [Linux](#installation-linux) • [macOS](#installation-macos) • [Settings](#configuration--settings) • [Command Line](#command-line) • [Building](#building-from-source) • [🎬 Video Converter Guide](scripts/README.md)

---

## Features

- **Multi-Monitor Support**: Covers every connected monitor, at any resolution and aspect ratio.
- **Per-Monitor Mode Selection**: Assign different animations and seasonal themes to the primary and the other displays.
- **Randomizer with Custom Pool**: Pick random modes on every launch from a checklist of your favorite animations.
- **Cross-Platform**: The same renderers run on Windows, Linux (X11 and Wayland) and macOS (Apple Silicon and Intel).
- **Zero GPU Overhead & 4K Ready**: A software rasterizer draws each frame in under 10 ms at 1080p, with 4K support.
- **Light**: Instant startup, typically < 25 MB of RAM, no runtime dependencies to install.

---

## Visual Modes (51 Built-in)

| #   | Mode                     | Description                                                                |
| --- | ------------------------ | -------------------------------------------------------------------------- |
| 0   | **Donut**                | Rotating 3D ASCII torus rendered with real-time mathematical illumination  |
| 1   | **Game of Life**         | Conway's Cellular Automata with customizable cell sizes and speed          |
| 2   | **Matrix**               | Iconic digital rain with glowing green glyphs and fading trails            |
| 3   | **Earth**                | Real-time rotating ASCII globe rendered with true spherical projection     |
| 4   | **Blank (Away)**         | Black screen with an away timer told by a random ASCII scene (cow, dragon vs cow, sleepy cat); when transparent the scene stands on the taskbar, with a dark outline so it reads on any wallpaper |
| 5   | **Julia Spirals**        | Smooth, dynamic fractal exploration rendered in real-time                  |
| 6   | **3D Starfield**         | Warp-speed retro space travel with depth-projected stars                   |
| 7   | **Bouncing DVD Logo**    | Classic bouncing logo that changes color on every wall collision           |
| 8   | **Grid**                 | Retro synthwave/cyberpunk perspective grid with flowing horizon            |
| 9   | **Pong**                 | Autonomous retro ping pong match with ball physics and paddle AI           |
| 10  | **Maze Generator**       | Procedural labyrinth that generates in real-time and solves itself         |
| 11  | **Odometer Clock**       | Minimalist mechanical flip/odometer-style digital clock                    |
| 12  | **Perlin Flow Field**    | Fluid particle trajectories driven by 2D Perlin noise gradients            |
| 13  | **ASCII Fire**           | Classic Doom-style fire simulation rendered with ASCII density glyphs      |
| 14  | **Hex Memory Dump**      | Cyberpunk-style animated memory buffer scanner                             |
| 15  | **Sorting Algorithms**   | Real-time step-by-step visualizations of classic sorting routines          |
| 16  | **Langton's Ant**        | Multi-agent cellular automata creating intricate tapestries                |
| 17  | **Pipes**                | Classic pipes screensaver with Unicode box-drawing chars and vivid colors  |
| 18  | **Brian's Brain**        | 3-state CA with gliders that never stabilise — white sparks on black       |
| 19  | **Mandelbrot Zoom**      | Infinite zoom into 8 curated targets with smooth coloring palette          |
| 20  | **Clifford Attractor**   | 2D strange attractor orbit density field with dynamic coefficient morphing |
| 21  | **Curl Noise Particles** | Incompressible fluid-like particle flow field with smooth fading trails    |
| 22  | **Harmonograph**         | Triple-pendulum rotary harmonograph with interlaced strands and bloom glow |
| 23  | **Bad Apple (ASCII)**    | High-framerate looped ASCII art video player with RLE compression          |
| 24  | **ASCIIQuarium**         | Vibrant underwater ecosystem with swimming fish, jellyfish, crabs & kelp   |
| 25  | **cbonsai**              | Procedural generative bonsai trees with L-systems and seasonal themes      |
| 26  | **Nyan Cat (ASCII)**     | Animated classic meme cat flying through space with rainbow trail & stars  |
| 27  | **Self-Playing Snake**   | Autonomous snake with spanning-tree Hamiltonian pathing, shortcuts & glow  |
| 28  | **Space Invaders**       | Autonomous arcade space defense with marching alien armada, bunkers & UFO  |
| 29  | **Pac-Man**              | Autonomous arcade maze with authentic ghost AI personalities, fruit & energizer chase |
| 30  | **Tetris**               | Self-playing arcade Tetris with Pierre Dellacherie heuristic AI & retro UI |
| 31  | **Space Invaders (Legacy)** | Original retro raster alien defense with bunkers and flying saucer      |
| 32  | **Pong (Legacy)**           | Minimalist classic 2-player arcade table tennis                         |
| 33  | **Sorting Algorithms (Legacy)** | Traditional vertical bar-chart comparison of sorting algorithms     |
| 34  | **Maze Generator (Legacy)** | Classic depth-first search labyrinth generation & traversal             |
| 35  | **Arkanoid (Breakout Neon)** | Autonomous cyber breakout arcade with physics, neon glows & brick effects |
| 36  | **Asteroids (Vector Arcade)** | Authentic 1979 vector arcade with autonomous ship AI, rock splitting, saucer & thruster particles |
| 37  | **Stone Dungeon Walk**      | First-person procedural 3D stone dungeon crawler with torchlight & minimap  |
| 38  | **Graph Algorithms** | Random graphs animate BFS, DFS, bidirectional BFS, Dijkstra, A*, and Kruskal in shuffled order |
| 39  | **Falling Sand** | Sand, water and fire pour from drifting emitters, pile up on stone ledges and slide off slopes |
| 40  | **Scrolling Source Code** | Types out the screensaver's own C++ renderers with syntax colors, line numbers and the odd typo |
| 41  | **System Monitor** | Live htop-style screen with real per-core CPU, memory, GPU, a history graph and the busiest processes (GPU load on Windows, and on Linux for AMD, NVIDIA and Intel GPUs) |
| 42  | **Double Pendulum Chaos** | Pendulums start almost identical, then chaos splits them apart into glowing trails |
| 43  | **Rubik's Cube Solver** | 3D cube scrambles itself, then solves layer by layer (cross, corners, middle, last layer) with the moves shown |
| 44  | **Monitor Glitch** | Transparent monitor signal artifacts, RGB tears, dead pixels and VRAM glitches over your live desktop |
| 45  | **PCB Auto-Router** | Transparent 45-degree circuit traces, vias and signal pulses routed through empty desktop zones |
| 46  | **Window Walkers** | Transparent ASCII creatures that walk along real window titlebars and toolbars, climb window sides and panel edges, slide down them, peek over edges, nap and wave, open doors cut out of the desktop and carry pieces of the screen around; they ride along when windows move and react when screen content changes |
| 47  | **Pop-up Shells** | Transparent hacker terminals popping open, rapidly scrolling logs, hex dumps and packets, then closing |
| 48  | **Melting Screen** | Transparent melting columns and bright pixel-sorting streaks dripping downward from desktop windows |
| 49  | **Snowfall & Drift** | Transparent snowfall of big unique 6-fold ice crystals that pile up on desktop windows and the taskbar and spill off corners |
| 50  | **Sliding Tile Puzzle** | Transparent 3x3 or 4x4 sliding puzzle that splits your live screen (or a floating region) into tiles, shuffles and solves itself, then fades back seamlessly |

---

## Downloads

Every [GitHub Release](https://github.com/Quo-len/win32-dual-screensaver/releases) carries the files below
(Linux and macOS from v1.3.0 on). Builds of the latest commit are also attached to each run of the
[*Portable build & tests*](https://github.com/Quo-len/win32-dual-screensaver/actions/workflows/portable.yml) workflow
(artifacts **DualSaver-Linux** and **DualSaver-macOS**).

| OS | File | Contents |
| --- | --- | --- |
| Windows 10/11 (x64) | `DualScreenSaver.scr`, `DualScreenSaver-x64.zip` | the screensaver (`.scr`), plus the same program as `.exe` |
| Debian, Ubuntu, Mint | `dualsaver_<version>_amd64.deb` | app, XScreenSaver module, menu entries |
| Fedora, openSUSE, RHEL | `dualsaver-<version>-1.x86_64.rpm` | same as the `.deb` |
| Other Linux (x86_64) | `dualsaver-<version>-Linux.tar.gz` | same files under `usr/` |
| macOS 12+ (universal) | `DualSaver-macOS.dmg` | `DualSaver.saver` and `DualSaver.app` |

---

## Installation (Windows)

1. Download `DualScreenSaver.scr`, right-click it and choose **Install**. This sets it as the active screensaver.
2. Or copy it into `System32` from an **Administrator** PowerShell:

   ```powershell
   Copy-Item .\DualScreenSaver.scr C:\Windows\System32\DualScreenSaver.scr -Force
   ```

3. Open the screensaver settings (`Win + R`, then `control desk.cpl,,@screensaver`), pick **DualSaver** in the
   **Screen saver** list, click **Settings...** to choose modes and the random pool, then **Apply** → **OK**.

To uninstall, choose another screensaver and delete `DualScreenSaver.scr` (from `System32` if you copied it there).

### Transparent Modes on Idle (Task Scheduler)

On Windows 10/11, the built-in `.scr` idle timer switches to an isolated `Screen-saver` desktop with no wallpaper or windows, so transparent modes (`glitch`, `pcb`, `walkers`, `shells`, `melt`, `snow`, `fifteen`, and `blank`, `matrix`, `fire`, `ant`, `pipes`, `bonsai` or `sand` with their **Transparent** setting on) render over a black background when triggered automatically. To run them over your **live desktop** on idle with zero background CPU/RAM overhead, use **Task Scheduler**:

1. Open `control desk.cpl,,@screensaver` and set **Screen saver** to **(None)**.
2. Press `Win + R`, run `taskschd.msc`, and click **Create Task...** in the right pane.
3. **General:** select **Run only when user is logged on**.
4. **Triggers:** click **New...** and set **Begin the task** to **On idle**.
5. **Actions:** click **New...** → **Start a program**, select `DualScreenSaver.exe` (e.g. from your build or release folder), and set **Add arguments** to `/s` (or a specific mode like `shells`).
6. **Conditions:** set **Start the task only if the computer is idle for** (e.g. `5 minutes`), and uncheck **Stop if the computer ceases to be idle** (DualSaver already exits on mouse or keyboard input) and **Start the task only if the computer is on AC power** if on a laptop.
7. **Settings:** set **If the task is already running** to **Do not start a new instance**.

Or create it in one PowerShell command (5-minute idle, replace `/s` with a mode name like `shells` if desired):

```powershell
schtasks /create /tn "DualSaver" /tr "C:\Path\To\DualScreenSaver.exe" /sc ONIDLE /i 5 /f; Set-ScheduledTask -TaskName "DualSaver" -Action (New-ScheduledTaskAction -Execute "C:\Path\To\DualScreenSaver.exe" -Argument "/s") -Settings (New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries -DontStopOnIdleEnd -IdleDuration (New-TimeSpan -Minutes 5))
```

To test it immediately: `Start-ScheduledTask -TaskName "DualSaver"` (or check `LastTaskResult` with `Get-ScheduledTaskInfo -TaskName "DualSaver"`). To remove it later: `schtasks /delete /tn "DualSaver" /f`.

---

## Installation (Linux)

### 1. Install the package

```bash
sudo apt install ./dualsaver_*_amd64.deb        # Debian, Ubuntu, Mint
sudo dnf install ./dualsaver-*.x86_64.rpm       # Fedora, RHEL
sudo zypper install ./dualsaver-*.x86_64.rpm    # openSUSE
```

On other distributions, unpack the tarball over `/usr` (or run `usr/bin/dualsaver` straight from the unpacked folder):

```bash
tar -xzf dualsaver-*-Linux.tar.gz
sudo cp -r dualsaver-*-Linux/usr/. /usr/
```

The package installs:

| Path | Purpose |
| --- | --- |
| `/usr/bin/dualsaver` | the app (X11 and Wayland) |
| `/usr/libexec/xscreensaver/dualsaver` | link to the app, so XScreenSaver finds it as a module |
| `/usr/share/xscreensaver/config/dualsaver.xml` | the module's options page in XScreenSaver |
| `/usr/share/applications/dualsaver*.desktop` | menu entries *DualSaver* and *DualSaver Settings* |

### 2. Try it

```bash
dualsaver                  # fullscreen on every monitor; any key or mouse move exits
dualsaver matrix fire      # matrix on the primary display, fire on the others
dualsaver --window tetris  # in a window; Esc closes it
dualsaver --config         # settings window (also in the application menu)
```

### 3. Use it as the screensaver

- **XScreenSaver (X11):** add this line to the `programs:` list in `~/.xscreensaver`, then pick **DualSaver** in
  `xscreensaver-settings`. Its options page chooses between your saved settings, a random mode or one fixed mode.

  ```text
  "DualSaver"  dualsaver --xscreensaver \n\
  ```

- **Wayland (sway, Hyprland, river...):** start it from your idle daemon, e.g. with swayidle:

  ```bash
  swayidle -w timeout 300 'dualsaver' timeout 600 'swaylock -f'
  ```

- **GNOME and KDE** have no screensaver hooks for third-party programs; run `dualsaver` from a shortcut or an idle
  tool instead.

Settings are stored in `~/.config/dualsaver/settings.ini` (or `$XDG_CONFIG_HOME/dualsaver/settings.ini`).
To uninstall: `sudo apt remove dualsaver` or `sudo dnf remove dualsaver`.

---

## Installation (macOS)

Requires macOS 12 Monterey or later; one universal build runs on Apple Silicon and Intel Macs.

1. Open `DualSaver-macOS.dmg`.
2. Double-click **DualSaver.saver** and choose whether to install it for you or for all users.
3. Open **System Settings → Screen Saver** and select **DualSaver**. **Options...** picks the saver for the main
   display and for the other displays.
4. Drag **DualSaver.app** to **Applications** as well. It runs the savers fullscreen on demand and has the full
   settings window (speeds, sizes, themes, random pool), which the screen saver shares: open it with
   **All Settings...** in **Options...**, or `open -a DualSaver --args --config`.

> [!NOTE]
> The builds are ad-hoc signed but not notarized, so Gatekeeper blocks them the first time. Right-click the app and
> choose **Open**, or click **Open Anyway** in **System Settings → Privacy & Security**. For the screen saver, run
> `xattr -dr com.apple.quarantine ~/Library/Screen\ Savers/DualSaver.saver` if macOS refuses to load it.

Settings are stored in `~/Library/Application Support/DualSaver/settings.ini`. To uninstall, right-click
**DualSaver** in the Screen Saver list and choose **Delete**, and move `DualSaver.app` to the Trash.

---

## Configuration & Settings

| | Windows | Linux | macOS |
| --- | --- | --- | --- |
| Open settings | **Settings...** in the screensaver dialog, right-click the `.scr` → **Configure**, or `DualScreenSaver.exe /c` | `dualsaver --config` or *DualSaver Settings* in the menu | **All Settings...** in the screen saver's **Options...**, or `open -a DualSaver --args --config` |
| Stored in | `HKEY_CURRENT_USER\Software\DualSaver` | `~/.config/dualsaver/settings.ini` | `~/Library/Application Support/DualSaver/settings.ini` |

The settings window looks and works the same on every OS: pick a saver on the left to see its live preview,
tick the savers the random pool may pick, assign the saver to the primary or secondary display, and adjust its
settings with sliders, switches or by typing a value. Keyboard: **↑/↓** select a saver, **Space** toggles it in
the random pool, **←/→** move the last-used slider (hold **Shift** for ten steps), **Enter** saves and closes,
**Esc** closes without saving. It follows the system light or dark theme.

### Configurable Options

- **Per-Animation Parameters**, for example:
  - Donut: A rotation speed, B rotation speed, torus radius, distance, text size
  - Game of Life: Cell size (px), tick interval (ms)
  - Earth: Spin velocity
  - Pong & DVD: Velocity multipliers
  - Maze: Generation speed, solver step speed
  - Perlin: Scale, particle velocity
  - Langton's Ant: Ant set count, simulation speed (ops/frame)
  - Tetris: Initial falling speed (with auto-scaling progression rate and maximum speed cap)
- **Display Routing**: Assign any mode independently to the **Primary** and **Secondary** monitors.
- **Randomizer & Pool**:
  - Toggle **"Randomize every launch"** for spontaneous variety.
  - On Windows, **"Random Pool..."** (or `/pool`) chooses exactly which animations may appear, with **Select All** and
    **Deselect All** buttons.

---

## Command Line

### Windows (`DualScreenSaver.exe` / `.scr`)

| Flag                      | Purpose                                                            | Example                                     |
| ------------------------- | ------------------------------------------------------------------ | ------------------------------------------- |
| `/s`                      | Runs fullscreen screensaver on all monitors (default behavior)     | `DualScreenSaver.exe /s`                    |
| `/4k`                     | Renders screensaver in full 4K (3840x2160) canvas                  | `DualScreenSaver.exe /s /4k`                |
| `/c`                      | Opens the graphical Settings configuration dialog                  | `DualScreenSaver.exe /c`                    |
| `/pool`                   | Opens the Randomizer Pool checklist dialog directly                | `DualScreenSaver.exe /pool`                 |
| `/p <HWND>`               | Renders preview inside parent window handle                        | `DualScreenSaver.exe /p 123456`             |
| `/debug`                  | Launches with live Performance HUD overlay enabled by default      | `DualScreenSaver.exe /debug`                |
| `--benchmark [4k]`        | Runs headless benchmark & GDI leak test on all modes (1080p or 4K) | `DualScreenSaver.exe --benchmark 4k`        |
| `--benchmark visual [4k]` | Runs on-screen visual benchmark showcase (1080p or 4K)             | `DualScreenSaver.exe --benchmark visual 4k` |
| `--benchmark transparent [4k]` | Benchmarks the savers with a Transparent option, see-through mode on | `DualScreenSaver.exe --benchmark transparent` |
| `<mode1> [mode2]`         | Launch immediately with specific modes by name                     | `DualScreenSaver.exe matrix earth`          |

> [!TIP]
> **Live Diagnostics HUD**: Press **`F5`** while the screensaver runs to toggle the Performance HUD (frame time,
> FPS capacity, CPU and memory usage; on Windows also the GDI handle count). On Linux and macOS it is in the
> `dualsaver` app, not in the macOS screen saver.

### Linux and macOS (`dualsaver`; on macOS `DualSaver.app/Contents/MacOS/DualSaver`)

| Flag | Purpose | Example |
| --- | --- | --- |
| *(none)* | Fullscreen on every monitor with the saved modes; exits on input | `dualsaver` |
| `<mode1> [mode2]` | Primary display mode, other displays mode | `dualsaver matrix earth` |
| `--random` | Random modes from the pool | `dualsaver --random` |
| `--window` | Run in a resizable window instead of fullscreen | `dualsaver --window donut` |
| `--config` | Settings window | `dualsaver --config` |
| `--xscreensaver` | Draw into XScreenSaver's window (used by the module) | `dualsaver --xscreensaver` |
| `--xscreensaver-config [FILE]` | Write the XScreenSaver options page | `dualsaver --xscreensaver-config dualsaver.xml` |
| `--benchmark [4k]` | Headless benchmark of every mode (1080p or 4K), writes `benchmark_report.txt` | `dualsaver --benchmark 4k` |
| `--benchmark visual [4k]` | The same benchmark with every frame shown in a window; Esc stops it | `dualsaver --benchmark visual` |
| `--smoke [--shots DIR]` | Render a few frames of every mode, optionally saving PNGs | `dualsaver --smoke --shots shots` |

### Mode Names

`donut`, `gol`, `matrix`, `earth`, `blank`, `julia`, `stars`, `dvd`, `grid`, `pong`, `maze`, `clock`, `perlin`, `fire`,
`memory`, `sort`, `ant`, `pipes`, `brain`, `mandelbrot`, `clifford`, `curl`, `harmonograph`, `badapple`, `asciiquarium`,
`cbonsai`, `nyancat`, `snake`, `invaders`, `pacman`, `tetris`, `invaders-legacy`, `pong-legacy`, `sort-legacy`,
`maze-legacy`, `arkanoid`, `asteroids`, `dungeon`, `graph`, `sand`, `source`, `monitor`, `pendulum`, `rubik`, `glitch`, `pcb`, `walkers`, `shells`, `melt`, `snow`, `fifteen`.

Aliases also work, e.g. `bonsai`, `tree`, `aquarium`, `fish`, `nyan`, `pac`, `blocks`, `space`, `breakout`, `rocks`,
`cube`, `chaos`, `code`, `top`. `just modes` lists them all.

---

## Building from Source

The renderers are shared by every OS; only the hosts differ. CMake fetches SDL3 and stb automatically when they
are not installed.

### Windows

Requires Visual Studio 2022 / 2026 with **Desktop development with C++**.

1. Open `dual-screensaver.slnx` in Visual Studio, select `Release` / `x64` and press **Ctrl + Shift + B**.
   `DualScreenSaver.exe` and `DualScreenSaver.scr` are written to `dual-screensaver\x64\Release\`.
2. Or use [`just`](https://github.com/casey/just):

```powershell
just build               # Build Release (x64) and create DualScreenSaver.scr
just debug               # Build Debug (x64)
just run                 # Launch screensaver in fullscreen (/s)
just run 4k              # Launch screensaver in 4K resolution (/s /4k)
just run <mode>          # Launch specific mode (e.g., just run matrix)
just run 4k <mode>       # Launch specific mode in 4K (e.g., just run 4k bonsai)
just modes               # List all available animation modes
just bench               # Run headless benchmark at 1080p
just bench 4k            # Run headless benchmark in 4K (3840x2160)
just bench-visual        # Run visual on-screen showcase benchmark (1080p)
just config              # Launch configuration settings dialog (/c)
just golden              # Check every mode against the golden frame hashes
just package             # DualScreenSaver.scr and DualScreenSaver-x64.zip into dist/
just cmake-test          # CMake build + CTest
just linux-test          # Linux build + tests in Docker
just linux-package       # Linux .deb, .rpm and .tar.gz into dist/, built in Docker
just clean               # Clean intermediate build files
```

### Linux

Requires CMake 3.21+, a C++20 compiler (GCC or Clang), Ninja, pkg-config and the X11/Wayland development
headers SDL3 needs (without pkg-config, SDL3 is built without Wayland). On Debian/Ubuntu:

```bash
sudo apt install g++ cmake ninja-build pkg-config libx11-dev libxext-dev libxcursor-dev libxi-dev libxrandr-dev \
  libxss-dev libxfixes-dev libxtst-dev libwayland-dev libxkbcommon-dev wayland-protocols \
  libegl1-mesa-dev libdecor-0-dev
cmake --preset linux-release
cmake --build --preset linux-release
ctest --preset linux-release
sudo cmake --install build/linux-release --prefix /usr   # or: cd build/linux-release && cpack -G DEB
```

With [`just`](https://github.com/casey/just) installed, the same steps are `just build`, `just test`, `just package`
(`.deb`, `.tar.gz` and, if `rpmbuild` is installed, `.rpm` into `dist/`) and `just install`. From Windows or macOS,
`just linux-package` builds the three Linux packages in an Ubuntu container (needs Docker).

### macOS

Requires Xcode Command Line Tools (`xcode-select --install`), CMake 3.21+ and Ninja (`brew install cmake ninja`).

```bash
cmake --preset macos-release
cmake --build --preset macos-release
ctest --preset macos-release
cp -R build/macos-release/DualSaver.saver ~/Library/Screen\ Savers/
```

The build produces `DualSaver.app` and `DualSaver.saver` in `build/macos-release/`, both universal (arm64 + x86_64).
With `just`: `just build`, `just test`, `just install` (the `.saver` for this user) and `just package`
(`dist/DualSaver-macOS.dmg`).

### Testing & Golden Hashes

- **Unit & build checks:** `just cmake-test` (Windows), `ctest --preset linux-release` / `macos-release`, or `just linux-test` (Ubuntu Docker container). This compiles `dualsaver_core_check` (proving renderers do not depend on `<windows.h>`) and runs `rubik_solver`, `settings_store`, `retro_canvas`, `overlay`, `settings_model`, `platform_services`, `sdl_smoke`, and `golden_frames` / `sdl_golden`.
- **Golden frame hashes:** `just golden` renders frames 1, 30, and 90 at 1280x720 for every mode and compares their hashes against `tests/golden/windows.txt` (or `tests/golden/linux.txt` on Linux). Mismatches are saved to `golden_diff/`. When a renderer change intentionally alters pixels (or a new mode is added), update the hashes with `just golden-update` (and on Windows with Docker, run `dualsaver --golden /src/tests/golden/linux.txt --update` inside the Ubuntu container to refresh `tests/golden/linux.txt`).
- **Lint & copy-paste checks:** `just lint` (Docker `cppcheck` + `clang-tidy`), `just lint-windows` (Visual Studio `clang-tidy` on `platform/win32/`), and `just dupes` (`jscpd`).

Contributors: see [AGENTS.md](AGENTS.md) for the architecture, coding rules and how to verify a change.

---

## Documentation & Related Guides

- 🤖 **[AGENTS.md](AGENTS.md)** — Architecture, hard rules, adding a screensaver, build and test commands.
- 🎬 **[ASCII Video Converter Pipeline](scripts/README.md)** — Step-by-step guide to convert any video into an ASCII screensaver binary stream (`.bin`).

---

## Acknowledgments & Credits

- 🐮 **[cowsay](https://github.com/tnalpgge/rank-amateur-cowsay)** by Tony Monroe — The cow and the `dragon-and-cow` artwork in the `Blank` screensaver.
- 🌳 **[PyBonsai](https://github.com/Ben-Edwards44/PyBonsai)** by [Ben Edwards](https://github.com/Ben-Edwards44) — Procedural fractal bonsai generation algorithms and tree branching models (Classic, Fibonacci, Offset Fibonacci, and Random Offset Fibonacci) in the `cbonsai` screensaver.
- 🔤 **[DejaVu Fonts](https://dejavu-fonts.github.io/)** — Terminal font (Sans Mono) and settings window font (Sans) embedded in the Linux and macOS builds.
- 🈂️ **[M PLUS 1 Code](https://github.com/coz-m/MPLUS_FONTS)** by the M+ FONTS Project (SIL Open Font License) — Katakana subset for the Matrix rain in the Linux and macOS builds.
- 🧩 **[SDL3](https://libsdl.org/)** and **[stb_truetype](https://github.com/nothings/stb)** — Windowing, input and font rasterizing on Linux and macOS.
