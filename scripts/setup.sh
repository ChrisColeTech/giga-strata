#!/usr/bin/env bash
# One-time setup: installs aqtinstall into the venv, then Qt (clang_64) into ~/Qt.
# Safe to re-run: skips whatever is already present.
# Log: logs/setup.log
set -uo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=_env.sh
source "$SCRIPT_DIR/_env.sh"

if [ -f "$QT_DIR/lib/cmake/Qt6/Qt6Config.cmake" ]; then
    echo "[SETUP] Qt $GIGA_STRATA_QT_VERSION already installed at \"$QT_DIR\""
    exit 0
fi

echo "[SETUP] Installing aqtinstall..."
"$PY" -m pip install --disable-pip-version-check -q aqtinstall==3.3.0 >"$LOGS/setup.log" 2>&1 || {
    echo "[SETUP] FAILED - $LOGS/setup.log"; tail -20 "$LOGS/setup.log"; exit 1;
}

echo "[SETUP] Downloading Qt $GIGA_STRATA_QT_VERSION clang_64 into $GIGA_STRATA_QT_ROOT (about 1 GB)..."
"$PY" -m aqt install-qt mac desktop "$GIGA_STRATA_QT_VERSION" clang_64 -O "$GIGA_STRATA_QT_ROOT" >>"$LOGS/setup.log" 2>&1 || {
    echo "[SETUP] FAILED - $LOGS/setup.log"; tail -20 "$LOGS/setup.log"; exit 1;
}
if [ ! -f "$QT_DIR/lib/cmake/Qt6/Qt6Config.cmake" ]; then
    echo "[SETUP] FAILED - Qt6Config.cmake missing under \"$QT_DIR\""; exit 1
fi

echo "[SETUP] SUCCESS - Qt at $QT_DIR - logs/setup.log"
