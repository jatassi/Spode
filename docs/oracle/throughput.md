# T9: Oracle throughput under Wine

**Result: with rendering off, a fixed 16 ms time step and no frame cap, one copy of the original
game ran the playable cell stage at 675 ticks per second, which is 10.8 times real time (one
reading of 10 seconds). With rendering on it ran at 17 to 30 ticks per second, which at the same
fixed step is 0.3 to 0.5 times real time.** Eight copies side by side
gave about 5.8 times the throughput of one. Measured on the operator's PC (32 hardware threads) on
2026-12-11, in the setup that [wine-wsl2-boot.md](wine-wsl2-boot.md) and
[headless-framecap.md](headless-framecap.md) describe. A cloud session reached 443 to 498 ticks per
second in the same stage with rendering off; see [The cloud](#the-cloud).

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

Measured on 2026-12-11 in a Claude cloud session: 4 cores of a 2.3 GHz Xeon, 15 GB of memory, no
GPU, Wine 11.0, set up as [wine-cloud-boot.md](wine-cloud-boot.md) describes. One copy of the
game, 1280x720, fixed step of 16 ms, readings of 10 seconds.

**Result: with rendering off, one copy ran the playable cell stage at 443 to 498 ticks per second,
which is 7 to 8 times real time and about 70% of the PC's rate. With rendering on, the cloud stays
at T7's frame rates: 13.4 to 13.9 ticks per second in the creator (T7 saw about 12 frames per
second) and 4.2 to 4.5 in the playable cell stage, which at the fixed step is 0.2 and 0.07 times
real time.** Four copies side by side with rendering off gave about 4 times the throughput of one.

| Scene | Rendering on, capped or not | Rendering off, capped | Rendering off, cap lifted | Speed with cap lifted |
| --- | ---: | ---: | ---: | ---: |
| Main menu | not measured (T7: about 4 frames per second) | 62 | 799 to 854 (four runs) | 13 to 14 times |
| Creature creator | 13.4 to 13.9 (two runs) | 62 | 468 to 501 (two runs) | 7.5 to 8 times |
| Cell stage, playable | 4.2 to 4.5 (two runs) | 62 | 443 to 498 (three runs) | 7 to 8 times |

- "Rendering on" is Wine's Direct3D on Mesa `llvmpipe`, which draws on the CPU. The game used
  3.9 of the 4 cores and lifting the cap changed nothing. With wall-clock steps the creator kept
  real time, but the cell stage did not: at 4 ticks per second each tick hits the 100 ms limit, so
  game time ran at 0.45 times real time even before the fixed step was set.
- "Rendering off" is the null Direct3D 9. The game then used about 0.9 of one core, so one copy
  leaves three cores idle.
- The menu row ran with no display; the creator and cell stage rows ran under Xvfb.
- In every reading the frame counter agreed with the clock's tick count within about 10%.

### Runs per hour in the cloud

For the same run as above, 10 game minutes in the cell stage (37,500 ticks):

| Setup | Boot | Play | Runs per hour, one copy |
| --- | ---: | ---: | ---: |
| Rendering on (at 4.3 ticks per second) | not timed (driven by hand) | 8,720 s | 0.4 at most |
| Rendering off, cap lifted (at 470), today's script | 104 s | 80 s | 20 |

Every new session also pays a one-time setup before the first boot: here under 3 minutes to
download and unpack the game and 88 s for `setup.sh`, including installing Wine.

### Several copies in the cloud

Main menu, rendering off, no display, fixed step, cap lifted, each copy in its own copy of the
prefix, no affinity set, two readings per copy:

| Copies | Ticks per second, each | Ticks per second, total |
| ---: | ---: | ---: |
| 1 | 799 to 854 | 799 to 854 |
| 2 | 754 to 785 | 1,510 to 1,550 |
| 3 | 862 to 1,006 | 2,740 to 2,770 |
| 4 | 734 to 936 | 3,330 to 3,450 |

The copies did not pile onto one core as they did on the PC, so no `taskset` was needed. The
spread between readings is wide (the 3-copy runs were faster per copy than the 1-copy runs), which
fits a shared host whose speed varies from minute to minute; treat the totals as rough. Four copies
filled all four cores. Several copies were only measured on the menu, not in gameplay.

### What the cloud is good for

- **Headless recording works in the cloud.** One session can record gameplay at about 7 times real
  time per copy, and about 4 copies fit if gameplay scales as the menu did, which was not measured. Sessions do
  not persist, so each one pays the setup again.
- **Rendered runs in the cloud are only for looking at a scene.** At the fixed step they are 5 to
  14 times slower than real time, and no better than T7 measured.

### Limits of the cloud readings

- **The headless cell stage was not seen.** It was checked by its game mode. The two clicks that
  confirm the tutorial messages were checked on a rendered run in the same session, and the
  headless rate (about 55% of the menu's) matches the PC's ratio for the playable stage, not the
  much faster rate with a message up.
- **`boot-cell.sh` did not reach the cell stage as committed.** On this fresh prefix no star sits
  where the script clicks, so it stopped at the menu. The script now takes `STAR="<x> <y>"`; this
  prefix used `STAR="557 540"`, read off a rendered screenshot. The rendered cell stage run was
  driven by hand with the script's other clicks and longer waits, because `SLOW=2` alone does not
  fix the star.
- **Whether a cloud run computes the same thing as a PC run was not tested.**
- The screenshots are frames from the original game, so they are in the project's private shared
  files and not in this repository.

## How to run it

```sh
ADDRS=<private address file> NULL_D3D9=1 tools/oracle/wine/boot-cell.sh <output folder>
ADDRS=<private address file> tools/oracle/wine/throughput.sh <output folder>/wine.log
wineserver -k
```

The addresses and offsets that `gamemem.py` needs are in the private repository
(`oracle/addresses-gog-3.1.0.29.env`).
