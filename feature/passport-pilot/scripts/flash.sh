#!/usr/bin/env bash
# Flash a pilot badge. Requires explicit confirmation; never auto-flashes.
# Usage: PORT=/dev/ttyUSB0 bash feature/passport-pilot/scripts/flash.sh
set -euo pipefail

PORT="${PORT:-${1:-}}"
if [[ -z "$PORT" ]]; then
  echo "ERROR: set PORT, e.g. PORT=/dev/ttyUSB0 bash $0" >&2
  exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(git -C "$SCRIPT_DIR" rev-parse --show-toplevel)"
cd "$ROOT"

FIRMWARE="build/FoloToy-AI-Passport-full.bin"
if [[ ! -f "$FIRMWARE" ]]; then
  echo "ERROR: $FIRMWARE missing. Run scripts/build.sh first." >&2
  exit 1
fi

if ! command -v idf.py >/dev/null 2>&1; then
  echo "ERROR: idf.py not found. Source ESP-IDF export.sh first." >&2
  exit 1
fi

echo "Target port : $PORT"
echo "Firmware    : $FIRMWARE"
echo "SHA256      : $(cat build/full.bin.sha256 2>/dev/null || echo 'not recorded')"
echo
echo "This will OVERWRITE the firmware on the connected device."
echo "Device #1 (golden master) must NEVER be flashed."
read -r -p "Type the badge suffix (e.g. defc) to confirm: " CONFIRM
if [[ ${#CONFIRM} -lt 3 ]]; then
  echo "ABORT: confirmation too short." >&2
  exit 1
fi

echo "== flashing $CONFIRM on $PORT =="
idf.py -p "$PORT" flash
echo "DONE. Record the result in docs/assets/events-$CONFIRM.jsonl as passport.badge.flashed."
