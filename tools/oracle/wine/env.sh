# Shared environment for the Wine oracle scripts. Source it, do not run it.
# Starts a headless X display because WSLg may be unusable (see docs/oracle/wine-wsl2-boot.md).
export DISPLAY=:99
unset WAYLAND_DISPLAY
export WINEPREFIX="${WINEPREFIX:-$HOME/.wine-spore}" WINEARCH=wow64
export GAME_DIR="${GAME_DIR:-/opt/spore}"
# d3d12 renders on the host GPU through /dev/dxg; llvmpipe renders on the CPU.
export GALLIUM_DRIVER="${GALLIUM_DRIVER:-d3d12}"
if ! pgrep -x Xvfb >/dev/null; then
  (setsid nohup Xvfb :99 -screen 0 1600x900x24 +extension GLX -nolisten tcp >/tmp/xvfb.log 2>&1 &)
  sleep 2
fi
