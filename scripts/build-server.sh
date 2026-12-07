#!/usr/bin/env bash
# Builds the fork's llama-server, ready for scripts/stage-server.sh (run by scripts/build.sh) to
# copy next to the app. Builds whatever the fork checkout has checked out; switch branches there
# first (normally `giga-strata`).
#   macOS  arm64/Metal, one self-contained binary (mac plan sections 17 and 19)
#   Linux  x86-64/CUDA, the binary plus the CUDA runtime libraries it links, RPATH=$ORIGIN
#          (linux plan section 7)
# Usage: scripts/build-server.sh
# Fork:  GIGA_STRATA_FORK_DIR overrides <root>/third_party/llama.cpp-upstream
# Env:   GIGA_STRATA_SERVER_BACKEND=cuda|cpu (Linux; default cuda, cpu for machines without nvcc)
#        GIGA_STRATA_CUDA_ARCHS  CMAKE_CUDA_ARCHITECTURES (Linux; default Ampere, Ada, Blackwell + PTX)
# Log:   logs/server_build.log
#
# Flags common to both:
#   BUILD_SHARED_LIBS=OFF    llama/ggml linked in; only system (and on Linux CUDA) libraries left
#   LLAMA_CURL/OPENSSL=OFF   otherwise it links the build machine's OpenSSL
#   GGML_NATIVE=OFF          NATIVE tunes for the build machine (-mcpu=native+i8mm on an M2, which
#                            an M1 lacks; -march=native on x86, which older CPUs lack)
#   -ffile-prefix-map        assert messages carry llama.cpp/<file>, not the builder's home path
# macOS: GGML_METAL=ON (shaders embedded), DEPLOYMENT_TARGET=14.0 to match the app.
set -uo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=_env.sh
source "$SCRIPT_DIR/_env.sh"

FORK="${GIGA_STRATA_FORK_DIR:-$ROOT/third_party/llama.cpp-upstream}"
BUILD_DIR="$FORK/build"
LOG="$LOGS/server_build.log"
BACKEND="${GIGA_STRATA_SERVER_BACKEND:-cuda}"

if [ ! -f "$FORK/CMakeLists.txt" ]; then
    echo "[SERVER-BUILD] FAILED - no llama.cpp checkout at \"$FORK\""
    echo "  git clone -b giga-strata https://github.com/ChrisColeTech/llama.cpp \"$FORK\""
    exit 1
fi

BRANCH="$(git -C "$FORK" rev-parse --abbrev-ref HEAD 2>/dev/null || echo unknown)"
COMMIT="$(git -C "$FORK" rev-parse --short HEAD 2>/dev/null || echo unknown)"
echo "[SERVER-BUILD] $BRANCH @ $COMMIT ($OS)"
PIN="$(tr -d '[:space:]' <"$SCRIPT_DIR/server-release.txt")"
PIN="${PIN#llama-server-}"
if [ "$(git -C "$FORK" rev-parse --short=12 HEAD 2>/dev/null)" != "$PIN" ]; then
    echo "[SERVER-BUILD] WARNING - the fork is not at the server pin ($PIN, scripts/server-release.txt);"
    echo "  releases ship the pin. scripts/fetch-server-source.sh checks it out."
fi
if [ -n "$(git -C "$FORK" status --porcelain --untracked-files=no 2>/dev/null)" ]; then
    echo "[SERVER-BUILD] WARNING - the fork has uncommitted changes; BUILD_INFO.txt will not show them"
fi

PREFIX_MAP="-ffile-prefix-map=$FORK=llama.cpp"
ARGS=(-DCMAKE_MAKE_PROGRAM="$NINJA" -DCMAKE_BUILD_TYPE=Release -DGGML_NATIVE=OFF -DBUILD_SHARED_LIBS=OFF
      -DLLAMA_CURL=OFF -DLLAMA_OPENSSL=OFF "-DCMAKE_C_FLAGS=$PREFIX_MAP" "-DCMAKE_CXX_FLAGS=$PREFIX_MAP")
if [ "$OS" = "Darwin" ]; then
    ARGS+=(-DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 -DGGML_METAL=ON
           "-DCMAKE_OBJC_FLAGS=$PREFIX_MAP")
elif [ "$BACKEND" = "cuda" ]; then
    if ! command -v nvcc >/dev/null 2>&1 && [ ! -x /usr/local/cuda/bin/nvcc ]; then
        echo "[SERVER-BUILD] FAILED - nvcc not found; install the CUDA toolkit or set GIGA_STRATA_SERVER_BACKEND=cpu"
        exit 1
    fi
    # Pinned to the CUDA runtime it is built with; ship that runtime beside it (below).
    ARGS+=(-DGGML_CUDA=ON "-DCMAKE_CUDA_ARCHITECTURES=${GIGA_STRATA_CUDA_ARCHS:-86-real;89-real;120-real;120-virtual}"
           "-DCMAKE_CUDA_FLAGS=$PREFIX_MAP" "-DCMAKE_BUILD_RPATH=\$ORIGIN" -DCMAKE_BUILD_RPATH_USE_ORIGIN=ON)
fi

{
    "$CMAKE" -S "$FORK" -B "$BUILD_DIR" -G Ninja "${ARGS[@]}" \
    && "$CMAKE" --build "$BUILD_DIR" --target llama-server -j "$JOBS"
} >"$LOG" 2>&1 || {
    echo "[SERVER-BUILD] FAILED - logs/server_build.log"; grep -E "error" "$LOG" | head -20; exit 1;
}

SERVER="$BUILD_DIR/bin/llama-server"
if grep -qE -- "-mcpu=native|-march=native" "$BUILD_DIR/build.ninja"; then
    echo "[SERVER-BUILD] FAILED - build.ninja still targets the native CPU (stale cache?); delete \"$BUILD_DIR\""
    exit 1
fi

if [ "$OS" = "Darwin" ]; then
    # Self-contained means only system libraries: anything else would be missing on another Mac.
    FOREIGN="$(otool -L "$SERVER" | grep $'^\t' | awk '{print $1}' \
        | grep -v -E '^(/usr/lib/|/System/Library/)' || true)"
else
    # The CUDA runtime is not part of the driver: copy the libcudart/libcublas(Lt) the binary links
    # next to it (stage-server.sh copies *.so.* siblings). libcuda.so.1 and libnvidia-ml.so.1 ARE
    # the driver and must come from the user's system, never from us.
    for library in $(ldd "$SERVER" | awk '/libcudart|libcublas/ {print $3}'); do
        cp -Lf "$library" "$BUILD_DIR/bin/" || { echo "[SERVER-BUILD] FAILED - copying $library"; exit 1; }
    done
    if command -v patchelf >/dev/null 2>&1; then
        patchelf --set-rpath '$ORIGIN' "$SERVER"
    fi
    # Allowed: glibc/libstdc++/libgcc/libm/libgomp, the driver (libcuda, libnvidia-ml), and the
    # copied CUDA runtime.
    FOREIGN="$(ldd "$SERVER" | awk '{print $1, $3}' \
        | grep -v -E '^(linux-vdso|/lib.*ld-linux|libc\.so|libm\.so|libdl\.so|libpthread\.so|librt\.so|libstdc\+\+\.so|libgcc_s\.so|libgomp\.so|libcuda\.so|libnvidia-ml\.so)' \
        | grep -v -F "$BUILD_DIR/bin/" | grep -v '^$' || true)"
fi
if [ -n "$FOREIGN" ]; then
    echo "[SERVER-BUILD] FAILED - llama-server links libraries it would not find elsewhere:"; echo "$FOREIGN"
    exit 1
fi
echo "[SERVER-BUILD] SUCCESS - $SERVER - logs/server_build.log"
