#!/usr/bin/env bash
# Measures how fast the running game ticks, from the app's own clock, under three settings:
# as booted, with a fixed 16 ms time step, and with the fixed step and no frame cap.
# With a fixed step every tick advances game time by the step, so ticks per second is the
# clock's advance divided by the step. It leaves the game on the last setting.
# usage: throughput.sh [wine.log of the running game, to print its frame counter beside each reading]
# env:   ADDRS=<private address file for gamemem.py> (required), SECONDS_EACH (default 10)
HERE="$(cd "$(dirname "$0")" && pwd)"
: "${ADDRS:?set ADDRS to the private address file}"
export ADDRS
G="python3 $HERE/gamemem.py"
N="${SECONDS_EACH:-10}"
read_out() {
  echo "$1: $($G clock "$N")" || exit 1
  [ -z "$2" ] || echo "    frames: $(grep -E "trace:fps:wined3d|nulld3d9: frame" "$2" | tail -1)"
}
$G info || exit 1
$G step 0 >/dev/null || exit 1
read_out "wall-clock steps" "$1"
$G step 16 >/dev/null || exit 1
read_out "fixed 16 ms step" "$1"
$G cap 0 >/dev/null || exit 1
read_out "fixed 16 ms step, cap lifted" "$1"
