#!/usr/bin/env bash
# Launches the built app: release first, debug as fallback.
# macOS: `open` gives proper Finder/LaunchServices behavior (dock icon, activation).
# Linux: runs build/<config>/bin/giga-strata against the Qt install it was built with.
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if [ "$(uname -s)" = "Linux" ]; then
    APP="$ROOT/build/release/bin/giga-strata"
    [ -x "$APP" ] || APP="$ROOT/build/debug/bin/giga-strata"
    if [ ! -x "$APP" ]; then
        echo "[START] giga-strata not built. Run scripts/build.sh release"
        exit 1
    fi
    exec "$APP" "$@"
fi

APP="$ROOT/build/release/bin/Giga Strata.app"
[ -d "$APP" ] || APP="$ROOT/build/debug/bin/Giga Strata.app"
if [ ! -d "$APP" ]; then
    echo "[START] Giga Strata.app not built. Run scripts/build.sh release"
    exit 1
fi
open "$APP"
