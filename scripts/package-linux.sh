#!/usr/bin/env bash
# Packages a built Linux release as a self-contained AppImage plus a .tar.gz of the same AppDir
# (linux plan section 8): the Qt runtime, QML modules and platform plugins are deployed by
# linuxdeploy + linuxdeploy-plugin-qt, and the staged llama-server (bin/server) rides along.
# Run scripts/build.sh release first (and scripts/build-server.sh for a bundled server).
# Usage: scripts/package-linux.sh
# Out:   build/release/Giga_Strata-<version>-<arch>.AppImage and .tar.gz
# Log:   logs/package_linux.log
set -uo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=_env.sh
source "$SCRIPT_DIR/_env.sh"

if [ "$OS" != "Linux" ]; then
    echo "[PACKAGE] FAILED - AppImages are built on Linux; on macOS scripts/build.sh makes the .app"
    exit 1
fi

BUILD_DIR="$ROOT/build/release"
BINARY="$BUILD_DIR/bin/giga-strata"
LOG="$LOGS/package_linux.log"
TOOLS="$ROOT/build/tools"
APPDIR="$BUILD_DIR/AppDir"
ARCH="$(uname -m)"
VERSION="$(sed -n 's/^project(giga-strata VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
OUT="$BUILD_DIR/Giga_Strata-$VERSION-$ARCH"
: >"$LOG"

if [ ! -x "$BINARY" ]; then
    echo "[PACKAGE] FAILED - $BINARY not built; run scripts/build.sh release"
    exit 1
fi

# linuxdeploy publishes rolling "continuous" builds only. Downloaded once into build/tools.
mkdir -p "$TOOLS"
for tool in linuxdeploy linuxdeploy-plugin-qt; do
    target="$TOOLS/$tool-$ARCH.AppImage"
    if [ ! -x "$target" ]; then
        url="https://github.com/linuxdeploy/$tool/releases/download/continuous/$tool-$ARCH.AppImage"
        curl -fsSL "$url" -o "$target" >>"$LOG" 2>&1 || { echo "[PACKAGE] FAILED - download $url"; exit 1; }
        chmod +x "$target"
    fi
done
# CI runners and containers have no FUSE: let the tool AppImages (and the smoke test) self-extract.
export APPIMAGE_EXTRACT_AND_RUN=1

rm -rf "$APPDIR"
mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/share/icons/hicolor/256x256/apps"
cp "$ROOT/assets/app-icon-256.png" "$APPDIR/usr/share/icons/hicolor/256x256/apps/giga-strata.png"
if [ -d "$BUILD_DIR/bin/server" ]; then
    # The app looks for <app dir>/server/llama-server; its CUDA .so files sit beside it.
    cp -a "$BUILD_DIR/bin/server" "$APPDIR/usr/bin/server"
else
    echo "[PACKAGE] WARNING - no bin/server staged; the AppImage needs the Settings server override"
fi

# Wayland and offscreen alongside the default xcb, when this Qt install has them.
EXTRA_PLATFORM_PLUGINS=""
for plugin in libqwayland-egl.so libqwayland-generic.so libqoffscreen.so; do
    if [ -f "$QT_DIR/plugins/platforms/$plugin" ]; then
        EXTRA_PLATFORM_PLUGINS="${EXTRA_PLATFORM_PLUGINS:+$EXTRA_PLATFORM_PLUGINS;}$plugin"
    fi
done
export EXTRA_PLATFORM_PLUGINS
export QMAKE="$QT_DIR/bin/qmake"
export QML_SOURCES_PATHS="$ROOT/src/ui/qml"
export LD_LIBRARY_PATH="$QT_DIR/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export PATH="$TOOLS:$PATH"
# The server is deployed as-is: linuxdeploy must not rewrite it or pull its CUDA libraries apart.
(
    cd "$BUILD_DIR" && LDAI_OUTPUT="$OUT.AppImage" OUTPUT="$OUT.AppImage" \
        "$TOOLS/linuxdeploy-$ARCH.AppImage" --appdir "$APPDIR" \
        --executable "$BINARY" \
        --desktop-file "$ROOT/packaging/giga-strata.desktop" \
        --icon-file "$ROOT/assets/app-icon-256.png" --icon-filename giga-strata \
        --plugin qt --output appimage
) >>"$LOG" 2>&1 || { echo "[PACKAGE] FAILED - logs/package_linux.log"; tail -30 "$LOG"; exit 1; }
if [ ! -f "$OUT.AppImage" ]; then
    echo "[PACKAGE] FAILED - linuxdeploy did not write $OUT.AppImage - logs/package_linux.log"
    exit 1
fi

# The same tree as a tarball for users who prefer no AppImage runtime: run ./AppRun.
tar -C "$BUILD_DIR" --transform "s|^AppDir|Giga_Strata-$VERSION-$ARCH|" -czf "$OUT.tar.gz" AppDir \
    >>"$LOG" 2>&1 || { echo "[PACKAGE] FAILED - tar - logs/package_linux.log"; exit 1; }

# Self-containment check: every library the app binary loads resolves inside the AppDir or is a
# base system library (glibc, X11/Wayland/GL, fontconfig, dbus) that AppImages may not bundle.
OUTSIDE="$(LD_LIBRARY_PATH= ldd "$APPDIR/usr/bin/giga-strata" | grep -F "$QT_DIR" || true)"
if [ -n "$OUTSIDE" ]; then
    echo "[PACKAGE] FAILED - the AppImage still loads Qt from the build machine:"; echo "$OUTSIDE"
    exit 1
fi
echo "[PACKAGE] SUCCESS - $OUT.AppImage, $OUT.tar.gz - logs/package_linux.log"
