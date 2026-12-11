#!/usr/bin/env python3
"""Builds the private SQLite work-graph database from the tables ExportTables.java wrote.

usage: build-db.py <tables folder> <out.sqlite> [--exe <SporeApp.exe>]

The database is derived from the game executable. Keep it out of the public repository.
Addresses are stored as integers. --exe records the executable's SHA-256 in the meta table.
"""
import csv, hashlib, os, sqlite3, sys

SCHEMA = """
create table meta (key text primary key, value text);
create table functions (
  address integer primary key, size integer, name text,
  source text,      -- DEFAULT (Ghidra's placeholder), ANALYSIS, IMPORTED (Spore-ModAPI symbol map)
  thunk integer, convention text,
  evidence text,    -- analysis, or how DiscoverFunctions.java found it
  kind text);       -- function, eh-unwind, eh-catch, eh-handler
create table calls (caller integer, callee integer, count integer, primary key (caller, callee)) without rowid;
create index calls_callee on calls (callee);
create table import_calls (caller integer, library text, name text, count integer);
create index import_calls_caller on import_calls (caller);
create table classes (type_descriptor integer primary key, mangled text, name text);
create table bases (type_descriptor integer, position integer, base_type_descriptor integer, member_offset integer,
  primary key (type_descriptor, position)) without rowid;
create table vtables (address integer primary key, type_descriptor integer, offset_in_object integer, slots integer,
  kind text);       -- rtti, code-loaded, data-only (see ExportTables.java)
create table vtable_slots (vtable integer, slot integer, target integer, primary key (vtable, slot)) without rowid;
create index vtable_slots_target on vtable_slots (target);
"""
# column -> converter; anything not listed stays text
HEX = {"address", "caller", "callee", "type_descriptor", "base_type_descriptor", "vtable", "target"}
INT = {"size", "thunk", "count", "position", "member_offset", "offset_in_object", "slots", "slot"}

def convert(column, value):
    if value == "":
        return None
    if column in HEX:
        return int(value, 16)
    if column in INT:
        return int(value)
    return value

def load(db, folder, table):
    with open(os.path.join(folder, table + ".tsv"), newline="", encoding="utf-8") as f:
        reader = csv.reader(f, delimiter="\t", quoting=csv.QUOTE_NONE)
        header = next(reader)
        rows = [[convert(c, v) for c, v in zip(header, row)] for row in reader]
    db.executemany(f"insert into {table} ({','.join(header)}) values ({','.join('?' * len(header))})", rows)
    return len(rows)

def main():
    args = [a for a in sys.argv[1:] if a != "--exe"]
    if len(args) < 2:
        raise SystemExit(__doc__)
    folder, out = args[0], args[1]
    if os.path.exists(out):
        os.remove(out)
    db = sqlite3.connect(out)
    db.executescript(SCHEMA)
    for table in ("functions", "calls", "import_calls", "classes", "bases", "vtables", "vtable_slots"):
        db.execute("insert into meta values (?, ?)", (f"rows.{table}", str(load(db, folder, table))))
    if "--exe" in sys.argv and len(args) > 2:
        with open(args[2], "rb") as f:
            db.execute("insert into meta values ('exe.sha256', ?)", (hashlib.sha256(f.read()).hexdigest(),))
    db.commit()
    for key, value in db.execute("select key, value from meta order by key"):
        print(f"{key} = {value}")
    for kind, n in db.execute("select kind, count(*) from functions group by kind order by 2 desc"):
        print(f"functions of kind {kind}: {n}")
    db.close()

if __name__ == "__main__":
    main()
