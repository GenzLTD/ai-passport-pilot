# ESP-IDF 5.5 environment activator for Windows PowerShell 5.1+.
# Copy of the local D:\esp\activate.ps1, made portable for team members.
#
# Usage:
#   . .\activate-esp-idf.ps1                       # activate in CURRENT shell
#   $env:IDF_ROOT = 'E:\esp'; . .\activate-esp-idf.ps1   # custom install root
#   idf.py build                                   # from any project dir
#
# Why this exists: the official esp-idf\export.ps1 misdetects the shell as
# cmd.exe on some Windows PowerShell 5.1 setups, and the legacy exporter hits
# a duplicate-env-key bug when HTTP_PROXY/https_proxy both exist. This script
# sets the same environment directly. It de-duplicates PATH on every call so
# repeated activation in one shell does not grow PATH.

# PS 5.1 treats native-command stderr (harmless CMake warnings) as terminating
# errors when ErrorActionPreference is Stop, which aborts idf.py builds.
$ErrorActionPreference = 'Continue'

$IDF_ROOT  = if ($env:IDF_ROOT) { $env:IDF_ROOT } else { 'D:\esp' }
$IDF_PATH  = Join-Path $IDF_ROOT 'esp-idf'
$IDF_TOOLS = Join-Path $IDF_ROOT 'tools'

# Tool versions installed by ESP-IDF 5.5.3 (edit if your versions differ).
$PY_ENV_NAME    = 'idf5.5_py3.13_env'
$GDB_VER        = '16.3_20250913'
$RISCV_VER      = 'esp-14.2.0_20251107'
$CMAKE_VER      = '3.30.2'
$NINJA_VER      = '1.12.1'
$IDFEXE_VER     = '1.0.3'
$CCACHE_VER     = '4.12.1'
$OPENOCD_VER    = 'v0.12.0-esp32-20251215'
$ROM_ELFS_VER   = '20241011'

$PY_ENV     = Join-Path $IDF_TOOLS "python_env\$PY_ENV_NAME"
$IDF_PY     = Join-Path $PY_ENV 'Scripts\python.exe'
$IDF_SCRIPT = Join-Path $IDF_PATH 'tools\idf.py'

if (-not (Test-Path $IDF_PY))     { throw "Missing Python env: $IDF_PY" }
if (-not (Test-Path $IDF_SCRIPT)) { throw "Missing idf.py: $IDF_SCRIPT" }

# idf.py launcher dir (ships alongside this script's sibling idf.py.cmd copy).
$LauncherDir = Join-Path $IDF_ROOT 'bin'
if (-not (Test-Path $LauncherDir)) {
    Write-Warning "Launcher dir not found: $LauncherDir — 'idf.py' may resolve to idf-exe's stub."
}

# Tool bins must come BEFORE system equivalents (ServBay ships cmake 4.4.4 /
# ninja 1.13.2, which ESP-IDF rejects).
$ToolBins = @(
    $LauncherDir
    "$IDF_TOOLS\tools\riscv32-esp-elf-gdb\$GDB_VER\riscv32-esp-elf-gdb\bin"
    "$IDF_TOOLS\tools\riscv32-esp-elf\$RISCV_VER\riscv32-esp-elf\bin"
    "$IDF_TOOLS\tools\cmake\$CMAKE_VER\cmake-$CMAKE_VER-windows-x86_64\bin"
    "$IDF_TOOLS\tools\cmake\$CMAKE_VER\bin"
    "$IDF_TOOLS\tools\ninja\$NINJA_VER"
    "$IDF_TOOLS\tools\idf-exe\$IDFEXE_VER"
    "$IDF_TOOLS\tools\ccache\$CCACHE_VER\ccache-$CCACHE_VER-windows-x86_64"
    "$IDF_TOOLS\tools\openocd-esp32\$OPENOCD_VER\openocd-esp32\bin"
    "$PY_ENV\Scripts"
    "$IDF_PATH\tools"
) | Where-Object { $_ -and (Test-Path $_) }

# Strip any previous activation from PATH, then prepend the tool bins.
$ExistingToolBins = $ToolBins | ForEach-Object { $_.TrimEnd('\') }
$BasePath = ($env:PATH -split ';' | Where-Object {
    $_ -and -not ($ExistingToolBins -contains $_.TrimEnd('\'))
}) -join ';'
$env:PATH = (($ToolBins | ForEach-Object { $_.TrimEnd('\') }) -join ';') + ';' + $BasePath

$env:IDF_PATH            = $IDF_PATH
$env:IDF_TOOLS_PATH      = $IDF_TOOLS
$env:IDF_PYTHON_ENV_PATH = $PY_ENV
$env:ESP_IDF_VERSION     = '5.5'
$env:ESP_ROM_ELF_DIR     = "$IDF_TOOLS\tools\esp-rom-elfs\$ROM_ELFS_VER\"
$env:OPENOCD_SCRIPTS     = "$IDF_TOOLS\tools\openocd-esp32\$OPENOCD_VER\openocd-esp32\share\openocd\scripts"

Write-Host "ESP-IDF 5.5 activated." -ForegroundColor Green
Write-Host "  IDF_PATH  = $IDF_PATH"
Write-Host "  Tools     = $IDF_TOOLS"
Write-Host "  Python    = $IDF_PY"
Write-Host "Run 'idf.py build' from a project directory."
