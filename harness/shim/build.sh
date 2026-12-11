#!/usr/bin/env bash
# Builds the shim as a 32-bit dinput8.dll. Needs g++-mingw-w64-i686.
# usage: build.sh <output folder>
set -e
OUT="${1:?usage: build.sh <output folder>}"
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)   # absolute, because the build runs from the source folder
cd "$(dirname "$0")"
i686-w64-mingw32-g++ -std=c++20 -O2 -Wall -Wextra -shared -static \
  -o "$OUT/dinput8.dll" shim.cpp sched.cpp ../tape/tape.cpp -Wl,--kill-at
