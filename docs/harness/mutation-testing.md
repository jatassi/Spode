# T30: Mutation testing with Mull

**Result: with their current tests, the PROP code has a mutation-kill rate of 97.0% (195 of 201
mutants) and the RefPack code 86.0% (209 of 243).** Measured on 2026-12-11 in a cloud session
(Ubuntu 24.04, clang 18.1.3, Mull 0.39.1) with `tools/mutation/run.sh prop refpack`. Three runs
gave the same counts and the same surviving mutants.

| Target | Source files | Test program | Mutants | Killed | Survived | Kill rate |
| --- | --- | --- | --- | --- | --- | --- |
| `prop` | `src/spode/formats/prop.cpp`, `prop.hpp` | `spode_prop_test` | 201 | 195 (2 by timeout) | 6 | 97.0% |
| `refpack` | `src/spode/formats/refpack.cpp`, `refpack.hpp` | `spode_refpack_test` | 243 | 209 (7 by timeout) | 34 | 86.0% |

The gate for logic code from M3 on is 90%. PROP is above it and RefPack is below it. This task
only measures; nothing enforces the number yet, and running the script in CI is a separate change
that needs the operator's approval.

## What the number means

A mutant is one small change to the source, such as `<` turned into `<=`, `+` into `-`, a
constant replaced or a call removed. If the tests still pass with the change in place, the mutant
survived, which means no test notices that difference in behavior. The kill rate is the share of
mutants that made the test program exit with a failure, crash or run past its time limit.

Only the target's own test program counts. The `ctest` cases that run the round-trip tools on
sample packages also exercise this code, but they are not part of the measurement.

## Running it

Install Mull's two packages for the installed clang, from Mull's package repository
(`dl.cloudsmith.io/public/mull-project/mull-stable`): `mull`, which has `mull-runner`, and
`mull-<N>`, which has the compiler plugin for LLVM `<N>`. Then:

```sh
tools/mutation/run.sh prop refpack        # report the rates
tools/mutation/run.sh --min 90 refpack    # also exit with status 1 below 90%
```

Targets are lines in `tools/mutation/targets.txt`: a name, the CMake target of the test program,
and the source files to mutate. For each target the script:

1. Writes a Mull configuration that turns on every mutator (`cxx_all`) and limits mutation to
   the target's source files.
2. Builds the test program with clang and Mull's plugin into `build/mutation/<target>/`. The
   plugin plants every mutant in the one program, each behind a switch.
3. Runs the program once with no mutant switched on. It must pass. Each mutant then gets ten
   times that long, and at least 10 seconds.
4. Has `mull-runner` run the program once per mutant, and computes the rate from the SQLite
   report it writes. `report.txt` beside it lists each surviving mutant with its source position.

Results are never reused from an earlier run (`--no-cache`), and a mutant that no test reaches
counts as a survivor.

## What it costs

The switch on each mutant is an environment variable lookup, so code with mutants in a hot loop
runs much slower. `spode_refpack_test` takes 0.1 seconds as CI builds it and 14 seconds with the
plugin, which made the RefPack pass take 12 to 13 minutes on 4 processors. The PROP pass took
about 20 seconds, build included.

Some RefPack mutants allocate without end. One pass that ran without a memory limit had a process
killed by the kernel for lack of memory, so the script caps the address space of each run at
4 GB (`--memory`).

## The survivors

PROP, 6 survivors: five are in the checks that a declared count fits in what is left of the
file (`count > left()`, `in.left() / 2`, `in.left() / 9` and the array check), whose exact
bounds no test pins, and one is the loop bound that pads a fixed-width text field.

RefPack, 34 survivors:

- 21 are in the compressor: the hash of the next three bytes, the chain depth, the choice
  between a new match and the best so far, the limits that pick a command form, and the input
  size check. Many of these only change which matches the compressor finds. The tests check that
  streams decompress back and are small enough, not their exact bytes.
- 5 are in `encodable`, the boundaries of the shortest match each command form may carry.
- 8 are in the decompressor: bounds checks on a truncated or oversized stream, one boundary
  between command forms, and two initial values.

Whether to pin the compressor's exact output, and so kill most of its 21, is open: the round-trip
work accepted that Spode's compressor does not reproduce the game's bytes.
