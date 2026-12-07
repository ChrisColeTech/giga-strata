#!/usr/bin/env bash
# Generates build/debug or build/release with CMake + Ninja + Qt (arm64 macOS or x86-64/arm64 Linux).
# Usage: scripts/configure.sh [debug|release]     (default: debug)
# Log:   logs/configure_<config>.log
set -uo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=_env.sh
source "$SCRIPT_DIR/_env.sh"

CONFIG="${1:-debug}"
case "$CONFIG" in
    debug)   BUILD_TYPE=Debug ;;
    release) BUILD_TYPE=Release ;;
    *) echo "[CONFIGURE] FAILED - unknown config \"$CONFIG\"; use debug or release"; exit 1 ;;
esac
BUILD_DIR="$ROOT/build/$CONFIG"
LOG="$LOGS/configure_$CONFIG.log"

if [ ! -f "$QT_DIR/lib/cmake/Qt6/Qt6Config.cmake" ]; then
    echo "[CONFIGURE] FAILED - Qt not installed at \"$QT_DIR\"; run scripts/setup.sh first"
    exit 1
fi
if [ ! -f "$ROOT/CMakeLists.txt" ]; then
    echo "[CONFIGURE] FAILED - no CMakeLists.txt at \"$ROOT\""
    exit 1
fi

PLATFORM_ARGS=()
if [ "$OS" = "Darwin" ]; then
    PLATFORM_ARGS=(-DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0)
fi

"$CMAKE" -S "$ROOT" -B "$BUILD_DIR" -G Ninja \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
    -DCMAKE_MAKE_PROGRAM="$NINJA" \
    -DCMAKE_PREFIX_PATH="$QT_DIR" \
    "${PLATFORM_ARGS[@]}" \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON >"$LOG" 2>&1 || {
    echo "[CONFIGURE] FAILED - logs/configure_${CONFIG}.log"; grep -i "error" "$LOG" | head -20; exit 1;
}

echo "[CONFIGURE] SUCCESS - $BUILD_TYPE - logs/configure_${CONFIG}.log"
