# T13: A per-frame hash log, and where replays differ

**Result: the proxy writes a hash line for every frame of a creature creator session, and six
replays of one tape are not the same frame by frame.** They make the same calls in the same
frames almost everywhere, but the numbers in those calls differ in most frames, and the creator
comes up in one of two layouts. Measured in the Wine oracle on the operator's PC on 2026-12-11,
GOG build 3.1.0.29.

The proxy is in [harness/d3d9hash](../../harness/d3d9hash/README.md), which says what each hash
covers. The tape and the shim are those of [T12](tape-replay.md).

## What was run

`D3D9_HASH=1 tools/oracle/wine/tape.sh replay` six times with the T12 tape: 4,240 frames from
launch to the creature creator, rendered, with the `rdtsc` list. Every replay delivered all 36
events and ended in the creator. A log has one line per frame; `tools/oracle/compare-frames.py`
compares two of them. The figures below are over the tape's 4,240 frames and the 15 pairs of
replays.

One replay makes 2.96 million device calls, 698 a frame on average, 433 thousand of them draw
calls, and writes 4.55 GB into buffers and textures. No call came from a thread other than the
one that created the device.

## How alike the replays are

| | Frames identical in all six | Frames that differ in a pair |
| --- | ---: | ---: |
| Number of calls | 4,224 (99.6%) | 1 to 13 |
| Number of draw calls | 4,238 | 0 to 2 |
| Data hash | 4,200 (99.1%) | 11 to 32 |
| Shape hash | 2,564 (60.5%) | 6 to 29, or 1,653 to 1,671 |
| Call hash | 935 (22.1%) | 1,220 to 3,299 |

An earlier replay with rendering turned off (nulld3d9 under the proxy, sleeps skipped) made the
same number of calls as a rendered one in all but 36 frames, and the same draws in all but one.

## Where and how they differ

Three things, found by comparing per-call logs.

1. **Shader constants differ in their last digits, in most frames.** This is nearly all of the
   call hash differences. The calls are `SetVertexShaderConstantF`, and the values that differ
   are a few floats per block: about one part in a million to one part in ten thousand. They
   are values the game animates from the clock. T12 found that other threads read the virtual
   clock a different number of times in each tick, and each read moves it by 100 ns, so the
   time the main thread sees inside a tick is not the same from run to run. Stretches where
   nothing on screen is animated from the clock hash the same.
2. **Loading finishes in a different frame, or in a different order.** On the loading screen
   (frames 86 to 101) the same textures are created and filled, up to five a frame, but not in
   the same frames. When the creator opens (frames 2,594 to 2,597) two meshes go into a shared
   index buffer in either order. Three replays had one order and three the other. From then on
   the draw calls for those meshes start at swapped places in the buffer, which changes the
   call hash of every later frame between the two groups (1,645 frames), while the number of
   calls, the draws and the picture are the same. The shape hash differs in the same frames
   for a reason of the proxy's own: it knows a buffer by the last write into it, and the two
   orders end on a different last write, so the buffer has another number in each group. A
   start index is not part of the shape. Within a group, shape differs in 6 to 29 frames.
3. **A few events land a frame apart.** Draw counts differ only at frames 2,597 and 3,721,
   where something starts or ends one frame earlier in some replays. Call counts differ in
   16 frames in all, around the loading screen, frames 819 to 820, 1,626 to 1,628, 2,008 to
   2,010 and those two.

One of the 22 earlier rendered replays, made while the proxy was being written, settled in the creator with
12 fewer calls a frame than the others and the same number of draws. Its end screenshot differs
from another replay's in about a hundred pixels. It had no per-call log, so what the 12 calls
were is not known.

## What this means for replay

The tape decides what the game does, down to the number of calls in 99.6% of frames. It does
not yet decide the values: time inside a tick, and the order in which loading work finishes,
come from thread timing. A frame-exact replay needs the clock the main thread reads to not
depend on other threads' reads, and needs loading to finish at the same point in every run.
That is filed as [T20](https://github.com/jatassi/Spode/issues/60). T20 has since done
both: see [frame-exact-replay.md](frame-exact-replay.md).

Until then, the hashes can be used at three strengths. The number of calls and draws per frame
and the data hash repeat well enough to tell a replay that went wrong from one that did not.
The shape hash repeats within a layout group. The call hash only repeats where nothing is
animated.

## Limits

- One tape, one route, six replays. The recording itself was not
  hashed; replays are compared to each other.
- The proxy changed while the earlier replays were made, so only the last six are in the
  table. The earlier ones show the same three kinds of difference.
- The values that differ in shader constants were read from per-call logs of frames 0 to 900
  and 2,030 to 2,600, not from every frame.
- What happens at frame 3,721 was not traced.
- The shape hash is sensitive to the order of writes into a shared buffer, as described above.
  Numbering that ignored that order would make the two groups one in the shape column.
- The six `frames.log` files and the per-call logs are kept privately with the tape's other
  recordings, on the operator's PC.

## Reproduce

```sh
harness/d3d9hash/build.sh "$GAME_DIR/SporebinEP1"
export TSC_SITES=<private list> D3D9_HASH=1
tools/oracle/wine/tape.sh replay <tape> <folder a>
tools/oracle/wine/tape.sh replay <tape> <folder b>
python3 tools/oracle/compare-frames.py <folder a>/frames.log <folder b>/frames.log --frames 4240
```

Add `CALLS=2590-2600` to both replays to get per-call logs of those frames to compare.
