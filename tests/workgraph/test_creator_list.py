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

depth = tool.reach(graph, own, creator_tables)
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

# The distance is from the end of one function to the start of the next, and --run is allowed.
assert len(set(tool.units(graph, {0x1000: 0, 0x1040: 0}, run=32).values())) == 1
assert len(set(tool.units(graph, {0x1000: 0, 0x1040: 0}, run=31).values())) == 2

# SEED_A's unit needs PRIVATE's and SHARED's units, which come earlier: with the order.
needs_of = tool.unit_needs(graph, unit)
assert needs_of[unit[SEED_A], unit[PRIVATE]] == [1, 0], needs_of
assert needs_of[unit[SEED_A], unit[SHARED]] == [1, 0], needs_of
# Numbered the other way round, the same lead goes against the order.
flipped = {a: 7 - n for a, n in unit.items()}
assert tool.unit_needs(graph, flipped)[flipped[SEED_A], flipped[PRIVATE]] == [1, 1]
assert (unit[SHARED], unit[SHARED]) not in needs_of           # inside a unit is not a need


def tables_case(names, tables, loads=(), leads=(), library=(), unowned=(), sizes=()):
    """Functions 1..9 of 32 bytes, 0x1000 apart so that the span rule stays out of it."""
    size = {n * 0x1000: 32 for n in range(1, 10)}
    size.update(sizes)
    g = tool.Graph(size, names, dict(library), dict(leads), dict(loads), tables, set(unowned))
    return tool.creator_code(g, {a for a, name in names.items() if tool.is_seed(name)}, gap=0)


A, B, C, D, E = 0x1000, 0x2000, 0x3000, 0x4000, 0x5000
T, U = 0x9000, 0x9100
seed_names = {A: "Editors::X::A", B: "UI::EditorNamePanel::B"}
assert tool.is_seed("cSkinPainter__ctor") and tool.is_seed("SkinpaintParticleDescription__ctor")
assert tool.is_seed("cSkinnerTexturePainter__ctor") and tool.is_seed("_ZN11PaletteItemC2Ev")
assert tool.is_seed("UI::EditorNamePanel::B") and not tool.is_seed("UI::SpaceGameUI::SetActivePalette")

# A table with as many other names as seeds is not a creator table; one more seed makes it one.
own, found = tables_case({A: "Editors::X::A", C: "App::Y::C"}, {T: {A, C, D}})
assert found == {} and D not in own
own, found = tables_case({**seed_names, C: "App::Y::C"}, {T: {A, B, C, D}})
assert found == {T: "seeds"} and own[D] == "only" and C not in own
# Another name of at most STUB bytes does not count against the table.
own, found = tables_case({A: "Editors::X::A", C: "App::Y::C"}, {T: {A, C, D}}, sizes={C: 16})
assert found == {T: "seeds"} and own[D] == "only"
# A seed of at most STUB bytes, or one that sits in more than SHARED tables, does not count for it.
assert tables_case({A: "Editors::X::A"}, {T: {A, D}}, sizes={A: 16})[1] == {}
many = {T + 16 * n: {A, D} for n in range(tool.SHARED + 1)}
assert tables_case({A: "Editors::X::A"}, many)[1] == {}
assert len(tables_case({A: "Editors::X::A"}, dict(list(many.items())[:tool.SHARED]))[1]) == tool.SHARED

# A table that only creator code loads is a creator table, and its functions are creator code.
own, found = tables_case({A: "Editors::X::A"}, {U: {D}}, loads={A: {U}})
assert found == {U: "loaded"} and own[D] == "only"
# Not when something else loads it too, when it holds another name, or when data refers to it.
assert tables_case({A: "Editors::X::A"}, {U: {D}}, loads={A: {U}, E: {U}})[1] == {}
assert tables_case({A: "Editors::X::A", D: "App::Y::D"}, {U: {D}}, loads={A: {U}})[1] == {}
assert tables_case({A: "Editors::X::A"}, {U: {D}}, loads={A: {U}}, unowned={U})[1] == {}
# A function in a creator table and in another table is not the creator's alone.
own, found = tables_case(seed_names, {T: {A, B, D}, U: {D}})
assert found == {T: "seeds"} and D not in own
# What a creator table holds is needed even when no creator code loads the table.
lone = tool.Graph({n * 0x1000: 32 for n in range(1, 10)}, {**seed_names, C: "App::Y::C"}, {0x7000: "zlib"},
                  {C: {E}, D: {0x6000}}, {C: {T}}, {T: {A, B, C, D, 0x7000}, U: {D}}, set())
own, found = tool.creator_code(lone, {A, B}, gap=0)
assert own == {A: "seed", B: "seed"} and found == {T: "seeds"}
assert tool.reach(lone, own, found) == {A: 0, B: 0, C: 1, D: 1, E: 2, 0x6000: 2}
# Library code and functions with another name do not become loaders or `only`.
own, _ = tables_case({**seed_names, C: "App::Y::C"}, {T: {A, B}}, loads={C: {T}, D: {T}, E: {T}},
                     leads={A: {0x6000, 0x7000}}, library={D: "zlib", 0x6000: "zlib"})
assert own == {A: "seed", B: "seed", E: "loader", 0x7000: "only"}, own

# A function found by `only` does not bound a gap; library code in a gap refuses it.
near = {0x100: 32, 0x140: 32, 0x180: 32}
far = tool.Graph({**near, A: 32}, {A: "Editors::X::A", 0x100: "Editors::X::Near"}, {}, {A: {0x180}},
                 {}, {}, set())
own, _ = tool.creator_code(far, {A, 0x100}, gap=1)
assert own[0x180] == "only" and 0x140 not in own
gap = lambda **more: tool.creator_code(tool.Graph(
    near, {0x100: "Editors::X::A", 0x180: "Editors::X::B"}, more.get("library", {}), {}, {}, {}, set()),
    {0x100, 0x180}, gap=1)[0]
assert gap()[0x140] == "span" and 0x140 not in gap(library={0x140: "zlib"})
print("creator-list rules: ok")
