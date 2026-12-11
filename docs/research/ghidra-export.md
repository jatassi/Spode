# T4: Ghidra export of the work graph

Library code is marked in the same database afterward; see [library-tags.md](library-tags.md).

**Result: one command rebuilds a Ghidra project from the game executable and exports 94,051
functions, their call graph and every table of function pointers into a private SQLite file.**
Of those, 89,688 are ordinary functions and 4,363 are pieces the compiler emits for C++ exception
handling. spore-decomp counts about 90,500 functions, so the count of ordinary functions agrees to
within 1%. Built on the
operator's PC on 2026-12-11 with Ghidra 12.1.3 from the GOG `SporeApp.exe` 3.1.0.29.

The database is derived from the game, so it is private. It is the release asset
`spore-graph-v1` in `jatassi/spode-private`; the Ghidra project stays on the PC. This repository
holds only the scripts and this note.

## The pipeline

`tools/workgraph/rebuild.ps1 -Exe <SporeApp.exe>` runs these steps, in about 12 minutes on the PC:

| Step | What it does |
| --- | --- |
| Import and analyze | Ghidra's auto-analysis, then the Spore-ModAPI symbol map (`ImportSporeSDK.java` from the SDK) |
| `CreateMissingFunctions.java` | Functions at symbol-map addresses that analysis missed, then the symbol map again to name them |
| `DiscoverFunctions.java` | Functions that are only reached through pointers |
| `TextCoverage.java` | How much code is still outside functions |
| `ExportTables.java` | Tab-separated tables |
| `build-db.py` | The SQLite file |

It needs Ghidra 12, JDK 21, Python 3 and a Spore-ModAPI checkout that has the importer's
calling-convention fix (the fork `jatassi/Spore-ModAPI`, branch `fix/importer-calling-convention`,
until upstream merges it). Two rebuilds with one earlier revision of the scripts gave the same function list (addresses and
sizes) and the same call edges; the numbers below are from a third rebuild with the final scripts.

## Where the functions come from

| How it was found | Functions |
| --- | ---: |
| Ghidra's auto-analysis and the symbol map | 58,239 |
| A pointer to it exists in data or in an instruction operand (pointer tables, unwind tables) | 32,987 |
| Unreferenced, 16-byte aligned, after a return, jump or padding | 2,674 |
| A call or a tail call from newly found code | 151 |
| **Total** | **94,051** |

Auto-analysis creates a function where it sees a call. This game calls most of its code through
virtual tables, so a third of the functions had been disassembled but belonged to no function.
The discovery pass took code outside functions from about 2.1 MB (measured on an earlier build of
the same project) to 97 KB of the 16.6 MB code section.

What the pass leaves alone, and why:

- **4,829 unreferenced starts that are not 16-byte aligned.** The compiler aligns functions: 96%
  of the functions analysis found on its own are aligned. Unaligned code that nothing refers to is
  nearly always the rest of a function after a call that Ghidra took as non-returning. These
  pieces are not attached to their functions yet, so some function sizes are too small.
- **825 starts that only a conditional jump or a jump table reaches, and 79 that the code before
  falls into**, which are parts of other functions.
- **940 starts that Ghidra's pseudo-disassembler rejects**, and 434 runs of undefined bytes
  (31 KB) with no reference to them.

## What is in the database

| Table | Rows | Contents |
| --- | ---: | --- |
| `functions` | 94,051 | Address, size, name, name source, thunk flag, calling convention, how it was found, kind |
| `calls` | 166,416 | Caller, callee, number of call sites; thunks are replaced by their targets |
| `import_calls` | 5,143 | Caller, library, imported name, number of call sites |
| `vtables` | 10,352 | Every run of relocated function pointers outside the code, with its kind |
| `vtable_slots` | 82,494 | Table, slot number, target function |
| `classes`, `bases` | 1 each | Classes with run-time type information |
| `meta` | | Row counts and the executable's SHA-256 |

- **Names.** 1,894 functions have a Spore-ModAPI name and 3,397 have a name from Ghidra's own
  analysis (library and compiler helpers). The other 88,760 have Ghidra's placeholder. No name
  comes from spore-decomp or from the 2008 development build.
- **The retail build has no run-time type information.** The only type descriptor in the image is
  `type_info` itself. So there are no class names or class hierarchies to export, and the `classes`
  and `bases` tables are all but empty. Class names will have to come from ModAPI and from analysis.
- **Pointer tables stand in for virtual tables.** Without type information a virtual table is
  just a run of function pointers. 4,489 tables are loaded by an instruction, as a constructor
  does with a virtual table (39,709 slots); 5,862 are referenced only from data or not at all
  (42,784 slots); one more is the table of `type_info`. 52,040 distinct functions sit in some
  table. The data-only count includes one-slot runs that are really the handler pointers inside
  exception-handling records, so it overstates the number of real tables.
- **Exception-handling pieces are marked.** 1,013 handler stubs, 3,339 unwind funclets and 11
  catch blocks, found from the compiler's function-info records. They are not source functions;
  filter on `kind = 'function'` to leave them out.
- **The call graph is static.** 50,977 functions make at least one direct call. Calls through
  virtual tables have no static target and are not edges, and neither are tail calls (a jump to
  another function). 1,674 call sites sit in code outside any
  function.
- **5,310 ordinary functions have no direct caller and are in no table.** They are reached some
  other way (a pointer in a structure, a pointer passed as an argument), or are misfound.

## Limits

- **Tables are not split perfectly.** A run ends where something refers to a slot. Two virtual
  tables in a row with no reference to the second are exported as one; the largest runs have
  3,651 and 8,958 slots and are clearly several tables or a handler table. A "code-loaded" table
  can also be a plain callback table.
- **Function bounds are Ghidra's.** Nothing here was compared against spore-decomp function by
  function; only the total was. The count can be right while individual bounds are wrong.
- **Two symbol-map functions could not be created** and one address lies outside the image.
  They are listed in the rebuild log.
- **Unaligned discovered functions are trusted when a pointer refers to them** (874 on the first
  trial). Most are unwind funclets, which are legitimately unaligned.
- **Indirect calls, strings, globals and types are not exported.** T5 can add what it needs.

## How to query it

```sh
sqlite3 spore-graph.sqlite "select count(*) from functions where kind = 'function'"
sqlite3 spore-graph.sqlite "select printf('%08x', callee), sum(count) from calls group by 1 order by 2 desc limit 10"
```
