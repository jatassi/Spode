#!/usr/bin/env python3
"""Tags library functions in the private work-graph database so they drop out of the work.

    tag-libraries.py <database.sqlite> <tables folder>

The tables folder is the one ExportTables.java and ExportRefs.java wrote. The script adds two
columns to `functions` (`library` and `library_evidence`), a `libraries` table with one row per
library, and a view `work_functions` of the ordinary functions that no library claims. It can be
run again; it clears its own columns first.

How a function comes to belong to a library, in the order tried:

  signature  It refers to a string that only that library has (see LIBRARIES), or, for the
             compiler's run-time, Ghidra's function-ID database named it. Run-time functions
             are tagged this way only; the rules below do not spread from them.
  reached    A function of the library calls it, holds its address, or refers to a table of
             at most TABLE distinct functions that lists it, and it lies within NEAR bytes of a
             function the library already has. Libraries do not call game code directly, and
             the linker keeps a library's functions together, so both must hold. The distance
             is measured from any function the library has, so it can chain outward in steps
             of NEAR; `libraries.span_bytes` records how far each library ended up reaching.
  table      It sits in a table of at most TABLE distinct functions of which at least half
             already belong to one library and none to another, and within NEAR bytes of that
             library. These are virtual functions that nothing calls directly.
  between    It lies in a gap of fewer than WINDOW functions between two functions of the
             library, and everything it calls (possibly nothing) is library code too.

Nothing here reads a name, address or number from any other project.
"""
import argparse, bisect, collections, csv, re, sqlite3

NEAR = 64 * 1024
WINDOW = 8
TABLE = 64

# name: signature strings. All are literals in the libraries' public sources or, for Havok,
# RenderWare and EAText, class, namespace and allocation-tag names.
LIBRARIES = {
    "zlib": r"(deflate|inflate) 1\.\d|incorrect header check|invalid distance too far back"
            r"|invalid block type|need dictionary|incorrect data check",
    "libpng": r"png_|PNG unsigned integer|Not a PNG|MNG features|libpng",
    "libjpeg": r"Bogus (message code|marker length|D[QHA][TC] )|JPEGMEM|Thomas G\. Lane|7-Feb-96",
    "openssl": r"(?<!/)OpenSSL|\.\\crypto\\|\.\\ssl\\",
    "havok": r"^hk[A-Z]\w+$|hk\w+\.(cpp|h|inl)|Havok (libs|Physics|Account)",
    "renderware-audio": r"rw::audio::core::",
    "eatext": r"^EAText/",
    "expat": r"^NMTOKENS$|^IDREFS$",
}
RUNTIME = "msvc-runtime"


def rows(path):
    with open(path, encoding="utf-8", newline="") as f:
        reader = csv.reader(f, delimiter="\t", quoting=csv.QUOTE_NONE)
        next(reader)
        yield from reader


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("database")
    parser.add_argument("tables")
    args = parser.parse_args()
    db = sqlite3.connect(args.database)
    t = args.tables + "/"

    functions = [r[0] for r in db.execute("select address from functions where kind='function' order by 1")]
    place = {a: i for i, a in enumerate(functions)}
    size = dict(db.execute("select address, size from functions"))
    strings = {int(a, 16): text for a, text in rows(t + "strings.tsv")}
    refers = collections.defaultdict(set)
    for f, s in rows(t + "string_refs.tsv"):
        refers[int(f, 16)].add(strings[int(s, 16)])

    # What a function leads to: callees, functions whose address it holds, and the slots of the
    # tables it refers to.
    slots = collections.defaultdict(set)
    for table, target in db.execute("select vtable, target from vtable_slots"):
        slots[table].add(target)
    leads = collections.defaultdict(set)
    for a, b in db.execute("select caller, callee from calls"):
        leads[a].add(b)
    for a, b in rows(t + "pointer_refs.tsv"):
        leads[int(a, 16)].add(int(b, 16))
    for a, table in rows(t + "table_refs.tsv"):
        targets = slots.get(int(table, 16), set())
        if len(targets) <= TABLE:       # a longer run is several tables that could not be split
            leads[int(a, 16)] |= targets
    for a in leads:
        leads[a] = {b for b in leads[a] if b in place and b != a}

    tag, why = {}, {}
    members = collections.defaultdict(list)      # library -> sorted addresses
    far = collections.Counter()                  # library -> leads refused for distance

    def add(a, library, evidence):
        tag[a], why[a] = library, evidence
        bisect.insort(members[library], a)

    def near(a, library):
        m = members[library]
        i = bisect.bisect_left(m, a)
        return any(0 <= j < len(m) and abs(m[j] - a) <= NEAR for j in (i - 1, i))

    for a, name in db.execute(
            "select address, name from functions where kind='function' and source='ANALYSIS'"):
        # Ghidra gives the ANALYSIS source to names from its function-ID database and its
        # demangler; the prefixes keep the compiler's helpers.
        if name.startswith(("__", "`")) or name in ("_atexit", "_onexit"):
            add(a, RUNTIME, "signature")
    for library, signature in LIBRARIES.items():
        rx = re.compile(signature)
        for a in functions:
            if a not in tag and any(rx.search(s) for s in refers.get(a, ())):
                add(a, library, "signature")

    changed = True
    while changed:
        changed = False
        # reached
        stack = [a for a in tag if tag[a] != RUNTIME]
        far.clear()
        while stack:
            a = stack.pop()
            for b in leads.get(a, ()):
                if b in tag:
                    continue
                if near(b, tag[a]):
                    add(b, tag[a], "reached")
                    stack.append(b)
                    changed = True
                else:
                    far[tag[a]] += 1
        # table
        for targets in slots.values():
            owned = [tag[b] for b in targets if b in tag and tag[b] != RUNTIME]
            if len(targets) > TABLE or len(set(owned)) != 1 or 2 * len(owned) < len(targets):
                continue
            library = owned[0]
            for b in targets:
                if b in place and b not in tag and near(b, library):
                    add(b, library, "table")
                    changed = True
        # between
        tagged = [i for i, a in enumerate(functions) if a in tag]
        for k in range(len(tagged) - 1):
            lo, hi = tagged[k], tagged[k + 1]
            library = tag[functions[lo]]
            if hi - lo < 2 or hi - lo > WINDOW or tag[functions[hi]] != library or library == RUNTIME:
                continue
            for i in range(lo + 1, hi):
                a = functions[i]
                if all(b in tag for b in leads.get(a, ())):
                    add(a, library, "between")
                    changed = True

    # Calls from a library's functions to code no library claims: a measure of what is missing
    # or wrong, since a library should call only itself, other libraries and the run-time.
    loose = collections.Counter()
    for a, b in db.execute("select caller, callee from calls"):
        if a in tag and b in place and b not in tag:
            loose[tag[a]] += 1

    columns = {r[1] for r in db.execute("pragma table_info(functions)")}
    for column in ("library", "library_evidence"):
        if column not in columns:
            db.execute(f"alter table functions add column {column} text")
    db.execute("update functions set library = null, library_evidence = null")
    db.executemany("update functions set library = ?, library_evidence = ? where address = ?",
                   [(tag[a], why[a], a) for a in tag])
    db.execute("drop table if exists libraries")
    db.execute("create table libraries (name text primary key, functions integer, bytes integer,"
               " by_signature integer, reached integer, by_table integer, filled_between integer,"
               " leads_refused_as_far integer, calls_to_untagged integer, span_bytes integer)")
    db.execute("drop view if exists work_functions")
    db.execute("create view work_functions as"
               " select * from functions where kind = 'function' and library is null")
    for library in sorted(members):
        m = members[library]
        by = collections.Counter(why[a] for a in m)
        # The span leaves out stray functions more than 16 * NEAR from the rest.
        runs = [[m[0], m[0]]]
        for a in m[1:]:
            if a - runs[-1][1] > 16 * NEAR:
                runs.append([a, a])
            runs[-1][1] = a
        span = max(hi - lo for lo, hi in runs)
        db.execute("insert into libraries values (?,?,?,?,?,?,?,?,?,?)",
                   (library, len(m), sum(size[a] for a in m), by["signature"], by["reached"],
                    by["table"], by["between"], far[library], loose[library], span))
        print(f"{library}: functions={len(m)} bytes={sum(size[a] for a in m)}"
              f" signature={by['signature']} reached={by['reached']} table={by['table']}"
              f" between={by['between']} farLeads={far[library]} callsToUntagged={loose[library]}"
              f" spanBytes={span}")
    db.commit()
    total = len(functions)
    print(f"ordinary functions={total} library={len(tag)} work={total - len(tag)}")


if __name__ == "__main__":
    main()
