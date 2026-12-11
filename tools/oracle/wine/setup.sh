#!/usr/bin/env bash
# One-time setup of the Wine oracle inside an Ubuntu 24.04 WSL2 distro. Run as root.
# usage: setup.sh <path to the game's install folder, as seen from inside the distro>
# It deletes and recreates $WINEPREFIX (default $HOME/.wine-spore).
# The game files are copied to $GAME_DIR (default /opt/spore) and never leave the machine.
set -euo pipefail
SRC="${1:?usage: setup.sh <game install folder>}"
export DEBIAN_FRONTEND=noninteractive

# Wine 11 stable from WineHQ. Its new WoW64 mode runs the 32-bit game on 64-bit host
# libraries, so the 64-bit Mesa d3d12 driver is enough.
dpkg --add-architecture i386
mkdir -pm755 /etc/apt/keyrings
wget -qO /etc/apt/keyrings/winehq-archive.key https://dl.winehq.org/wine-builds/winehq.key
wget -qNP /etc/apt/sources.list.d/ https://dl.winehq.org/wine-builds/ubuntu/dists/noble/winehq-noble.sources
apt-get update -qq
apt-get install -y -qq --install-recommends winehq-stable
apt-get install -y -qq xvfb mesa-utils xdotool imagemagick x11-utils rsync

# Copy the game onto the distro's own filesystem. The mod loader's dinput8 hook is left out
# so the oracle runs the unmodified game.
. "$(dirname "$0")/env.sh"
mkdir -p "$GAME_DIR"
for d in Data DataEP1 SporebinEP1 SporeBin bp1content; do
  rsync -a --exclude 'dinput8.dll' --exclude 'Exception Report*' --exclude 'spore_log.txt' "$SRC/$d" "$GAME_DIR/"
done

# A fresh prefix. Disabling mscoree and mshtml stops wineboot from opening the Mono and
# Gecko install dialogs, which would hang a headless run.
export WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml="
wineserver -k 2>/dev/null || true
rm -rf "$WINEPREFIX"
wineboot -i
wineserver -w
ln -sfn "$GAME_DIR" "$WINEPREFIX/drive_c/SPORE"

# The registry keys the game reads to find its data, as the installer writes them.
EA='HKLM\SOFTWARE\WOW6432Node\Electronic Arts'
reg() { wine reg add "$@" /f >/dev/null; }
reg "$EA\\SPORE" /v DataDir /d 'C:\SPORE\Data'
reg "$EA\\SPORE" /v "Install Dir" /d 'C:\SPORE\'
reg "$EA\\SPORE" /v installloc /d 'C:\SPORE'
reg "$EA\\SPORE" /v PlayerDir /d 'My Spore Creations'
reg "$EA\\SPORE" /v appdir /d Spore
reg "$EA\\SPORE" /v Locale /d en-us
reg "$EA\\SPORE" /v installcompleted /t REG_DWORD /d 1
reg "$EA\\SPORE" /v reindexyesorno /t REG_DWORD /d 0
reg "$EA\\SPORE_EP1" /v DataDir /d 'C:\SPORE\DataEP1\'
reg "$EA\\SPORE_EP1" /v "Install Dir" /d 'C:\SPORE\'
reg "$EA\\SPORE_EP1" /v Locale /d en_US
reg "$EA\\SPORE_EP1" /v AddOnID /t REG_DWORD /d 2
reg "$EA\\SPORE_EP1" /v PackID /t REG_DWORD /d 0x07a7f786
reg "$EA\\SPORE(TM) Creepy & Cute Parts Pack" /v DataDir /d 'C:\SPORE\bp1content\'
reg "$EA\\SPORE(TM) Creepy & Cute Parts Pack" /v AddOnID /t REG_DWORD /d 1
reg "$EA\\SPORE(TM) Creepy & Cute Parts Pack" /v PackID /t REG_DWORD /d 0x06f4b5d1
# No audio device: the oracle does not need sound, and WSLg's PulseAudio may be unusable.
reg 'HKCU\Software\Wine\Drivers' /v Audio /d ''
wineserver -w
echo "setup done: $(wine --version), game in $GAME_DIR, prefix in $WINEPREFIX"
