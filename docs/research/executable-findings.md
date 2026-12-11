# Executable findings: compiler, floating point, recompilers

Findings for T18. Measured 2026-12-10 on the operator's GOG copy of the Galactic Adventures
`SporeApp.exe` (file version 3.1.0.29, SHA-256 prefix `dc04aee5`, suffix `e59a37`). This note holds
measurements and conclusions only: no game code, no disassembly.

It predates [rival-projects.md](rival-projects.md). Where that survey reports something this note
could not see, the difference is called out below.

## Summary

- Game code was built with Visual C++ 2008 SP1 (`cl` 15.00.30729). The compiler is known, so
  compiler archaeology is not a blocker.
- Floating point is mixed: scalar SSE dominates, x87 is everywhere.
- No ready static recompiler exists for a 32-bit x86 Windows game of this size.
- The binary has no SecuROM and no packer, and ships a full relocation table.
- The oracle does not need a recompiler or a 64-bit build. The unmodified executable under Wine is
  the first oracle; see T6 to T9.

## 1. Compiler, linker and flags

Read from the Rich header and PE headers. Product ids were checked against the
[richprint comp-id list](https://raw.githubusercontent.com/dishather/richprint/master/comp_id.txt).

| Objects | Tool | Version |
| ---: | --- | --- |
| 1,880 | C++ compiler | VS2008 SP1, build 30729 |
| 461 | C compiler | VS2008 SP1, build 30729 |
| 546 | C++ compiler | VS .NET 2003, build 3077 |
| 24 | MASM | VS2008 SP1, build 30729 |
| 5 C, 1 C++ | compiler | VS2005, build 50727 |
| 1 C, 1 C++ | compiler | build 4035 (Windows Server 2003 SP1 DDK) |
| 558 | unmarked objects | no compiler id |
| 1 | linker | 9.0, build 30729 |

- **No link-time code generation in the 2008 objects.** They carry the plain C and C++ product
  ids, not the LTCG ones. rival-projects.md reports that the RenderWare 4 core, built with the 2003
  compiler, did use it; this note did not check that.
- **Rebuilt in 2024.** The link timestamp is 2024-09-30 and the file carries a valid Electronic
  Arts signature. EA relinked with the original toolchain. The base-game executable has the same
  Rich header and the same `.text` size.
- **C runtime** is dynamic (`MSVCR90.dll`).
- **Flags inferred from code patterns**, not yet confirmed by trial compiles:
  - RTTI off: 2 type descriptors in the whole image.
  - Buffer security checks off almost everywhere: 87 cookie checks in total.
  - C++ exception frames are rare: about 2,000 set-ups.
  - `/arch:SSE`: scalar single-precision SSE, essentially no SSE2 double instructions.
  - Optimization varies by library. Some code keeps frame pointers and stores every intermediate
    to the stack; other code is fully optimized with frame-pointer omission.
- **The 546 VS2003 objects are prebuilt static libraries.** Havok source-file strings are present.
- zlib 1.2.3, libpng, libjpeg, OpenSSL and EASTL strings are present.

## 2. x87 or SSE

Both. Instruction counts from a linear disassembly of `.text` (5.5 million instructions):

| Class | Instructions |
| --- | ---: |
| Scalar SSE float | 415,841 |
| x87 | 213,508 |
| Packed SSE float | 67,321 |

A Ghidra census of the same file found 14,320 functions using scalar SSE, 8,048 using x87 and
4,753 using both. x87 carries float returns, square roots, trigonometry and whole expression trees
in simulation code.

A bit-exact oracle or reimplementation therefore has to reproduce x87 behavior, including precision
control and where intermediates are spilled to memory. Compiler flags on a 64-bit build cannot give
this. The live precision-control setting is measured by T10.

## 3. Static recompilers

None is ready for this binary.

| Project | Input | Output | State |
| --- | --- | --- | --- |
| [Theseus](https://github.com/evmar/theseus) | DOS and 32-bit Windows x86 | Rust | Its README calls it "very experimental"; runs DirectX demos; x87 precision handling not documented |
| [ARET](https://github.com/aciderix/Automatic-reverse-engineering-toolkit) | 32-bit Windows PE | C | Solo project; Direct3D unsupported; largest verified programs are small command-line tools |
| [McSema](https://github.com/lifting-bits/mcsema) | 32/64-bit ELF and PE | LLVM bitcode | Archived 2022; needs IDA Pro; Windows support experimental |
| [N64Recomp](https://github.com/N64Recomp/N64Recomp) | N64 MIPS | C | Mature, wrong architecture; a design model only |

- The executable ships a full relocation table (about 800 KB), which makes pointer identification
  exact. That removes the hardest heuristic in x86 static recompilation.
- A recompiler works on the binary and does not need a decompilation.
- A 64-bit oracle is not required for throughput. The original 32-bit executable runs on real x86
  hardware under Wine, so its x87 results are exact by construction. A recompiled 64-bit build has
  to emulate x87 in software. Static recompilation is worth building only if measured Wine
  throughput (T9) falls short.

## 4. Other facts

- **DRM and packing:** none. `.text` entropy is 6.64, the entry point is inside `.text`, there are
  no SecuROM sections or strings, and `steam_api.dll` is a 15 KB stub.
- **Symbols:** no PDB ships with the game. With RTTI off, class names cannot be recovered from the
  binary alone.
- **Size:** `.text` is 16,559,914 bytes. A default Ghidra analysis found about 58,100 functions,
  which is too low. Counting 16-byte-aligned starts after padding gives 88,238, in line with the
  roughly 88,300 game functions that rival-projects.md reports.

## Open items

1. Confirm the flag set with trial compiles once the compiler is available (T17).
2. Measure the live x87 control word in the running game (T10).
3. Measure Wine oracle throughput before considering a recompiler (T9).
