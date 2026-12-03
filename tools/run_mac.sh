#!/bin/sh
# Build and launch the macOS desktop build (used for UI screenshot tests without a Switch).
# Needs: brew install mpv cmake pkg-config (libarchive comes with macOS / brew).
#   tools/run_mac.sh [app args]   e.g. --server 127.0.0.1:5666 --user test --pass test123 -d
#   tools/run_mac.sh --build-only
# Env: NIUTV_HOME (data dir), FNTVNX_SCREENSHOT=<png> FNTVNX_SCREENSHOT_DELAY=<s> (save a frame and exit).
set -e
cd "$(dirname "$0")/.."
PKG_CONFIG_PATH="$(brew --prefix libarchive)/lib/pkgconfig:$(brew --prefix mpv 2>/dev/null)/lib/pkgconfig:$PKG_CONFIG_PATH"
export PKG_CONFIG_PATH
git submodule update --init --recursive library/borealis >/dev/null 2>&1 || true
# Desktop keyboard -> gamepad mapping (X/Y/A/D/Z/C/-/=), kept as a patch on the borealis submodule.
if git -C library/borealis apply --check ../../patches/borealis-desktop-keys.patch 2>/dev/null; then
    git -C library/borealis apply ../../patches/borealis-desktop-keys.patch
fi
[ -f build-mac/CMakeCache.txt ] || cmake -B build-mac -DPLATFORM_DESKTOP=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build-mac -j10
A=build-mac/NiuTV.app/Contents
mkdir -p "$A/MacOS"
cp tools/mac/Info.plist "$A/Info.plist"
cp build-mac/NiuTV "$A/MacOS/NiuTV"
[ "$1" = "--build-only" ] && exit 0
cd build-mac && exec ./NiuTV.app/Contents/MacOS/NiuTV "$@"
