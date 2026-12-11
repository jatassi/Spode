# Input tape format v0

An input tape is everything a run of the game is allowed to depend on: one
block of initial conditions, then for every tick the virtual time step and the
input and window events delivered on that tick. The same tape drives the
oracle (the original game) and the reimplementation, and their outputs are
compared.

The tape holds inputs only. Results the original process happened to see
(thread switches, file results, async completions) belong to the oracle trace,
which is a separate, debug-only artifact that the reimplementation never reads.

The reference reader and writer is `harness/tape/` (`spode::tape::encode` and
`spode::tape::decode`).

## Conventions

- Fields are packed in the order listed, with no padding or alignment.
- All integers are little-endian. `u8`, `u16`, `u32`, `u64` are unsigned;
  `i32` is two's complement.
- `str` is a `u16` byte length followed by that many bytes, with no
  terminator. Strings should be UTF-8, but a reader accepts any bytes and
  does not interpret them.
- A tape has exactly one valid encoding. Readers reject anything else, so two
  tapes are equal exactly when their bytes are equal, and a hash of the file
  identifies the tape.
- Tape files use the extension `.tape`. Recorded tapes are private material
  and never go in this repository; tests build tapes in code.

## Layout

A tape is a header, the initial conditions, then a stream of records that
ends with an `END` record. Nothing follows `END`.

### Header (16 bytes)

| Field | Type | Value |
| --- | --- | --- |
| magic | 8 bytes | ASCII `SPODTAPE` |
| version | `u32` | `0` |
| flags | `u32` | `0` (reserved) |

A reader rejects any other magic, version or flags value.

### Initial conditions

| Field | Type | Meaning |
| --- | --- | --- |
| install_sha256 | 32 bytes | Identifies the game install the tape was recorded against. |
| userdata_sha256 | 32 bytes | Identifies the snapshot of the save and creations folders the run starts from. |
| rng_seed | `u64` | Seed for every random source that the original seeds from time or addresses. |
| start_unix_ms | `u64` | Wall-clock time at virtual time zero, in milliseconds since the Unix epoch. |
| width | `u32` | Initial client-area width in pixels. |
| height | `u32` | Initial client-area height in pixels. |
| locale | `str` | Locale the game runs in, for example `en-us`. |
| config_count | `u32` | Number of config entries that follow. |
| config | `config_count` × (`str` key, `str` value) | Game settings that differ from the defaults. |

Config entries are sorted by key in lexicographic order of unsigned bytes (a
key sorts before any longer key it is a prefix of), and keys are unique. A reader rejects entries that are out of order or repeated.

The two digests are opaque to this format. How an install or a user-data
snapshot is hashed, and which config keys exist, is defined by the oracle
harness that records and replays tapes, not here. The snapshots themselves are
stored outside the tape.

### Records

Each record is a `u8` type followed by a fixed payload.

| Type | Name | Payload |
| --- | --- | --- |
| `0x01` | `TICK` | `u64` dt_ns |
| `0x10` | `KEY` | `u8` action, `u16` vk, `u16` scancode |
| `0x11` | `CHAR` | `u32` codepoint |
| `0x12` | `MOUSE_MOVE` | `i32` x, `i32` y |
| `0x13` | `MOUSE_BUTTON` | `u8` button, `u8` down, `i32` x, `i32` y |
| `0x14` | `MOUSE_WHEEL` | `i32` delta, `i32` x, `i32` y |
| `0x20` | `FOCUS` | `u8` gained |
| `0x21` | `RESIZE` | `u32` width, `u32` height |
| `0x22` | `CLOSE` | none |
| `0xFF` | `END` | `u64` tick_count, `u32` crc32 |

A reader rejects any other record type.

## Ticks and time

A tick is one iteration of the game's main loop: one pass of pumping events,
updating and presenting a frame.

A `TICK` record starts a tick. The event records that follow it, up to the
next `TICK` or `END`, belong to that tick and are delivered in file order
before the tick's update runs. An event record before the first `TICK` is
invalid.

The virtual clock is a `u64` count of nanoseconds that starts at zero. At the
start of each tick, the first included, it advances by that tick's `dt_ns`,
and it does not move at any other time. A `dt_ns` of zero is valid. A tape
whose `dt_ns` values sum to more than the largest `u64` is invalid, and a
reader rejects it.

Every clock the game can read is derived from the virtual clock. Monotonic
timers read it directly. Wall-clock time in nanoseconds since the Unix epoch
is `start_unix_ms` × 1,000,000 plus the virtual clock, computed in arithmetic
wide enough not to overflow (the result can exceed a `u64`); a read through a coarser API rounds that value down to the API's
unit.

A tape with no `TICK` records is valid.

Recorded tapes carry the real frame times of a human session, so code that
depends on dt is exercised. Synthetic tapes may use any dt sequence.

## Events

A run starts with the window focused and no keys or mouse buttons held. The
pointer position is undefined until the first mouse event, so a tape that
depends on it starts with a `MOUSE_MOVE`.

Coordinates are in pixels relative to the top-left of the client area and may
be negative or beyond the window while the mouse is captured.

- `KEY`: `action` is `0` for up, `1` for down, `2` for an auto-repeat down.
  `vk` is the Win32 virtual-key code, which is what the original game
  consumes. `scancode` is the hardware scan code, with the `0xE000` or
  `0xE100` prefix on keys that send one, or `0` when the event has no scan
  code.
- `CHAR`: one Unicode scalar value of text input (at most `0x10FFFF`, not a
  surrogate). Text input is recorded separately from key presses because the
  mapping depends on the keyboard layout, which is not part of the tape.
- `MOUSE_MOVE`: the pointer moved to (x, y).
- `MOUSE_BUTTON`: `button` is `0` left, `1` right, `2` middle, `3` X1, `4` X2.
  `down` is `1` for press and `0` for release. (x, y) is the pointer position
  at the event.
- `MOUSE_WHEEL`: `delta` is the vertical wheel movement in Win32 units, 120
  per notch, positive away from the user. (x, y) is the pointer position in
  client coordinates.
- `FOCUS`: `gained` is `1` when the window gains input focus, `0` when it
  loses it.
- `RESIZE`: the client area changed to width × height pixels.
- `CLOSE`: the user asked to close the window.

One-byte booleans (`down`, `gained`) are `0` or `1`. A reader rejects other
values, an `action` above `2`, a `button` above `4`, and a `codepoint` that is
above `0x10FFFF` or in the surrogate range `0xD800` to `0xDFFF`.

A reader checks only the rules stated in this document. Anything else, such as
a zero width, an empty locale or a key release with no press before it, is a
valid tape.

A replayer synthesizes the game's input from these events only. The real
keyboard, mouse and window are not consulted.

## End record and integrity

`END` closes the tape. `tick_count` is the number of `TICK` records in the
tape. `crc32` is the CRC-32 used by zlib and PNG (reflected polynomial
`0xEDB88320`, initial value and final XOR `0xFFFFFFFF`) over every byte of the
file before the `crc32` field, including the `END` type byte and `tick_count`.

A tape without `END` is truncated, for example by a crash while recording, and
is invalid. A reader rejects a wrong `tick_count`, a wrong `crc32`, and any
bytes after `END`.

## Out of scope for v0

- Relative (raw) mouse motion and game controllers. Whether the original reads
  input outside window messages is not yet measured. If it does, that is a
  new record type in a later version.
- Horizontal wheel, touch and IME composition.
- Compression. Tapes compress well with general-purpose tools if needed.

## Versioning

Any change to the layout or to the meaning of a field increments `version`.
A reader rejects versions it does not know; there is no skipping of unknown
records, because a replay that ignores an input is not the same run.
