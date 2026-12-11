#!/usr/bin/env python3
"""Finishes a library's tags in the work-graph database from where its functions sit.

    tag-span.py <database.sqlite> <SporeApp.exe> [--library havok]

Run it after tag-libraries.py. That script follows direct calls, so it misses virtual functions
and stops at the first function it cannot prove. This one uses what the linker does: it lays a
library's object files down together, so the code between two functions of a library is that
library's too, unless something in it says otherwise. It only adds tags to the one library. It
adds two kinds of evidence to `functions.library_evidence`:

  span     The function lies in a gap between two tagged functions of the library with no
           tagged function between them, and nothing in the gap speaks against it. A gap is
           refused whole when one of its functions has a name from the Spore-ModAPI symbol map
           and is longer than STUB bytes, or leads to code the library should not know. A lead
           is a call or a held function address. A lead is fine when its target
             - is not an ordinary function, is tagged with any library, or is at most STUB bytes;
             - lies in another gap that itself survives (gaps are judged together, to a fixed
               point, because the functions in them call each other);
             - is also a lead of a function that already has this library's tag (the game's
               operator new and delete, for example);
             - is called and held only by this library's functions (see `callers`); or
             - has only leads that are fine by the lines above (a helper; HELPERS is how many
               levels of them are allowed). On Havok these are a handful of small functions
               among the game's code that Havok and the game both call. They are taken to be
               inline functions from Havok's headers whose one kept copy the linker put there;
               that is an inference, and most of the span tags depend on it (see the note).
  callers  Every lead to the function comes from functions of the library, at least one does,
           and nothing without an owner leads to it: no table in the data, no
           exception-handling piece and no code outside a function. Only this library uses it,
           so it is the library's code wherever it sits. Such a function does not bound a gap.

Held addresses come from the executable's relocation table, which lists every absolute address
in the code. Nothing here reads a name, address or number from any other project.
"""
import argparse, bisect, collections, hashlib, sqlite3, struct

STUB = 16
HELPERS = 1


def relocations(exe):
    """Yields (address, value) for every relocated 32-bit address in the image."""
    pe = struct.unpack_from("<I", exe, 0x3C)[0]
    count, optional = struct.unpack_from("<H", exe, pe + 6)[0], struct.unpack_from("<H", exe, pe + 20)[0]
    base = struct.unpack_from("<I", exe, pe + 24 + 28)[0]
    sections = [struct.unpack_from("<IIII", exe, pe + 24 + optional + 40 * i + 8) for i in range(count)]

    def offset(rva):
        for virtual_size, start, raw_size, raw in sections:
            if start <= rva < start + min(virtual_size, raw_size):
                return raw + rva - start
        return None

    rva, size = struct.unpack_from("<II", exe, pe + 24 + 96 + 5 * 8)
    at, end = offset(rva), offset(rva) + size
    while at < end:
        page, block = struct.unpack_from("<II", exe, at)
        if block == 0:
            break
        for (entry,) in struct.iter_unpack("<H", exe[at + 8:at + block]):
            where = offset(page + (entry & 0xFFF))
            if entry >> 12 == 3 and where is not None:      # IMAGE_REL_BASED_HIGHLOW
                yield base + page + (entry & 0xFFF), struct.unpack_from("<I", exe, where)[0]
        at += block


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("database")
    parser.add_argument("exe")
    parser.add_argument("--library", default="havok")
    args = parser.parse_args()
    db = sqlite3.connect(args.database)
    lib = args.library
    with open(args.exe, "rb") as f:
        exe = f.read()
    (expected,) = db.execute("select value from meta where key = 'exe.sha256'").fetchone()
    if hashlib.sha256(exe).hexdigest() != expected:
        raise SystemExit("the executable is not the one the database was built from")

    every = [r[0] for r in db.execute("select address from functions order by 1")]
    size = dict(db.execute("select address, size from functions"))
    functions = [r[0] for r in db.execute("select address from functions where kind='function' order by 1")]
    ordinary = set(functions)
    named = {r[0] for r in db.execute("select address from functions where source = 'IMPORTED'")}
    db.execute("update functions set library = null, library_evidence = null"
               " where library = ? and library_evidence in ('span', 'callers')", (lib,))
    tag = dict(db.execute("select address, library from functions where kind='function' and library is not null"))

    # A lead from an ordinary function goes in `leads`. A lead from anywhere else (data, an
    # exception-handling piece, code that belongs to no function) has no owner to judge, so its
    # target goes in `unowned` and the callers rule leaves it alone.
    leads = collections.defaultdict(set)
    unowned = set()
    for a, b in db.execute("select caller, callee from calls"):
        (leads[a] if a in ordinary else unowned).add(b)
    for where, value in relocations(exe):
        if value not in ordinary:
            continue
        i = bisect.bisect_right(every, where) - 1
        if i >= 0 and where < every[i] + size[every[i]] and every[i] in ordinary:
            leads[every[i]].add(value)
        else:
            unowned.add(value)
    leads = {a: {b for b in bs if b in ordinary and b != a} for a, bs in leads.items()}
    led_by = collections.defaultdict(set)
    for a, bs in leads.items():
        for b in bs:
            led_by[b].add(a)

    why = {}
    refused = []
    changed = True
    while changed:
        changed = False
        mine = {a for a in tag if tag[a] == lib}
        known = set().union(*(leads.get(a, ()) for a in mine))
        # callers
        stack = list(mine)
        while stack:
            for b in leads.get(stack.pop(), ()):
                if b not in tag and b not in unowned and led_by[b] <= mine:
                    tag[b], why[b] = lib, "callers"
                    mine.add(b)
                    stack.append(b)
                    changed = True
        # span
        bounds = [i for i, a in enumerate(functions) if a in tag and why.get(a) != "callers"]
        gaps = [functions[lo + 1:hi] for lo, hi in zip(bounds, bounds[1:])
                if hi - lo > 1 and tag[functions[lo]] == lib and tag[functions[hi]] == lib]
        gaps = [[a for a in gap if a not in tag] for gap in gaps]
        refused = []
        while True:
            inside = {a for gap in gaps for a in gap}

            def fine(b, helpers=HELPERS):
                if b in tag or b in inside or b in known or size[b] <= STUB:
                    return True
                return helpers > 0 and all(fine(c, helpers - 1) for c in leads.get(b, ()))

            def objection(gap):
                for a in gap:
                    if a in named and size[a] > STUB:
                        return a, a
                    for b in leads.get(a, ()):
                        if not fine(b):
                            return a, b
                return None

            verdicts = [(gap, objection(gap)) for gap in gaps]
            refused += [(gap, no) for gap, no in verdicts if no]
            if all(no is None for _, no in verdicts):
                break
            gaps = [gap for gap, no in verdicts if no is None]
        for a in inside:
            tag[a], why[a] = lib, "span"
            changed = True

    db.executemany("update functions set library = ?, library_evidence = ? where address = ?",
                   [(lib, why[a], a) for a in why])
    columns = {r[1] for r in db.execute("pragma table_info(libraries)")}
    for column in ("by_span", "by_callers", "gaps_refused"):
        if column not in columns:
            db.execute(f"alter table libraries add column {column} integer default 0")
    loose = sum(1 for a, b in db.execute("select caller, callee from calls")
                if tag.get(a) == lib and b in ordinary and b not in tag)
    by = collections.Counter(why.values())
    total, total_bytes = db.execute(
        "select count(*), sum(size) from functions where library = ?", (lib,)).fetchone()
    db.execute("update libraries set functions = ?, bytes = ?, by_span = ?, by_callers = ?,"
               " gaps_refused = ?, calls_to_untagged = ? where name = ?",
               (total, total_bytes, by["span"], by["callers"], len(refused), loose, lib))
    db.commit()
    print(f"{lib}: functions={total} bytes={total_bytes} span={by['span']} callers={by['callers']}"
          f" callsToUntagged={loose}")
    for gap, (a, b) in refused:
        print(f"refused gap {gap[0]:#x}..{gap[-1]:#x} ({len(gap)} functions):"
              + (f" {a:#x} has a symbol-map name" if a == b else f" {a:#x} leads to {b:#x}"))
    work = db.execute("select count(*) from work_functions").fetchone()[0]
    print(f"ordinary functions={len(functions)} work={work}")


if __name__ == "__main__":
    main()
