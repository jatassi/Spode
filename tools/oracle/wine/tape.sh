#!/usr/bin/env bash
# Records an input tape while driving the game to the creature creator, or replays a tape.
# usage: tape.sh record|replay <tape file> <output folder, outside any repository>
# env:   SLOW=<whole-number wait multiplier> for record; NULL_D3D9=1 renders nothing;
#        TSC_SITES=<private file of rdtsc addresses>; FAST=1 skips the game's own sleeps;
#        ADDRS=<private address file> prints the game mode at the end;
#        D3D9_HASH=1 writes a per-frame hash log, frames.log, with harness/d3d9hash built into
#        SporebinEP1; add CALLS=<first>-<last> for a per-call log of those frames. With
#        NULL_D3D9=1 as well, harness/nulld3d9 goes into SporebinEP1/null instead.
# The game rewrites its saved data on every run and starts differently for it. A recording
# keeps a copy of the data it started from in <tape file>.userdata.tar, and a replay puts that
# copy back first.
# A replay leaves the game running at the end; stop it with `wineserver -k`.
# Needs harness/shim built into SporebinEP1 as dinput8.dll (harness/shim/README.md).
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/env.sh"
MODE="${1:?usage: tape.sh record|replay <tape file> <output folder>}"
TAPE="${2:?tape file}"; OUT="${3:?output folder}"
S="${SLOW:-1}"
[ "$MODE" = record ] || [ "$MODE" = replay ] || { echo "the mode is record or replay"; exit 1; }
[ -z "$NULL_D3D9$D3D9_HASH" ] || [ -f "$GAME_DIR/SporebinEP1/d3d9.dll" ] || { echo "build harness/nulld3d9 or harness/d3d9hash into $GAME_DIR/SporebinEP1 first"; exit 1; }
[ -z "$NULL_D3D9" ] || [ -z "$D3D9_HASH" ] || [ -f "$GAME_DIR/SporebinEP1/null/d3d9.dll" ] || { echo "build harness/nulld3d9 into $GAME_DIR/SporebinEP1/null first"; exit 1; }
[ -f "$GAME_DIR/SporebinEP1/dinput8.dll" ] || { echo "build harness/shim into $GAME_DIR/SporebinEP1 first"; exit 1; }
mkdir -p "$OUT" "$(dirname "$TAPE")"
OUT=$(cd "$OUT" && pwd); TAPE="$(cd "$(dirname "$TAPE")" && pwd)/$(basename "$TAPE")"
[ "$MODE" = replay ] && [ ! -r "$TAPE" ] && { echo "cannot read $TAPE"; exit 1; }
rm -f "$TAPE.stop" "$OUT/shim.log"; [ "$MODE" = record ] && rm -f "$TAPE"
export WINEDEBUG="${WINEDEBUG:-err+all,fixme-all}" WINEDLLOVERRIDES="mscoree,mshtml=;dinput8=n,b${NULL_D3D9:+;d3d9=n}${D3D9_HASH:+;d3d9=n,b}"
[ -z "$D3D9_HASH" ] || export SPODE_D3D9_LOG="$(winepath -w "$OUT/frames.log")" SPODE_D3D9_CALLS="$CALLS"
[ -z "$D3D9_HASH" ] || [ -z "$NULL_D3D9" ] || export SPODE_D3D9_REAL="$(winepath -w "$GAME_DIR/SporebinEP1/null/d3d9.dll")"
export SPODE_SHIM="$MODE" SPODE_TAPE="$(winepath -w "$TAPE")" SPODE_SHIM_LOG="$(winepath -w "$OUT/shim.log")"
[ -z "$TSC_SITES" ] || [ -r "$TSC_SITES" ] || { echo "cannot read $TSC_SITES"; exit 1; }
[ -n "$ADDRS" ] && export ADDRS="$(cd "$(dirname "$ADDRS")" && pwd)/$(basename "$ADDRS")"
[ -n "$TSC_SITES" ] && export SPODE_SHIM_TSC_SITES="$(winepath -w "$TSC_SITES")"
[ -n "$FAST" ] && export SPODE_SHIM_FAST=1
cd "$GAME_DIR/SporebinEP1" || exit 1
wineserver -k 2>/dev/null; sleep 1
DATA="$WINEPREFIX/drive_c/users/$(id -un)/AppData/Roaming/Spore"
if [ "$MODE" = record ]; then
  mkdir -p "$DATA" && tar -C "$DATA" -cf "$TAPE.userdata.tar" .
elif [ -r "$TAPE.userdata.tar" ]; then
  rm -rf "$DATA" && mkdir -p "$DATA" && tar -C "$DATA" -xpf "$TAPE.userdata.tar"
else
  echo "no $TAPE.userdata.tar: the game starts from the data its last run left, and replays may differ"
fi
setsid nohup wine SporeApp.exe -w -r:1280x720 >"$OUT/wine.log" 2>&1 &
W=
for _ in $(seq 60); do
  W=$(xdotool search --name "Galactic Adventures" 2>/dev/null | head -1)
  [ -n "$W" ] && break
  sleep 1
done
[ -z "$W" ] && { echo "no game window"; tail -20 "$OUT/wine.log"; exit 1; }
shot() { import -window "$W" "$OUT/$1.png"; }
if [ "$MODE" = record ]; then
  geo() { eval "$(xdotool getwindowgeometry --shell "$W")"; OX=$X; OY=$Y; }
  click() {
    geo
    xdotool mousemove $((OX + $1 - 6)) $((OY + $2 - 3)); sleep 0.3
    xdotool mousemove $((OX + $1)) $((OY + $2)); sleep 0.5
    xdotool mousedown 1; sleep 0.2; xdotool mouseup 1
  }
  # The same route as boot-creator.sh.
  sleep $((4 * S)); click 640 360; xdotool key Escape
  sleep $((22 * S))
  click 996 135; sleep $((2 * S)); click 860 402
  sleep $((4 * S)); shot menu
  click 60 165; sleep $((5 * S))
  geo; xdotool mousemove $((OX + 681)) $((OY + 224)); sleep $((2 * S))
  for x in 695 710 726; do xdotool mousemove $((OX + x)) $((OY + 221)); sleep 0.3; done
  sleep 0.5; xdotool mousedown 1; sleep 0.2; xdotool mouseup 1
  sleep $((2 * S)); shot chooser
  click 971 357
  sleep $((30 * S)); shot end
  [ -n "$ADDRS" ] && ADDRS="$ADDRS" python3 "$HERE/gamemem.py" info
  touch "$TAPE.stop"   # the shim writes the tape and ends the game
  for _ in $(seq 30); do [ -s "$TAPE" ] && break; sleep 1; done
  rm -f "$TAPE.stop"
  [ -s "$TAPE" ] || { echo "no tape was written"; tail -5 "$OUT/shim.log"; exit 1; }
else
  for _ in $(seq "${TIMEOUT:-600}"); do grep -q "^replay finished" "$OUT/shim.log" 2>/dev/null && break; sleep 1; done
  grep -q "^replay finished" "$OUT/shim.log" || { echo "the replay did not finish"; tail -5 "$OUT/shim.log"; exit 1; }
  sleep 2; shot end
  [ -n "$ADDRS" ] && ADDRS="$ADDRS" python3 "$HERE/gamemem.py" info
fi
grep -E "^(recording stopped|replay finished|wrote)" "$OUT/shim.log"
