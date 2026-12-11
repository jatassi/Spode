# OpenSpore study: what to keep and what to drop

Findings for T2. Read on the operator's PC on 2026-12-11.

"OpenSpore" here is the operator's own earlier private project, last touched 2026-09-07. It is not
[OpenSporeLabs/openspore](https://github.com/OpenSporeLabs/openspore), which
[rival-projects.md](rival-projects.md) covers. This note holds verdicts and conclusions only: no
addresses, no decompiler output, no game data. The kept files and the address-level details are in
the private repository under `openspore-salvage/`, with a README that maps them to Spode tasks.

## Summary

- OpenSpore took a different route from Spode. It replaced functions inside the running game, one
  at a time, through a mod-loader DLL on native Windows. Spode reimplements the game and uses the
  unmodified executable under Wine as its oracle. Most of OpenSpore's code served the in-process
  route and is dropped.
- What carries over is measurement, not architecture: how to make a session repeat, how to lift
  the frame cap safely, what the floating-point state probably is, and a working headless Ghidra
  pipeline.
- Everything was measured on native Windows, in one stage (an idle Space stage), in runs of about
  a minute. None of it is proven under Wine, in other stages, or in long sessions.
- The folder can be deleted once the operator agrees. Every part marked keep has been copied to
  the private repository. Three leftovers outside the folder need a decision; see
  [Leftovers on the PC](#leftovers-on-the-pc).

## The frame-cap and determinism harness

This is the part the issue asked about first. Verdict: **keep the findings and the code as a
reference; do not adopt the harness.**

What OpenSpore showed, on native Windows:

- **The frame cap is a property value, not code.** It is the app property list's frame-limit
  value (16 ms on the GOG install, not the 33 ms that wikis quote). Writing 0 to it at run time
  removes the cap. No file is edited.
- **Lifting it made an idle Space stage 4 to 5 times faster** and did not change the
  simulation's random draws: 15 of 16 runs agreed draw for draw, and the odd one was traced to a
  loading-screen tip, not to the cap.
- **It cannot be lifted at launch.** The galaxy screen's intro runs on the wall clock, so a script
  that counts frames from launch never gets past it once frames are faster. The write has to
  happen on the first frame of the target game mode.
- **Three settings made a session repeat:** the engine's own fixed-step setting, seeding the
  static random generators, and intercepting the generator constructor, which otherwise seeds from
  the CPU timestamp counter. With all three, 30,574 main-thread draws over 67 s matched frame for
  frame.
- **Leftover state still leaked in.** Three more values had to be pinned before runs agreed: the
  last loading-tip index, a block of uninitialized minimap memory, and the loading screen's tip
  timer. Each cost a separate investigation. More of these should be expected in other stages.
- **Not made repeatable:** particle effects (timed on the wall clock), worker-thread random
  generators, and load timing (a few frames of spread).

Why the harness itself is not adopted:

- It lives inside the game process and depends on the mod loader and on detours. T6 showed the
  frame-cap write also works from outside under Wine, so the in-process harness is not needed for
  T8.
- T6 already found that the lift made no difference in the creature creator under Wine, where the
  game runs below the cap anyway. The Windows speedup is a ceiling, not a forecast.
- Its script format, run store and scoring serve the function-replacement loop. Spode's tape
  format replaces the script format.
- It stopped with two open defects: one run in ten faulted at exit, and the draw log's final frame
  was cut at two different lengths.

What Spode takes from it:

| For | Take |
| --- | --- |
| T8 | Where the cap lives, the rule that the write is anchored on a game mode, and the list of extra state to pin |
| T12 | The three settings and their order, which input needs real events rather than posted messages, and the rule that scripts wait on game state, never on frames since launch |
| T10 | A static reading that the Direct3D device is created without the flag that preserves floating-point precision. It is a reading, not a measurement; T10 still has to measure the live control word |

## Verdict for each part

"Keep" means copied to the private repository as reference material. Nothing is copied into this
repository.

| Part | What it is | Verdict | Reason |
| --- | --- | --- | --- |
| Determinism spike (probe DLL, scripts, comparison tool, write-up) | Measures and pins random draws; the frame-cap follow-up | **Keep** | Direct input to T8 and T12 |
| Resident DLL: levers, script executor, console bridge, frame logs | The in-process harness | **Keep as reference** | The lever code is the precise record of what was pinned. Not adopted, as above |
| Resident DLL: hot-swap half | Reloads a replacement DLL without a restart | **Drop** | Spode replaces nothing inside the process |
| Replacement DLL, differential-test and corpus code, manifests, fold tables | Function-by-function replacement with same-call comparison | **Drop** | Wrong architecture for Spode. Its one replaced function is a name hash that T14 already implements |
| Hot-swap spike | Proof that a DLL swap takes 13 to 18 ms | **Drop** | Same reason |
| Coverage sampler and its spike | One-shot breakpoints on every function entry, recording which functions a session executes | **Keep, parked** | Cheap way to rank work by what actually runs (13.6% of code bytes in the measured session). No open task needs it. Uses the Windows debug API; untested under Wine |
| Python harness package | Runs, supervisor, measurement store, baselines, fake-game tests | **Drop** | Built around a Windows desktop and the replacement score. Two ideas are worth remembering: a detached supervisor that outlives the agent's shell, and a fake game process for testing the harness |
| Ghidra scripts and project reference | Headless import, ModAPI symbol import, function list, call graph, float census, decompile-at-address | **Keep** | Starting point for T4 |
| ModAPI fork | Fix for the symbol importer's calling conventions, and a shutdown crash fix | **Keep** (it is a separate repository) | Without the fix, every imported member function is mislabeled |
| Ghidra query service | Long-running service that answers decompile queries | **Drop** | T4 exports once to a database |
| x87 research | How to reproduce x87 results bit for bit; the precision-control question | **Keep** | Measured, and feeds T10. Written for a 32-bit replacement DLL, so its compiler advice does not transfer |
| Session determinism research | Source-reading study that preceded the spike | **Keep** | Background for T12. The spike supersedes it where they differ |
| Render-layer isolation study | How separable rendering is from the rest | **Keep as reference** | Relevant to T13 and to subsystem boundaries |
| Subsystem cut and replacement order | Tiles the executable into address windows; an ordered worklist | **Keep the method, drop the list** | Built on an incomplete function list (see below) and never reviewed by a person |
| Gameplay reference and data-mining scripts | Stage-by-stage behavior notes, with tables mined from game packages | **Keep** | Reference for behavior later on. The tables derive from game data, so they stay private |
| Host debugging scripts and tool reference | Time Travel Debugging, crash triage, a symbol file generated from Ghidra, the list of installed tools | **Keep as reference** | Useful for T10 and T13 on Windows. Low value otherwise |
| Reverse-engineering landscape survey | Community tools as of September 2026 | **Drop** | Superseded by rival-projects.md. Its headline claim, that no decompilation exists, is no longer true |
| Prior-art, oracle-capture, coverage-tool, graphics-wrapper and tooling-cart research | Surveys behind OpenSpore's design choices | **Drop** | They argue for the in-process route. One idea is worth keeping: OpenLoco's headless run compared bit for bit against a stored state, in CI |
| Decision records, specs, glossary, loop design | The replacement loop on paper | **Drop** | Describes a plan Spode does not follow. The one record with lasting facts (runs and levers) is kept with the harness |
| Build system and build scripts | CMake for the two DLLs, reproducible-build check | **Drop** | Nothing to build |
| Vendored libraries and SDK binaries | Detours, a test framework, prebuilt SDK libraries | **Drop** | All available upstream |
| Official game manuals (PDF) | Copies of EA's manuals | **Drop** | EA documents. Not copied anywhere |
| Agent rules, skills and settings | OpenSpore's own agent setup | **Drop** | Spode has its own |
| Spike logs | Per-run logs of the measurements | **Drop**, except the comparison summaries | The write-ups carry the results |

## Reasons for doubt

- **The Ghidra project is incomplete.** It holds about 58,200 functions. T18 counted about 88,000
  and T4 expects about 90,000. Every count OpenSpore built on that list (coverage percentages, the
  subsystem cut, the call graph) undercounts. T4 needs a function-discovery pass that OpenSpore
  never did, plus class and vtable tables, which OpenSpore did not export.
- **One stage, short runs, no player actions.** The repeatability result is for an idle Space
  stage. The attempt to start a flight failed, so no run exercised the simulation hard.
- **The floating-point finding is unmeasured.** OpenSpore concluded that the live precision
  setting "must be measured" and then did not measure it.
- **Addresses move.** The executable is relocated at load and the base changed between boots.
  Any address taken from the private notes has to be rebased.
- **Native Windows only.** Nothing was run under Wine. The mod loader was not loaded under Wine in
  T6 either.
- **A wrong number already slipped through once.** Its own research quoted a 30 fps cap from a
  wiki; the spike measured 16 ms. Treat the unmeasured claims in the kept research the same way.

## Licensing

OpenSpore has no license file and its repository is private. It is the operator's own work, so the
operator can release any of it under GPL-3.0. The kept code links against the Spore ModAPI SDK,
whose headers carry GPL-3.0-or-later notices, which is compatible with Spode. Nothing from
OpenSpore is copied into this repository by T2.

## Leftovers on the PC

These sit outside the OpenSpore folder. They are listed here so that deleting the folder does not
leave them forgotten. T2 changed none of them.

| Leftover | Recommendation |
| --- | --- |
| OpenSpore's resident DLL, still installed in the game's mod-loader folder | Remove before T10. Until then every native Windows launch of the game loads OpenSpore's detours, which would taint runtime probes |
| OpenSpore's run folders inside the game install (draw logs, swap copies) | Delete with the DLL |
| The built Ghidra project and its exports | Keep until T4 has produced its own |
| The unpacked game data used for the gameplay tables | Delete; it can be regenerated in seconds |
| The pristine copy of the Space-stage saved game | Keep. It is the operator's save and the only input that reproduces the measurements |

## Marked for deletion

The whole OpenSpore folder, once the operator agrees. Its GitHub repository is a separate decision:
archiving it rather than deleting it would keep the history at no cost.
