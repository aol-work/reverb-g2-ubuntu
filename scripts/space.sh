#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
mkdir -p build
g++ -std=c++17 -O2 demo/space/main.cpp -o build/space_flight -lopenxr_loader -lGL -lX11
HELLO_XR_TIMEOUT=${HELLO_XR_TIMEOUT:-0} bash scripts/desktop_hello_xr.sh space
