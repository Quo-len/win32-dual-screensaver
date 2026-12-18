# Task runner for DualSaver. Recipes marked [windows] use MSBuild and PowerShell; [unix] ones use the
# CMake preset for this OS (linux-release or macos-release). linux-test and linux-package need only Docker.
set windows-shell := ["powershell.exe", "-NoLogo", "-Command"]

# Detect MSBuild automatically using vswhere (Windows only)
msbuild := if os() == "windows" { `powershell.exe -NoLogo -Command "(& '${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe' -prerelease -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\\**\\Bin\\MSBuild.exe | Select-Object -First 1)"` } else { "" }
solution := "dual-screensaver.slnx"
bin := ".\\dual-screensaver\\x64\\Release\\DualScreenSaver.exe"
scr := ".\\dual-screensaver\\x64\\Release\\DualScreenSaver.scr"

# Linux and macOS: CMake preset, its build folder and the app inside it
preset := if os() == "macos" { "macos-release" } else { "linux-release" }
app := if os() == "macos" { "build/macos-release/DualSaver.app/Contents/MacOS/DualSaver" } else { "build/linux-release/dualsaver" }

# Ubuntu packages for the Docker recipes: compiler, SDL3's X11/Wayland headers (found through
# pkg-config; without it SDL silently drops Wayland) and rpm for cpack
linux_deps := "g++ cmake ninja-build pkg-config git ca-certificates rpm libx11-dev libxext-dev libxcursor-dev libxi-dev libxrandr-dev libxss-dev libxfixes-dev libxtst-dev libwayland-dev libxkbcommon-dev wayland-protocols libegl1-mesa-dev libdecor-0-dev"
docker_build := "apt-get update -qq >/dev/null && apt-get install -y -qq " + linux_deps + " >/dev/null 2>&1 && cmake -S /src -B /tmp/b -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build /tmp/b"

# Show all available commands
default:
    @just --list

# Build Release (x64) and generate DualScreenSaver.scr
[windows]
build:
    @Write-Host "==> Building Release (x64)..." -ForegroundColor Cyan
    & "{{msbuild}}" {{solution}} /p:Configuration=Release /p:Platform=x64 /v:minimal /nologo

# Build the app (and on macOS the .saver) with this OS's CMake preset
[unix]
build:
    cmake --preset {{preset}}
    cmake --build --preset {{preset}}

# Alias for build
release: build

# Build Release with CMake (same flags and output as the Visual Studio project) into build/windows-release
[windows]
cmake-build:
    @Write-Host "==> Building Release with CMake..." -ForegroundColor Cyan
    $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -property installationPath; cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>nul && cmake --preset windows-release && cmake --build --preset windows-release"

# CMake build plus tests: Rubik solver and golden frames
[windows]
cmake-test: cmake-build
    $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -property installationPath; cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>nul && ctest --preset windows-release"

# Build the Linux app and run all its tests in an Ubuntu container (needs Docker)
linux-test:
    docker run --rm -v "{{justfile_directory()}}:/src:ro" ubuntu:24.04 bash -c "{{docker_build}} && ctest --test-dir /tmp/b --output-on-failure"

# Build the Linux .deb, .rpm and .tar.gz in an Ubuntu container into dist/ (needs Docker)
linux-package:
    docker run --rm -v "{{justfile_directory()}}:/src:ro" -v "{{justfile_directory()}}/dist:/out" ubuntu:24.04 bash -c "{{docker_build}} && cd /tmp/b && cpack -G 'DEB;RPM;TGZ' >/dev/null && cp *.deb *.rpm *.tar.gz /out/ && chown --reference=/src /out/* && ls -l /out"

# Find copy-pasted code with jscpd (needs Node; settings in .jscpd.json, HTML report in jscpd-report/)
dupes:
    npx -y jscpd@5.4.3

# Static analysis in an Ubuntu container (needs Docker): cppcheck and clang-tidy, see tools/lint.sh
lint:
    docker run --rm -v "{{justfile_directory()}}:/src:ro" ubuntu:24.04 bash -c "apt-get update -qq >/dev/null && apt-get install -y -qq {{linux_deps}} cppcheck clang-tidy python3 >/dev/null 2>&1 && bash /src/tools/lint.sh"

# Static analysis of the Win32-only code with Visual Studio's clang-tidy, see tools/lint-windows.ps1
[windows]
lint-windows:
    powershell -NoProfile -ExecutionPolicy Bypass -File "{{justfile_directory()}}\tools\lint-windows.ps1"; exit $LASTEXITCODE

# Build Debug (x64)
[windows]
debug:
    @Write-Host "==> Building Debug (x64)..." -ForegroundColor Cyan
    & "{{msbuild}}" {{solution}} /p:Configuration=Debug /p:Platform=x64 /v:minimal /nologo

# Run headless performance benchmark & GDI leak tests (default: 1080p, or specify '4k')
[windows]
bench res="": build
    @Write-Host "`n==> Running Headless Benchmark Suite..." -ForegroundColor Yellow
    Start-Process -FilePath "{{bin}}" -ArgumentList ("--benchmark " + "{{res}}").Trim() -Wait -NoNewWindow
    @Get-Content benchmark_report.txt

# Run the headless benchmark (default: 1080p, or specify '4k')
[unix]
bench res="": build
    {{app}} --benchmark {{res}}
    @cat benchmark_report.txt

# Compare every saver's frames (fixed seed and clock) with tests/golden/windows.txt
[windows]
golden: build
    @Write-Host "`n==> Checking golden frames..." -ForegroundColor Yellow
    $p = Start-Process -FilePath "{{bin}}" -ArgumentList "--golden tests/golden/windows.txt" -Wait -NoNewWindow -PassThru; if ($p.ExitCode -ne 0) { Write-Host "Golden frames differ; see golden_diff/" -ForegroundColor Red; exit 1 } else { Write-Host "Golden frames match" -ForegroundColor Green }

# Compare every saver's frames (fixed seed and clock) with tests/golden/linux.txt
[linux]
golden: build
    {{app}} --golden tests/golden/linux.txt

# Regenerate tests/golden/windows.txt after an intended visual change
[windows]
golden-update: build
    Start-Process -FilePath "{{bin}}" -ArgumentList "--golden tests/golden/windows.txt --update" -Wait -NoNewWindow

# Regenerate tests/golden/linux.txt after an intended visual change
[linux]
golden-update: build
    {{app}} --golden tests/golden/linux.txt --update

# Run 4K benchmark (3840x2160)
bench-4k: (bench "4k")

# Run on-screen visual benchmark showcase (e.g. 'just bench-visual' or 'just bench-visual 4k')
[windows]
bench-visual res="": build
    @Write-Host "`n==> Launching Visual Benchmark Showcase..." -ForegroundColor Yellow
    Start-Process -FilePath "{{bin}}" -ArgumentList ("--benchmark visual " + "{{res}}").Trim() -Wait -NoNewWindow
    @Get-Content benchmark_report.txt

[unix]
bench-visual res="": build
    {{app}} --benchmark visual {{res}}
    @cat benchmark_report.txt

# Alias for bench
[windows]
test res="": (bench res)

# Build and run every CTest test
[unix]
test: build
    ctest --preset {{preset}}

# Pack the release files into dist/: DualScreenSaver.scr and DualScreenSaver-x64.zip
[windows]
package: build
    New-Item -ItemType Directory -Force dist | Out-Null
    Copy-Item "{{scr}}", "{{bin}}", README.md dist/
    Compress-Archive -Path dist/DualScreenSaver.scr, dist/DualScreenSaver.exe, dist/README.md -DestinationPath dist/DualScreenSaver-x64.zip -Force
    Remove-Item dist/DualScreenSaver.exe, dist/README.md

# Pack the .deb and .tar.gz (and .rpm when rpmbuild is installed) into dist/
[linux]
package: build
    cd build/{{preset}} && cpack -G "DEB;TGZ$(command -v rpmbuild >/dev/null && echo ';RPM')"
    mkdir -p dist
    for f in build/{{preset}}/*.deb build/{{preset}}/*.rpm build/{{preset}}/*.tar.gz; do [ ! -e "$f" ] || cp "$f" dist/; done
    @ls -l dist

# Pack DualSaver.app and DualSaver.saver, ad-hoc signed, into dist/DualSaver-macOS.dmg
[macos]
package: build
    rm -rf dist/DualSaver && mkdir -p dist/DualSaver
    cp -R build/{{preset}}/DualSaver.app build/{{preset}}/DualSaver.saver README.md dist/DualSaver/
    codesign --force --deep --sign - dist/DualSaver/DualSaver.app
    codesign --force --deep --sign - dist/DualSaver/DualSaver.saver
    hdiutil create -volname DualSaver -srcfolder dist/DualSaver -ov -format UDZO dist/DualSaver-macOS.dmg
    rm -rf dist/DualSaver

# Install DualSaver.saver for this user (pick it in System Settings > Screen Saver)
[macos]
install: build
    rm -rf ~/Library/Screen\ Savers/DualSaver.saver
    cp -R build/{{preset}}/DualSaver.saver ~/Library/Screen\ Savers/

# Install into /usr like the packages (XScreenSaver looks for modules there): app, module, menu entries
[linux]
install: build
    sudo cmake --install build/{{preset}} --prefix /usr

# Launch screensaver configuration dialog (/c)
[windows]
config: build
    & "{{bin}}" /c

# Open the settings screen
[unix]
config: build
    {{app}} --config

# Launch screensaver in fullscreen (/s) or custom resolution/mode (e.g. 'just run', 'just run 4k', 'just run matrix')
[windows]
run *args: build
    & "{{bin}}" $(if ("{{args}}" -eq "4k") { "/s /4k" } elseif ("{{args}}" -ne "") { "{{args}}" } else { "/s" })

# Run fullscreen on every monitor, or with arguments (e.g. 'just run matrix', 'just run --window tetris')
[unix]
run *args: build
    {{app}} {{args}}

# Launch screensaver in 4K resolution
[windows]
run-4k: (run "4k")

# List all available animation modes for 'just run <mode>'
modes:
    @echo ""
    @echo "Available screensaver modes for 'just run <mode>':"
    @echo "  Simulations     : matrix, gol, ant, brain, perlin, fire, sand, pendulum (chaos)"
    @echo "  Geometry & Math : donut, julia, mandelbrot, clifford, curl, harmonograph (harmo), grid, pipes"
    @echo "  Retro & Visuals : tetris (blocks), pacman (pac), invaders (space/galaga), invaders-legacy (space-legacy), arkanoid (breakout), asteroids (rocks), dungeon (stone), snake, nyancat (nyan), asciiquarium (aquarium/fish), cbonsai (tree/bonsai), badapple (apple), stars, dvd, pong, pong-legacy, maze, maze-legacy, sort, sort-legacy, graph (graphs), rubik (cube), memory, source (code), monitor (top), glitch (artifacts/crt), pcb (router/circuit), walkers (walk/pet/shimeji), shells (hacker/term), melt (drip/melting), snow (snowfall/winter), fifteen (puzzle/slide), clock, earth, blank"
    @echo ""

# Clean build output and intermediate folders
[windows]
clean:
    @Write-Host "==> Cleaning build artifacts..." -ForegroundColor Red
    -& "{{msbuild}}" {{solution}} /t:Clean /p:Configuration=Release /p:Platform=x64 /v:minimal /nologo
    -& "{{msbuild}}" {{solution}} /t:Clean /p:Configuration=Debug /p:Platform=x64 /v:minimal /nologo
    Remove-Item -Recurse -Force -ErrorAction SilentlyContinue x64, dual-screensaver\x64, .vs, dist, benchmark_report.txt
    @Write-Host "Clean complete." -ForegroundColor Green

# Remove this OS's CMake build, dist/ and test output
[unix]
clean:
    rm -rf build/{{preset}} dist golden_diff benchmark_report.txt

# Print detected toolchain paths
[windows]
info:
    @Write-Host "MSBuild : {{msbuild}}" -ForegroundColor Cyan
    @Write-Host "Solution: {{solution}}" -ForegroundColor Cyan
    @Write-Host "Binary  : {{bin}}" -ForegroundColor Cyan
    @Write-Host "Scr     : {{scr}}" -ForegroundColor Cyan

# Print the preset, app path and tool versions
[unix]
info:
    @echo "Preset: {{preset}}"
    @echo "App   : {{app}}"
    @cmake --version | head -n 1
    @c++ --version | head -n 1
