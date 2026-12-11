#!/usr/bin/env bash
# Builds the hashing proxy as a 32-bit d3d9.dll. Needs g++-mingw-w64-i686.
# usage: build.sh <output folder>
set -e
OUT="${1:?usage: build.sh <output folder>}"
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)   # absolute, because the build runs from the source folder
cd "$(dirname "$0")"
i686-w64-mingw32-g++ -std=c++20 -O2 -Wall -Wextra -shared -static \
  -o "$OUT/d3d9.dll" d3d9hash.cpp -ldxguid -Wl,--kill-at
