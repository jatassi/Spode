# SPUI: the game's UI layouts

An SPUI file (resource type `0x250FE9A2`) is the layout of one screen or one piece of a screen: its windows, buttons, texts, the images they draw and the rules that place and animate them. The creator's screens are SPUI files.

Spode reads and writes them with `read_spui()` and `write_spui()` in `src/spode/formats/spui.hpp`. The layout of the file follows [SporeModder FX](https://github.com/emd4600/SporeModder-FX) (GPL-3.0).

## The file

Everything is little-endian.

| Part | Contents |
| --- | --- |
| Header | Mark `0xE3FE3FB8`, 16-bit version (3), then four 16-bit counts: images, atlases, hit masks, objects |
| Images | One resource key each: instance, type, group |
| Atlases | The same. An atlas is an image that holds several pictures |
| Hit masks | A byte (1), width, height, a count, and that many 16-bit values |
| Class IDs | One 32-bit ID per object |
| Blocks | Per object: mark `0x5FF5`, the object's 16-bit index (counted as a reference counts, below), a 16-bit property count whose top bit marks a root, then the properties |
| End | Mark `0x5FF5`, `0xFFFF`, mark `0x1C01C047` |

A property is a 32-bit ID, a 16-bit type code, a 16-bit count and that many values. The file describes itself this far, so reading it needs no table of classes.

| Code | Type | Value |
| --- | --- | --- |
| 2 | bool | one byte |
| 3, 7 | int8, uint8 | one byte |
| 5, 9 | int32, uint32 | four bytes. Colors, flags and IDs are uint32 |
| 11 | float | four bytes |
| 15 | point | two int32 |
| 16 | rect | four floats |
| 17 | vector2 | two floats |
| 18 | text | a 16-bit length and UTF-16 text, or length `0xFFFF` and a table ID and instance ID to look the text up |
| 19 | reference | a 16-bit index, or -1 for nothing |
| 20 | struct | a 32-bit field, then per value a 16-bit property count and properties |

A reference counts through the images, then the atlases, then the hit masks, then the objects. References are what make the objects a tree: a window's `Children` property refers to its child windows, and its `WinProcs` to the layout rules and effects attached to it.

## What is not known

- The 32-bit field at the start of a structure property. SporeModder FX writes zero. The game's files hold ten values (`0x02`, `0x10`, `0x1C`, `0x28`, `0x32`, `0x35`, `0x40`, `0x41`, `0x69`, `0x7A`). The reader keeps it as found.
- What the values of a hit mask count.
- Type codes 4, 6, 8, 10 and 12 (16 and 64-bit integers, double) and hit masks stored as a reference to a file are in SporeModder FX but in none of the game's files. The reader rejects them, and versions other than 3.

## Checking

`spode-spui roundtrip <package or directory>...` reads every SPUI file in the packages, writes each back and compares the bytes. On the GOG install (version 3.1.0.29, 82 packages):

```
packages: 82, SPUI files: 748, byte-identical after rewrite: 748
images: 35, atlases: 15489, hit masks: 1860
objects: 93726, roots: 1726, properties: 1183787
RESULT: pass
```

## Dumping a layout

`spode-spui dump <package> <0x instance ID>` prints a layout as a tree. The game's layouts are stored under IDs that are not hashes of their names; SporeModder FX's `reg_file.txt` lists the names. Three that the creator uses, each present in both `Spore_Graphics.package` and `PatchData.package`:

| Layout | Instance ID |
| --- | --- |
| `EditorFrameUI~`, the creator's frame | `0x5B168EB1` |
| `EditorPalettePageArrowsUI~` | `0xB0039D21` |
| `GlobalUICreature~` | `0x5ED10964` |

The dump names classes and properties where SporeModder FX's UI designer files have a name for them, and shows the ID otherwise. The table of names is `src/spode/formats/spui_names.inc`, written by `tools/formats/gen_spui_names.py`.
