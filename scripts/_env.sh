#!/usr/bin/env bash
# Shared environment for every macOS and Linux build script. `source`d by them, never run
# directly. Resolves every tool to an absolute path so nothing depends on the caller's PATH.
#
# Exports: ROOT LOGS PY CMAKE CTEST NINJA QT_DIR JOBS OS (Darwin|Linux)
# Overrides (optional env vars): GIGA_STRATA_VENV, GIGA_STRATA_QT_VERSION,
#                               GIGA_STRATA_QT_ROOT, GIGA_STRATA_JOBS
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export ROOT
export LOGS="$ROOT/logs"
mkdir -p "$LOGS"

: "${GIGA_STRATA_VENV:=$ROOT/.venv}"
export PY="$GIGA_STRATA_VENV/bin/python"

OS="$(uname -s)"
export OS
case "$OS" in
    Darwin|Linux) ;;
    *) echo "[ENV] FAILED - unsupported OS \"$OS\"; on Windows use the .bat scripts" >&2; exit 1 ;;
esac

# First of: Homebrew (mac), the tool venv (pip cmake/ninja, as on Windows), then PATH.
find_tool() {
    local name="$1"
    for candidate in "/opt/homebrew/bin/$name" "$GIGA_STRATA_VENV/bin/$name"; do
        if [ -x "$candidate" ]; then echo "$candidate"; return; fi
    done
    command -v "$name" || true
}
CMAKE="$(find_tool cmake)"
CTEST="$(find_tool ctest)"
NINJA="$(find_tool ninja)"
export CMAKE CTEST NINJA

: "${GIGA_STRATA_QT_VERSION:=6.8.3}"
: "${GIGA_STRATA_QT_ROOT:=$HOME/Qt}"
# aqt's folder per platform: clang_64 installs to macos/, linux_gcc_64 to gcc_64/.
if [ "$OS" = "Darwin" ]; then QT_ARCH_DIR=macos; else QT_ARCH_DIR=gcc_64; fi
export QT_DIR="$GIGA_STRATA_QT_ROOT/$GIGA_STRATA_QT_VERSION/$QT_ARCH_DIR"

# This rig segfaults compilers under heavy parallel load; 8 jobs is the safe default.
: "${GIGA_STRATA_JOBS:=8}"
export JOBS="$GIGA_STRATA_JOBS"

if [ ! -x "$PY" ]; then
    echo "[ENV] FAILED - Python venv not found at \"$PY\"" >&2
    exit 1
fi
if [ -z "${CMAKE:-}" ] || [ ! -x "$CMAKE" ]; then
    echo "[ENV] FAILED - cmake not found; run: brew install cmake (mac) or pip install cmake into the venv" >&2
    exit 1
fi
if [ -z "${NINJA:-}" ] || [ ! -x "$NINJA" ]; then
    echo "[ENV] FAILED - ninja not found; run: brew install ninja (mac) or pip install ninja into the venv" >&2
    exit 1
fi
