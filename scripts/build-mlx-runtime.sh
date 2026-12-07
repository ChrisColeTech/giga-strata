#!/usr/bin/env bash
# Builds the MLX runtime that build.sh copies into Giga Strata.app/Contents/Resources/mlx-runtime
# (docs/08 section 7): python-build-standalone plus the packages packaging/mlx-runtime.lock pins,
# each checked against its sha256. The result, build/mlx-runtime, is reused until the lock or this
# script changes. macOS on Apple silicon only; elsewhere it skips (exit 0).
#   bin/python3          the interpreter the app runs with -I -B -u
#   mlx_models.json      the architectures this mlx-vlm runs (MlxRuntime reads it, no Python start)
#   BUILD_INFO.txt       versions and the lock's hash
# Usage: scripts/build-mlx-runtime.sh
# Log:   logs/mlx_runtime.log
set -uo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=_env.sh
source "$SCRIPT_DIR/_env.sh"
set +e

LOCK="$ROOT/packaging/mlx-runtime.lock"
SERVE_SCRIPT="$ROOT/packaging/mlx/giga_mlx_serve.py"
OUT="$ROOT/build/mlx-runtime"
DOWNLOADS="$ROOT/build/mlx-downloads"
RUNTIME_LOG="$LOGS/mlx_runtime.log"

if [ "$OS" != "Darwin" ] || [ "$(uname -m)" != "arm64" ]; then
    echo "[MLX-RUNTIME] SKIPPED - MLX runs on Apple silicon Macs only"
    exit 0
fi

fail() {
    echo "[MLX-RUNTIME] FAILED - $1 - logs/mlx_runtime.log"
    tail -15 "$RUNTIME_LOG"
    exit 1
}

STAMP="$(cat "$LOCK" "$0" | shasum -a 256 | awk '{print $1}')"
if [ -x "$OUT/bin/python3" ] && [ "$(cat "$OUT/.stamp" 2>/dev/null)" = "$STAMP" ]; then
    echo "[MLX-RUNTIME] UP-TO-DATE - \"$OUT\""
    exit 0
fi

: >"$RUNTIME_LOG"
PYTHON_URL="$(awk '$2 == "@python-url" {print $3}' "$LOCK")"
PYTHON_SHA="$(awk '$2 == "@python-sha256" {print $3}' "$LOCK")"
[ -n "$PYTHON_URL" ] && [ -n "$PYTHON_SHA" ] || fail "the lock names no Python (@python-url/@python-sha256)"
mkdir -p "$DOWNLOADS/wheels"
TARBALL="$DOWNLOADS/$(basename "$PYTHON_URL")"
if [ ! -f "$TARBALL" ]; then
    curl -fsSL --retry 3 -o "$TARBALL.part" "$PYTHON_URL" >>"$RUNTIME_LOG" 2>&1 \
        && mv "$TARBALL.part" "$TARBALL" || fail "downloading $PYTHON_URL"
fi
if [ "$(shasum -a 256 "$TARBALL" | awk '{print $1}')" != "$PYTHON_SHA" ]; then
    rm -f "$TARBALL"
    fail "$(basename "$TARBALL") does not match its sha256 in the lock"
fi

STAGE="$OUT.partial"
rm -rf "$STAGE"
mkdir -p "$STAGE"
tar -xzf "$TARBALL" -C "$STAGE" --strip-components=1 >>"$RUNTIME_LOG" 2>&1 || fail "unpacking Python"
RT_PY="$STAGE/bin/python3"

# Wheels for the runtime's own platform tags only, so each pin resolves to the one hashed file.
"$RT_PY" -I -m pip download --disable-pip-version-check --require-hashes --no-deps --only-binary=:all: \
    --python-version 3.13 --platform macosx_14_0_arm64 --platform macosx_11_0_arm64 --platform any \
    -d "$DOWNLOADS/wheels" -r "$LOCK" >>"$RUNTIME_LOG" 2>&1 || fail "downloading the locked wheels"
"$RT_PY" -I -m pip install --disable-pip-version-check --require-hashes --no-deps --no-index \
    --find-links "$DOWNLOADS/wheels" -r "$LOCK" >>"$RUNTIME_LOG" 2>&1 || fail "installing the locked wheels"

# What a server never uses: the installer, Tk/IDLE and C headers.
LIB="$STAGE/lib/python3.13"
rm -rf "$LIB/site-packages/pip" "$LIB/site-packages"/pip-*.dist-info "$LIB/ensurepip" "$LIB/idlelib" \
    "$LIB/tkinter" "$LIB/turtledemo" "$LIB/lib-dynload"/_tkinter.* "$STAGE/lib"/tcl* "$STAGE/lib"/tk* \
    "$STAGE/lib"/itcl* "$STAGE/lib"/thread* "$STAGE/lib"/libtcl* "$STAGE/lib"/libtk* "$STAGE/include"
# pip's console scripts (hf, uvicorn, ...) carry this build's absolute path in their #! line.
find "$STAGE/bin" -mindepth 1 ! -name 'python*' -exec rm -rf {} + >>"$RUNTIME_LOG" 2>&1

# Some wheels keep their CI machine's absolute rpath (e.g. Pillow's /Users/runner/...): never
# found, but the bundle gate rejects any absolute rpath, so drop it and re-sign that file.
while IFS= read -r -d '' FILE; do
    file "$FILE" | grep -q 'Mach-O' || continue
    otool -l "$FILE" | awk '/cmd LC_RPATH/{getline; getline; print $2}' | grep -v '^@' | sort -u \
        | while IFS= read -r RPATH; do
            install_name_tool -delete_rpath "$RPATH" "$FILE" >>"$RUNTIME_LOG" 2>&1 \
                && codesign --force --sign - "$FILE" >>"$RUNTIME_LOG" 2>&1 \
                && echo "dropped rpath $RPATH from ${FILE#"$STAGE/"}" >>"$RUNTIME_LOG"
        done
done < <(find "$STAGE" -type f \( -name '*.so' -o -name '*.dylib' -o -perm -u+x \) -print0)

# The app runs Python with -B inside a signed bundle, so compile everything now; hash-based .pyc
# stay valid whatever the files' times become when the .app is copied.
"$RT_PY" -I -m compileall -q -j 0 --invalidation-mode unchecked-hash "$LIB" >>"$RUNTIME_LOG" 2>&1 \
    || fail "compiling the runtime"
"$RT_PY" -I -B "$SERVE_SCRIPT" --list-models >"$STAGE/mlx_models.json" 2>>"$RUNTIME_LOG" \
    || fail "listing the engine's model types (import mlx_vlm)"

MLX_VLM="$("$RT_PY" -I -B -c 'import json,sys; print(json.load(open(sys.argv[1]))["mlx_vlm"])' \
    "$STAGE/mlx_models.json")"
{
    echo "python: $("$RT_PY" -I -B --version 2>&1) ($(basename "$PYTHON_URL"))"
    echo "mlx-vlm: $MLX_VLM"
    echo "lock sha256: $(shasum -a 256 "$LOCK" | awk '{print $1}')"
} >"$STAGE/BUILD_INFO.txt"
echo "$STAMP" >"$STAGE/.stamp"
rm -rf "$OUT"
mv "$STAGE" "$OUT"
echo "[MLX-RUNTIME] SUCCESS - mlx-vlm $MLX_VLM, $(du -sh "$OUT" | awk '{print $1}') - \"$OUT\""
exit 0
