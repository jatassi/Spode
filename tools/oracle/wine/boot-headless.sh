#!/usr/bin/env bash
# Runs the game under Wine with no display and no rendering, then lifts the frame cap.
# It sends no input, so the game stops at the main menu. It prints the frame rate before and
# after the cap is lifted.
# usage: boot-headless.sh <output folder for the log, outside any repository>
# env:   ADDRS=<private address file for gamemem.py> (required)
# Needs harness/nulld3d9 built into the game's SporebinEP1 folder as d3d9.dll.
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/env.sh"
OUT="${1:?usage: boot-headless.sh <output folder>}"
: "${ADDRS:?set ADDRS to the private address file}"
export ADDRS
[ -f "$GAME_DIR/SporebinEP1/d3d9.dll" ] || { echo "build harness/nulld3d9 into $GAME_DIR/SporebinEP1 first"; exit 1; }
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
export WINEDEBUG="${WINEDEBUG:-err+all,fixme-all}" WINEDLLOVERRIDES="mscoree,mshtml=;d3d9=n"
wineserver -k 2>/dev/null; sleep 1
# Wine's null graphics driver: windows exist only inside Wine and no X server is contacted.
wine reg add 'HKCU\Software\Wine\Drivers' /v Graphics /d null /f >/dev/null 2>&1
wineserver -k; sleep 1
restore() {
  wineserver -k 2>/dev/null; sleep 1
  DISPLAY=:99 wine reg delete 'HKCU\Software\Wine\Drivers' /v Graphics /f >/dev/null 2>&1
  wineserver -k 2>/dev/null
}
trap restore EXIT
unset DISPLAY
cd "$GAME_DIR/SporebinEP1" || exit 1
setsid nohup wine SporeApp.exe -w -r:1280x720 >"$OUT/wine.log" 2>&1 &
rate() { sleep 8; grep "nulld3d9: frame" "$OUT/wine.log" | tail -1; }
for _ in $(seq 60); do python3 "$HERE/gamemem.py" info >/dev/null 2>&1 && break; sleep 1; done
# The cap is lifted on a game-mode anchor, never at launch: screens before the menu run on the
# wall clock.
python3 "$HERE/gamemem.py" wait-mode MODE_MENU 120 || { tail -5 "$OUT/wine.log"; exit 1; }
python3 "$HERE/gamemem.py" info
echo "capped:   $(rate)"
python3 "$HERE/gamemem.py" cap 0
echo "uncapped: $(rate)"
