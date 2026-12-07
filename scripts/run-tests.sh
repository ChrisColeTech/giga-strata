#!/usr/bin/env bash
# Runs unit + golden tests through ctest. Builds first so tests never run stale binaries.
# Usage: scripts/run-tests.sh [debug|release]    (default: debug)
# Log:   logs/tests_<config>.log
set -uo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=_env.sh
source "$SCRIPT_DIR/_env.sh"

CONFIG="${1:-debug}"
BUILD_DIR="$ROOT/build/$CONFIG"
LOG="$LOGS/tests_$CONFIG.log"

"$SCRIPT_DIR/build.sh" "$CONFIG" || exit 1

# Test executables are not deployed; the Qt rpath lets them find the frameworks, but the
# offscreen platform plugin is found through the Qt install as well.
if ! "$CTEST" --test-dir "$BUILD_DIR" --output-on-failure --timeout 60 >"$LOG" 2>&1; then
    echo "[TESTS] FAILED - logs/tests_$CONFIG.log"
    grep -E "tests passed|Failed|FAIL!|\*\*\*" "$LOG" | head -40
    exit 1
fi

grep "tests passed" "$LOG" || true
echo "[TESTS] SUCCESS - logs/tests_$CONFIG.log"
