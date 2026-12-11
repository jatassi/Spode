# T9: Oracle throughput under Wine

**Result: with rendering off, a fixed 16 ms time step and no frame cap, one copy of the original
game ran the playable cell stage at 675 ticks per second, which is 10.8 times real time (one
reading of 10 seconds). With rendering on it ran at 17 to 30 ticks per second, which at the same
fixed step is 0.3 to 0.5 times real time.** Eight copies side by side
gave about 5.8 times the throughput of one. Measured on the operator's PC (32 hardware threads) on
2026-12-11, in the setup that [wine-wsl2-boot.md](wine-wsl2-boot.md) and
[headless-framecap.md](headless-framecap.md) describe. The cloud was not measured; see the end.

## What a tick is, and how it was counted

The game's main loop calls the app's update function once per presented frame, and passes it the
time since the last call. Two values decide how much game time that is:

- **The fixed step.** When it is 0, which is how the game boots, each tick advances game time by
  the wall-clock time since the last tick (at most 100 ms). When it is set, each tick advances game
  time by exactly that many milliseconds, however long the tick took.
- **The frame cap** (16 ms on this install), which makes the loop wait.

The app keeps two running clocks, one for app time and one for game time (app time multiplied by
the time scale, and stopped while paused). `gamemem.py clock` reads both from the game's memory
over a few seconds. With a fixed step, ticks per second is the clock's advance divided by the
step. That count does not use the frame counter, so it checks it: in every reading the two agreed
within 4%, and the two are sampled over different windows. **One presented frame is one tick.**

So frames per second alone says nothing about simulation speed. With the cap lifted and no fixed
step the menu presented 1,636 frames per second while game time advanced at exactly 1.00 times
real time. Speed needs both writes: the fixed step and the cap.

## Ticks per second

One copy of the game, 1280x720, fixed step of 16 ms. "Speed" is game time per wall-clock second.
Each cell is one run unless it gives a range.

| Scene | Rendering on, capped or not | Rendering off, capped | Rendering off, cap lifted | Speed with cap lifted |
| --- | ---: | ---: | ---: | ---: |
| Main menu | 34 | 62 | 1,202 to 1,271 (three runs) | 19 to 20 times |
| Creature creator | 55 | 62 (T8's frame rate) | 831 to 844 | 13 times |
| Cell stage, a tutorial message on screen | not measured | 62 | 1,400 to 1,556 (two runs) | 22 to 25 times |
| Cell stage, playable | 17 to 30 (three runs) | 62 | 675 | 10.8 times |

- "Rendering on" is Wine's own Direct3D on the GPU under Xvfb. Lifting the cap changes nothing
  there (the readings moved by less than 1 tick per second), because the game is already below it.
  At the 16 ms fixed step rendered runs are at 0.3 to 0.9 times real time. With wall-clock steps
  a rendered run keeps real time and just takes fewer, longer ticks; a recording oracle needs the
  fixed step, so the fixed-step figure is the one that counts.
- "Rendering off" is the null Direct3D 9 from T8. The menu row ran with no display at all; the
  creator and the cell stage ran under Xvfb, because the clicks that reach them need an X server.
- The playable cell stage is much slower than the same stage with a tutorial message up, so the
  first rows are not a guide to gameplay. Other stages were not measured and will differ.
- A two-minute soak in the cell stage (with a tutorial message up) held 1,552 ticks per second,
  about 50 minutes of game time, and the game was still in the cell stage at the end.

## Runs per hour

A run is: start the game, reach the scene, play for some game time, stop.

| Part | Time |
| --- | --- |
| Launch to the menu's game mode, rendering off, no display | 2.6 s (one reading, files already cached) |
| Launch to a playable cell stage with `boot-cell.sh` | 102 to 109 s, rendering on or off (four runs) |
| Stopping the game with `wineserver -k` | under 0.1 s |

The scripted route to the cell stage is nearly all fixed waits that were sized for rendered runs:
about 100 of its 105 seconds are `sleep`. It is the same with rendering off, so it is a property of
the script and not of the game.

For a run of 10 game minutes in the cell stage (37,500 ticks of 16 ms):

| Setup | Boot | Play | Runs per hour, one copy |
| --- | ---: | ---: | ---: |
| Rendering on (at 21 ticks per second) | 105 s | 1,786 s | 1.9 |
| Rendering off, cap lifted (at 675), today's script | 105 s | 56 s | 22 |
| Rendering off, cap lifted, if the boot were 20 s | 20 s | 56 s | 47 (estimate, not measured) |

The play times rest on single short readings of the tick rate, so treat the table as a first
estimate. With rendering off the boot is two thirds of the run. Waiting on game state in place of fixed
sleeps is the cheapest gain, and it belongs to the session executor in T12.

## Several copies at once

- **One Wine prefix runs one copy.** A second copy started in the same prefix never presents a
  frame. Each copy needs its own prefix; a copy of the prefix (1.5 GB) works.
- **The game pins one of its threads to a single processor.** On this PC that was processor 11 for
  every copy, so four copies shared one core and each ran at a quarter of the speed. Setting the
  affinity of each copy from outside (`taskset -a -p -c <cores> <pid>`) after it started fixed it.

Main menu, rendering off, no display, fixed step, cap lifted, one run each:

| Copies | Cores given to each | Ticks per second, each | Ticks per second, total |
| ---: | ---: | ---: | ---: |
| 1 | not set | 1,250 | 1,250 |
| 4 | not set (all on one core) | 345 | 1,380 |
| 4 | 4 | 1,188 to 1,228 | 4,840 |
| 8 | 4 | 890 to 927 | 7,280 |
| 16 | 2 | 399 to 431 | 6,710 |

Eight copies is the best point measured, at 5.8 times one copy. Whether the copies stay
independent in what they compute was not checked. The parallel runs were made with a private
one-off script; there is no parallel runner in the repository yet.

## What this means for the M1 decision

- A headless Wine oracle on this PC is fast enough to record gameplay at about ten times real
  time per copy, and several times that with copies side by side.
- A rendered oracle at the same fixed step is slower than real time and is only useful for
  looking at a run.
- The numbers are for one early stage. They say nothing yet about whether a fast run computes the
  same thing as a slow one. That is T12 (fixed step, seeds, input) and the gates after it.

## Limits

- **Game time is the app's clock, not every subsystem's.** The earlier project found effects that
  follow the wall clock (particle effects, loading). They are not sped up by the fixed step.
- **The fixed step is written from outside, on the running game.** It is one 4-byte write, to the
  place the game's own setter writes to, made after the scene was reached.
- **The null device may change gameplay cost**, since nothing is drawn and occlusion queries
  always pass. The tick counts are what the oracle would see, not a profile of the game.
- **Every `boot-cell.sh` run adds a save game** to the prefix, and it uses a planet picked by a
  fixed click. A prefix that has been used many times may show a different menu.
- **The cell stage route with rendering off cannot be seen.** It was checked by the game mode it
  reaches, and by the same clicks on a rendered run.
- **Ranges are small samples**: one to four runs of 8 to 10 seconds each.

## The cloud

Not measured here, so the issue stays open for it. T7 measured about 12 frames per second in the
creator and 4 on the menu with rendering on, in a 4-core container. By the result above those are
also ticks per second. T7 ran with wall-clock steps; at a 16 ms fixed step those rates would be
0.2 and 0.06 times real time. Rendering off has not been tried in the cloud. To measure it there:

```sh
harness/nulld3d9/build.sh /opt/spore/SporebinEP1          # needs g++-mingw-w64-i686
ADDRS=<private address file> KEEP=1 tools/oracle/wine/boot-headless.sh <output folder>
ADDRS=<private address file> tools/oracle/wine/throughput.sh <output folder>/wine.log
```

## How to run it

```sh
ADDRS=<private address file> NULL_D3D9=1 tools/oracle/wine/boot-cell.sh <output folder>
ADDRS=<private address file> tools/oracle/wine/throughput.sh <output folder>/wine.log
wineserver -k
```

The addresses and offsets that `gamemem.py` needs are in the private repository
(`oracle/addresses-gog-3.1.0.29.env`).
