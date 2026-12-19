#!/usr/bin/env bash
# Build the AI Passport pilot firmware from the upstream baseline at repo root.
# Output: build/FoloToy-AI-Passport-full.bin (+ .sha256)
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(git -C "$SCRIPT_DIR" rev-parse --show-toplevel)"
cd "$ROOT"

if ! command -v idf.py >/dev/null 2>&1; then
  echo "ERROR: idf.py not found. Source ESP-IDF export.sh first." >&2
  exit 1
fi

echo "== idf.py build =="
idf.py build

echo "== merge-bin =="
# merge-bin executes esptool from inside build/, so a relative "build/..." output
# path resolves to build/build/ and fails. Always pass an absolute path here.
idf.py merge-bin -o "$ROOT/build/FoloToy-AI-Passport-full.bin"

echo "== checksum =="
if command -v sha256sum >/dev/null 2>&1; then
  sha256sum build/FoloToy-AI-Passport-full.bin | tee build/full.bin.sha256
else
  python3 -c "import hashlib,pathlib; p=pathlib.Path('build/FoloToy-AI-Passport-full.bin'); h=hashlib.sha256(p.read_bytes()).hexdigest(); print(h+'  '+str(p)); pathlib.Path('build/full.bin.sha256').write_text(h+'  '+str(p)+'\n')"
fi

echo "OK: build/FoloToy-AI-Passport-full.bin"
