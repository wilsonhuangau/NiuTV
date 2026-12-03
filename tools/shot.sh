#!/bin/sh
# Scripted desktop run / screenshot: tools/shot.sh <out.png> <delay-seconds> [app args...]
# Env: FNTVNX_KEYS / FNTVNX_KEYS_DELAY (see src/app/screenshot.hpp). Needs the mock server on :5666.
# A sleeping display makes glfw abort ("monitor != NULL"); the script wakes it and retries.
cd "$(dirname "$0")/.."
OUT=$1; DELAY=$2; shift 2
for try in 1 2 3 4 5; do
    caffeinate -u -t 15 >/dev/null 2>&1 &
    sleep 2
    NIUTV_HOME=${NIUTV_HOME:-/tmp/fnh} FNTVNX_SCREENSHOT=$OUT FNTVNX_SCREENSHOT_DELAY=$DELAY \
      timeout 120 build-mac/NiuTV.app/Contents/MacOS/NiuTV --server 127.0.0.1:5666 --user test --pass test123 "$@" > /tmp/shot.log 2>&1
    grep -q "monitor != NULL" /tmp/shot.log || break
done
