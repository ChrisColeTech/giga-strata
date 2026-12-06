#!/usr/bin/env bash
# Deletes a build directory. Use when CMake cache or objects go stale.
# Usage: scripts/clean.sh [debug|release|all]    (default: debug)
set -uo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=_env.sh
source "$SCRIPT_DIR/_env.sh"

CONFIG="${1:-debug}"
if [ "$CONFIG" = "all" ]; then
    rm -rf "$ROOT/build"
    echo "[CLEAN] removed build/"
    exit 0
fi
case "$CONFIG" in
    debug|release) ;;
    *) echo "[CLEAN] FAILED - unknown config \"$CONFIG\"; use debug, release or all"; exit 1 ;;
esac
rm -rf "$ROOT/build/$CONFIG"
echo "[CLEAN] removed build/$CONFIG"
