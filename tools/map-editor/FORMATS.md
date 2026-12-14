# G-Nome map data: what the map editor reads and writes

Everything here was checked against the 1997 data (`G-NOME.BIN` + `G-NOME.000`-`.099`, BIN of the current
Runtime) and the running native build (`[maps]` log lines from `native/mapmod.c`, `GNOME_TRACE_MAPS=1`).
`gamedata.js` implements every format below. All numbers are little-endian.

## The short answer: what is a map?

| Question | Answer | Evidence |
|---|---|---|
| Heightmap? | **None.** The ground is the plane y = 0. | `AddGround`/`RemoveGround` (RENDER.R32) are never called by any of the 2,342 scripts; every placement script calls `SetGravity 0` and puts objects at y = 0 or y = G1846. |
| RW world / BSP file? | **None.** The world is a set of ordinary objects. | No `RpWorld`/BSP stream in any pack; RENDER.R32 builds its scene from `AddObject` calls only. |
| Terrain | Flat 600 x 600 ground tiles, a 2 x 2 pattern of four tile objects per environment, laid between the mission's corners. | Scripts 2418 / 2439 / 2460 / 2481 (desert, ice, green, dark) place OPRT 2414-2417 / 2435-2438 / 2456-2459 / 2477-2480. |
| Textures per tile | One per tile model: `DGRD*`, `IGRD*`, `GGRD*`, `MGRD*` .BMP (128 x 128) | Tile models MPRT 2398/2400 (and the ice/green/dark twins), 6 x 6 quads, texture names in the model. |
| Hills, ridges, rivers, roads, buildings, units | **All placed objects**, from one table per mission. | Table rows below; rivers are class 251 pieces (row 27 of 2-2 River Race moved in the game, see REPORT). |
| Environment (sky, fog, palette) | Table 2512 row chosen per mission. | Script 2514. |
| Waypoints, triggers | Objects too (class 500 triggers, 550-553 markers) plus logic in the mission's scripts. | Catalog 5843 + `G113`-style row lists in mission scripts. |

## G-NOME.BIN

- `+0` signature `37 4C` ("7L", 7th Level).
- `+0x138`: 14 keys of `{u32 offset, u32 size}`.
  - key 0: resource table, 10 bytes per resource: `{u8 type, u8 pack, u32 offset, u32 size}`. 9,440 resources.
  - key 5: the script buffer. Resources of types 13-22 (scripts, strings, ...) live here at `key5.offset + offset`.
  - key 6: default palette.
- Every other resource is `size` bytes at `offset` in `G-NOME.<pack as 3 digits>`.

Types used by maps: 1 bitmap, 2 texture set, 7 MODL, 8 MPRT, 9 OB3D, 10 OPRT, 11 table, 19 script.

## Type 11: tables

60-byte header, then `i32` cells.

| Offset | Meaning |
|---|---|
| +0 | pointer (written by the loader: data = block + 60; a file's value is ignored) |
| +4 | data bytes |
| +8 | set to 1 by the loader (`0x10045A91`) |
| +12 | resource id |
| +16 | dimensions (1-3) |
| +20 | strides, 5 x u32 (2-D: `[cols, 1]`) |
| +40 | sizes, 5 x u32 (2-D: `[rows, cols]`) |

Scripts read them with `TableGet(table, row, col)` and write with `TableSet`.

### Mission placement table (one per mission, 7 columns)

| Col | Meaning |
|---|---|
| 0 | catalog row in table 5843 (what object) |
| 1 | object id; 0 in the file, filled in by script 2523 at run time (`TableSet`) |
| 2 | x (script units; RenderWare units = /100) |
| 3 | z |
| 4 | 1 = placed at height G1846, 0 = on the ground |
| 5 | yaw, 1/100 degree (9000 = 90 degrees; +Z turns towards +X) |
| 6 | 1 = skip (not placed) |

- Row 0 is unused. Row 1 is the player's unit (`G973 = TableGet(L1, 1, 1)`, e.g. script 8737). The camera start
  is chosen separately (`script_2528(row, table)`): in 2-2 River Race the player starts at (-5212, 0, -1025)
  facing (0, -1), not at row 1's (-5250, -1475).
- Mission scripts name rows by number (objectives, waypoint and reinforcement lists such as G113). **Never
  renumber**: delete = set col 6, add = append a row. Script 2527 places later rows during the mission
  (reinforcements).
- Script 2523 places each row through 2039 -> 2040 (kind 1 scenery) / 2041 (kind 2 building) / 2043
  (kind 3 unit): `CopyResource`, `SetProperty(obj, 0, class)`, `AddObject(obj, 0, x, y, z)`, `SetGravity 0`,
  `ObjectYaw`, `UpdatePosOrient`, and `SetProperty(obj, 11, row)`.
- Class-specific placement: 250 (ridges) `SetModelTexture(2482 + environment)`; 251 `SetLevel(-50)`;
  570 `SetLevel(-25)`; 252 offset 600 along its yaw (script 2524).
- Collision cells: table 427 (26 x 26 cells of 1200 units, offset +15600). Script 431 computes an object's
  cells from its row (cols 2-3), 432 adds, 433 removes, 428(obj, class) computes the flag and calls 432.
  G1848 = the running mission's table.

### Missions (found automatically: every script calling `script_2515` + `script_2523` with constants)

Each mission's start script is table id + 1 and runs `script_2515(x1, x0, z1, z0)` (play-area corners, stored
in G1833-G1836) then `script_2523(mission, table, environment)`.

| Mission | Table | Env | | Mission | Table | Env |
|---|---|---|---|---|---|---|
| 0 Pre-Briefing | 8731 | dark | | 12 3-1 | 9035 | green |
| 1 1-1 Renegade Mercs | 8743 | desert | | 13 3-2 | 9064 | green |
| 2 1-2 | 8767 | desert | | 14 3-3 | 9090 | green |
| 3 1-3 | 8796 | desert | | 15 3-4 | 9119 | green |
| 4 1-4 | 8813 | desert | | 16 3-5 | 9140 | green |
| 5 1-5 | 8834 | desert | | 17 4-1 | 9159 | green |
| 6 2-1 | 8869 | ice | | 18 4-2 | 9171 | green |
| 7 2-2 River Race | 8894 | ice | | 19 4-3 | 9202 | dark |
| 8 2-3 | 8922 | ice | | 20 4-4 General Delivery | 9219 | dark |
| 9 2-4 | 8947 | ice | | 21 4-5 | 9235 | dark |
| 10 2-5 | 8976 | ice | | 22 4-6 | 9262 | dark |
| 11 2-6 | 8997 | ice | | | | |

Network maps: 31 (9294, desert), 32 (9324, desert), 33 (9354, desert), 41 (9365, green), 43 (9378, ice),
44 (9400, dark), 45 (9411, green), 46 (9423, ice), 47 (9436, desert), 80 (9389, desert). Table 6984 lists
the campaign (mission, briefing, ..., start script).

### Catalog: table 5843 (197 x 5)

`{OB3D/OPRT resource, init script, kind (1 scenery, 2 building, 3 unit), class, type index}`.
Classes seen: 141-182 units, 211-236 structures, 237 gates, 250 ridges, 251 river / terrain pieces,
252, 253 rocks, 255, 500 triggers, 550-553 markers, 570.

### Environments: table 2512 (16 x 8)

`{backdrop, palette, fog depth, fog r, g, b, environment 0-3, setup script}`; script 2514 picks row G1851.
Background colours (`SetBackgroundColor` in 2514): desert 222,198,148; ice 248,255,249; green 43,105,17;
dark 60,66,56. Palette resources are 236 x RGBX for slots 10-245 (Windows' 20 colours around them).

## OB3D / OPRT objects (types 9, 10)

`"OB3D"`, `u32 count`, then records: `1 {a, b}`, `2 {min f32, max f32, type, value}`, `6 {a, script}`,
`8 {a}`, and last `7 {tag (144), n, props[n]}`. `props[0]` = class, `props[1]` = model (MODL/MPRT id).

## MODL / MPRT models (types 7, 8)

RenderWare RWX script as binary opcodes after an 8-byte header (`gamedata.js` `ARGS` lists the argument count of
each). Used here: `06`/`07` clump begin/end, `34` transform (16 f32, row vectors), `3B` vertex, `3C` vertex
with `12 u v` extras ended by `14`, `39` triangle, `23` quad, `1D` polygon (n indices), `08` colour,
`1C` opacity, `19` flags (8 = double-sided), `2E` texture (u32 has-name, NUL-terminated path padded to 4),
`2D` tag. Indices are 1-based. Units are 1/100 of the script units.

## Textures and bitmaps (types 2, 1)

- Type 2 = records `{u32 61, u32 size (from this field to the record end), u32 path length, path, bitmap}`.
  RENDER.R32 loads the type 2 resource right after a model (id + 1) first; a name may exist elsewhere with a
  different picture.
- Type 1 bitmap: `{u32 width, u32 height, u32 flags, ...}` 24-byte header, then either RLE rows
  (flags & 0x80: u16 row offsets, then `c < 0x80` = run of one byte, else literal run of `0xFF - c` bytes, or
  `FF n` for n) or packed DIB rows (bottom first, padded to 4) in blocks `{u16 method|size}`: method 0 raw,
  0x4000 / 0x6000 / 0x8000 LZW with 10 / 11 / 12-bit codes, 0xE000 end. Palette index 0 is transparent.

## Map mod file (what the editor saves)

The mission's placement table in exactly the layout above, saved as
`GNome Data\Maps\Replace\<table id> <any name>.table` (or in any folder under `GNome Data\Maps`, e.g. a Mod
browser install). The editor writes 0 into +0 and col 1. The game:

1. at load (RTLIB32 `ResLoadResource` 0x10045893) swaps the table for the file, after checking the id, the
   dimensions and that the sizes match the length;
2. while a single-player mission runs, applies moves, turns and removals at once (RENDER SetPosition,
   ObjectYaw, UpdatePosOrient, ObjectSetState; footprint hotspots and collision cells moved with them).
   Added rows and a changed object type appear when the mission next starts.
