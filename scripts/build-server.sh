#!/usr/bin/env bash
# Builds the fork's llama-server for arm64/Metal as one self-contained binary, ready for
# scripts/stage-server.sh (run by scripts/build.sh) to copy into the .app. Builds whatever the
# fork checkout has checked out; switch branches there first (normally `giga-strata`).
# Usage: scripts/build-server.sh
# Fork:  GIGA_STRATA_FORK_DIR overrides <root>/third_party/llama.cpp-upstream
# Log:   logs/server_build.log
#
# Flags (mac plan sections 17 and 19):
#   GGML_METAL=ON            the GPU backend; EMBED_LIBRARY (default) puts the shaders in the binary
#   BUILD_SHARED_LIBS=OFF    one binary, no sibling dylibs
#   LLAMA_CURL/OPENSSL=OFF   otherwise it links Homebrew OpenSSL and stops being self-contained
#   GGML_NATIVE=OFF          NATIVE tunes for the build machine (-mcpu=native+i8mm on an M2), and
#                            M1 has no i8mm; OFF targets the arm64 macOS baseline (apple-m1)
#   DEPLOYMENT_TARGET=14.0   matches the app (scripts/configure.sh)
#   -ffile-prefix-map        assert messages carry llama.cpp/<file>, not the builder's home path
set -uo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=_env.sh
source "$SCRIPT_DIR/_env.sh"

FORK="${GIGA_STRATA_FORK_DIR:-$ROOT/third_party/llama.cpp-upstream}"
BUILD_DIR="$FORK/build"
LOG="$LOGS/server_build.log"

if [ ! -f "$FORK/CMakeLists.txt" ]; then
    echo "[SERVER-BUILD] FAILED - no llama.cpp checkout at \"$FORK\""
    echo "  git clone -b giga-strata https://github.com/ChrisColeTech/llama.cpp \"$FORK\""
    exit 1
fi

BRANCH="$(git -C "$FORK" rev-parse --abbrev-ref HEAD 2>/dev/null || echo unknown)"
COMMIT="$(git -C "$FORK" rev-parse --short HEAD 2>/dev/null || echo unknown)"
echo "[SERVER-BUILD] $BRANCH @ $COMMIT"
if [ -n "$(git -C "$FORK" status --porcelain --untracked-files=no 2>/dev/null)" ]; then
    echo "[SERVER-BUILD] WARNING - the fork has uncommitted changes; BUILD_INFO.txt will not show them"
fi

{
    "$CMAKE" -S "$FORK" -B "$BUILD_DIR" -G Ninja \
        -DCMAKE_MAKE_PROGRAM="$NINJA" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_OSX_ARCHITECTURES=arm64 \
        -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 \
        -DGGML_METAL=ON \
        -DGGML_NATIVE=OFF \
        -DBUILD_SHARED_LIBS=OFF \
        -DLLAMA_CURL=OFF \
        -DLLAMA_OPENSSL=OFF \
        "-DCMAKE_C_FLAGS=-ffile-prefix-map=$FORK=llama.cpp" \
        "-DCMAKE_CXX_FLAGS=-ffile-prefix-map=$FORK=llama.cpp" \
        "-DCMAKE_OBJC_FLAGS=-ffile-prefix-map=$FORK=llama.cpp" \
    && "$CMAKE" --build "$BUILD_DIR" --target llama-server -j "$JOBS"
} >"$LOG" 2>&1 || {
    echo "[SERVER-BUILD] FAILED - logs/server_build.log"; grep -E "error" "$LOG" | head -20; exit 1;
}

SERVER="$BUILD_DIR/bin/llama-server"
# Self-contained means only system libraries: anything else would be missing on another Mac.
FOREIGN="$(otool -L "$SERVER" | tail -n +2 | awk '{print $1}' | grep -v -E '^(/usr/lib/|/System/Library/)' || true)"
if [ -n "$FOREIGN" ]; then
    echo "[SERVER-BUILD] FAILED - llama-server links non-system libraries:"; echo "$FOREIGN"; exit 1
fi
if grep -q -- "-mcpu=native" "$BUILD_DIR/build.ninja"; then
    echo "[SERVER-BUILD] FAILED - build.ninja still has -mcpu=native (stale cache?); delete \"$BUILD_DIR\""; exit 1
fi
echo "[SERVER-BUILD] SUCCESS - $SERVER - logs/server_build.log"
