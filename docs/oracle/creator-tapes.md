# T21: Tapes that work inside the creature creator

**Result: all three tapes gave identical per-frame hash logs over six replays.** In the first
round the third tape did so in only five of six. The cause was the address of Wine's Direct3D
device, which the game passes back to Direct3D as part of a shader constant and which is not
the same in every run. The hash proxy now gives the game a device at a fixed address, and the
six replays of each tape were run again. Measured in the Wine oracle on the operator's PC on
2026-12-11 and 12, GOG build 3.1.0.29, with the shim and scheduler of
[T20](frame-exact-replay.md) unchanged.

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
This was done twice: with the hash proxy as it was, and again with the device stand-in
described below.

| Tape | Pairs with exit 0, first round | Pairs with exit 0, with the stand-in | Frames with the same hashes in all six | Wall time of a replay |
| --- | ---: | ---: | ---: | ---: |
| `creator-parts` | 15 of 15 | 15 of 15 | 16,912 (100%) | 450 s |
| `creator-paint` | 15 of 15 | 15 of 15 | 17,984 (100%) | 375 s |
| `creator-save` | 10 of 15 | 15 of 15 | 16,944 (100%) | 500 s |

Every replay delivered every event. The shim's log was the same in all six replays of each
tape, tick by tick, in both rounds: clock reads, locks taken and thread switches.

The save tape writes two creature files and an animated picture of the first. All three files
were byte for byte the same after each of the six replays, in both rounds. That needed one
change: `<tape>.userdata.tar` now also holds the game's folder of saved creations, and a replay
puts it back, so a replay does not find the creations of the run before it.

## Waits outside the scheduler

**There were none.** The shim counts, per tick, how often every thread was blocked with none
sleeping, so that real time had to pass (`outside` in its log). The count was 0 in every tick
of the three recordings and of all 36 replays. Saving included: the game writes its files
without the main thread waiting on anything the shim does not schedule.

A replay switched threads about 465,000 to 492,000 times. The clock jumped to the end of a
sleep once per replay and two ticks ran past their 16 ms, both before the creator, as in T20.

## The replay that differed

In the first round, replay 4 of `creator-save` differed from the other five in the call hash
of 491 frames, in four stretches between frames 6,741 and 7,910. That is while the mouths and
eyes are being dragged on, before paint mode. Shape hash, data hash and every count were the
same in all frames, and from frame 7,911 to the end the six logs were identical again.

In each of those frames exactly one call differs: a `SetVertexShaderConstantF` that sets one
register, four floats, from the address of a single float on the game's stack. The first float
is the same value in every run. The other three are whatever lies above it on the stack.

**What the three words are.** A write watchpoint on the stack slot of the word that differs
shows the last instruction to write it before the call: the push of the device pointer for an
`IDirect3DDevice9::Clear` call a little earlier in the frame. The word before it is that
call's return address, and the word after it is an address on the stack. So the word that
moved between runs is the address of the Direct3D device itself, left over from an earlier
call's arguments.

**Why the device's address moves.** Wine's Direct3D 9 allocates the device from the process
heap when the game creates it, during startup. Two things move it:

- *Wine's own startup.* The game was started 30 times, with a walk of the process heap at the
  moment the device is created. In 29 runs the device was at one address and in one run at
  another. In that run a free block early in the heap had been taken by a different
  allocation of Wine's than in the others, 4 bytes longer, and many later blocks sat
  elsewhere. The numbers of handles Wine had opened by then differed as well, in that run and
  between the other 29. These allocations are made by Wine's libraries while the process
  starts, in an order the shim does not control, and the heap also holds values that are
  random in every run. Making that layout the same in every run would mean controlling Wine's
  own startup, which the shim cannot do from inside the game.
- *The length of the output folder's name.* The proxy's log path is in the environment, which
  lies in the same heap. Two replays that differ only in the folder name (1 and 17 characters)
  had the device 192 bytes apart, and differed in every frame that makes this call. The
  tenth run of the earlier hunt, the one that differed, had a folder name one character longer
  than the nine before it, so this is the likely cause there.

With rendering off the first round saw 20 identical runs, although their folder names had two
lengths. nulld3d9 allocates its device itself; where that lands, and why it did not move, was
not looked into. The stand-in was not run with rendering off.

**What was changed.** The hash proxy hands the game a stand-in for the device at a fixed
address. Each of its methods calls the real device's, in a call of its own, so the arguments
the game pushed keep the stand-in's address. The hash still covers every word of the constant;
the game now passes the same words in every run. Checked two ways:

- The two folder names that gave different logs before give identical logs with the stand-in,
  over the first 6,800 frames, and the per-call log shows the stand-in's address in the word.
  Against the old proxy only the call hash of the frames with this call changed.
- The six full replays of each tape, in the table above.

## Limits

- **Only the device has a fixed address.** Textures, buffers, surfaces and shaders are still
  Wine's objects in the process heap. If the game passes one of their addresses on as data, in
  a leftover word as here, replays can differ again in the call hash. None of the 18 replays
  with the stand-in did. The real device's address is also still on the stack, below the
  game's arguments, where the stand-in's own call pushed it.
- **Which of the two causes moved the device in replay 4 of the first round is not known.**
  Its folder name was as long as the others', which leaves Wine's startup.
- **Logs made with the stand-in do not compare with earlier ones** in the frames where the
  game passes leftover stack words on: the device's address in them is another, and the
  stand-in's methods put Direct3D's own use of the stack a little deeper.
- **Whether the three stray words change the picture was not tested.** If the shader reads
  only the first float, they do not.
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
