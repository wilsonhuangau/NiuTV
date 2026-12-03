#!/bin/sh
# PS Vita build in wiliwili's PSV builder image (vitasdk + SDL2 + PVR_PSP2 GLES2 + libmpv + curl).
# Output: build-psv/NiuTV.vpk
set -e
cd "$(dirname "$0")/.."
docker run --rm --platform linux/amd64 -v "$PWD":/src xfangfang/wiliwili_psv_builder:latest \
  "cmake -B build-psv -G Ninja -DPLATFORM_PSV=ON -DUSE_SYSTEM_SDL2=ON -DCMAKE_BUILD_TYPE=Release && cmake --build build-psv"
