# T20: Replays of one tape repeat frame by frame

**Result: six replays of the creature creator tape in a row gave identical per-frame hash
logs over all 4,240 frames.** `tools/oracle/compare-frames.py` exits 0 for every pair. In
[T13](frame-hash.md) the call hash matched across six replays in 22% of frames. A second tape,
recorded with the new shim, repeated too. Measured in the Wine oracle on the operator's PC on
2026-12-11, GOG build 3.1.0.29.

## What made replays differ, and what fixes each

T13 named two causes. Tracing the rest turned up two more. All four had to go before two logs
matched.

1. **Thread timing.** Which thread ran when came from the machine. The
   [shim](../../harness/shim/README.md) now schedules the game's threads itself: one runs at a
   time, and it hands over only where it blocks. Work a frame hands to another thread is done at
   the same point of every run, so loading finishes in the same frame and in the same order.
2. **The clock inside a tick.** Other threads' reads moved the clock the main thread saw. The
   clock now belongs to the main thread, and every other thread reads a view of its own.
3. **The game's saved data.** The game rewrites its preferences, caches and planet files on
   every run, and the next run starts a little differently: replays fell into two groups that
   alternated run by run. `tools/oracle/wine/tape.sh` now keeps a copy of the data a recording
   started from next to the tape and puts it back before each replay.
4. **Timers on real time.** One game timer (`SetTimer`, every 2 s) and Windows' own mouse
   tracking timer delivered their messages after real time, in a different tick each run. Each
   message makes the main thread take a lock or two, which moves its clock. Game timers now run
   on the virtual clock, and Windows' own timer messages are handled out of the game's sight.

With 1 and 2 alone, call counts, shape hashes and data hashes already matched in every frame,
and the call hash differed in 26% of frames between the two groups of cause 3. With the saved
data put back, 57 frames (1.3%) differed, all from cause 4.

One loop needed care. Before some frames the main thread waits for another thread by taking a
lock, reading a counter and going round again, with no sleep and no clock read. With one
thread running at a time that loop would never end. The main thread's clock therefore moves
25 ns for each lock it takes, and the main thread lets a sleeping thread run when the clock
reaches the end of its sleep.

## What was run

`D3D9_HASH=1 tools/oracle/wine/tape.sh replay` with the T12 tape, six times in a row, rendered,
with the `rdtsc` list.

| | T13, threads free | T20 |
| --- | ---: | ---: |
| Frames with the same call hash in all six replays | 935 (22.1%) | 4,240 (100%) |
| Same shape hash | 2,564 (60.5%) | 4,240 (100%) |
| Same data hash | 4,200 (99.1%) | 4,240 (100%) |
| Same number of calls | 4,224 (99.6%) | 4,240 (100%) |

Every replay delivered all 36 events and ended in the creature creator. The shim's own log was
the same in all six, tick by tick: clock reads, locks taken and thread switches. A replay
switched threads 129,938 times, 25 times in a typical tick and 10,852 in the busiest. The game
never waited on anything outside the scheduler (`outside` was 0 in every tick), and the clock
jumped to the end of a sleep once. Two ticks ran past their 16 ms. A replay took about 116 s of
wall time.

A new recording of the same route under the scheduler (6,416 ticks, 36 events) replayed twice
with identical logs over all 6,416 frames, and both replays ended in the creator.

The tape of T12 was recorded before the scheduler existed and still replays to the creator.
Its saved-data copy was taken on the day of this measurement, not when it was recorded.

## Limits

- **Two tapes, one route.** Launch to the creature creator, with 36 input events. Nothing with
  dragging, typing, saving or a long loading stretch in play was tried.
- **Replays are compared to each other, not to the recording.** The recording is not hashed.
- **Only what the game's own imports show is controlled.** Threads of libraries (sound, Wine's
  Direct3D) run freely. Nothing on this route made a frame depend on them, but the shim has a
  fallback to real time for a wait on something outside it, and a stretch that uses it would
  not repeat exactly. The log counts those waits.
- **The game runs on one processor.** Loading is slower than with free threads, and a thread
  that never blocks would starve the rest. None does on this route.
- **Time departs further from the tape format.** A tick still lasts at least its `dt_ns`, and
  now also grows with the locks the main thread takes.
- **The saved-data copy is about 100 MB** for this install, mostly the game's caches, and is
  kept privately with the tape. It holds game-made data and must not go in this repository.
- The end screenshots still differ between replays. They are taken at a loosely timed moment
  after the tape ends.
- Run under Wine only. The six logs are kept privately on the operator's PC.

## Reproduce

```sh
harness/shim/build.sh "$GAME_DIR/SporebinEP1"
harness/d3d9hash/build.sh "$GAME_DIR/SporebinEP1"
export TSC_SITES=<private list> D3D9_HASH=1
SLOW=2 tools/oracle/wine/tape.sh record <tape> <folder>      # also writes <tape>.userdata.tar
tools/oracle/wine/tape.sh replay <tape> <folder a>
tools/oracle/wine/tape.sh replay <tape> <folder b>
python3 tools/oracle/compare-frames.py <folder a>/frames.log <folder b>/frames.log --frames <ticks>
```
