#!/usr/bin/env python3
"""Checks creator-list.py's rules on a small hand-made graph.

    test_creator_list.py <path to creator-list.py>

The addresses, names and edges below are invented for the test; none come from the game.
"""
import importlib.util, sys

spec = importlib.util.spec_from_file_location("creator_list", sys.argv[1])
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)

# Functions are 32 bytes long and 0x40 apart unless noted.
SEED_A, SEED_B = 0x1000, 0x1040         # Editors::Thing::A and ::B, both in table 0x9000
CONSTRUCTOR = 0x1080                    # loads table 0x9000
BETWEEN = 0x10C0                        # nothing leads to it; lies before SEED_C
SEED_C = 0x1100
PRIVATE = 0x5000                        # only SEED_A calls it
PRIVATE_LEAF = 0x5040                   # only PRIVATE calls it
SHARED = 0x6000                         # SEED_A and OTHER call it
SHARED_LEAF = 0x6040                    # SHARED calls it and it calls SHARED back
LIBRARY = 0x7000                        # SHARED calls it; tagged zlib
BEHIND_LIBRARY = 0x7040                 # only LIBRARY calls it
OTHER = 0x8000                          # App::Other::Run
FROM_DATA = 0x8040                      # only SEED_B holds it, but data does too
VIRTUAL = 0x8080                        # only in table 0x9100, which only CONSTRUCTOR loads
NAMED_GAP = 0x2000, 0x2040, 0x2080      # seed, App::Other::Mid, seed: the gap is refused
WIDE_GAP = 0x3000, 0x3040, 0x3080, 0x30C0   # seed, two unnamed, seed: wider than --gap 1

size = dict.fromkeys(
    (SEED_A, SEED_B, CONSTRUCTOR, BETWEEN, SEED_C, PRIVATE, PRIVATE_LEAF, SHARED, SHARED_LEAF,
     LIBRARY, BEHIND_LIBRARY, OTHER, FROM_DATA, VIRTUAL) + NAMED_GAP + WIDE_GAP, 32)
names = {SEED_A: "Editors::Thing::A", SEED_B: "Editors::Thing::B", SEED_C: "Editor_Save",
         OTHER: "App::Other::Run", NAMED_GAP[0]: "Palettes::P::A", NAMED_GAP[1]: "App::Other::Mid",
         NAMED_GAP[2]: "Palettes::P::B", WIDE_GAP[0]: "Skinner::S::A", WIDE_GAP[3]: "Skinner::S::B"}
leads = {SEED_A: {PRIVATE, SHARED}, PRIVATE: {PRIVATE_LEAF}, SHARED: {SHARED_LEAF, LIBRARY},
         SHARED_LEAF: {SHARED}, LIBRARY: {BEHIND_LIBRARY}, OTHER: {SHARED}, SEED_B: {FROM_DATA}}
loads = {CONSTRUCTOR: {0x9000, 0x9100}}
tables = {0x9000: {SEED_A, SEED_B, OTHER}, 0x9100: {VIRTUAL}}
graph = tool.Graph(size, names, {LIBRARY: "zlib"}, leads, loads, tables, unowned={FROM_DATA})
seeds = {a for a, name in names.items() if tool.is_seed(name)}

assert seeds == set(names) - {OTHER, NAMED_GAP[1]}, seeds
assert not tool.is_seed("Simulator::cGameModeManager::SubmitEditorRequest")
assert not tool.is_seed("GetTerrainEditor")

own, creator_tables = tool.creator_code(graph, seeds, gap=1)
assert creator_tables == {0x9000: "seeds", 0x9100: "loaded"}, creator_tables
expected = dict.fromkeys(seeds, "seed")
expected.update({CONSTRUCTOR: "loader", BETWEEN: "span", PRIVATE: "only", PRIVATE_LEAF: "only",
                 VIRTUAL: "only"})
assert own == expected, {hex(a): own.get(a) for a in own.keys() ^ expected.keys()}

# With a wider gap the two unnamed functions join; the named one still refuses its gap.
wider, _ = tool.creator_code(graph, seeds, gap=2)
assert wider.keys() - own.keys() == set(WIDE_GAP[1:3]), wider.keys() - own.keys()

depth = tool.reach(graph, own)
needs = {a: d for a, d in depth.items() if a not in own}
# OTHER is in a creator table, so the creator leads to it. Library code is not entered.
assert needs == {SHARED: 1, FROM_DATA: 1, OTHER: 1, SHARED_LEAF: 2}, needs

place = tool.places(graph, depth.keys())
assert place[PRIVATE_LEAF] == 0 and place[PRIVATE] == 1
assert place[SHARED] == place[SHARED_LEAF] == 0      # a cycle shares a place
assert place[OTHER] == 1 and place[SEED_A] == 2
assert place[CONSTRUCTOR] == 3                       # through the table: SEED_A, SEED_B, OTHER

unit = tool.units(graph, place, run=64)
assert unit[SEED_A] == unit[SEED_C] != unit[PRIVATE] == unit[PRIVATE_LEAF]
# The ends of the two refused gaps stand alone: an untagged function is 96 bytes of distance.
assert len({unit[a] for a in (NAMED_GAP[0], NAMED_GAP[2], WIDE_GAP[0], WIDE_GAP[3])}) == 4
assert sorted(set(unit.values())) == list(range(8)), sorted(set(unit.values()))
mean = lambda number: sum(place[a] for a in unit if unit[a] == number) / list(unit.values()).count(number)
assert [mean(n) for n in range(8)] == sorted(mean(n) for n in range(8))
print("creator-list rules: ok")
