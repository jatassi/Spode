#!/usr/bin/env bash
# Measures how fast the running game ticks, from the app's own clock, under three settings:
# capped with wall-clock steps (as the game boots), capped with a fixed 16 ms time step, and
# with the fixed step and no frame cap. It writes the cap first, so the readings mean the same
# whatever an earlier script left behind.
# With a fixed step every tick advances game time by the step, so ticks per second is the
# clock's advance divided by the step. It leaves the game on the last setting.
# usage: throughput.sh [wine.log of the running game, to print its frame counter beside each reading]
# env:   ADDRS=<private address file for gamemem.py> (required), SECONDS_EACH (default 10),
#        CAP_MS=<the game's own frame limit, default 16>
HERE="$(cd "$(dirname "$0")" && pwd)"
: "${ADDRS:?set ADDRS to the private address file}"
export ADDRS
G="python3 $HERE/gamemem.py"
N="${SECONDS_EACH:-10}"
read_out() {
  local line
  line=$($G clock "$N") || { echo "$1: no reading"; exit 1; }
  echo "$1: $line"
  [ -z "$2" ] || echo "    frames: $(grep -E "trace:fps:wined3d|nulld3d9: frame" "$2" | tail -1)"
}
$G info || exit 1
$G cap "${CAP_MS:-16}" >/dev/null || exit 1
$G step 0 >/dev/null || exit 1
read_out "capped, wall-clock steps" "$1"
$G step 16 >/dev/null || exit 1
read_out "capped, fixed 16 ms step" "$1"
$G cap 0 >/dev/null || exit 1
read_out "fixed 16 ms step, cap lifted" "$1"
