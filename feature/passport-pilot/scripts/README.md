<p align="right">
  <a href="README.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Pilot scripts (feature/passport-pilot)

This directory holds scripts **only for the five-device pilot**. The authoritative firmware verification scripts remain in the repository root `tools/`:

- `tools/validate.sh` — repository structure and static checks
- `tools/verify_firmware.py` — firmware artifact verification
- `tools/archive_firmware.py` — firmware archiving

## Scripts

| Script | Purpose | Notes |
|--------|---------|-------|
| `build.sh` | Runs `idf.py build` + `merge-bin` from the repository root and produces `build/FoloToy-AI-Passport-full.bin` and its sha256 | Activate the ESP-IDF environment first (see below) |
| `flash.sh` | Flashing wrapper with an explicit confirmation | **Device #1 golden unit must not be flashed**; requires entering the device's tail number to proceed |
| `verify_events.py` | Validates `docs/assets/events-*.jsonl` against `event-schema.md` | Standard library only; checks event types, required fields, privacy red lines, and `consent` |
| `activate-esp-idf.ps1` | Windows PowerShell environment activation script | Replaces the official `export.ps1` (which misdetects the shell on PowerShell 5.1) |
| `idf.py.cmd` | `idf.py` launcher template | Copy to `<IDF_ROOT>\bin\` and put it first on PATH to avoid the same-named stub from `idf-exe` |

## Activating the ESP-IDF environment (Windows)

The official `export.ps1` misdetects the shell in some PowerShell 5.1 environments, and the legacy version is affected by duplicate proxy variable keys. Use this alternative that sets environment variables directly:

```powershell
# 1. Install dependencies: run ESP-IDF install.ps1 esp32c3 (installed at D:\esp on this machine)
# 2. Copy idf.py.cmd to D:\esp\bin\, then activate in PowerShell:
. .\feature\passport-pilot\scripts\activate-esp-idf.ps1
# 3. Set IDF_ROOT first for a custom install root:
#    $env:IDF_ROOT = 'E:\esp'; . .\feature\passport-pilot\scripts\activate-esp-idf.ps1
# 4. Afterwards use idf.py from any project directory
idf.py build
```

Verified on this machine: `idf.py build` returns 0 with `Project build complete` (ESP-IDF 5.5.3 / ESP32-C3).

## Usage

```bash
# Build
bash feature/passport-pilot/scripts/build.sh

# Flash (adjust the port as needed)
PORT=/dev/ttyUSB0 bash feature/passport-pilot/scripts/flash.sh

# Validate event logs
python3 feature/passport-pilot/scripts/verify_events.py
python3 feature/passport-pilot/scripts/verify_events.py feature/passport-pilot/docs/assets/events-defc.jsonl
```

## Source boundaries

- **Repository root**: the official FoloToy `main` baseline (MIT), the firmware source of truth.
- **`vendor/passport-os/`**: full source of a community downstream fork (MIT), brought in as a subtree for reference and component reuse only; it is **not the build root** of this pilot firmware.
- **This directory**: pilot-specific scripts that do not modify the contracts of upstream `components/bsp` or `main`. For firmware changes, open a new `feature/*` branch from `upstream/main`.
