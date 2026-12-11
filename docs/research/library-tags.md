# T5: Library code set aside

**Result: 4,408 of the 89,688 ordinary functions in the work-graph database are tagged as library
code, and a view named `work_functions` lists the 85,280 that remain.** The tags are cautious:
they claim a function only on evidence from our own copy, so they miss library code more often
than they claim game code. T5 tagged 3,208 on the operator's PC on 2026-12-11, on the database
from [ghidra-export.md](ghidra-export.md). T19 finished Havok the same day in a cloud session,
which added 1,200 (see [Havok, finished](#havok-finished)). The other libraries still have
untagged functions inside their address spans.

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
| Havok | Class names, source file names and its license messages | 3.1.0, likely. A function inside Havok's block refers to the strings `Havok-3.1.0` and `Havok-3.0.0`, the versions of saved files it accepts. No string states the version of the code itself. |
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

`tools/workgraph/tag-span.py` then adds two more rules for Havok only (see
[Havok, finished](#havok-finished)):

5. **Span.** It lies in a gap between two tagged Havok functions, and nothing in the gap speaks
   against it.
6. **Callers.** Every call to it and every use of its address comes from Havok functions, and
   none comes from a table, an exception-handling piece or code outside a function.

The rules repeat until nothing changes. Run-time helpers are tagged by name only and nothing
spreads from them. They are the functions that Ghidra's analysis named with the compiler's `__`
or backtick prefix, plus `_atexit` and `_onexit`.

## What was tagged

The Havok row is as T19 left it. Of its functions, 1,147 came by the span rule and 53 by the
callers rule; T5's four rules found the 1,178 in the middle columns.

| Library | Functions | Bytes | By signature | Reached | By table | Between | Calls to untagged code | Span |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Havok | 2,378 | 711,696 | 208 | 777 | 46 | 147 | 61 | 757 KB |
| OpenSSL | 1,298 | 309,514 | 247 | 667 | 26 | 358 | 0 | 437 KB |
| EAText | 265 | 52,774 | 8 | 220 | 2 | 35 | 195 | 151 KB |
| libpng | 216 | 80,720 | 15 | 156 | 0 | 45 | 0 | 91 KB |
| expat | 128 | 41,644 | 1 | 80 | 17 | 30 | 0 | 81 KB |
| RenderWare audio | 57 | 14,099 | 10 | 27 | 6 | 14 | 8 | 143 KB |
| Compiler run-time | 31 | 3,050 | 31 | 0 | 0 | 0 | 7 | scattered |
| libjpeg | 30 | 3,798 | 2 | 28 | 0 | 0 | 2 | 72 KB |
| zlib | 5 | 7,862 | 2 | 2 | 0 | 1 | 0 | 7 KB |
| **Total** | **4,408** | **1,225,157** | 524 | 1,957 | 97 | 630 | 273 | |

That is 4.9% of the ordinary functions and 7.9% of their bytes. The work graph keeps 85,280
functions and 14,350,518 bytes.

"Calls to untagged code" counts pairs of caller and callee where a library's function calls code
that no library claims. "Span" is the distance from the first to the last function of the
library's main group.
For OpenSSL, libpng, expat and zlib it is zero, which is what a self-contained library looks like.
Havok's 61 go to the game's memory operators and to a few small functions among the game's code
that Havok and the game both call (see the helper clause below). EAText's 195 go to other EA code it is built on, such as
memory allocators.

## Havok, finished

T5 tagged 1,178 Havok functions and left the rest because its rules follow direct calls. Most of
Havok is virtual functions that no direct call reaches, the game has no run-time type
information to name their tables, and a table only counted once half of it was tagged.

Havok's code is one block of 2,123 functions, plus 48 more in a second small block, plus
initializer stubs in the area at the end of the code where the compiler puts every object
file's initializers. T5 had 977 of the main block, spread through all of it. `tag-span.py` uses
what the linker does: it lays a library's object files down together, so the code between two
Havok functions is Havok's unless something in it says otherwise.

- **Span.** A gap between two tagged Havok functions, with no tagged function inside, is taken
  whole or refused whole. It is refused when one of its functions has a name from the
  Spore-ModAPI symbol map and is longer than 16 bytes, or calls or holds the address of code that
  Havok should not know. Havok may know: tagged code of any library, other gaps that survive
  (gaps are judged together, because their functions call each other), anything a tagged Havok
  function already calls, functions of at most 16 bytes, and a helper: a function whose own
  calls all pass these tests, one level deep.
- **Callers.** A function that only Havok functions call or point at is Havok's wherever it
  sits. A function is left alone if a table in the data lists it, or if an exception-handling
  piece or code outside any function leads to it, because those leads have no owner to judge.
  This found 41 functions of the second block, 8 small ones at the very end of the code whose
  addresses only Havok's initializers hold, and 4 among the game's code. A function tagged this
  way does not bound a gap.

**The helper clause carries most of the result.** A handful of small functions among the game's
code are called by Havok functions and by untagged functions alike. Without the clause each one
is an objection: the tool then tags 233 functions by span instead of 1,147, refuses 22 gaps
instead of one, and Havok ends at 1,450 functions. With it those callees pass, most of them
because they call nothing at all. The ones that were disassembled copy small arrays of floats or
handle an array's size-and-flags word, which is what inline functions from Havok's headers look
like when the linker keeps one copy and that copy came from a game object file. That reading is
an inference and was not checked for every one of them. What supports the result without it is
that T5's 977 tags run from one end of the main block to the other, and the two checks below.

Held addresses come from the executable's relocation table, so this step needs the executable
and the database, and not the Ghidra project. It ran in a cloud session.

| | T5 | T19 |
| --- | ---: | ---: |
| Havok functions tagged | 1,178 | 2,378 |
| Havok bytes tagged | 335,747 | 711,696 |
| Tagged in the main block of 2,123 | 977 | 2,116 |
| Tagged in the second block of 48 | 0 | 41 |
| Functions left in `work_functions` | 86,480 | 85,280 |

Two checks use evidence that the rules do not:

- **Havok's own class registry.** The data holds 74 records of a Havok class name, a function
  and a virtual table. A table was read from its first slot until a slot that is not a function
  or the start of the next table in the database, so the count depends on where tables end. Of
  the 298 distinct functions longer than 16 bytes in those tables, T5
  had tagged 116 and 293 are tagged now. Three of the other five are in or just past the second block, where
  the callers rule does not take a function that a table lists, and two are among the game's
  code. All 74 of the records' functions are tagged now; T5 had 26. No function in these tables
  carries another library's tag.
- **Strings.** The newly tagged functions refer to 129 distinct strings. All were read. They are
  Havok's profiler labels, shape and agent names, its file-format keywords and the debug-help
  names its stack tracer loads. None is game text.

One gap was refused: 854 functions in the initializer area, between two Havok initializers. It
holds other libraries' and the game's initializers, and the rule refused it because one of them
registers a destructor that leads outside Havok.

## In the database

- `functions.library` is the library's name or null, and `functions.library_evidence` is
  `signature`, `reached`, `table`, `between`, `span` or `callers`. The library names are `openssl`, `havok`,
  `eatext`, `libpng`, `expat`, `renderware-audio`, `msvc-runtime`, `libjpeg` and `zlib`.
- `libraries` has one row per library with the counts above, its span in bytes, the number
  of leads refused for being too far away, and from `tag-span.py` the columns `by_span`,
  `by_callers` and `gaps_refused`.
- `work_functions` is a view of the functions whose kind is `function` and whose library is null.
  Later tasks should read this view.

The tagged database is the release asset `spore-graph-v3` in the private repository. T5's is
`spore-graph-v2` and the untagged one is `spore-graph-v1`.

## Limits

- **Tags miss library code.** Outside Havok, the libraries' address groups still hold untagged
  functions, mostly virtual functions that nothing reaches by a direct call, in classes whose
  tables are not yet half tagged. libjpeg is thin for the same reason: it calls most of its code
  through pointers it stores as it runs. T5 counted about 7,200 functions in the groups with
  3,177 tagged, but that count took in 854 functions of the initializer area as Havok's group,
  so it overstated the gap. The span rule has not been run or checked on the other libraries.
- **What is left of Havok.** Seven functions at the two ends of the main block, where no tagged
  function bounds them. They are counted in the block's 2,123 because they sit between the last
  function with game text and the first of another library, and tagged Havok functions call two
  of them, but nothing proves the other five. Seven functions of the second block and one just past it; three of the
  eight are in class tables. Any
  Havok initializers inside the refused gap; they are a few bytes each.
- **The span rule trusts the linker and its bounds.** A wrong tag from T5 at the edge of Havok
  would let a gap reach into a neighbor. The objections guard against that, but they see only
  direct calls and held addresses. A jump to another function at the end of a function is not
  an edge in the database unless Ghidra recorded it as a call, so game code that reaches its
  callees only that way would not object, and the callers rule does not see such a jump either.
  The leads of a gap function's exception-handling pieces are not looked at.
- **Three of T5's Havok tags lie past the main block,** among RenderWare audio's functions (two
  by table, one reached). They bound no gap, because tagged functions of that library sit
  between, but they are probably wrong and are the kind of tag the point above is about.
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

`tools/workgraph/rebuild.ps1` runs `ExportRefs.java`, `tag-libraries.py` and `tag-span.py` as its
last steps.
To tag an existing database:

```powershell
tools\workgraph\run-script.ps1 -Script ExportRefs.java -ScriptArgs <tables folder>
python tools\workgraph\tag-libraries.py <database.sqlite> <tables folder>
python tools\workgraph\tag-span.py <database.sqlite> <SporeApp.exe>
```

The last step alone turns `spore-graph-v2` into `spore-graph-v3`. It can be run again; it clears
its own tags first.
