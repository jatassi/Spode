#!/usr/bin/env bash
# Builds the null Direct3D 9 as a 32-bit d3d9.dll. Needs g++-mingw-w64-i686.
# usage: build.sh <output folder>
set -e
OUT="${1:?usage: build.sh <output folder>}"
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)   # absolute, because the build runs from the source folder
cd "$(dirname "$0")"
i686-w64-mingw32-g++ -std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -shared -static \
  -o "$OUT/d3d9.dll" nulld3d9.cpp -ldxguid -Wl,--kill-at
