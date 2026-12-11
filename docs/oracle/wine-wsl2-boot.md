# T6: Wine boot spike in WSL2

**Result: the unmodified GOG `SporeApp.exe` boots under Wine in WSL2 and reaches the creature creator, driven entirely by script, on both GPU and software rendering.** Measured on the operator's PC on 2026-12-11. The screenshots are frames from the original game, so they stay on the PC and are not in this repository.

## What was run

| Part | Version |
| --- | --- |
| Host | Windows 11, WSL 2.7.13, NVIDIA GPU exposed through `/dev/dxg` |
| Distro | A dedicated Ubuntu 24.04 distro, used for nothing else |
| Wine | WineHQ `winehq-stable` 11.0, prefix created with `WINEARCH=wow64` |
| Direct3D 9 | Wine's built-in wined3d on OpenGL. No DXVK, no native DLLs, no winetricks |
| OpenGL | Mesa 25.2.8: the `d3d12` driver (host GPU) or `llvmpipe` (CPU) |
| Display | Xvfb, headless, 1600x900, no window manager |
| Game | GOG build, `SporebinEP1\SporeApp.exe -w -r:1280x720`, mod loader hook left out |

## Setup steps

1. Create a distro: `wsl --install Ubuntu-24.04 --name <name> --no-launch`.
2. Inside it, as root, run `tools/oracle/wine/setup.sh <game install folder>`. It installs Wine and Xvfb, copies the game's five data and binary folders to `/opt/spore` (5.8 GB), creates the prefix and writes the registry keys the game uses to find its data.
3. Run `tools/oracle/wine/boot-creator.sh <output folder>`. It launches the game, skips the intro, dismisses the registration dialog, clicks Create, picks the creature creator and saves `menu.png`, `chooser.png` and `creator.png`. Give it an output folder outside any repository.

Both scripts were run as committed from a fresh prefix and reached the creator. A draft of the boot script with the same clicks reached it on three earlier runs. The creator screenshot is taken 82 s after launch with the default waits, which are generous; the script uses fixed sleeps and fixed click positions, not game state.

## Findings

- **It works with stock parts.** Intro movies, the galaxy menu, the creator chooser, the creature creator's 3D scene, part palette and text all render. Wine logged two `err:d3d` lines per run (an undefined render state and a held back buffer at resize) and nothing else at error level.
- **Software rendering works.** With `GALLIUM_DRIVER=llvmpipe` the game reaches the same screen with no GPU. This matters for an oracle because it removes the GPU and its driver from the recording. It keeps about 17 cores busy on this 32-thread machine, and the boot script needs `SLOW=2`.
- **Frame rate is about 52 fps in the creator on both renderers**, below the game's own 16 ms cap. The game's main thread and wined3d's command thread each use a full core, so the limit is CPU-side translation, not the GPU.
- **WSLg was unusable, so the display is Xvfb.** On this PC the WSL VM had been started from a Windows service session, and WSLg's compositor hung and crashed whenever a client connected. Xvfb avoids WSLg entirely and is the better fit for an unattended oracle anyway. Mesa's `d3d12` driver still renders on the GPU under Xvfb.
- **Wine's new WoW64 mode is required for GPU rendering.** Ubuntu ships the `d3d12` driver for 64-bit only, and `WINEARCH=wow64` lets the 32-bit game use it.
- **`wineboot` hangs headless unless `mscoree` and `mshtml` are disabled**, because it opens the Mono install dialog.
- **Input needs care.** XTEST clicks from `xdotool` work, but a click must approach, settle, and hold the button for a moment, and the window must not be moved: with no window manager Wine keeps the old position and clicks land off by that offset.
- **The registration dialog appears on every boot** of a fresh profile and has to be dismissed.
- **The creator's starting creature differs from run to run** (color and body shape were different in every screenshot). The oracle will need the game's random state pinned before recordings can be compared.

## The frame-cap lever from the earlier project

The earlier in-process project removed the game's frame limiter by writing 0 to `kFrameLimitMS`, fast-access property 44 of the app property list, from an injected DLL, and measured the Space stage running several times faster with identical random draws.

Checked here without any injection: a Wine process is a Linux process, so the 32-bit game's memory can be read and written through `/proc/<pid>/mem` at the same addresses.

- The property is where the earlier notes say it is, and it reads 16.
- Writing 0 sticks (it still read 0 later).
- **It made no difference to speed in the creature creator**: about 52 fps before and after, on both renderers. Under Wine the creator is already slower than the cap, so the cap is not what limits it.

So the lever is mechanically available under Wine with no mod loader, but its payoff is unproven here. It was not tested in the Space stage, where the earlier measurement was made, or in any lighter scene where the game would otherwise hit the cap. The earlier caveat still applies: wall-clock-timed screens break a frame-numbered script once the cap is gone.

## Not covered

- No comparison against the game running natively on Windows, so rendering correctness is judged by eye only.
- Sound is disabled in the prefix.
- Only the path to the creature creator was exercised: no save, no stage gameplay, no long run.
- DXVK was not tried. It needs Vulkan, which in WSL2 means Mesa's `dzn` driver.
- The mod loader was not loaded under Wine.
