#!/usr/bin/env bash
# Boots the game under Wine and drives it to the creature creator with synthetic input.
# usage: boot-creator.sh <output folder for screenshots and the log, outside any repository>
# env:   GALLIUM_DRIVER=d3d12|llvmpipe, SLOW=<whole-number wait multiplier>, WINEDEBUG
#        NULL_D3D9=1 renders nothing (needs harness/nulld3d9 built into SporebinEP1; screenshots are blank)
#        ADDRS=<private address file> lifts the frame cap once the creator's game mode is active
# Run it as the same user that ran setup.sh, so it finds the same prefix.
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/env.sh"
OUT="${1:?usage: boot-creator.sh <output folder>}"
S="${SLOW:-1}"
export WINEDEBUG="${WINEDEBUG:-+fps,err+all,fixme-all}" WINEDLLOVERRIDES="mscoree,mshtml=${NULL_D3D9:+;d3d9=n}"
if [ -n "$ADDRS" ]; then   # absolute, because the game is launched from its own folder
  [ -r "$ADDRS" ] || { echo "cannot read $ADDRS"; exit 1; }
  ADDRS="$(cd "$(dirname "$ADDRS")" && pwd)/$(basename "$ADDRS")"
fi
[ -z "$NULL_D3D9" ] || [ -f "$GAME_DIR/SporebinEP1/d3d9.dll" ] || { echo "build harness/nulld3d9 into $GAME_DIR/SporebinEP1 first"; exit 1; }
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)   # absolute, because the game is launched from its own folder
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
# Clicks are sent in window coordinates. Do not move the window: with no window manager
# Wine does not notice, and every click then lands off by the old offset. The game moves its
# own window during startup, so the position is read again before every click.
geo() { eval "$(xdotool getwindowgeometry --shell "$W")"; OX=$X; OY=$Y; }
click() {  # approach, settle, then press and release slowly enough for the game to see both
  geo
  xdotool mousemove $((OX + $1 - 6)) $((OY + $2 - 3)); sleep 0.3
  xdotool mousemove $((OX + $1)) $((OY + $2)); sleep 0.5
  xdotool mousedown 1; sleep 0.2; xdotool mouseup 1
}
shot() { import -window "$W" "$OUT/$1.png"; }

sleep $((4 * S)); click 640 360; xdotool key Escape   # skip the intro movies
sleep $((22 * S))
click 996 135; sleep $((2 * S)); click 860 402        # registration dialog: close, confirm
sleep $((4 * S)); shot menu
click 60 165; sleep $((5 * S))                        # Create
geo; xdotool mousemove $((OX + 681)) $((OY + 224)); sleep $((2 * S))   # hover the creature creators
for x in 695 710 726; do xdotool mousemove $((OX + x)) $((OY + 221)); sleep 0.3; done
sleep 0.5; xdotool mousedown 1; sleep 0.2; xdotool mouseup 1      # the creature creator
sleep $((2 * S)); shot chooser
click 971 357                                         # build
sleep $((30 * S)); shot creator
echo "creator screenshot taken $(( $(date +%s) - T0 )) s after launch"
rate() { sleep 8; grep -E "trace:fps:wined3d|nulld3d9: frame" "$OUT/wine.log" | tail -1; }
echo "frame rate: $(rate)"
if [ -n "$ADDRS" ]; then
  export ADDRS
  python3 "$HERE/gamemem.py" wait-mode MODE_EDITOR 30 || exit 1
  python3 "$HERE/gamemem.py" cap 0 || exit 1
  echo "frame rate with the cap lifted: $(rate)"
fi
