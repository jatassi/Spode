#!/usr/bin/env python3
"""Lists the editor ("creator") code in the work-graph database, and what that code needs.

    creator-list.py <database.sqlite> <SporeApp.exe> [--gap 32] [--run 1024] [--holdout]

Run it after tag-span.py. It changes the database in place and can be run again. The database is
derived from the game, so it stays private. --holdout changes nothing: it hides half of the
seeds a few times and prints how many the rules find again.

A lead is a call, a held function address, or a loaded table (which leads to every function in
the table). A function becomes creator code by one of these, repeated until nothing changes:

  seed    Its Spore-ModAPI name starts with one of NAMESPACES, or has no namespace, contains
          one of the words in WORDS and none of NOT_WORDS.
  loader  It loads a creator table, as a constructor does, and is neither library code nor a
          function with another name longer than STUB bytes. A table is a creator table when
          it holds more seeds than other named functions (longer than STUB bytes; a seed that
          sits in more than SHARED tables does not count), whoever loads it. It is one too when
          only creator code loads it, it holds no other named function longer than STUB bytes
          and nothing without an owner refers to it.
  only    Every call to it and every use of its address comes from creator code, every table
          that holds it is a creator table (a place in one counts as a lead), there is at
          least one such lead, and nothing
          without an owner leads to it (data outside the tables, an exception-handling piece,
          code outside a function). It is neither library code nor a function with another
          name longer than STUB bytes.
  span    It lies between two creator functions with at most --gap functions between them, none
          of them library code or a function with another name longer than STUB bytes. The
          linker keeps an object file's functions together. Functions found by `only` do not
          bound a gap.

Everything else that creator code leads to, at any distance, is tagged `needs`, and so is
everything else in a creator table, even when no creator code loads that table. Library code is
not followed. Each tagged function gets a place in the dependency order: 0 for a function that
leads to no other tagged function, otherwise one more than the highest place it leads to.
Functions that lead to each other in a cycle share a place. A unit is a run of tagged functions
with at most --run bytes between neighbors. Units are numbered by the mean place of their
functions; units lead to each other in cycles, so that order is only approximate, and
`creator_unit_needs.against_order` marks the leads that go against it.

Nothing here reads a name, address or number from any project other than Spore-ModAPI.
"""
import argparse, bisect, collections, hashlib, importlib.util, os, random, re, sqlite3

NAMESPACES = ("Editors::", "Palettes::", "Skinner::", "UI::EditorNamePanel::")
WORDS = re.compile("Editor|Palette|SkinPainter|SkinnerTexturePainter|Skinpaint")
NOT_WORDS = re.compile("TerrainEditor")
STUB = 16
SHARED = 16


def is_seed(name):
    if name.startswith(NAMESPACES):
        return True
    return "::" not in name and bool(WORDS.search(name)) and not NOT_WORDS.search(name)


class Graph:
    """The functions and leads the rules read. Addresses are integers.

    size: every ordinary function's size.  names: symbol-map names.  library: library tags.
    leads: function -> functions it calls or holds.  loads: function -> tables it loads.
    tables: table -> functions in it.  unowned: functions and tables that something without an
    owner leads to.
    """

    def __init__(self, size, names, library, leads, loads, tables, unowned):
        self.size, self.names, self.library, self.unowned = size, names, library, unowned
        self.ordinary = sorted(size)
        self.tables = {t: {f for f in fs if f in size} for t, fs in tables.items()}
        self.leads = {a: {b for b in leads.get(a, ()) if b in size and b != a} for a in size}
        self.loads = {a: {t for t in loads.get(a, ()) if t in tables} for a in size}
        self.led_by, self.loaded_by, self.in_tables = (collections.defaultdict(set) for _ in range(3))
        for a, bs in self.leads.items():
            for b in bs:
                self.led_by[b].add(a)
        for a, ts in self.loads.items():
            for t in ts:
                self.loaded_by[t].add(a)
        for t, fs in self.tables.items():
            for f in fs:
                self.in_tables[f].add(t)

    def out(self, a):
        """Everything `a` leads to, tables opened."""
        return self.leads[a].union(*(self.tables[t] for t in self.loads[a]))


def creator_code(g, seeds, gap):
    """Returns ({function: evidence}, {table: evidence}) for the rules in the module text."""
    named = {a for a in g.names if g.size.get(a, 0) > STUB}
    foreign = named - seeds
    counted = {a for a in seeds & named if len(g.in_tables[a]) <= SHARED}
    barred = foreign | set(g.library)
    own = {a: "seed" for a in seeds}
    tables = {t: "seeds" for t, fs in g.tables.items() if len(fs & counted) > len(fs & foreign)}
    changed = True
    while changed:
        changed = False
        for t, fs in g.tables.items():
            if (t not in tables and t not in g.unowned and g.loaded_by[t]
                    and g.loaded_by[t] <= own.keys() and not fs & foreign):
                tables[t] = "loaded"
                changed = True
        for t in tables:
            for a in g.loaded_by[t] - own.keys() - barred:
                own[a] = "loader"
                changed = True
        stack = [b for a in own for b in g.leads[a]] + [f for t in tables for f in g.tables[t]]
        while stack:
            b = stack.pop()
            if (b not in own and b not in barred and b not in g.unowned
                    and g.led_by[b] <= own.keys() and g.in_tables[b] <= tables.keys()):
                own[b] = "only"
                changed = True
                stack.extend(g.leads[b])
        bounds = [i for i, a in enumerate(g.ordinary) if own.get(a, "only") != "only"]
        for lo, hi in zip(bounds, bounds[1:]):
            between = g.ordinary[lo + 1:hi]
            new = [a for a in between if a not in own]
            if new and len(between) <= gap and not barred.intersection(between):
                own.update((a, "span") for a in new)
                changed = True
    return own, tables


def reach(g, own, tables):
    """Returns {function: distance in leads from creator code}; library code is not entered.

    A creator table is the creator's whoever loads it, so its functions are at distance 1.
    """
    depth = dict.fromkeys(own, 0)
    frontier = list(own)
    for t in sorted(tables):
        for b in sorted(g.tables[t]):
            if b not in depth and b not in g.library:
                depth[b] = 1
                frontier.append(b)
    while frontier:
        following = []
        for a in frontier:
            for b in g.out(a):
                if b not in depth and b not in g.library:
                    depth[b] = depth[a] + 1
                    following.append(b)
        frontier = following
    return depth


def places(g, tagged):
    """Returns {function: place in the dependency order}; a cycle's functions share a place."""
    out = {a: [b for b in g.out(a) if b in tagged] for a in tagged}
    index, low, place, stack, on_stack = {}, {}, {}, [], set()
    for root in sorted(tagged):         # Tarjan's algorithm without recursion
        if root in index:
            continue
        work = [(root, iter(out[root]))]
        index[root] = low[root] = len(index)
        stack.append(root)
        on_stack.add(root)
        while work:
            a, rest = work[-1]
            for b in rest:
                if b not in index:
                    index[b] = low[b] = len(index)
                    stack.append(b)
                    on_stack.add(b)
                    work.append((b, iter(out[b])))
                    break
                if b in on_stack:
                    low[a] = min(low[a], index[b])
            else:
                work.pop()
                if work:
                    low[work[-1][0]] = min(low[work[-1][0]], low[a])
                if low[a] == index[a]:
                    cycle = set()
                    while a not in cycle:
                        cycle.add(stack.pop())
                    on_stack -= cycle
                    # Every cycle this one leads to was closed earlier, so its place is known.
                    below = [place[b] for c in cycle for b in out[c] if b not in cycle]
                    place.update(dict.fromkeys(cycle, 1 + max(below, default=-1)))
    return place


def units(g, place, run):
    """Returns {function: unit}; units are numbered from 0 in order of their mean place."""
    groups = []
    for a in sorted(place):
        if groups and a - (groups[-1][-1] + g.size[groups[-1][-1]]) <= run:
            groups[-1].append(a)
        else:
            groups.append([a])
    groups.sort(key=lambda group: (sum(place[a] for a in group) / len(group), group[0]))
    return {a: number for number, group in enumerate(groups) for a in group}


def read(database, exe_path):
    """Builds the Graph from the database and the executable's relocation table."""
    here = os.path.dirname(os.path.abspath(__file__))
    spec = importlib.util.spec_from_file_location("tag_span", os.path.join(here, "tag-span.py"))
    tag_span = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tag_span)
    with open(exe_path, "rb") as f:
        exe = f.read()
    (expected,) = database.execute("select value from meta where key = 'exe.sha256'").fetchone()
    if hashlib.sha256(exe).hexdigest() != expected:
        raise SystemExit("the executable is not the one the database was built from")

    every = [r[0] for r in database.execute("select address from functions order by 1")]
    all_sizes = dict(database.execute("select address, size from functions"))
    size = dict(database.execute("select address, size from functions where kind = 'function'"))
    tables = collections.defaultdict(set)
    for table, target in database.execute("select vtable, target from vtable_slots"):
        tables[table].add(target)
    leads, loads, unowned = collections.defaultdict(set), collections.defaultdict(set), set()
    for a, b in database.execute("select caller, callee from calls"):
        if a in size:
            leads[a].add(b)
        else:
            unowned.add(b)
    starts = sorted(tables)
    slots = dict(database.execute("select address, slots from vtables"))
    for where, value in tag_span.relocations(exe):
        if value not in size and value not in tables:
            continue
        i = bisect.bisect_right(every, where) - 1
        t = bisect.bisect_right(starts, where) - 1
        if i >= 0 and where < every[i] + all_sizes[every[i]] and every[i] in size:
            (leads if value in size else loads)[every[i]].add(value)
        elif t < 0 or where >= starts[t] + 4 * slots[starts[t]]:    # a table's slot has an owner
            unowned.add(value)
    names = dict(database.execute("select address, name from functions where source = 'IMPORTED'"))
    library = dict(database.execute(
        "select address, library from functions where kind = 'function' and library is not null"))
    return Graph(size, names, library, leads, loads, tables, unowned)


def unit_needs(g, unit):
    """Returns {(unit, unit it needs): [leads, 1 if the needed unit has the later number]}."""
    between = collections.Counter(
        (unit[a], unit[b]) for a in unit for b in g.out(a) if b in unit and unit[b] != unit[a])
    return {(u, v): [n, int(v > u)] for (u, v), n in between.items()}


def holdout(g, seeds, gap, trials=4):
    """Hides half of the seeds and reports how many come back, and how many other names do."""
    named = {a for a in g.names if g.size.get(a, 0) > STUB}
    rng = random.Random(1)
    if not seeds & named:
        raise SystemExit("no seeds")
    for limit in sorted({0, 8, 16, gap, 64, 128}):
        found = hidden = others = 0
        for _ in range(trials):
            held = {a for a in sorted(seeds & named) if rng.random() < 0.5}
            # Hidden seeds and other names lose their names, so nothing bars a gap or a table.
            blind = Graph(g.size, {a: g.names[a] for a in seeds - held}, g.library,
                          g.leads, g.loads, g.tables, g.unowned)
            own, _ = creator_code(blind, seeds - held, limit)
            hidden += len(held)
            found += len(held & own.keys())
            others += len((named - seeds) & own.keys())
        print(f"gap={limit}: hidden seeds found again {found}/{hidden} ({found / hidden:.0%}),"
              f" other named functions taken {others}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("database")
    parser.add_argument("exe")
    parser.add_argument("--gap", type=int, default=32)
    parser.add_argument("--run", type=int, default=1024)
    parser.add_argument("--holdout", action="store_true")
    args = parser.parse_args()
    db = sqlite3.connect(args.database)
    g = read(db, args.exe)
    seeds = {a for a, name in g.names.items() if a in g.size and a not in g.library and is_seed(name)}
    if args.holdout:
        return holdout(g, seeds, args.gap)

    own, tables = creator_code(g, seeds, args.gap)
    depth = reach(g, own, tables)
    place = places(g, depth.keys())
    unit = units(g, place, args.run)

    have = {r[1] for r in db.execute("pragma table_info(functions)")}
    columns = ("creator", "creator_evidence", "creator_depth", "creator_place", "creator_unit")
    for column in columns:
        if column not in have:
            kind = "text" if column in columns[:2] else "integer"
            db.execute(f"alter table functions add column {column} {kind}")
    db.execute("update functions set " + ", ".join(f"{c} = null" for c in columns))
    db.executemany(
        "update functions set creator = ?, creator_evidence = ?, creator_depth = ?,"
        " creator_place = ?, creator_unit = ? where address = ?",
        [("creator" if a in own else "needs", own.get(a), depth[a], place[a], unit[a], a) for a in depth])
    db.executescript("""
        drop table if exists creator_tables; drop table if exists creator_units;
        drop table if exists creator_unit_needs;
        create table creator_tables (vtable integer primary key, evidence text);
        create table creator_units (unit integer primary key, first integer, last integer,
          functions integer, creator_functions integer, bytes integer, mean_place real);
        create table creator_unit_needs (unit integer, needs integer, leads integer,
          against_order integer, primary key (unit, needs)) without rowid;
        insert into creator_units
          select creator_unit, min(address), max(address), count(*), sum(creator = 'creator'),
                 sum(size), avg(creator_place)
          from functions where creator is not null group by 1;""")
    db.executemany("insert into creator_tables values (?, ?)", sorted(tables.items()))
    between = unit_needs(g, unit)
    db.executemany("insert into creator_unit_needs values (?, ?, ?, ?)",
                   [(u, v, n, against) for (u, v), (n, against) in sorted(between.items())])
    db.commit()

    by = collections.Counter(own.values())
    total = lambda role: sum(g.size[a] for a in depth if (a in own) == (role == "creator"))
    print(f"creator: functions={len(own)} bytes={total('creator')} seed={by['seed']}"
          f" loader={by['loader']} only={by['only']} span={by['span']} tables={len(tables)}")
    print(f"needs: functions={len(depth) - len(own)} bytes={total('needs')}"
          f" farthest={max(depth.values())}")
    into = collections.Counter(g.library[b] for a in depth for b in g.out(a) if b in g.library)
    print("leads into libraries: " + " ".join(f"{k}={v}" for k, v in sorted(into.items())))
    cycles = collections.Counter(place.values())
    against = sum(n for n, against in between.values() if against)
    print(f"order: places={len(cycles)} at-place-0={cycles[0]} units={len(set(unit.values()))}"
          f" unit-leads={sum(n for n, _ in between.values())} against-order={against}")


if __name__ == "__main__":
    main()
