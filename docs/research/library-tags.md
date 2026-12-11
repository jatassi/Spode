# T5: Library code set aside

**Result: 3,208 of the 89,688 ordinary functions in the work-graph database are tagged as library
code, and a view named `work_functions` lists the 86,480 that remain.** The tags are cautious:
they claim a function only on evidence from our own copy, so they miss library code more often
than they claim game code. Up to about 4,000 more functions sit inside the libraries' address
spans without a tag. Measured on the operator's PC on 2026-12-11, on the database from
[ghidra-export.md](ghidra-export.md).

## What was confirmed on our copy

T3 recorded a library list from another project as facts to confirm. This is what the retail
executable itself shows. A version is "confirmed" when the library's own version string is in the
executable.

| Library | Confirmed by | Version |
| --- | --- | --- |
| zlib | Its copyright strings and error messages | 1.2.3, confirmed |
| libpng | Its error messages and version string | 1.2.25, confirmed |
| libjpeg | Its message table and version string | 6a of 7 February 1996, confirmed |
| OpenSSL | Its version string and its source file paths, in about 250 functions | 0.9.8g of 19 October 2007, confirmed |
| Havok | Class names, source file names and its license messages | Not confirmed. The text `3.1.0` is in the executable, but nothing ties it to Havok. |
| expat | Two keywords of the XML document-type grammar in one function, and the code around it | Not confirmed. There is no expat version or error string. This is the weakest match. |
| EAText | The names it gives its memory allocations | None |
| RenderWare | Only the audio core, by its namespace in diagnostic strings | None. No signature of the RenderWare graphics core was found. |
| EAIO, EAThread | Nothing. No string names them. | Not confirmed and not tagged |
| C run-time | It is not in the executable: the game imports it from the Visual C++ 2008 run-time library. Only 31 small compiler helpers are linked in, named by Ghidra's function-ID database. | |
| Standard library | The C++ standard library is not imported and no Dinkumware string is present. Containers are EASTL templates compiled into the functions that use them: 1,625 functions refer to EASTL's allocator name. Template code cannot be told apart from its caller, so nothing is tagged. | |

## How a function gets a tag

`tools/workgraph/tag-libraries.py` reads the database and the reference tables that
`ExportRefs.java` writes. Its rules, in order:

1. **Signature.** The function refers to a string that matches the library's pattern in the
   script. The patterns matched 350 distinct strings on our copy. All of them were read, and all
   are the libraries' own text.
2. **Reached.** A function of the library calls it, holds its address or refers to a table of at
   most 64 distinct functions that lists it, and it lies within 64 KB of a function the library
   already has. A library does not call game code directly, and the linker keeps a library
   together, so both must hold.
3. **Table.** It is in a table of at most 64 distinct functions of which at least half already
   belong to one library and none to another, and it lies within 64 KB of that library.
4. **Between.** It lies in a gap of fewer than eight functions between two functions of the
   library, and everything it calls is already tagged. A function that calls nothing passes.

The rules repeat until nothing changes. Run-time helpers are tagged by name only and nothing
spreads from them. They are the functions that Ghidra's analysis named with the compiler's `__`
or backtick prefix, plus `_atexit` and `_onexit`.

## What was tagged

| Library | Functions | Bytes | By signature | Reached | By table | Between | Calls to untagged code | Span |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| OpenSSL | 1,298 | 309,514 | 247 | 667 | 26 | 358 | 0 | 437 KB |
| Havok | 1,178 | 335,747 | 208 | 777 | 46 | 147 | 79 | 757 KB |
| EAText | 265 | 52,774 | 8 | 220 | 2 | 35 | 195 | 151 KB |
| libpng | 216 | 80,720 | 15 | 156 | 0 | 45 | 0 | 91 KB |
| expat | 128 | 41,644 | 1 | 80 | 17 | 30 | 0 | 81 KB |
| RenderWare audio | 57 | 14,099 | 10 | 27 | 6 | 14 | 8 | 143 KB |
| Compiler run-time | 31 | 3,050 | 31 | 0 | 0 | 0 | 7 | scattered |
| libjpeg | 30 | 3,798 | 2 | 28 | 0 | 0 | 2 | 72 KB |
| zlib | 5 | 7,862 | 2 | 2 | 0 | 1 | 0 | 7 KB |
| **Total** | **3,208** | **849,208** | 524 | 1,957 | 97 | 630 | 291 | |

That is 3.6% of the ordinary functions and 5.5% of their bytes. The work graph keeps 86,480
functions and 14,726,467 bytes.

"Calls to untagged code" counts pairs of caller and callee where a library's function calls code
that no library claims. "Span" is the distance from the first to the last function of the
library's main group.
For OpenSSL, libpng, expat and zlib it is zero, which is what a self-contained library looks like.
Most of Havok's 79 go to small stubs at the very end of the code. EAText's 195 go to other EA
code it is built on, such as memory allocators.

## In the database

- `functions.library` is the library's name or null, and `functions.library_evidence` is
  `signature`, `reached`, `table` or `between`. The library names are `openssl`, `havok`,
  `eatext`, `libpng`, `expat`, `renderware-audio`, `msvc-runtime`, `libjpeg` and `zlib`.
- `libraries` has one row per library with the counts above, its span in bytes, and the number
  of leads refused for being too far away.
- `work_functions` is a view of the functions whose kind is `function` and whose library is null.
  Later tasks should read this view.

The tagged database is the release asset `spore-graph-v2` in the private repository. The untagged
one stays as `spore-graph-v1`.

## Limits

- **Tags miss library code.** Inside the libraries' address groups there are about 7,200
  functions, and 3,177 of them are tagged (the run-time helpers aside). The rest are mostly
  virtual functions that nothing reaches by a direct call, in classes whose tables are not yet
  half tagged. Havok is the largest gap: 1,178 tagged out of 3,405. libjpeg is thin for the same
  reason: it calls most of its code through pointers it stores as it runs. Some of the untagged ones belong to
  neighbors that have no signature, so the gap is an upper bound.
- **The 64 KB limit chains.** It is measured from any function the library already has, not
  from a signature, so a library can grow outward in steps. The span column shows how far each
  one went. Havok needs this, because its signature functions are sparse. Where a library calls
  untagged code (Havok and EAText above), distance was the only thing that kept that code out,
  so functions near the edge of those two are the least certain tags.
- **Neighboring libraries blur.** When two libraries sit side by side and one calls the other,
  the callee can get the caller's name. zlib shows only 5 functions because libpng reached most
  of zlib first. The function is still excluded, under the wrong library's name.
- **Shared stubs.** The linker merges identical tiny functions. A merged stub that a library and
  the game both use gets the library's tag. 6 of the 1,894 functions named from Spore-ModAPI
  carry a tag, and all 6 are stubs of 3 to 7 bytes.
- **EA's own libraries are still in.** EAText is tagged only where its allocation names lead.
  EAIO, EAThread, EASTL, the memory allocators and the RenderWare graphics core have no
  signature that separates them from game code, so they are in `work_functions`.
- **Exception-handling pieces are not tagged.** They were already outside the work graph by
  their kind.
- **The rebuild command was not rerun end to end** with the two new steps. Each step was run by
  hand on the existing project and database.

## Reproduce

`tools/workgraph/rebuild.ps1` now runs `ExportRefs.java` and `tag-libraries.py` as its last steps.
To tag an existing database:

```powershell
tools\workgraph\run-script.ps1 -Script ExportRefs.java -ScriptArgs <tables folder>
python tools\workgraph\tag-libraries.py <database.sqlite> <tables folder>
```
