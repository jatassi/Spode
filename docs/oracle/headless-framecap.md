# T8: Headless device and frame-cap lift under Wine

**Result: the unmodified game runs under Wine with no display, no rendering and no frame cap.**
With rendering replaced by a Direct3D 9 that draws nothing, lifting the cap takes the main menu
from about 60 to between 1,040 and 1,210 frames per second and the creature creator from 62 to
between 810 and 880. With real rendering the game runs below the cap, and lifting it in the
creature creator changed nothing. Measured on the operator's PC
on 2026-12-11, in the setup that [wine-wsl2-boot.md](wine-wsl2-boot.md) describes.

## What was built

| Part | Role |
| --- | --- |
| [`harness/nulld3d9/`](../../harness/nulld3d9/README.md) | A `d3d9.dll` that accepts every Direct3D 9 call and renders nothing |
| `tools/oracle/wine/gamemem.py` | Reads the active game mode and writes the frame limit through `/proc/<pid>/mem`. Nothing is injected into the game |
| `tools/oracle/wine/boot-headless.sh` | Runs the game with no display and no rendering, waits for the menu's game mode, lifts the cap and prints the frame rate before and after |
| `tools/oracle/wine/boot-creator.sh` | Now takes `NULL_D3D9=1` and `ADDRS=`, and reads the window position before every click |

The addresses and structure offsets that `gamemem.py` needs are in the private repository
(`oracle/addresses-gog-3.1.0.29.env`). They come from the Spore ModAPI SDK and were checked against
the running game.

## Measurements

Frame rate in frames per second, 1280x720. One run each, except where a range is given: a range
spans the readings of two or three runs.

| Setup | Scene | Capped | Cap lifted |
| --- | --- | ---: | ---: |
| Wine's Direct3D on the GPU, Xvfb | Main menu | 35 | not measured |
| Wine's Direct3D on the GPU, Xvfb | Creature creator | 53 | 54 |
| Null Direct3D 9, Xvfb | Main menu | 62 | 1,040 to 1,130 (one run, three readings) |
| Null Direct3D 9, Xvfb | Creature creator | 62 | 810 to 880 (three runs) |
| Null Direct3D 9, no display | Main menu | 60 to 62 | 1,136 to 1,206 (two runs) |

With the null renderer and the cap lifted the game used about one full core (90% in the one
reading taken).

## Findings

- **Rendering was the limit, not the cap.** With Wine's own Direct3D the game runs below its 16 ms
  cap in both scenes. In the creator, removing the cap did nothing, which repeats T6's result.
- **A renderer that does nothing works with this game.** The game starts, reaches the menu and loads
  the creature creator on the null device, judged by its game mode. It needed no game-specific
  workarounds. The game asks for a 640x480 device first and then resets it to the window size.
- **No display is needed.** With Wine's null graphics driver (`Graphics=null` under
  `HKCU\Software\Wine\Drivers`) and no `DISPLAY`, the game still reaches the menu by itself.
  This was checked once with Xvfb stopped: no X server was running and the game ran at 62 frames
  per second on the menu. `boot-headless.sh` itself still sources `env.sh`, which starts Xvfb, but
  clears `DISPLAY` before it starts Wine.
- **Wine's `no3d` renderer does not work.** The game shows an error dialog at startup.
- **The cap must be lifted on a game-mode anchor.** The scripts wait for the target game mode
  and then write the limit. The earlier project found that lifting it at launch breaks scripted
  boots, because the screens before the menu run on the wall clock.
- **The frame limit sits behind a pointer.** The property list holds a pointer to its array of
  fast-access values, not the array itself, which is easy to misread in the earlier project's notes.
- **The Direct3D device is created without the flag that preserves floating-point precision.**
  The null device logs the behavior flags the game passes; they are `0x80` on every run. This is a
  runtime observation under Wine and agrees with the static reading recorded in
  [openspore-study.md](../research/openspore-study.md). T10 still has to check it on Windows.
- **The game imports DirectSound and WinMM.** Seen in the executable's import table while building
  the null device. It is a first answer for T10's audio question, not a runtime measurement.
- **The window moves during startup.** With no window manager the game still repositions its own
  window, and with the null device it ends up somewhere else than with Wine's Direct3D. A script
  that reads the position once clicks in the wrong place. `boot-creator.sh` now reads it before
  every click.

## Limits

- **Frames per second is not simulation speed.** These numbers count presented frames. Whether
  game time advances faster depends on fixed stepping, which belongs to T12. T9 measures
  throughput.
- **The null device changes what the game can read back.** Anything that reads rendered pixels
  gets zeros, and occlusion queries always report one visible pixel. Creation thumbnails will be
  blank. If any simulation code depends on a rendered image, a run on the null device will differ
  from a rendered run. This was not tested.
- **The null device reports a fixed graphics card.** The game picks quality settings from the
  card it sees, so its settings can differ from a run on Wine's Direct3D.
- **No input without a display.** `xdotool` needs an X server, so the no-display run cannot be
  driven past the menu yet. Input injection is part of T12. The creature creator was reached on
  the null device under Xvfb.
- **DXVK on lavapipe was not tried.** The issue names it as one option. It would still render
  every frame on the CPU, and the measurements above say rendering is the cost to remove.
- **If `boot-headless.sh` is killed hard, the prefix stays on the null graphics driver** and the
  next `boot-creator.sh` finds no game window. Recover with
  `wine reg delete 'HKCU\Software\Wine\Drivers' /v Graphics /f`. On a normal exit or an interrupt
  the script does this itself.
- **Only the menu and the creature creator were exercised**, for seconds, not minutes. No stage
  gameplay, no save, no long run.
- **The leftover state the earlier project had to pin** (a loading-tip index and two others, see
  the private salvage notes) was not pinned here. It matters once runs are compared, which starts
  with T12.

## How to run it

```sh
harness/nulld3d9/build.sh /opt/spore/SporebinEP1
ADDRS=<private address file> tools/oracle/wine/boot-headless.sh <output folder>
NULL_D3D9=1 ADDRS=<private address file> tools/oracle/wine/boot-creator.sh <output folder>
```
