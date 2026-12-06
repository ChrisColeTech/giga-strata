#!/usr/bin/env bash
# Launches the built app: release first, debug as fallback.
# `open` gives proper Finder/LaunchServices behavior (dock icon, activation).
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

APP="$ROOT/build/release/bin/Giga Strata.app"
[ -d "$APP" ] || APP="$ROOT/build/debug/bin/Giga Strata.app"
if [ ! -d "$APP" ]; then
    echo "[START] Giga Strata.app not built. Run scripts/build.sh release"
    exit 1
fi
open "$APP"
