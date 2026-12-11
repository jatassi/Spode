# spode-judge

Compares a candidate run of a tape with the golden of that tape
([golden format](../../docs/golden-format-v0.md)) and says where they first
part. This is the first two layers of the judge: state and graphics commands.
Pictures and audio are not compared here.

```
spode-judge <golden> <candidate>
```

The candidate is a golden file too, written by whatever ran the tape. Its
recorder string is not compared, since a candidate names its own recorder.
What the two recorders must agree on is what is compared: the state hash
names, the hash functions, and the layout of each function's input and output
bytes.

## What is compared

| Layer | Records | Reported |
| --- | --- | --- |
| state | the state hashes of every `TICK` | the first tick and hash that differ |
| commands | the `FRAME` of every tick | the first tick that differs, and the first field of it |
| calls | the `CALL` records of every tick, in order | the first call that differs: its tick, its position in the tick, the function, and whether the function, the input or the output differs |

- The two tapes must be byte-equal. Otherwise the runs are not comparable.
- A layer is compared when both sides recorded it: both have state hashes,
  both have a `FRAME` in some tick, both have a `CALL` in some tick. A layer
  only one side recorded is skipped and reported as skipped.
- When both sides have state hashes, their names must be equal, or the runs
  are not comparable.
- When commands are compared, a tick where only one side has a `FRAME` is a
  difference.
- Calls are matched by function name, so the two function tables may differ.

The verdict names the first divergent tick, which is the earlier of the state
and command differences. The calls line then narrows it down to a function.
Both files hold every record, so the first differing call is found by reading
them in order, and no run is repeated. Function records can differ before any
hash does, or when no hash does; the calls line reports its own tick, and the
verdict then says the runs diverged in function records only.

## Output

```
state: first difference at tick 3: "rng" (hash 0) golden 0x0000000000000067 candidate 0x0000000000000abc
commands: first difference at tick 4: draws golden 5 candidate 6
calls: first difference at tick 3, call 1: "beta" output differs at byte 0 (golden 4 bytes, candidate 4 bytes)
verdict: diverged, first at tick 3
```

| Exit code | Meaning |
| --- | --- |
| 0 | Every compared layer matches. |
| 1 | A difference was found. |
| 2 | A file is not a valid golden, the runs are not comparable, or no layer is recorded on both sides. |

Recorded goldens are private material and never go in this repository; the
tests build goldens in code.
