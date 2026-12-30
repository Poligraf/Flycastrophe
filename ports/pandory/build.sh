#!/bin/bash
# Build Flycastrophe for the Pandory DX, or for this PC (tests):
#   bash ports/pandory/build.sh [--host] [--out DIR] [--sdk /opt/pandorydx] [--gcc13 KIT/sdk] [--sanitize thread|address] [--jobs N] [-DNAME=VALUE ...]
# --gcc13: a folder with gcc13/ (arm-linux-gnueabihf-g++ 13), cxxrt/ (static libstdc++ 13) and sdl2-2.0.7-include/.
# Result: <out>/flycast, not stripped (package.sh strips a copy).
set -euo pipefail
R=$(cd "$(dirname "$0")/../.." && pwd)
SDK=/opt/pandorydx; HOST=; OUT=; SAN=; JOBS=$(nproc); MORE=()
G13=${PANDORY_GCC13:-/opt/pandorydx/ports/.cache/cps2-kit/pandory-cps2-builder/sdk}
while [ $# -gt 0 ]; do case "$1" in
    --host) HOST=1; shift;; --out) OUT=$2; shift 2;; --sdk) SDK=$2; shift 2;; --gcc13) G13=$2; shift 2;;
    --sanitize) SAN=$2; shift 2;; --jobs) JOBS=$2; shift 2;; -D*) MORE+=("$1"); shift;;
    *) echo "unknown option: $1" >&2; exit 64;; esac; done
git -C "$R" submodule update --init --depth 1 core/deps/asio core/deps/libchdr core/deps/rcheevos core/deps/tinygettext core/deps/xbyak \
    core/deps/freetype core/deps/websocketpp core/deps/libjuice
git -C "$R/core/deps/tinygettext" submodule update --init --recursive --depth 1
ARGS=(-DPANDORY=ON -DCMAKE_BUILD_TYPE=Release)
if [ -n "$HOST" ]; then
    OUT=${OUT:-$R/../build/host}; ARGS+=(-DUSE_HOST_SDL=ON)
else
    OUT=${OUT:-$R/../build/arm}
    if [ -d "$G13/gcc13" ]; then export PATH="$G13/gcc13/usr/bin:$PATH" LD_LIBRARY_PATH="$G13/gcc13/host-lib"; fi
    command -v arm-linux-gnueabihf-g++ >/dev/null || { echo "no arm-linux-gnueabihf-g++ 13: see --gcc13" >&2; exit 1; }
    ARGS+=(-DCMAKE_TOOLCHAIN_FILE="$R/ports/pandory/gcc13_armhf.cmake" -DPANDORY_SDK="$SDK" -DPANDORY_CXXRT="$G13/cxxrt"
        -DPANDORY_SDL2_INCLUDE="$G13/sdl2-2.0.7-include" -DPANDORY_LIBS="$SDK/libraries_from_pandoradx")
fi
if [ -n "$SAN" ]; then ARGS+=(-DCMAKE_C_FLAGS="-fsanitize=$SAN -g -O1" -DCMAKE_CXX_FLAGS="-fsanitize=$SAN -g -O1" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=$SAN"); fi
if command -v ccache >/dev/null; then ARGS+=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache); fi
cmake -S "$R" -B "$OUT" -G Ninja "${ARGS[@]}" ${MORE[@]+"${MORE[@]}"}
cmake --build "$OUT" --target flycast -j "$JOBS" -- ${KEEP_GOING:+-k 0}
