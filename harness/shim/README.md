# spodeshim: record and replay an input tape in the original game

A DLL that sits inside the original game and makes its view of time, input and random seeds come
from a tape ([format](../../docs/tape-format-v0.md), [codec](../tape)). In record mode it writes
the tape; in replay mode it feeds the tape back. Measurements are in
[docs/oracle/tape-replay.md](../../docs/oracle/tape-replay.md).

## What it virtualizes

- **Time.** `timeGetTime`, `GetTickCount`, `QueryPerformanceCounter` and its frequency,
  `GetSystemTimeAsFileTime`, `GetSystemTime`, `_time64` and `_time32` read one virtual clock. The
  clock moves by the tick's `dt_ns` at every presented frame, by the length of a sleep the main
  thread asks for, and by 100 ns on every read, so code that waits for time to pass gets there.
  The calendar starts at a fixed date. Only the game executable's own imports are redirected;
  libraries it loads still see the real clock.

  This departs from the tape format, which says the clock moves only at the start of a tick. The
  game waits on the clock in loops, before its first frame and in its frame limiter, and would
  never leave them if time stood still inside a tick. A tick therefore lasts at least its
  `dt_ns`, and longer when the game reads the clock or sleeps enough to pass it.
- **Frames.** A tick is one presented frame. The shim finds the frame boundary by wrapping
  `IDirect3DDevice9::Present`, whichever Direct3D 9 is loaded.
- **Input.** In record mode, keyboard and mouse messages the game takes from its queue go on the
  tape. In replay mode, live keyboard and mouse messages are dropped and the tape's events are
  handed to the game in their place. In both modes `GetCursorPos`, `GetKeyState`,
  `GetAsyncKeyState` and `GetKeyboardState` answer from the events seen so far, so polling
  agrees with the tape.
- **Seeds.** Given a list of the addresses of the game's `rdtsc` instructions, the shim replaces
  each with an instruction that traps and answers with a value made from the tape's seed and the
  virtual clock. The list is private, because it is addresses in the game; make it with
  `tools/workgraph/scripts/ListInstructions.java RDTSC <file>`.
- **Thread start.** `CreateThread` and `_beginthreadex` are wrapped. Each new thread gets a
  number in creation order, and the log records the tick it was created in. The shim does not
  schedule threads.

## What it does not do

- It is not loaded through the ModAPI loader. It stands in for `dinput8.dll`, which the game
  imports, and passes the one DirectInput call through. That is the slot the ModAPI loader uses
  itself, so the two cannot be installed together as built.
- DirectInput devices are not virtualized. Nothing on the tested route reads them.
- Double clicks are taped as presses. Focus, resize and close events are not replayed. The two
  extra mouse buttons, the horizontal wheel and system and dead-key characters are not taped. A
  character outside the 16-bit range arrives as two halves, and both are dropped.
- The tape's install and user-data hashes and its locale are left empty.
- It was run under Wine only.

## Build and install

Needs the 32-bit MinGW cross-compiler (`g++-mingw-w64-i686` on Ubuntu).

```sh
harness/shim/build.sh <game folder>/SporebinEP1
```

Under Wine, add `dinput8=n,b` to `WINEDLLOVERRIDES`. `tools/oracle/wine/tape.sh` does this.

## Environment

| Variable | Meaning |
| --- | --- |
| `SPODE_SHIM` | `record` or `replay`. Anything else leaves the game alone. |
| `SPODE_TAPE` | The tape file, as a Windows path. |
| `SPODE_SHIM_LOG` | A text log: one line per tick and one per thread. |
| `SPODE_SHIM_TSC_SITES` | The private list of `rdtsc` addresses, one hexadecimal address per line. |
| `SPODE_SHIM_DT_MS` | Record: length of every tick in milliseconds. Default 16. |
| `SPODE_SHIM_SEED` | Record: the seed stored in the tape. Default 1. |
| `SPODE_SHIM_TICKS` | Record: stop after this many ticks. Without it, recording stops when a file named like the tape plus `.stop` appears. The shim then writes the tape and ends the game. |
| `SPODE_SHIM_FAST` | `1` skips the sleeps the game's main thread asks for. |
| `SPODE_SHIM_EXIT` | Replay: `1` ends the game when the tape ends. Otherwise the game keeps running on the last tick's `dt_ns`, with live input still dropped. |
| `SPODE_SHIM_SKIP` | Comma-separated function names to leave unhooked, for finding a hook that upsets the game. |
