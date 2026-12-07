#!/usr/bin/env bash
# One-time setup: installs aqtinstall into the venv, then Qt (clang_64 on macOS, linux_gcc_64 on
# Linux) into ~/Qt. Linux also needs the system packages in docs/07 section 3.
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

if [ "$OS" = "Darwin" ]; then AQT_HOST=mac; AQT_ARCH=clang_64; else AQT_HOST=linux; AQT_ARCH=linux_gcc_64; fi
echo "[SETUP] Downloading Qt $GIGA_STRATA_QT_VERSION $AQT_ARCH into $GIGA_STRATA_QT_ROOT (about 1 GB)..."
"$PY" -m aqt install-qt "$AQT_HOST" desktop "$GIGA_STRATA_QT_VERSION" "$AQT_ARCH" -O "$GIGA_STRATA_QT_ROOT" \
        >>"$LOGS/setup.log" 2>&1 || {
    echo "[SETUP] FAILED - $LOGS/setup.log"; tail -20 "$LOGS/setup.log"; exit 1;
}
if [ ! -f "$QT_DIR/lib/cmake/Qt6/Qt6Config.cmake" ]; then
    echo "[SETUP] FAILED - Qt6Config.cmake missing under \"$QT_DIR\""; exit 1
fi

echo "[SETUP] SUCCESS - Qt at $QT_DIR - logs/setup.log"
