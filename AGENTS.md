# Agent rules for Spode

Spode is an open-source reimplementation of Spore (2008). This repository is **public**. These rules are short on purpose. Do not add rules, notes files or process docs; propose changes to this file in a PR, which needs operator approval.

## Finding and claiming work

- Work comes from [GitHub issues](https://github.com/jatassi/Spode/issues). `T<n>` issues are tasks; `Q<n>` issues are operator decisions, which agents never take.
- Take only issues that are open, labeled `type:task`, not labeled `status:in-progress`, and whose blocked-by issues are all closed.
- Claim before working: add the `status:in-progress` label and post a comment saying you are starting. A claim with no pushes for a day lapses; anyone may remove the label and take the issue.

## Branches and pull requests

- One issue, one branch at a time, named `claude/T<n>-short-name`.
- The PR title starts with the issue key (`T7: ...`). The body says `Closes #<n>`.
- Large work is a sequence of PRs on the same issue: each says `Refs #<n>`, only the last says `Closes #<n>`.
- Keep PRs small. The guard warns above 400 changed lines and fails above 800, not counting files marked `linguist-generated` in `.gitattributes`, lockfiles and `tests/fixtures/`. The reviewer may add `large-pr-ok` with a one-line reason in a PR comment (for example a vendored library).
- Squash merge only. Agents may merge to `main` without the operator once CI is green and the review below approves.
- `main` stays green. If `main` breaks, revert the offending PR first, then fix forward.

## Review

- Every PR is reviewed before merge by a different agent with fresh context: a new session that did not write the code and reads only the issue, the diff and this file.
- The reviewer posts a PR comment starting `Fresh-context review: approve` or `Fresh-context review: changes requested`, with reasons. Merge only after an approve on the latest commit.
- Reviewers check behavior against the issue's "Done when", not just style. Reject invented logic, guessed types and tests that assert nothing.

## Follow-up work

File a new issue only if all three hold: it is outside the current issue's "Done when", a planned milestone or gate needs it, and no open issue covers it (search first). Label it `agent-filed` and add blocked-by links. A small fix (under about 50 lines, same lane) is done in its own PR that refs the current issue, with no new issue.

## Protected paths

These need the operator's approval, given by the `operator-approved` label, which only the operator adds:

- `.github/`, `tools/guard/`, `gates/`, `AGENTS.md`, `CLAUDE.md`, `LICENSE`

Never change code and the gate that judges it in the same PR. Never weaken, skip or special-case a test or gate to get green.

## Nothing private in this repository

The guard blocks these, and so must you:

- Any EA file or file derived from one: game binaries, packages, models, textures, audio, saves, creations, frames or audio captured from the original game.
- Matching decomp source, disassembly, Ghidra exports, oracle tapes and golden recordings.
- Local paths, machine names, credentials and tokens.

Where private material lives instead:

| Material | Location |
| --- | --- |
| Matching decomp, disassembly, Ghidra exports, small tapes and goldens | The private repository `jatassi/spode-private` |
| The game install and large oracle recordings | The operator's PC, outside any repository |
| Mid-size recordings passed between cloud sessions | The project's private shared files |

Hashes of EA files are fine to commit (`tools/guard/ea-sha256.txt`).

## Machines

- Work that needs the game, Windows, a GPU or Ghidra runs on the operator's PC through a Remote Control session. There is no self-hosted runner, and there must not be one while this repository is public.
- Everything else runs in cloud sessions and GitHub-hosted Actions.

## Code

- C++ for the runtime. Strict IEEE math, no fast-math.
- Bit-exact parity with the original comes before any change in behavior.
- Throw away bad generated code rather than repairing it.
