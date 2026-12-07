#!/usr/bin/env bash
# Shared environment for every mac build script. `source`d by them, never run directly.
# Resolves every tool to an absolute path so nothing depends on the caller's PATH.
#
# Exports: ROOT LOGS PY CMAKE CTEST NINJA QT_DIR JOBS
# Overrides (optional env vars): GIGA_STRATA_VENV, GIGA_STRATA_QT_VERSION,
#                               GIGA_STRATA_QT_ROOT, GIGA_STRATA_JOBS
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export ROOT
export LOGS="$ROOT/logs"
mkdir -p "$LOGS"

: "${GIGA_STRATA_VENV:=$ROOT/.venv}"
export PY="$GIGA_STRATA_VENV/bin/python"

# Homebrew's cmake/ninja. Fall back to PATH if the keg is elsewhere.
if [ -x /opt/homebrew/bin/cmake ]; then CMAKE=/opt/homebrew/bin/cmake; else CMAKE="$(command -v cmake)"; fi
if [ -x /opt/homebrew/bin/ctest ]; then CTEST=/opt/homebrew/bin/ctest; else CTEST="$(command -v ctest)"; fi
if [ -x /opt/homebrew/bin/ninja ]; then NINJA=/opt/homebrew/bin/ninja; else NINJA="$(command -v ninja)"; fi
export CMAKE CTEST NINJA

: "${GIGA_STRATA_QT_VERSION:=6.8.3}"
: "${GIGA_STRATA_QT_ROOT:=$HOME/Qt}"
export QT_DIR="$GIGA_STRATA_QT_ROOT/$GIGA_STRATA_QT_VERSION/macos"

# This rig segfaults compilers under heavy parallel load; 8 jobs is the safe default.
: "${GIGA_STRATA_JOBS:=8}"
export JOBS="$GIGA_STRATA_JOBS"

if [ ! -x "$PY" ]; then
    echo "[ENV] FAILED - Python venv not found at \"$PY\"" >&2
    exit 1
fi
if [ -z "${CMAKE:-}" ] || [ ! -x "$CMAKE" ]; then
    echo "[ENV] FAILED - cmake not found; run: brew install cmake" >&2
    exit 1
fi
if [ -z "${NINJA:-}" ] || [ ! -x "$NINJA" ]; then
    echo "[ENV] FAILED - ninja not found; run: brew install ninja" >&2
    exit 1
fi
