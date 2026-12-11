# spodeshim: record and replay an input tape in the original game

A DLL that sits inside the original game and makes its view of time, input and random seeds come
from a tape ([format](../../docs/tape-format-v0.md), [codec](../tape)). In record mode it writes
the tape; in replay mode it feeds the tape back. Measurements are in
[docs/oracle/tape-replay.md](../../docs/oracle/tape-replay.md).

## What it virtualizes

- **Time.** `timeGetTime`, `GetTickCount`, `QueryPerformanceCounter` and its frequency,
  `GetSystemTimeAsFileTime`, `GetSystemTime`, `_time64` and `_time32` read one virtual clock. The
  clock belongs to the main thread. It moves by the tick's `dt_ns` at every presented frame, by
  the length of a sleep the main thread asks for, by 100 ns on every read by the main thread and
  by 25 ns every time the main thread takes a lock. Another thread's reads do not move it: each
  thread sees a time of its own that is never behind the clock and moves 100 ns per read. The
  calendar starts at a fixed date. Only the game executable's own imports are redirected;
  libraries it loads still see the real clock.

  This departs from the tape format, which says the clock moves only at the start of a tick. The
  game waits on the clock in loops, before its first frame and in its frame limiter, and would
  never leave them if time stood still inside a tick. It also has loops that take a lock, look
  at what another thread has done and go round again, with no sleep and no clock read; the step
  per lock is what gets such a loop to the moment a sleeping thread wakes. A tick therefore
  lasts at least its `dt_ns`, and longer when the game reads the clock, sleeps or takes locks
  enough to pass it.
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
- **Threads.** `CreateThread` and `_beginthreadex` are wrapped, and each new thread gets a
  number in creation order. The shim then schedules the game's threads itself: one runs at a
  time, and it runs until it blocks in `Sleep`, `SleepEx`, `WaitForSingleObject`,
  `WaitForMultipleObjects`, `WaitForMultipleObjectsEx`, or `EnterCriticalSection` on a section
  another thread holds. The next thread in creation order whose wait can end then runs. The
  main thread also lets every other thread run as far as it can at each frame boundary, when it
  sleeps, when the clock reaches the end of another thread's sleep or timed wait, and when it
  leaves a section another thread is waiting for. Which thread runs when therefore follows from
  the tape and not from how fast the machine is, and work a frame hands to another thread is
  done at the same point of every run.

  A sleep on another thread ends when the clock reaches its end. If every thread is blocked and
  one is sleeping, the clock jumps to the end of the earliest sleep. If every thread is blocked
  and none is sleeping, the game is waiting on something the shim does not schedule, and real
  time passes a millisecond at a time until a wait ends; the log counts these as `outside`.
- **Timers.** `SetTimer` and `KillTimer` keep timers on the virtual clock, and a due timer's
  message is handed over when the game's queue is otherwise empty. Timer messages of Windows'
  own are dispatched without the game seeing them.

## What it does not do

- It is not loaded through the ModAPI loader. It stands in for `dinput8.dll`, which the game
  imports, and passes the one DirectInput call through. That is the slot the ModAPI loader uses
  itself, so the two cannot be installed together as built.
- Threads the game does not start itself, such as a library's, are not scheduled, and a lock
  or wait inside a library is not seen. Reads that finish later (overlapped) are not waited for.
  While the game waits on something outside it, the clock follows real time for any thread
  whose wait has a time limit, so such a stretch does not repeat exactly.
- A thread is taken to end by returning from its routine. `ExitThread`, `_endthreadex`,
  `TerminateThread`, `SuspendThread`, `WaitForSingleObjectEx` and the `MsgWaitFor...` calls are
  not replaced; the game does not import them.
- With its threads scheduled the game uses one processor, so loading takes longer.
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
| `SPODE_SHIM_LOG` | A text log: one line per tick, with what the scheduler did in it, and lines for threads and timers. If no frame ends for 10 s it says where every thread is. |
| `SPODE_SHIM_TSC_SITES` | The private list of `rdtsc` addresses, one hexadecimal address per line. |
| `SPODE_SHIM_DT_MS` | Record: length of every tick in milliseconds. Default 16. |
| `SPODE_SHIM_SEED` | Record: the seed stored in the tape. Default 1. |
| `SPODE_SHIM_TICKS` | Record: stop after this many ticks. Without it, recording stops when a file named like the tape plus `.stop` appears. The shim then writes the tape and ends the game. |
| `SPODE_SHIM_FAST` | `1` skips the sleeps the game's main thread asks for. |
| `SPODE_SHIM_EXIT` | Replay: `1` ends the game when the tape ends. Otherwise the game keeps running on the last tick's `dt_ns`, with live input still dropped. |
| `SPODE_SHIM_THREADS` | `free` leaves the game's threads to Windows. Runs then differ from each other. The clock is still per thread, but taking a lock does not move it. |
| `SPODE_SHIM_TRACE` | `<first>-<last>`: for these ticks, log every clock read, every wait that ends and every window message. |
| `SPODE_SHIM_SKIP` | Comma-separated function names to leave unhooked, for finding a hook that upsets the game. |
