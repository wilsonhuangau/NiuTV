#!/bin/sh
# Starts the mock server on a free port, builds tools/cli and runs `selftest` against it.
set -e
cd "$(dirname "$0")/.."
[ -f tools/mock_server/assets/test.mp4 ] || tools/mock_server/make_assets.sh >/dev/null
cmake -S tools/cli -B tools/cli/build >/dev/null
cmake --build tools/cli/build -j4 2>&1 | grep -E "warning|error|Error" || true
PORT=${PORT:-$(python3 -c 'import socket;s=socket.socket();s.bind(("127.0.0.1",0));print(s.getsockname()[1])')}
python3 tools/mock_server/server.py --port "$PORT" >/tmp/niutv-mock.log 2>&1 &
MOCK=$!
trap 'kill $MOCK 2>/dev/null' EXIT INT TERM
for i in 1 2 3 4 5 6 7 8 9 10; do curl -s "http://127.0.0.1:$PORT/" >/dev/null && break; sleep 0.3; done
tools/cli/build/niutv_cli --server "127.0.0.1:$PORT" selftest
