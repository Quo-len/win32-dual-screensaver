# Static analysis of the Windows-only code that `just lint` (tools/lint.sh, Linux) never compiles:
# the Win32 host, the settings window in config/, the *Win32 backends, GDI helpers, the benchmark
# and the entry point. Configures the Windows CMake build only for its MSVC compile database, then
# runs the clang-tidy that ships with Visual Studio with the checks in .clang-tidy. Run by
# `just lint-windows`; exits 1 when clang-tidy reports anything.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$build = Join-Path $root 'build\lint-windows'

$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -property installationPath
$tidy = "$vs\VC\Tools\Llvm\x64\bin\clang-tidy.exe"
if (-not (Test-Path $tidy)) {
    Write-Host "clang-tidy not found: install the 'C++ Clang tools for Windows' Visual Studio component" -ForegroundColor Red
    exit 1
}

cmd /c "call `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>nul && cmake -S `"$root`" -B `"$build`" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON >nul"
if ($LASTEXITCODE -ne 0) { exit 1 }

# The portable code and the Linux backends are already covered by tools/lint.sh.
$windowsOnly = '[\\/](host|config)[\\/]|Win32\.cpp$|FontGdi\.cpp$|BackBuffer\.cpp$|SystemMetrics\.cpp$|[\\/]Benchmark\.cpp$|[\\/]dual-screensaver\.cpp$'
$files = (Get-Content (Join-Path $build 'compile_commands.json') -Raw | ConvertFrom-Json) |
    ForEach-Object { $_.file } | Where-Object { $_ -match $windowsOnly } | Sort-Object -Unique

Write-Host "==> clang-tidy ($($files.Count) files)"
$logs = Join-Path $build 'tidy'
New-Item -ItemType Directory -Force $logs | Out-Null
$running = @()
$i = 0
foreach ($file in $files) {
    while (@($running | Where-Object { -not $_.HasExited }).Count -ge [Environment]::ProcessorCount) {
        Start-Sleep -Milliseconds 200
    }
    $i++
    $running += Start-Process -FilePath $tidy -NoNewWindow -PassThru `
        -ArgumentList @('-p', "`"$build`"", "--config-file=`"$root\.clang-tidy`"", '--quiet', "`"$file`"") `
        -RedirectStandardOutput (Join-Path $logs "$i.txt") -RedirectStandardError (Join-Path $logs "$i.err")
}
$running | ForEach-Object { $_.WaitForExit() }

# Our own files only; include-cleaner's reports of symbols that arrive through windows.h are noise.
$own = [regex]::Escape((Join-Path $root 'dual-screensaver')) + '.*(warning|error):'
$findings = Get-ChildItem $logs -Filter '*.txt' | Get-Content |
    Where-Object { $_ -match $own -and $_ -notmatch 'no header providing' } | Sort-Object -Unique
$findings | ForEach-Object { $_.Replace("$root\", '') }
if ($findings) { exit 1 }
Write-Host "==> lint clean" -ForegroundColor Green
