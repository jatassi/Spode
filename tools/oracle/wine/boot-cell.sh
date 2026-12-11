#!/usr/bin/env bash
# Boots the game under Wine and starts a new cell-stage game with synthetic input, then leaves
# it running. Each run adds a save game to the Wine prefix.
# usage: boot-cell.sh <output folder for screenshots and the log, outside any repository>
# env:   ADDRS=<private address file for gamemem.py> (required)
#        NULL_D3D9=1 renders nothing (needs harness/nulld3d9 built into SporebinEP1; screenshots are blank)
#        GALLIUM_DRIVER, SLOW=<whole-number wait multiplier>, WINEDEBUG as in boot-creator.sh
#        STAR="<x> <y>" is the galaxy star to click (default "733 427"). The stars with unused
#        planets sit in different places in different prefixes; find one on a rendered run.
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/env.sh"
OUT="${1:?usage: boot-cell.sh <output folder>}"
S="${SLOW:-1}"
: "${ADDRS:?set ADDRS to the private address file}"
[ -r "$ADDRS" ] || { echo "cannot read $ADDRS"; exit 1; }
ADDRS="$(cd "$(dirname "$ADDRS")" && pwd)/$(basename "$ADDRS")"   # absolute: the game runs from its own folder
export ADDRS WINEDEBUG="${WINEDEBUG:-+fps,err+all,fixme-all}" WINEDLLOVERRIDES="mscoree,mshtml=${NULL_D3D9:+;d3d9=n}"
[ -z "$NULL_D3D9" ] || [ -f "$GAME_DIR/SporebinEP1/d3d9.dll" ] || { echo "build harness/nulld3d9 into $GAME_DIR/SporebinEP1 first"; exit 1; }
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
G="python3 $HERE/gamemem.py"
cd "$GAME_DIR/SporebinEP1" || exit 1
wineserver -k 2>/dev/null; sleep 1
T0=$(date +%s)
setsid nohup wine SporeApp.exe -w -r:1280x720 >"$OUT/wine.log" 2>&1 &
W=
for _ in $(seq 60); do
  W=$(xdotool search --name "Galactic Adventures" 2>/dev/null | head -1)
  [ -n "$W" ] && break
  sleep 1
done
[ -z "$W" ] && { echo "no game window"; tail -20 "$OUT/wine.log"; exit 1; }
# Window coordinates, read again before every click: see boot-creator.sh.
click() {
  eval "$(xdotool getwindowgeometry --shell "$W")"
  xdotool mousemove $((X + $1 - 6)) $((Y + $2 - 3)); sleep 0.3
  xdotool mousemove $((X + $1)) $((Y + $2)); sleep 0.5
  xdotool mousedown 1; sleep 0.2; xdotool mouseup 1
  sleep $(($3 * S))
}
shot() { import -window "$W" "$OUT/$1.png"; }

sleep $((4 * S)); click 640 360 0; xdotool key Escape   # skip the intro movies
sleep $((22 * S))
click 996 135 2; click 860 402 4                        # registration dialog: close, confirm
click 343 357 8                                         # a first click on the galaxy settles its camera
click ${STAR:-733 427} 4; shot stages                       # a star with an unused planet
click 642 212 4                                         # the cell stage
click 821 358 3; click 1006 438 4; shot name            # herbivore, next
click 1011 428 0                                        # play
$G wait-mode MODE_CELL_INTRO 60 || exit 1
sleep $((20 * S)); xdotool key Escape                   # the intro can be skipped once it has loaded
$G wait-mode MODE_CELL 90 || exit 1
sleep $((8 * S)); click 811 447 3; click 811 345 3; shot cell   # confirm the two tutorial messages
echo "cell stage ready $(( $(date +%s) - T0 )) s after launch"
$G info
