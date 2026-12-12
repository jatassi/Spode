# T21: Tapes that work inside the creature creator

**Result: two of three tapes gave identical per-frame hash logs over six replays. The third
did in five of six.** The sixth differs in the call hash of 491 frames out of 16,944, and in
nothing else. The cause is a shader constant the game sets only in part: the rest is whatever
was in memory, and one of those words is an address that is not the same in every run.
Measured in the Wine oracle on the operator's PC on 2026-12-11, GOG build 3.1.0.29, with the
shim and scheduler of [T20](frame-exact-replay.md) unchanged.

## The tapes

`tools/oracle/wine/tape.sh record` now takes `ROUTE=<script>`. Once the creator is open it runs
the script, which drives the creator with synthetic input. The three routes are in
`tools/oracle/wine/routes/`. Each waits on the game's tick count, not on wall time, and keeps
going until at least 10,300 ticks have passed since it began.

| Tape | What the route does | Ticks | Ticks in the creator | Events |
| --- | --- | ---: | ---: | ---: |
| `creator-parts` | Adds a mouth, eyes, a limb and a detail part, moves a part, turns the mouse wheel over the body, then turns the camera, undoes and redoes in a loop | 16,912 | 10,528 | 406 |
| `creator-paint` | Adds a mouth and eyes, opens paint mode, applies coat after coat, page after page, and turns the camera | 17,984 | 11,549 | 346 |
| `creator-save` | Adds mouths and eyes, paints, types a name, saves, goes back to build mode, undoes, saves a second creation, then turns the camera | 16,944 | 10,502 | 426 |

"Ticks in the creator" counts from the tick at which the route began. The creator was open and
loaded by then: `tape.sh` waits and takes a screenshot first.

The random starting creature was a different one in every recording, because input lands in
different ticks from one recording to the next. Replays of one tape all start from that tape's
creature. The routes therefore drop parts near the middle of the stand, and the save route
drops three mouths, because the game does not save a creature without one.

## What was run

`D3D9_HASH=1 tools/oracle/wine/tape.sh replay`, six times for each tape, rendered, with the
`rdtsc` list, and `tools/oracle/compare-frames.py --frames <ticks>` for each of the 15 pairs.

| Tape | Pairs with exit 0 | Frames with the same hashes in all six | Wall time of a replay |
| --- | ---: | ---: | ---: |
| `creator-parts` | 15 of 15 | 16,912 (100%) | 450 s |
| `creator-paint` | 15 of 15 | 17,984 (100%) | 375 s |
| `creator-save` | 10 of 15 | 16,453 (97.1%) | 500 s |

Every replay delivered every event. The shim's log was the same in all six replays of each
tape, tick by tick, the save tape included: clock reads, locks taken and thread switches.

The save tape writes two creature files and an animated picture of the first. All three files
were byte for byte the same after each of the six replays. That needed one change:
`<tape>.userdata.tar` now also holds the game's folder of saved creations, and a replay puts
it back, so a replay does not find the creations of the run before it.

## Waits outside the scheduler

**There were none.** The shim counts, per tick, how often every thread was blocked with none
sleeping, so that real time had to pass (`outside` in its log). The count was 0 in every tick
of the three recordings and of all 18 replays. Saving included: the game writes its files
without the main thread waiting on anything the shim does not schedule.

A replay switched threads about 465,000 to 492,000 times. The clock jumped to the end of a
sleep once per replay and two ticks ran past their 16 ms, both before the creator, as in T20.

## The replay that differs

Replay 4 of `creator-save` differs from the other five in the call hash of 491 frames, in four
stretches between frames 6,741 and 7,910. That is while the mouths and eyes are being dragged
on, before paint mode. Shape hash, data hash and every count are the same in all frames, and
from frame 7,911 to the end the six logs are identical again.

To see the calls, the first 7,960 ticks were replayed again with a per-call log until a run
differed. Nine runs matched replay 1 and the tenth differed in the same 491 frames as replay 4.
So there are two outcomes, and the rarer one came up twice in 16 runs.

In each of those frames exactly one call differs: a `SetVertexShaderConstantF` that sets one
register, four floats. The first float is the same sensible value in both outcomes. The other
three are not floats at all. Read as integers they are an address in the game's code, an
address on its heap and an address on its stack: words left over in memory the game did not
fill in before passing it on. The heap address is 8 bytes higher in the rarer outcome. The
other three words are identical.

So the game's state, as far as the hashes show it, is the same in all six replays, and the
log differs because the game hands Direct3D uninitialized memory. What moves a heap address
by 8 bytes between runs was not found. The shim's log shows the game's own threads doing the
same thing in the same order, which points at something outside them: memory taken from a
shared heap by a library thread, or by Wine.

With rendering off (nulld3d9 under the proxy) the same 7,960 ticks were replayed 20 times,
and all 20 had the same call hash in every frame. At the rate seen with rendering on, about
two or three of 20 would have differed, and none would in about one try in 14. That leans
toward Wine's Direct3D, which runs threads of its own, but does not settle it. A replay with
rendering off does not hash the same as a rendered one: 1,825 of those frames differ.

The other two tapes drag parts on in the same way, and each matched in six replays. At two in
16 that is no evidence that they are free of this.

## Limits

- **The third tape does not meet the bar of six identical logs.** Whether the three stray
  words change the picture was not tested; if the shader reads only the first float, they do
  not.
- **Replays are compared to each other, not to the recording**, as in T20.
- **A recording is not repeatable.** A route gives another tape each time it is recorded,
  with another starting creature. A route that drops a part where that creature has no body
  records a miss.
- **Rendered replays are slower than real time**: 34 to 48 ticks a second over a whole
  replay on this machine, against 62.
- **Not tried:** the other creators, loading a saved creation, the test drive, anything that
  leaves the creator, and typing beyond plain letters.
- **A data copy made by the older `tape.sh` is refused.** It held the data folder only; record
  the tape again, or repack the copy with the folder names `tape.sh` uses.
- The tapes, logs and screenshots are private. Each tape's data copy is about 100 MB.
- Run under Wine only.

## Reproduce

```sh
harness/shim/build.sh "$GAME_DIR/SporebinEP1"
harness/d3d9hash/build.sh "$GAME_DIR/SporebinEP1"   # replaces nulld3d9 there, if installed
export TSC_SITES=<private list>
ROUTE=tools/oracle/wine/routes/creator-save.sh SLOW=2 tools/oracle/wine/tape.sh record <tape> <folder>
D3D9_HASH=1 tools/oracle/wine/tape.sh replay <tape> <folder a>
D3D9_HASH=1 tools/oracle/wine/tape.sh replay <tape> <folder b>
python3 tools/oracle/compare-frames.py <folder a>/frames.log <folder b>/frames.log --frames <ticks>
```

Add `CALLS=<first>-<last>` to a replay for a per-call log of those frames.
