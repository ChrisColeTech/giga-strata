#!/usr/bin/env bash
# Builds assets/app-icon.icns from the SVG (via an intermediate PNG iconset) using
# macOS's sips/iconutil. Output is committed so a build without the source SVG still works.
# Usage: scripts/make-icns.sh
set -uo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

SRC="$ROOT/assets/app-icon.svg"
OUT="$ROOT/assets/app-icon.icns"
if [ ! -f "$SRC" ]; then
    echo "[ICNS] FAILED - $SRC not found"
    exit 1
fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
ICONSET="$TMP/app-icon.iconset"
mkdir -p "$ICONSET"
BASE="$TMP/base.png"

# sips renders SVG via a 1024px PNG master, then downsamples each iconset entry.
sips -s format png -z 1024 1024 "$SRC" --out "$BASE" >/dev/null 2>&1 || {
    echo "[ICNS] FAILED - sips could not read $SRC"; exit 1;
}
make_png() { # size, name
    sips -z "$1" "$1" "$BASE" --out "$ICONSET/$2" >/dev/null 2>&1
}
make_png 16   icon_16x16.png
make_png 32   icon_16x16@2x.png
make_png 32   icon_32x32.png
make_png 64   icon_32x32@2x.png
make_png 128  icon_128x128.png
make_png 256  icon_128x128@2x.png
make_png 256  icon_256x256.png
make_png 512  icon_256x256@2x.png
make_png 512  icon_512x512.png
make_png 1024 icon_512x512@2x.png
iconutil -c icns "$ICONSET" -o "$OUT" || {
    echo "[ICNS] FAILED - iconutil could not build $OUT"; exit 1;
}
echo "[ICNS] SUCCESS - $OUT"
