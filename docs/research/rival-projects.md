# Rival Spore reimplementations: findings and reuse list

Findings for T3 (issue #3). Surveyed 2026-12-11 by reading full clones of each repository. Numbers are the projects' own claims at the commits below; none were reproduced here. Spode stays independent of both projects.

| Project | Commit surveyed | Last commit | License at that commit |
| --- | --- | --- | --- |
| [NoahBPeterson/spore-decomp](https://github.com/NoahBPeterson/spore-decomp) | `ed7a808c` | 2026-12-10 | GPL-2.0-only |
| [tricko3D/spore-decomp](https://github.com/tricko3D/spore-decomp) (fork) | `35666b0d` | 2026-11-02 | GPL-2.0-only |
| [OpenSporeLabs/openspore](https://github.com/OpenSporeLabs/openspore) | `b2f7a39d` | 2026-10-18 | No license file |

## Headline findings

1. **spore-decomp can no longer be copied into Spode.** It was GPL-3.0 from 2026-10-05, then switched to GPL-2.0-only on 2026-10-29 (commit `ef7b8448`). GPL-2.0-only code cannot be combined with Spode's GPL-3.0 code. Only revisions up to `0014d490` (the parent of the switch) were published under GPL-3.0.
2. **spore-decomp is now a public byte-matching decompilation, and it is far along.** It reports 62,245 of 88,293 game functions byte-exact (70.5% by count, 26.8% by code size) and compilable source for 97.3% of functions, after about 14,100 commits since 2026-10-02. It has almost no portable runtime yet.
3. **The original compilers can be obtained without a Visual Studio purchase.** spore-decomp builds its toolchain from archived copies of two free Microsoft downloads: Visual C++ 2008 SP1 (cl 15.00.30729.01) from the "Microsoft Visual C++ Compiler for Python 2.7" MSI, fetched from a Wayback Machine copy of the retired Microsoft URL, and cl 13.10.3077 from the Visual C++ Toolkit 2003 installer, fetched from an archive.org upload. The MSI is extracted with `msiextract`; the Toolkit installer needs an InstallShield unpack step first. Both compilers then run under Wine. Both remain under Microsoft's license terms and must never be committed. This is a lead for the open "find MSVC 2008 SP1" question (T17), with that caveat.
4. **OpenSpore is small, stalled and has no license.** It cannot be copied at all. Its evidence discipline is worth imitating.

## NoahBPeterson/spore-decomp

### What it is

A function-by-function rebuild of the retail executable in C++ that compiles to identical machine code with the original compilers. Every function carries the original address it rebuilds. Work is done mostly by AI agents under a written rulebook, with a public progress site. Thirteen commit authors; one has roughly 92% of commits.

The project changed course twice. It first spliced its compiled functions into the original executable (a "hybrid" binary) and booted that as the acceptance test. It shelved that on 2026-11-01 because each boot crash took hours to bisect across several hooks that hid one another. It now relies on function-level differential testing.

### What is finished

| Area | State |
| --- | --- |
| Byte-exact functions | 62,245 of 88,293 (26.8% of code bytes; large functions are the remainder) |
| Complete but not byte-exact source | 23,654 functions, about 67% of code bytes |
| Differential verdicts, covering a subset of the non-exact functions | 2,275 pass, 4,636 weak, 3,772 fail, 3,772 blocked on inputs, harness limits or exception funclets, 931 not run |
| Portable code | File formats only: DBPF read path, RefPack, name hashing (about 700 lines with tests) |
| Rendering, audio, simulation, platform layer | Not started; the plan defers portability until after a full relink |

### Harnesses and tools

- **Differential harness** (`tools/difftest/`, about 19,000 lines of Python). Runs the original function and the rebuilt one side by side under the Unicorn emulator on the same generated inputs. Inputs are typed from the function signature; pointers lead to lazily created objects filled with a deterministic mix of pointers, small integers and floats. It repairs faulting pointers and runaway loops, uses coverage-guided mutation, resets all writable state between runs, and compares return values, registers, memory writes, call traces and import calls. The x87 control word is set to match the game's render thread.
- **Layered equivalence checks** (`tools/equiv/`): register renaming, symbolic execution with angr, a data-driven equivalence checker, and source mutants to measure whether the harness can tell a wrong function from a right one.
- **Byte-match gate** (`tools/ci/`). Pull requests are checked against per-function fingerprints: size, positions of relocated operands and a SHA-256 of the remaining bytes. The fingerprints contain no instructions, so the gate runs in public CI without the game.
- **Ghidra automation** (`tools/ghidra/`): PyGhidra scripts for function discovery, naming, bulk decompile export and cross-references, plus two decompiler patches for floating point output.
- **Compiler knowledge base** (`docs/codegen.md`, `docs/matching.md`): about 1,700 lines on how the 2008 and 2003 compilers turn source shapes into machine code.
- **Cross-build name recovery** (`tools/xmatch/`): carries names from a February 2008 development build and its PDB across to the retail build. See the warning below.

### Facts it established about the executable

These are facts, not code, so Spode can use them. Each should be confirmed on Spode's own copy before a plan depends on it.

- The Spore and Galactic Adventures executables are one program: 99.75% of Spore's functions are byte-identical in Galactic Adventures. The current Steam and GOG builds were rebuilt by EA in 2024 and are identical apart from Steam's DRM section.
- The project counts about 90,500 functions, of which about 2,200 are third-party library code. Spode's planning figure of about 58,000 is too low.
- Compilers: game code and the EA framework use Visual C++ 2008 SP1. Havok 3.1.0 and the RenderWare 4 core were built with Visual C++ .NET 2003, and the RenderWare 4 core also used link-time code generation. Spode's note that the executable has no link-time code generation holds for game code only.
- Statically linked libraries with public source: OpenSSL 0.9.8g, zlib 1.2.3, libpng 1.2.25, libjpeg 6a, expat, and EA's EAText, EAIO and EAThread. These can be compiled from upstream source instead of decompiled.
- Floating point: the C runtime starts at 53-bit x87 precision, but the Direct3D 9 device is created without the FPU-preserve flag, so the thread that owns the device runs at 24-bit precision. Float math on that thread ports closely to SSE single precision; `double` expressions there do not behave like plain C++ doubles. This answers an open check from the oracle research.
- The retail executable, with patches, booted to the main menu under Wine (CrossOver, wined3d, Apple Silicon). It needs the installer's registry keys for the data directory, and windowed mode set in the preferences file for screen capture to work.

### Cautions

- The repository publishes byte-matching source for EA's code and treats it as "no game code". Spode's rule is stricter: matching decompilation stays private. Nothing from `src/game/` or `match/` may enter this repository under either license.
- The 2008 development build and PDB behind `tools/xmatch/` and `symbols/pdb_*.json` do not appear to be an official public release. Spode should not use that build, or name tables derived from it, unless the operator decides otherwise.
- Its differential results show the limits of function-level testing with synthetic inputs: of the 10,683 functions with a pass, weak or fail verdict, 21% earn a clean pass.

## tricko3D/spore-decomp

A fork frozen at upstream's 2026-11-02 state. Its head commit is an ancestor of upstream's head and it has no commits of its own. Nothing to study separately.

## OpenSporeLabs/openspore

### What it is

A standalone Windows program (C++20, Direct3D 9, 32-bit, about 14,000 lines) written from disassembly of the Galactic Adventures executable and checked against shipped data. It has 349 commits, all between 2026-10-12 and 2026-10-18, and no activity since.

### What is finished

- Boots, mounts all 57 packages (150,945 records) with RefPack decompression.
- Parses all 748 SPUI layout files and renders the real launcher screen with atlas images and button states; one click path reaches the creature editor state, which is empty.
- Reads a subset of `gmdl` models and DXT rasters, locale text tables, and parts of the save header and star database.
- No editors, no gameplay, no audio, no RenderWare 4 models, no animation.

### Harness and method

- Small `*_verify` executables, one per format or subsystem, that assert counts against a specific set of installed packages.
- A written authority order for evidence: target binary first, shipped data second, community SDK names third, other reimplementations last. Unknown, absent, empty and failed are kept as distinct outcomes. A claims ledger (`VERIFY.md`) ties each claim to its evidence.
- A persistent Ghidra project that imports Spore-ModAPI names as hypotheses and confirms each against the target binary before use.

### Cautions

- There is no license file at the surveyed commit, so all rights are reserved. Earlier project notes called it MIT; that could not be confirmed.
- The repository contains screenshots with game artwork, string dumps from the executable and a name list from a pre-release PDB. Spode's guard would reject all three.

## Reuse list

| Item | Source and license | Recommendation |
| --- | --- | --- |
| Compiler acquisition recipe (VC++ 2008 SP1 and Toolkit 2003 from archived Microsoft installers, under Wine) | spore-decomp; a procedure, not copied code. The compilers stay under Microsoft's license terms | **Adopt, subject to the operator accepting archive copies.** Write Spode's own setup script, verify downloads by hash, and keep the compilers out of every repository. |
| Compiler map, library list, floating point and build identity facts | spore-decomp; facts | **Adopt after confirming** on Spode's copy. |
| Upstream library sources (zlib, libpng, libjpeg, expat) | Their own permissive licenses | **Adopt** for the decomp lane instead of decompiling them. Keep OpenSSL 0.9.8g out of the repository; its license does not combine with the GPL. |
| Wine boot notes (registry keys, windowed mode, error codes) | spore-decomp; facts | **Adopt** as input to the Wine oracle proof of concept (T6). |
| Fingerprint-style public gate (hashes and relocation masks, no code) | spore-decomp; an idea | **Borrow the idea** when a public check must judge private material. |
| Mutants that measure a harness's ability to reject wrong code | spore-decomp; an idea | **Borrow the idea**; it matches Spode's mutation-kill gates. |
| Evidence authority order and distinct unknown/absent/failed outcomes | OpenSpore; an idea | **Borrow the idea** for reviewer checks. |
| Differential harness, Ghidra scripts, codegen documents (current) | spore-decomp, GPL-2.0-only | **Run and read privately, never copy.** Running a GPL tool places no condition on its output. |
| DBPF, RefPack and hash code, early harness and Ghidra scripts (revisions up to `0014d490`) | spore-decomp, GPL-3.0 at those revisions | **Allowed, not recommended by default.** The file-format code is small and SporeModder FX (GPL-3.0) is the better-documented reference. Take a file only when it clearly saves work, and record the source revision in its header. |
| Byte-matching source (`src/game/`, `match/`) | spore-decomp, GPL-2.0-only | **Do not copy.** It may be read as a behavioral reference in the private workspace; Spode code is then written from observed oracle behavior, not transcribed. |
| Names derived from the 2008 development PDB | Unclear provenance | **Do not use** without an operator decision. |
| Any OpenSpore code, screenshots or dumps | No license | **Do not copy.** |

## Consequences for Spode's plan

- Spode's private matching-decompilation lane overlaps a public project that is months ahead. Whether to shrink that lane and lean on spore-decomp as a read-only reference is an operator decision.
- Neither rival has a whole-program oracle or judges perceived output. spore-decomp abandoned whole-program boots as too costly to debug; Spode's record-and-replay oracle remains a real difference, and the reason to keep the Wine proof of concept on the critical path.
- Neither rival has a portable renderer, audio or a creature creator. Spode's "creature creator first" target is uncontested.
