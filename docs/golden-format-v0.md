# Golden format v0

A golden is what one oracle run of an input tape leaves behind for the judge:
the tape itself, then for every tick the state hashes, the function records,
the frame hashes, a sampled picture and the audio of that tick. A candidate
run of the same tape is compared with it, tick by tick.

A golden holds results only. Everything the run was allowed to depend on is in
the tape ([tape format](tape-format-v0.md)), which the golden carries whole.

The reference reader and writer is `harness/golden/` (`spode::golden::encode`
and `spode::golden::decode`).

## Conventions

- Fields are packed in the order listed, with no padding or alignment.
- All integers are little-endian. `u8`, `u16`, `u32`, `u64` are unsigned;
  `i16` is two's complement.
- `str` is a `u16` byte length followed by that many bytes, with no
  terminator. Strings should be UTF-8, but a reader accepts any bytes and
  does not interpret them.
- `blob` is a `u32` byte length followed by that many bytes.
- A golden has exactly one valid encoding. Readers reject anything else, so
  two goldens are equal exactly when their bytes are equal. A golden holds no
  time stamp, machine name or path, so two recordings of one tape by one
  recorder are the same file when the oracle repeats.
- Golden files use the extension `.golden`. Recorded goldens are private
  material and never go in this repository; tests build goldens in code.

## Layout

A golden is a header, the run description, then a stream of records that ends
with an `END` record. Nothing follows `END`.

### Header (16 bytes)

| Field | Type | Value |
| --- | --- | --- |
| magic | 8 bytes | ASCII `SPODGOLD` |
| version | `u32` | `0` |
| flags | `u32` | `0` (reserved) |

A reader rejects any other magic, version or flags value.

### Run description

| Field | Type | Meaning |
| --- | --- | --- |
| recorder | `str` | Names the recorder and its version. Goldens from different recorders are not comparable. |
| tape | `blob` | The complete tape file the run replayed. |
| state_count | `u32` | Number of state hashes in every tick. |
| state_names | `state_count` × `str` | What each state hash covers, for example `rng`. |
| function_count | `u32` | Number of entries in the function table. |
| functions | `function_count` × `str` | Names the functions whose calls are recorded. |
| sample_rate | `u32` | Audio sample frames per second, or `0` when the golden has no audio. |
| channels | `u8` | Audio channels, or `0` when the golden has no audio. |

The tape is a valid tape of [tape format v0](tape-format-v0.md), byte for
byte as replayed. A reader rejects a golden whose tape does not decode.

`sample_rate` and `channels` are both zero or both nonzero. A reader rejects
one without the other.

The strings are opaque to this format. What a state hash covers, how a
function is named and what the recorder string says are defined by the
recorder. Names need not be unique or sorted; their order is the order of the
state hashes in a tick and of the function numbers in `CALL` records. A
function table of a recorded golden holds private names or addresses, which is
one reason recorded goldens stay private.

### Records

Each record is a `u8` type followed by its payload.

| Type | Name | Payload |
| --- | --- | --- |
| `0x01` | `TICK` | `state_count` × `u64` state hash |
| `0x10` | `CALL` | `u32` function, `blob` input, `blob` output |
| `0x20` | `FRAME` | `u32` calls, `u32` draws, `u32` writes, `u64` bytes, `u64` shape_hash, `u64` call_hash, `u64` data_hash |
| `0x21` | `IMAGE` | `u32` width, `u32` height, width × height × 3 bytes |
| `0x30` | `AUDIO` | `u32` frame_count, frame_count × `channels` × `i16` |
| `0xFF` | `END` | `u64` tick_count, `u32` crc32 |

A reader rejects any other record type.

## Ticks

A `TICK` record starts a tick. The golden has one `TICK` for every `TICK` of
its tape, in the same order, and the records that follow it, up to the next
`TICK` or `END`, are what the run produced in that tick. A reader rejects a
golden whose number of ticks differs from its tape's, and a record before the
first `TICK`.

Within a tick, record types never decrease, and only `CALL` may repeat. So a
tick is its `TICK`, then any number of `CALL` records, then at most one each
of `FRAME`, `IMAGE` and `AUDIO`, in that order. A reader rejects any other
order.

Every kind of result is optional. A golden recorded without the function
probe has no `CALL` records, a run that draws nothing has no `IMAGE`, and
`state_count` may be zero. A judge compares what both sides have.

## Record contents

- `TICK`: the state hashes of the tick, one per entry of `state_names`. The
  hash function and the point in the tick at which state is hashed belong to
  the recorder, which keeps both the same for every tick.
- `CALL`: one finished call of a function in the table. `function` is an
  index into `functions`, and a reader rejects an index that is not below
  `function_count`. `input` is what the function was given and `output` what
  it returned or wrote; how a recorder lays those bytes out for a function is
  its own business. A recorder keeps the layout the same on every call of
  that function and writes calls in the order in which they returned.
- `FRAME`: the hashes of what the tick asked the graphics API to draw, as
  the frame hash proxy defines them
  ([harness/d3d9hash](../harness/d3d9hash/README.md)): the number of device
  calls, the draw calls among them, the number of writes into buffers and
  textures and their bytes, then the shape, call and data hashes. The
  proxy's count of calls from other threads is not kept. The proxy and the
  tape shim count frames alike, so the proxy's line for a tick's frame is
  that tick's `FRAME`.
- `IMAGE`: the picture the tick presented, `height` rows from the top, each
  `width` pixels from the left, each pixel one byte of red, green and blue.
  A recorder samples: most ticks have no `IMAGE`. Which ticks are sampled is
  the recorder's choice, and a judge compares the ticks that have one.
  width × height × 3 can pass a `u64`, so a reader works out the size
  without overflow; a picture that runs past the end of the file is a
  truncated golden.
- `AUDIO`: the sound the game put out during the tick, as `frame_count`
  sample frames of signed 16-bit PCM, channels interleaved. Joined in tick
  order, the `AUDIO` records are the run's whole audio stream. A tick that
  put out no sound has no `AUDIO` record: a reader rejects a `frame_count` of
  zero, and any `AUDIO` record in a golden whose `channels` is zero.

A reader checks only the rules this document says a reader rejects. What it
asks of a recorder (the same hash function in every tick, one layout per
function, calls in return order, the tape as replayed) cannot be seen in the
file and is not checked. Anything else, such as an image of zero width, an
empty recorder string or a sample rate no sound card has, is a valid golden.

## End record and integrity

`END` closes the golden. `tick_count` is the number of `TICK` records in the
golden. `crc32` is the CRC-32 used by zlib and PNG (reflected polynomial
`0xEDB88320`, initial value and final XOR `0xFFFFFFFF`) over every byte of the
file before the `crc32` field, including the `END` type byte and `tick_count`.

A golden without `END` is truncated, for example by a crash while recording,
and is invalid. A reader rejects a wrong `tick_count`, a wrong `crc32`, and
any bytes after `END`.

## Out of scope for v0

- Compression. Pictures and audio are stored raw so that a golden has one
  encoding; a golden compresses well with general-purpose tools for storage
  and transfer.
- Files over 4 GiB in one piece of data. A `blob` and an `IMAGE` are limited
  by their `u32` fields; the file as a whole is not.
- Thresholds and comparison rules. How far a candidate's picture or audio may
  be from the golden's is the judge's business.
- Calls that never return, and the nesting of calls. A `CALL` is one finished
  call, and the order of records is the order of returns.

## Versioning

Any change to the layout or to the meaning of a field increments `version`.
A reader rejects versions it does not know.
