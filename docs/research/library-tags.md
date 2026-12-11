# T5: Library code set aside

**Result: 3,211 of the 89,688 ordinary functions in the work-graph database are tagged as library
code, and a view named `work_functions` lists the 86,477 that remain.** The tags are cautious:
they claim a function only on evidence from our own copy, so they miss library code more often
than they claim game code. Up to about 3,700 more functions sit inside the libraries' address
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

1. **Signature.** The function refers to a string that only one library has.
2. **Reached.** A function of the library calls it, holds its address or refers to a table that
   lists it, and it lies within 64 KB of a function the library already has. A library does not
   call game code directly, and the linker keeps a library together, so both must hold.
3. **Table.** It is in a table of at most 64 function pointers of which at least half already
   belong to one library, and it lies within 64 KB of that library.
4. **Between.** The nearest tagged functions within eight places on both sides belong to the
   library, and everything the function calls is already tagged.

The rules repeat until nothing changes. Run-time helpers are tagged by name only and nothing
spreads from them.

## What was tagged

| Library | Functions | Bytes | By signature | Reached | By table | Between | Calls to untagged code |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| OpenSSL | 1,301 | 309,737 | 249 | 667 | 26 | 359 | 0 |
| Havok | 1,178 | 335,747 | 208 | 777 | 46 | 147 | 79 |
| EAText | 265 | 52,774 | 8 | 220 | 2 | 35 | 195 |
| libpng | 216 | 80,720 | 15 | 156 | 0 | 45 | 0 |
| expat | 128 | 41,644 | 1 | 80 | 17 | 30 | 0 |
| RenderWare audio | 57 | 14,099 | 10 | 27 | 6 | 14 | 8 |
| Compiler run-time | 31 | 3,050 | 31 | 0 | 0 | 0 | 7 |
| libjpeg | 30 | 3,798 | 2 | 28 | 0 | 0 | 2 |
| zlib | 5 | 7,862 | 2 | 2 | 0 | 1 | 0 |
| **Total** | **3,211** | **849,431** | 526 | 1,957 | 97 | 631 | 291 |

That is 3.6% of the ordinary functions and 5.5% of their bytes. The work graph keeps 86,477
functions and 14,726,244 bytes.

The last column counts direct calls from a library's functions to code that no library claims.
For OpenSSL, libpng, expat and zlib it is zero, which is what a self-contained library looks like.
Most of Havok's 79 go to small stubs at the very end of the code. EAText's 195 go to other EA
code it is built on, such as memory allocators.

## In the database

- `functions.library` is the library's name or null, and `functions.library_evidence` is
  `signature`, `reached`, `table` or `between`.
- `libraries` has one row per library with the counts above.
- `work_functions` is a view of the functions whose kind is `function` and whose library is null.
  Later tasks should read this view.

The tagged database is the release asset `spore-graph-v2` in the private repository. The untagged
one stays as `spore-graph-v1`.

## Limits

- **Tags miss library code.** Between each library's first and last tagged function there are
  about 6,900 functions, and 3,177 of them are tagged. The rest are mostly virtual functions that
  nothing reaches by a direct call, in classes whose tables are not yet half tagged. Havok is the
  largest gap: 1,178 tagged out of 3,090 in its spans. Some of the untagged ones belong to
  neighbors that have no signature, so the gap is an upper bound.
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
