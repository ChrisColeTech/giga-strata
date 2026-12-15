#!/usr/bin/env bash
# Copies a self-built llama-server (and its sibling shared libraries) into the folder the app
# looks in, <app dir>/server, with a BUILD_INFO.txt:
#   macOS  build/<config>/bin/Giga Strata.app/Contents/MacOS/server
#   Linux  build/<config>/bin/server
# Skips (exit 0) when no fork/binary is present, exactly as docs/03 does on Windows.
# Usage: scripts/stage-server.sh [debug|release]
# Fork:  GIGA_STRATA_FORK_DIR overrides <root>/third_party/llama.cpp-upstream
#        GIGA_STRATA_SERVER_BIN overrides the built llama-server path
# Log:   logs/server_<config>.log
set -uo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=_env.sh
source "$SCRIPT_DIR/_env.sh"

CONFIG="${1:-debug}"
BUILD_DIR="$ROOT/build/$CONFIG"
if [ "$OS" = "Darwin" ]; then
    SERVER_DIR="$BUILD_DIR/bin/Giga Strata.app/Contents/MacOS/server"
else
    SERVER_DIR="$BUILD_DIR/bin/server"
fi
SERVER_LOG="$LOGS/server_$CONFIG.log"
if [ -n "${GIGA_STRATA_RELEASE_SERVER:-}" ]; then
    # Preserve the pinned build's provenance and bundled runtime libraries.
    mkdir -p "$SERVER_DIR"
    cp -a "$GIGA_STRATA_RELEASE_SERVER/." "$SERVER_DIR/" >"$SERVER_LOG" 2>&1
    test -x "$SERVER_DIR/llama-server"
    cat "$SERVER_DIR/BUILD_INFO.txt"
    exit 0
fi
FORK="${GIGA_STRATA_FORK_DIR:-$ROOT/third_party/llama.cpp-upstream}"

# The fork's CMake build drops llama-server in a few possible places; take the first that exists.
SERVER_BIN="${GIGA_STRATA_SERVER_BIN:-}"
if [ -z "$SERVER_BIN" ]; then
    for candidate in \
        "$FORK/build/bin/llama-server" \
        "$FORK/bin/llama-server" \
        "$FORK/bin/Release/llama-server"; do
        if [ -x "$candidate" ]; then SERVER_BIN="$candidate"; break; fi
    done
fi

{
    echo "fork: \"$FORK\""
    if [ -z "$SERVER_BIN" ] || [ ! -x "$SERVER_BIN" ]; then
        echo "no llama-server binary found"
    else
        echo "binary: $SERVER_BIN"
    fi
} >"$SERVER_LOG" 2>&1

if [ -z "$SERVER_BIN" ] || [ ! -x "$SERVER_BIN" ]; then
    echo "[SERVER] SKIPPED - no llama-server found under \"$FORK\"; use the Settings override"
    exit 0
fi

mkdir -p "$SERVER_DIR"
cp -f "$SERVER_BIN" "$SERVER_DIR/llama-server" >>"$SERVER_LOG" 2>&1 || {
    echo "[SERVER] FAILED - copying $SERVER_BIN failed - logs/server_$CONFIG.log"; exit 1;
}
# A self-built binary may link sibling libraries (.dylib on mac; .so and the CUDA runtime's
# versioned .so.N on Linux); copy them when present, keeping symlinks as symlinks.
for library in "$(dirname "$SERVER_BIN")"/*.dylib "$(dirname "$SERVER_BIN")"/*.so "$(dirname "$SERVER_BIN")"/*.so.*; do
    [ -e "$library" ] || continue
    cp -Pf "$library" "$SERVER_DIR/" >>"$SERVER_LOG" 2>&1 || true
done

{
    echo "commit: $(git -C "$FORK" rev-parse HEAD 2>/dev/null || echo unknown)"
    echo "branch: $(git -C "$FORK" rev-parse --abbrev-ref HEAD 2>/dev/null || echo unknown)"
    echo "built: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
} >"$SERVER_DIR/BUILD_INFO.txt"
echo "[SERVER] SUCCESS - $SERVER_DIR - logs/server_$CONFIG.log"
