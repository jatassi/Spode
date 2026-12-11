#!/usr/bin/env bash
# Runs the game under Wine with no display and no rendering, then lifts the frame cap.
# It sends no input, so the game stops at the main menu. It prints the frame rate before and
# after the cap is lifted, then stops the game. With KEEP=1 it leaves the game running instead,
# for throughput.sh or other tools; stop it later with `wineserver -k`.
# usage: boot-headless.sh <output folder for the log, outside any repository>
# env:   ADDRS=<private address file for gamemem.py> (required), KEEP=1
# Needs harness/nulld3d9 built into the game's SporebinEP1 folder as d3d9.dll. Run it as the
# user that ran setup.sh; reading the game's memory needs root or ptrace_scope 0.
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/env.sh"
OUT="${1:?usage: boot-headless.sh <output folder>}"
: "${ADDRS:?set ADDRS to the private address file}"
[ -r "$ADDRS" ] || { echo "cannot read $ADDRS"; exit 1; }
ADDRS="$(cd "$(dirname "$ADDRS")" && pwd)/$(basename "$ADDRS")"   # absolute: the game runs from its own folder
export ADDRS
[ -f "$GAME_DIR/SporebinEP1/d3d9.dll" ] || { echo "build harness/nulld3d9 into $GAME_DIR/SporebinEP1 first"; exit 1; }
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
export WINEDEBUG="${WINEDEBUG:-err+all,fixme-all}" WINEDLLOVERRIDES="mscoree,mshtml=;d3d9=n"
KEY='HKCU\Software\Wine\Drivers'
restore() {  # put the prefix back on its normal graphics driver, whatever happened
  # A running game keeps the driver it started with, so the setting can go back under it.
  [ -n "$KEEP" ] || { wineserver -k 2>/dev/null; sleep 1; }
  if wine reg query "$KEY" /v Graphics >/dev/null 2>&1 && ! wine reg delete "$KEY" /v Graphics /f >/dev/null 2>&1; then
    echo "WARNING: the prefix is still on the null graphics driver. Run: wine reg delete '$KEY' /v Graphics /f"
  fi
  [ -n "$KEEP" ] || wineserver -k 2>/dev/null
}
trap restore EXIT
trap 'exit 130' INT TERM
unset DISPLAY   # from here on nothing can reach an X server
wineserver -k 2>/dev/null; sleep 1
# Wine's null graphics driver: windows exist only inside Wine.
wine reg add "$KEY" /v Graphics /d null /f >/dev/null 2>&1 || { echo "could not select the null graphics driver"; exit 1; }
wineserver -k; sleep 1
cd "$GAME_DIR/SporebinEP1" || exit 1
setsid nohup wine SporeApp.exe -w -r:1280x720 >"$OUT/wine.log" 2>&1 &
rate() { sleep 8; grep "nulld3d9: frame" "$OUT/wine.log" | tail -1; }
for _ in $(seq 60); do python3 "$HERE/gamemem.py" info >/dev/null 2>&1 && break; sleep 1; done
# The cap is lifted on a game-mode anchor, never at launch: screens before the menu run on the
# wall clock.
python3 "$HERE/gamemem.py" wait-mode MODE_MENU 120 || { tail -5 "$OUT/wine.log"; exit 1; }
python3 "$HERE/gamemem.py" info || exit 1
echo "capped:   $(rate)"
python3 "$HERE/gamemem.py" cap 0 || exit 1
echo "uncapped: $(rate)"
