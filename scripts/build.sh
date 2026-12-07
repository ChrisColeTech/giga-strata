#!/usr/bin/env bash
# Builds every target, then stages the bundled llama-server (docs/05 section 7) when a fork is
# present. On macOS it also deploys the Qt runtime into the .app so it runs on its own (NFR-1),
# checks the bundle is self-contained and ad-hoc signs it. On Linux the build folder runs against
# the Qt install; scripts/package-linux.sh makes the self-contained AppImage (docs/07 section 8).
# Configures first if the build dir is empty.
# Usage: scripts/build.sh [debug|release] [target]   (default: debug, all targets)
# Logs:  logs/build_<config>.log, logs/deploy_<config>.log, logs/server_<config>.log
# Fork:  GIGA_STRATA_FORK_DIR overrides <root>/third_party/llama.cpp-upstream (worktrees have none)
set -uo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=_env.sh
source "$SCRIPT_DIR/_env.sh"

CONFIG="${1:-debug}"
TARGET="${2:-}"
BUILD_DIR="$ROOT/build/$CONFIG"
LOG="$LOGS/build_$CONFIG.log"
: >"$LOG"

if [ ! -f "$BUILD_DIR/build.ninja" ]; then
    "$SCRIPT_DIR/configure.sh" "$CONFIG" || exit 1
fi

# A CMakeLists edit only reaches build.ninja when ninja regenerates it; do that before
# asking it about targets, or new targets look undefined.
"$NINJA" -C "$BUILD_DIR" build.ninja >"$LOGS/regenerate_$CONFIG.log" 2>&1
if [ -n "$TARGET" ] && ! "$NINJA" -C "$BUILD_DIR" -t query "$TARGET" >/dev/null 2>&1; then
    echo "[BUILD] FAILED - target \"$TARGET\" is not defined in build/$CONFIG"
    exit 1
fi

if ! "$NINJA" -C "$BUILD_DIR" -j "$JOBS" $TARGET >"$LOG" 2>&1; then
    echo "[BUILD] FAILED - \"$LOG\""
    grep -iE "error|warning" "$LOG" | head -40
    exit 1
fi

# A real run always prints "[n/m]" progress or "no work to do", so their absence is a failure.
if ! grep -Eq '^\[[0-9]' "$LOG" && ! grep -q 'no work to do' "$LOG"; then
    echo "[BUILD] FAILED - ninja did not run"
    exit 1
fi

# R32 is about project-code compiler warnings. ld's "ignoring duplicate libraries" (CMake links
# the static libs through both the app and its QML plugin) is not one of those.
if grep 'warning:' "$LOG" | grep -qv 'ld: warning:'; then
    echo "[BUILD] FAILED - warnings present (R32 requires warning-free) - \"$LOG\""
    grep 'warning:' "$LOG" | grep -v 'ld: warning:' | head -20
    exit 1
fi
echo "[BUILD] SUCCESS - $CONFIG - \"$LOG\""

if [ "$OS" = "Linux" ]; then
    # bin/giga-strata looks for bin/server/llama-server, as on Windows.
    "$SCRIPT_DIR/stage-server.sh" "$CONFIG" || exit $?
    exit 0
fi

APP="$BUILD_DIR/bin/Giga Strata.app"
if [ ! -d "$APP" ]; then
    echo "[DEPLOY] SKIPPED - \"$APP\" not built yet"
    exit 0
fi
if ! "$QT_DIR/bin/macdeployqt" "$APP" -qmldir="$ROOT/src/ui/qml" -always-overwrite \
        >"$LOGS/deploy_$CONFIG.log" 2>&1; then
    echo "[DEPLOY] FAILED - logs/deploy_$CONFIG.log"
    tail -20 "$LOGS/deploy_$CONFIG.log"
    exit 1
fi
echo "[DEPLOY] SUCCESS - \"$APP\" is self-contained - logs/deploy_$CONFIG.log"

# Stage the llama-server before signing so the code seal covers it: anything added after
# codesign invalidates the bundle signature (mac plan 9.1).
"$SCRIPT_DIR/stage-server.sh" "$CONFIG" || exit $?

# The MLX runtime (docs/08 section 7), also before signing: build/mlx-runtime, built or reused by
# build-mlx-runtime.sh from packaging/mlx-runtime.lock, copied whole into Contents/Resources.
"$SCRIPT_DIR/build-mlx-runtime.sh" || exit $?
MLX_RUNTIME="$APP/Contents/Resources/mlx-runtime"
rm -rf "$MLX_RUNTIME"
ditto "$ROOT/build/mlx-runtime" "$MLX_RUNTIME" || {
    echo "[MLX-RUNTIME] FAILED - copying it into the .app"; exit 1;
}

# Self-containment gate: the .app must run after being moved anywhere (e.g. /Applications) on a
# Mac without Qt, Homebrew or this checkout. Every Mach-O may load only system libraries or
# something inside the bundle (@rpath/@executable_path/@loader_path), and may carry no absolute
# rpath. macdeployqt copies every Qt SQL driver, and Qt's builds of mimer/odbc/psql link
# /usr/local and Postgres.app; the app uses no SQL, so a plugin with an outside dependency is
# removed. Anything else that reaches outside fails the build. The MLX runtime's Mach-O files
# are its .so/.dylib modules and executables; its ~17,000 Python sources are skipped unread.
SELF_LOG="$LOGS/selfcontained_$CONFIG.log"
: >"$SELF_LOG"
OUTSIDE=0
while IFS= read -r -d '' FILE; do
    file "$FILE" | grep -q 'Mach-O' || continue
    # Dependency lines are tab-indented; the unindented lines are "<file> (architecture x):"
    # headers, one per slice of Qt's universal binaries. A library's own install name (otool -D)
    # is listed too but is not a load; wheels leave theirs as their CI path.
    OWN_ID="$(otool -D "$FILE" | grep -v ':$' || true)"
    DEPS="$(otool -L "$FILE" | grep $'^\t' | awk '{print $1}' | sort -u \
        | grep -vxF -e "${OWN_ID:-/nonexistent}" \
        | grep -vE '^(/usr/lib/|/System/Library/|@rpath/|@executable_path/|@loader_path/)' || true)"
    RPATHS="$(otool -l "$FILE" | awk '/cmd LC_RPATH/{getline; getline; print $2}' \
        | grep -vE '^(@executable_path|@loader_path)' || true)"
    [ -z "$DEPS$RPATHS" ] && continue
    case "$FILE" in
        "$APP/Contents/PlugIns/"*)
            echo "removed plugin ${FILE#"$APP/"} (needs: $DEPS $RPATHS)" >>"$SELF_LOG"
            rm -f "$FILE" ;;
        *)
            echo "OUTSIDE ${FILE#"$APP/"}: $DEPS $RPATHS" >>"$SELF_LOG"
            OUTSIDE=1 ;;
    esac
done < <(find "$APP" -type f \( ! -path "$MLX_RUNTIME/*" -o -name '*.so' -o -name '*.dylib' \
    -o -perm -u+x \) -print0)
if [ "$OUTSIDE" -ne 0 ]; then
    echo "[SELF-CONTAINED] FAILED - the bundle loads files from outside itself - logs/selfcontained_$CONFIG.log"
    grep '^OUTSIDE' "$SELF_LOG" | head -20
    exit 1
fi
echo "[SELF-CONTAINED] SUCCESS - $(grep -c '^removed' "$SELF_LOG") unusable plugin(s) removed - logs/selfcontained_$CONFIG.log"

# Ad-hoc sign so a copy to another Mac does not draw a Gatekeeper "damaged" prompt (mac plan 9.1).
# A hybrid signature is fine for the owner's own machines; no Developer ID/notarization in v1.
codesign --force --deep --sign - "$APP" >"$LOGS/sign_$CONFIG.log" 2>&1 || {
    echo "[SIGN] FAILED - logs/sign_$CONFIG.log"; tail -10 "$LOGS/sign_$CONFIG.log"; exit 1;
}
echo "[SIGN] SUCCESS - ad-hoc signed \"$APP\" - logs/sign_$CONFIG.log"
exit 0
