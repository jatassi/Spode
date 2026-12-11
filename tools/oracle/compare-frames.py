#!/usr/bin/env python3
"""Compares two per-frame hash logs written by harness/d3d9hash.

usage: compare-frames.py <frames.log> <frames.log> [--frames N] [--list N]
Prints, for each hash and count, how many frames differ, the first frame that differs and the
runs of consecutive differing frames. --frames compares only the first N frames, for example
the length of the tape. --list sets how many runs are printed (default 10).
Exits 1 if any frame differs.
"""
import sys

COLUMNS = ("calls", "draws", "other", "writes", "bytes", "shape_hash", "call_hash", "data_hash")


def read(path):
    frames = []
    for line in open(path):
        if line.startswith("#") or not line.strip():
            continue
        frames.append(dict(zip(COLUMNS, line.split()[1:])))
    return frames


def runs(flags):
    """Yields (first, last) for each run of consecutive true flags."""
    start = None
    for i, flag in enumerate(list(flags) + [False]):
        if flag and start is None:
            start = i
        elif not flag and start is not None:
            yield start, i - 1
            start = None


def option(name, default):
    return int(sys.argv[sys.argv.index(name) + 1]) if name in sys.argv else default


def main():
    paths = [a for i, a in enumerate(sys.argv[1:], 1) if not a.startswith("--") and not sys.argv[i - 1].startswith("--")]
    if len(paths) != 2:
        sys.exit(__doc__)
    a, b = read(paths[0]), read(paths[1])
    n = min(len(a), len(b), option("--frames", len(a)))
    if n == 0:
        sys.exit("a log has no frames")
    limit = option("--list", 10)
    print(f"frames: {len(a)} and {len(b)}; comparing the first {n}")
    any_differ = False
    for key, label in (("shape_hash", "shape hash"), ("call_hash", "call hash"), ("data_hash", "data hash"),
                       ("calls", "call count"), ("draws", "draw count"), ("writes", "write count")):
        spans = list(runs(a[i][key] != b[i][key] for i in range(n)))
        count = sum(last - first + 1 for first, last in spans)
        any_differ = any_differ or count > 0
        first = f", first at frame {spans[0][0]}" if spans else ""
        print(f"{label}: {count} frames differ ({100 * count / n:.1f}%) in {len(spans)} runs{first}")
        for first_frame, last_frame in spans[:limit]:
            print(f"    frames {first_frame}-{last_frame}")
        if len(spans) > limit:
            print(f"    ... and {len(spans) - limit} more runs")
    return 1 if any_differ else 0


if __name__ == "__main__":
    sys.exit(main())
