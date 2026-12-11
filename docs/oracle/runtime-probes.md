# T10: Runtime probes on Windows

Three questions about the retail game as it runs on Windows, each answered with evidence.
Measured on the operator's PC (Windows 11, NVIDIA graphics) on 2026-12-11, GOG build 3.1.0.29,
in a window at the galaxy menu. The game ran from a copy of its program folder without the mod
loader, so no mod code was in the process.

| Question | Answer |
| --- | --- |
| Audio output API | DirectSound, through the RenderWare audio core's mixer |
| Threads at the menu | 28: the main thread, 10 the game starts itself, and 17 that libraries and Windows start |
| Is Direct3D 9 created with `D3DCREATE_FPU_PRESERVE`? | No. The main thread runs with 24-bit x87 precision. |

## Audio output API: DirectSound

- **Imports.** The executable imports two functions from `DSOUND.dll`, by ordinal: 1
  (`DirectSoundCreate`) and 9 (`GetDeviceID`). From `WINMM.dll` it imports only the three timer
  functions, so it does not use the wave-out API. It imports no other audio library.
- **Loaded modules.** At the menu, with music playing, `dsound.dll` is loaded. So are
  `mmdevapi.dll` and `audioses.dll`, which are how DirectSound reaches the sound device on
  current Windows. No XAudio or OpenAL module is loaded.
- **Threads.** Three threads start inside `dsound.dll`, and one of them had used 0.4 s of
  processor time a minute after launch.
- **The game's own text.** A help string in the executable for the RenderWare audio core says
  that on the PC its output stage writes to one DirectSound secondary buffer, with the priority
  cooperative level and global focus.

For Spode this means the game mixes all sound itself and hands Windows one stream. The oracle can
capture audio at that single buffer, though that has not been tried yet.

## Threads at the menu

Two probes about a minute apart saw 28 and then 27 threads. Grouped by the module that holds each
thread's start address:

| Started in | Count | What they are |
| --- | ---: | --- |
| `SporeApp.exe` | 1 | The main thread. It had used 4.8 s of processor time, about ten times more than any other. |
| `MSVCR90.dll` | 10, then 9 | Threads the game creates through the C run-time. All share one start address, the run-time's thread start routine, so the probe cannot tell them apart by function. Three had used between 0.1 and 0.5 s; the rest were idle. |
| `DSOUND.dll` | 3 | DirectSound's own threads |
| `d3d9.dll` | 1 | Direct3D |
| `nvd3dum.dll` | 1 | The graphics driver |
| `DINPUT8.dll` | 1 | DirectInput |
| `ntdll.dll` | 8 | Windows thread-pool workers |
| `inputhost.dll`, `combase.dll`, `CRYPT32.dll` | 1 each | Windows services |

No thread has a name. The game does almost all of its work on the main thread at the menu.

## Direct3D 9 and the floating-point control word: not preserved

When a Direct3D 9 device is created without `D3DCREATE_FPU_PRESERVE`, Direct3D lowers the x87
precision of the calling thread to 24 bits and leaves it there. A new thread starts at 53 bits.

- **Measured under Wine.** The null Direct3D device from T8 logs the flags the game passes when it
  creates its device. The value is `0x80`, which is mixed vertex processing only. The preserve
  flag is `0x2` and is not set. This is the direct evidence. The log is kept privately.
- **Measured on Windows.** The main thread's x87 control word is `0x007F`: 24-bit precision,
  round to nearest, all exceptions masked. It was the same in both probes. This agrees with the
  flag being absent but does not prove it alone, because the game also lowers precision itself
  on some threads (below). The flags the game passes on real hardware were not read.

Two more facts from the same probe that matter for bit-exact replay:

- **Four of the game's own threads also run at 24 bits.** New threads start at 53 bits, so the
  game lowers them itself. The other game threads and every library thread are at 53 bits
  (`0x027F`).
- **The main thread's SSE control word is `0x9FB6`.** Flush-to-zero is on, denormals-are-zero is
  off, rounding is to nearest. Other threads have flush-to-zero off. What turns it on was not
  traced.

Spode's simulation code must therefore run x87 arithmetic at 24-bit precision and SSE arithmetic
with flush-to-zero to match the original on its main thread.

## Limits

- **Only the menu was probed.** Other game modes may start more threads. The count of Windows
  thread-pool threads changes from moment to moment.
- **The game's own threads are not identified.** They share the run-time's start routine. Telling
  them apart needs the argument each was started with, which this probe does not read.
- **Why four game threads are at 24 bits was not traced** to the code that sets it.
- **Processor times** are from one launch and only show which threads were busy.

## Reproduce

Start the game on Windows, wait for the menu, then:

```powershell
python tools\oracle\win\probe.py SporeApp.exe --out <private folder>\probe.json
```

The JSON lists every module and thread with addresses, so it stays out of this repository.
