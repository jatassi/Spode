# T7: Wine boot spike in a cloud session

**Result: the unmodified GOG `SporeApp.exe` boots in a Claude cloud container and reaches the creature creator, driven by the T6 scripts with no changes.** There is no GPU, so it renders on the CPU, and it is slow: about 12 fps in the creator against about 52 fps on the operator's PC. Measured on 2026-12-11. The screenshots are frames from the original game, so they are in the project's private shared files and not in this repository.

## What was run

| Part | Version |
| --- | --- |
| Container | Ubuntu 24.04, 4 cores of a 2.3 GHz Xeon, 15 GB of memory, no GPU and no `/dev/dri`, running as root |
| Wine | WineHQ `winehq-stable` 11.0, prefix created with `WINEARCH=wow64` |
| Direct3D 9 | Wine's built-in wined3d on OpenGL, as in T6 |
| OpenGL | Mesa 25.2.8 `llvmpipe` (LLVM 20.1.2) |
| Display | Xvfb, headless, 1600x900, no window manager |
| Game | The same five folders T6 used, `SporebinEP1\SporeApp.exe -w -r:1280x720` |

## Steps

1. Get the game files into the container. They came from the operator's PC as a split tar attached to a draft release in the private repository, were checked against their SHA-256 list and unpacked to a scratch folder. The 5.8 GB download took about 3 minutes.
2. As root, run `tools/oracle/wine/setup.sh <scratch folder>`. It took 75 s with the packages already installed. Installing Wine and the X tools from the WineHQ and Ubuntu archives was done beforehand and was not timed.
3. Run `GALLIUM_DRIVER=llvmpipe SLOW=2 tools/oracle/wine/boot-creator.sh <output folder>`.

The container is not kept between sessions, so every new session repeats all three steps. That is several minutes of setup before the first boot.

## Findings

- **It works with the T6 scripts as committed.** The first run from a fresh prefix reached the creator, and a second `SLOW=2` run did too. The menu, the creator chooser and the creator's 3D scene, palette and text all render. Each run showed a different starting creature, as T6 found.
- **`SLOW=2` is required.** One run with the default waits ended on the galaxy menu: the clicks went out before the game was ready for them. With `SLOW=2` the creator screenshot is taken 153 s after launch.
- **`GALLIUM_DRIVER=llvmpipe` must be set.** The scripts default to the `d3d12` driver, which needs a host GPU that the container does not have.
- **Frame rate is about 12 fps in the creator and about 4 fps on the galaxy menu.** These are wined3d's own `+fps` figures. The game process uses about 3.7 of the 4 cores throughout, so the limit is CPU rasterization. T6 measured about 52 fps with llvmpipe on a 32-thread machine, where it kept about 17 cores busy.
- **Memory and disk are not a constraint.** The game process holds about 650 MB. The game folder is 5.8 GB and the prefix 1.5 GB; the container had 61 GB free.
- **Wine logged three `err` lines per run:** the two `err:d3d` lines T6 saw, and one failure to load Wine's Bluetooth driver, which is harmless here.
- **Network access was enough.** The WineHQ and Ubuntu package archives and the private repository's release assets were all reachable through the session's proxy. `gh release download` is refused in cloud sessions; fetching each asset by id with `gh api` and `Accept: application/octet-stream` works.

## What this means for the oracle

A cloud session can run the original game, so it can serve as a second oracle host for short, scripted recordings and for checking that a recording made on the PC replays elsewhere. At 4 to 12 fps with all cores busy it is a poor place for bulk recording, and it cannot run several copies of the game side by side. Whether a cloud run produces the same frames and state as a PC run was not tested.

## Not covered

- No comparison of frames or game state between the cloud and the PC.
- Only the path to the creature creator: no save, no stage gameplay, no long run.
- No tuning: a smaller window, fewer llvmpipe threads and the frame-cap property were not tried.
- Sound is disabled in the prefix, as in T6.
- The boot script still uses fixed sleeps and fixed click positions, which is why it needs `SLOW=2` here.
