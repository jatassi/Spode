# T36: The creator work list

**Result: 9,085 of the 85,280 work functions are on the creator work list: 1,618 that are the
editor's own code and 7,467 other game functions that code or its tables lead to.** That is 10.7% of the work
functions and 15.6% of their bytes. Each has a place in a dependency order, and they are grouped
into 752 units. Made in a cloud session on 2026-12-11 from the database of
[library-tags.md](library-tags.md) (`spore-graph-v3`) and the GOG `SporeApp.exe` 3.1.0.29.

The tagged database is derived from the game, so it is private: it is to be the release asset
`spore-graph-v4` in `jatassi/spode-private`. This note gives counts only.

"Creator" here means the editor that all creation types share. The symbol map does not say
which editor code is for creatures only, so the list is not narrowed to creatures.

## How it was made

`tools/workgraph/creator-list.py <database> <SporeApp.exe>` changes the database in place. On
`spore-graph-v3` it prints:

```
creator: functions=1618 bytes=481263 seed=222 loader=25 only=940 span=431 tables=127
needs: functions=7467 bytes=1761654 farthest=17
leads into libraries: eatext=131 expat=16 havok=177 libpng=9 msvc-runtime=83 openssl=35 zlib=2
order: places=55 at-place-0=2755 units=752 unit-leads=19697 against-order=3612
```

The retail build has no run-time type information, so "the creator's classes" cannot be read
from the executable. The only names are the 1,894 from the Spore-ModAPI symbol map. The tool
starts from the ones in the map's `Editors`, `Palettes` and `Skinner` namespaces, the
`UI::EditorNamePanel` class and 25 editor names without a namespace, and grows the set by four rules. A lead is a call, a held
function address, or a loaded table of function pointers, which leads to every function in it.

| Evidence | Functions | Rule |
| --- | ---: | --- |
| `seed` | 222 | The symbol-map name is an editor name |
| `loader` | 25 | It loads a creator table, as a constructor does |
| `only` | 940 | Every lead to it comes from creator code or a creator table |
| `span` | 431 | It lies between two creator functions at most 32 functions apart, with no library code and no other named function between them |
| **Creator code** | **1,618** | 481,263 bytes |

A table is a creator table when it holds more seeds than other named functions (35 tables), or
when only creator code loads it and it holds no other named function (92 tables). The exact
conditions are in the script's module text. No name comes from spore-decomp or from the 2008
development build.

Everything else that creator code leads to, at any distance, is tagged `needs`. So is
everything else in a creator table, at distance 1, even when no creator code loads the table:
14 of the 35 tables found by their seeds are like that, and 3 functions are on the list only
for this reason. Library code is not followed and not tagged.

| Leads away from creator code | Functions tagged `needs` |
| ---: | ---: |
| 1 | 1,289 |
| 2 | 1,102 |
| 3 | 1,132 |
| 4 | 935 |
| 5 | 738 |
| 6 to 17 | 2,271 |
| **Total** | **7,467** (1,761,654 bytes) |

Of the `needs` functions, 634 have a symbol-map name. The largest namespaces are the user-interface
toolkit (159), the application layer (116), resources (82), files (60) and the script parser
(56). Ten are in the simulator namespace, which has 370 names in all. The list leads into
library code by 453 leads: Havok 177, EAText 131, compiler run-time 83, OpenSSL 35, expat 16,
libpng 9 and zlib 2.

## How far to trust the span rule

The span rule has one number in it, the widest gap it will fill. The tool's `--holdout` option
measures it: it hides half of the seeds four times and counts how many the rules find again
without their names. In those runs no other name bars anything either, so the last column
counts how many of the functions with some other symbol-map name the rules then take.

| Widest gap | Hidden seeds found again, four runs together | Other named functions taken, four runs together |
| ---: | ---: | ---: |
| 0 (no span rule) | 166 of 405 (41%) | 4 |
| 8 | 256 of 404 (63%) | 11 |
| 16 | 295 of 432 (68%) | 22 |
| 32 | 318 of 418 (76%) | 26 |
| 64 | 364 of 416 (88%) | 36 |
| 128 | 401 of 456 (88%) | 34 |

The tool uses 32. At that width about one named function in thirteen that the rules take is
not an editor name. In the real run those named functions bar their gaps, and the full set of
seeds is twice as dense, so the real list should do better than both columns. Nothing measures
that yet. T37 will, by recording which functions run during the creator tapes.

## Order and units

- **Order.** Each tagged function has a place: 0 if it leads to no other tagged function,
  otherwise one more than the highest place it leads to. Functions that lead to each other in a
  cycle share a place. 2,755 functions are at place 0 and the highest place is 54. A function
  can be drafted once everything at lower places that it leads to is done. This order is exact
  for the leads the tool sees: the database's calls and tables, and the held addresses and
  table loads it reads from the executable.
- **Units.** A unit is a run of tagged functions with at most 1,024 bytes between neighbors,
  which is roughly what one source file leaves in the executable. There are 752. 88 of them
  hold creator code.

| Functions in the unit | Units | Functions | Of them creator code |
| --- | ---: | ---: | ---: |
| 1 | 323 | 323 | 9 |
| 2 to 4 | 184 | 478 | 30 |
| 5 to 16 | 135 | 1,193 | 69 |
| 17 to 64 | 75 | 2,317 | 102 |
| 65 to 443 | 35 | 4,774 | 1,408 |

- **Unit order is approximate.** Units lead to each other in cycles: 509 of them, holding 8,580
  of the functions, are in one cycle, so no strict order of units exists. Units are numbered by the mean place of their
  functions. Of the 19,697 leads from one unit to another, 3,612 (18%) go to a unit with a later
  number. The database marks them, so a plan can see which units have to be started together.

## In the database

- `functions.creator` is `creator`, `needs` or null. `functions.creator_evidence` is `seed`,
  `loader`, `only` or `span` for creator code. `functions.creator_depth` is the number of leads
  from creator code, `functions.creator_place` the place in the order and
  `functions.creator_unit` the unit.
- `creator_tables` lists the creator tables with their evidence, `seeds` or `loaded`.
- `creator_units` has one row per unit: number, first and last address, functions, creator
  functions, bytes and mean place.
- `creator_unit_needs` has one row per pair of a unit and a unit it leads to, with the number
  of leads and whether the pair goes against the unit numbering.

A database has this version's tags when `functions` has the `creator` column. The tool records
nothing in `meta`.

## Limits

- **The list is static.** A call through a table is followed only when listed code loads that
  table or the table is a creator table. An object that other code builds and hands to the editor through an interface leads
  nowhere here, so the list misses what the editor reaches that way. In the other direction,
  loading a table counts every function in it as needed, whether or not the editor calls it.
- **Seeds decide the result.** They are 222 names from one symbol map, chosen by namespace and
  by five words. Editor code that sits far from any named function and that only other code
  calls is not found.
- **A loader may be more than a constructor.** If the compiler put a constructor inline in a
  larger function, that whole function is tagged creator code. This was not checked case by
  case.
- **The span rule is an inference** from how the linker lays out object files, with the
  measured error above. 431 functions rest on it, and through the `only` rule so do some of the
  940.
- **Tail calls are not leads**, because the database does not have them.
- **Function bounds and table bounds are Ghidra's**, with the limits listed in
  [ghidra-export.md](ghidra-export.md).
