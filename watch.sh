#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BUILD_DIR="$SCRIPT_DIR/build"
SIM="$BUILD_DIR/hot_plate_sim"

command -v entr &>/dev/null || { echo "ERROR: entr not found. Run: brew install entr"; exit 1; }
[ -d "$BUILD_DIR" ] || { echo "ERROR: run cmake -B build first"; exit 1; }

echo "=== hot-plate dev watch — Ctrl-C to stop ==="
while true; do
    find "$SCRIPT_DIR/src" \( -name '*.c' -o -name '*.h' \) \
        | entr -d -r sh -c "make -C '$BUILD_DIR' 2>&1 && '$SIM'"
done
