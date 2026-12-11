# T12: A recorded tape replays into the game

**Result: a tape recorded from the original game replays into a fresh launch of it.** The tape
covers 4,272 frames from launch to the creature creator. Three replays each reached the creator
with every taped event delivered, and with the same random starting creature as the recording.
Measured in the Wine oracle on the operator's PC on 2026-12-11, GOG build 3.1.0.29.

The shim is in [harness/shim](../../harness/shim/README.md), which says what it virtualizes.

## What was run

`tools/oracle/wine/tape.sh record` starts the game with the shim in record mode, drives it with
synthetic mouse and keyboard input along the route of `boot-creator.sh` (skip the intro, close the
registration dialog, Create, creature creator, build), and then tells the shim to write the tape.
`tape.sh replay` starts the game with the shim in replay mode and sends it no input at all.

| Run | Ticks | Events | Ended in | Events not delivered |
| --- | ---: | ---: | --- | ---: |
| Record, rendered | 4,272 | 36 | creature creator | |
| Replay A, rendered | 4,272 | 36 | creature creator | 0 |
| Replay B, rendered | 4,272 | 36 | creature creator | 0 |
| Replay, rendering off, sleeps skipped | 4,272 | 36 | creature creator | 0 |

"Ended in" is the game mode read from the game's memory after the last tick. The tape is 38,909
bytes. Every tick is 16 ms of game time, so the tape is 68 s of game time. The replay with
rendering off took 80 s of wall time from launch, most of it loading.

## How alike the runs are

- **The end screenshots of replays A and B are identical, pixel for pixel.** The recording's own
  end screenshot differs from them in 0.6% of its bytes. It was taken at a different moment, a
  few seconds before the tape ended, and the creature is animated.
- **The random starting creature is the same** in the recording and both replays, in shape and
  color. An earlier recording and replay without the `rdtsc` list reached the creator too, but
  with two different creatures, so the seed virtualization is what pins it.
- **Threads.** Each run created the same 10 threads through the C run-time, 4 before the first
  frame. Replays A and B created each one in the same tick. The recording created two of them in
  a different tick than the replays did.
- **Clock reads differ.** The number of clock reads in a tick differed between replays A and B in
  2,335 of 4,272 ticks, because other threads read the clock too. Each read moves the clock by
  100 ns, so the times the game sees inside a tick are not the same from run to run.

So the tape decides where the game goes and what its random choices are, but a replay is not yet
shown to be exact frame by frame. One identical screenshot is weak evidence. T13's per-frame hash
of the draw calls is the tool that will measure it.

## Limits

- **One route, one tape.** Launch to the creature creator, with 36 input events. Nothing with
  dragging in the 3D view or typing was taped.
- **Thread start is recorded, not controlled.** The shim numbers threads and logs when they
  start. It does not make them start or run at the same point in every run.
- **The first tick is long.** Before the first frame the game reads the clock about 2.5 million
  times while it waits on it, so the first tick lasts longer than 16 ms of virtual time. Two
  ticks in the recording ran past their length this way.
- **Not loaded through the ModAPI loader, and not run on Windows.** The oracle's copy of the game
  has no mod loader. The shim stands in for `dinput8.dll` instead, which is how that loader gets
  in too.
- **666 `rdtsc` instructions are replaced, and 289 of them ran** in the recording. Which of them
  seed random generators was not worked out; all are answered the same way.
- The screenshots show the game and are kept privately. The list of `rdtsc` addresses and the
  tape are private too.

## Reproduce

```sh
harness/shim/build.sh "$GAME_DIR/SporebinEP1"
export TSC_SITES=<private list> ADDRS=<private address file>
SLOW=2 tools/oracle/wine/tape.sh record <tape> <output folder>
tools/oracle/wine/tape.sh replay <tape> <another output folder>
```
