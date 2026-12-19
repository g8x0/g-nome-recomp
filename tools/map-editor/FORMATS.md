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
| Hills, ridges, rivers, roads, buildings, units | **All placed objects**, from one table per mission. | Table rows below; rivers are class 251 pieces (row 27 of 2-2 River Race, a river piece, was moved in the running game as a test). |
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
Type index (column 4) 5-8 marks terrain made for one environment (desert, ice, green, dark): its textures use
that environment's own palette slots 186-245 (slots 10-185 are the same in all four palettes, and vehicles and
buildings use only those). On a map of another environment those 60 colours are different ones, so a desert
rock on an ice map comes out in the wrong colours. Twins: river pieces desert 37-45, ice 46-54, green 165-173,
dark 174-182 (same nine shapes in the same order); rocks desert 88-95, ice 96-103, green 183-190, dark 191-196;
trees desert 55-62, ice 63-67, green 68-71 (none for dark); mesas desert 72-75, green 76-79, ice 80-83, dark
84-87. Ridges (class 250) have no type: script 2523 gives them the rock texture 2482 + environment.

### Environments: table 2512 (16 x 8)

`{backdrop, palette, fog depth, fog r, g, b, environment 0-3, setup script}`; script 2514 picks row G1851.
Script 2513(row) sets G1851; the mission's `script_2523(table, ?, environment)` places the objects and at its
end (2538 → 2514) sets the sky picture, palette, fog, background colour and the ground tiles of row G1851.
Rows 0-3 desert, 4-7 ice, 8-11 green, 12-15 dark (rows 1, 7, 11 and 15 repeat a sky of their group).
The ground is not a map: scripts 2418 / 2439 / 2460 / 2481 lay one environment's four 600-unit tiles as the
same 2 x 2 pattern over the whole play area (only at ground detail above 1). There is no height field: the
ground is flat, hills are ridge and mesa objects.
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

## New multiplayer map (what "Save as new map" writes)

A folder `GNome Data\Maps\<name>\` (any folder under `Maps`, 8 deep; a Mod browser `maps` mod installs into
`Maps\<id>`) holding:

- `map.table`: a placement table in the layout above (2-D, 7 columns), with at least as many rows as the base
  mission's table, because the base mission's scripts use rows by number.
- `map.json`:

```json
{ "format": 1, "name": "Frozen Arena", "description": "One line players see on the setup screen",
  "author": "...", "base": 43, "env": 1, "corners": [-12000, 12000, -12000, 12000], "version": "1.0.3",
  "look": 4, "units": [ ... ] }
```

  - `base`: the network mission whose scripts are the rules: 43 Hell on Ice, 80 Desert Fury, 45 Fields of Fire,
    46 Fog of War (deathmatch); 41 Last Defense, 44 RedHot Bottleneck, 47 King of the Hill (team). Required.
  - `corners`: the play area `[x0, x1, z0, z1]`, given to `script_2515`; each side 1,200 to 60,000 units. Required.
  - `name`, `description`: the setup screen's list row and description ("New map" if no name).
  - `author`, `env` (the base map's environment, for the editor), `format` and `version`: the editor's. Each
    save of a new map raises the last number of `version` (1.0.0, 1.0.1, ...).
  - `look`, `units`: as for a map mod (next section).
- `thumbnail.png`: the editor's picture of the map (the game does not read it).

The game (`native/mapmod.c`) lists each new map under its base's list on the network setup screen, which
shows eight rows and scrolls: up to 32 new maps (35 deathmatch or 36 team rows; one is kept for "Missing map").
A network game names objects by row in ONE byte, so when a map has more than 256 rows the game moves added
objects that can be hit or that move (units, buildings) below row 256, trading rows with added ground decals,
rocks, trees, triggers or markers, which never appear in a network message; every copy does the same. The host
sends the map as the mission number `0x40000000 | base slot << 24 | 24 bits of FNV-1a over map.json + map.table`,
so any change to either file is a new version. A joiner without that exact map sees "Missing map" and a window
at LAUNCH, and plays the base mission's own layout. A map that fails a check is skipped and the log says why
(`[maps] new map ... not used: ...`). A folder holding a file named `disabled` is skipped.

Every save keeps the previous version in `Maps\Backups\<name>\` (for a map mod: `Maps\Backups\<table>\`): the
editor's History. The game never reads `Backups`.

## Map settings (look, sides and orders)

What a table has no column for. A map mod keeps them in a JSON file with the same name as its table
(`Replace\8743 1-1 Renegade Mercs.json` next to `Replace\8743 1-1 Renegade Mercs.table`); a new map in its
`map.json` (so they are part of the map's version check). Every key is optional; the editor writes only what
differs from the game.

```json
{ "look": 4,
  "units": [ { "row": 76, "side": "enemy", "do": "hunt" },
             { "row": 77, "side": "enemy", "do": "patrol", "radius": 1500, "path": [78, 79] },
             { "row": 80, "side": "neutral" } ] }
```

- `look`: a row of table 2512 (0-15). native/mapmod.c runs `script_2513(look)` when the mission's 2523 starts
  and gives 2523 that row's environment, so the sky, palette, fog, ground tiles and ridge rock all change.
- `units[].row`: a placement-table row with a unit, turret or building (catalog kind 3, class below 240).
- `side`: `enemy`, `friendly` or `neutral`. Applied with the game's own `script_2094(unit, side, team, pilot)`
  after the mission's setup: enemy = the mission's enemy team (the commonest team among its computer units
  that does not share the player's IFF code); friendly = the player's side and team; neutral = IFF code 0,
  which script 2080 never treats as hostile. Network games: enemy = team 6 (fights every player), friendly
  counts as neutral (players have no one side). `team1`-`team4` (network maps): that team's side and IFF code
  (`script_2094(unit, t, t, pilot)`; players get `G1225[team]` the same way, script 5939), for team games with
  **Team Play** on. While a team map's player comes back (5948, which picks `G748[Random(0, 7)]`), `G748` holds
  only the places of his team, by slot parity (team 1 the even slots, team 2 the odd ones: the first places
  follow the player's number, 9358, as the default teams do, 5954).
- `respawn` (network maps, 5-600 seconds): when the unit is destroyed, it comes back after that many seconds
  at its row, as **HAWC Regeneration** brings back empty HAWCs (5949): `script_2527(row, table, 0,0,0,0, 2, 1)`,
  the same side and team, `TableSet(table, unit, row, 1)`, `script_2085`, and on the host 5958 and its orders.
  Every copy does it, as every copy runs 5949.
- `core: true` (team sides): when it is destroyed, its team loses and the others win, as King of the Hill
  ends: `script_5991(team, 0)` on every copy, each deciding by its own player's team.
- `do`: `guard` (task 2024 around where it stands, `radius` default 3000, pop-up turrets 2000),
  `hunt` (2019 attack on the player, re-aimed when the player changes vehicle), `follow` (2018 on the player,
  1000 away), `patrol` (2016 "go to" each `path` row in turn, round and round; between waypoints it runs the
  guard scan 2015 with `radius` and fights what it finds). Pop-up turrets (class 234) are woken the way their
  control building would (as script 2127). Orders run on the host only in a network game, as the game's AI does.
- Turn it off with `GNOME_MAP_UNITS=0`. `GNOME_TRACE_UNITS=76,77` logs those rows every 2 seconds.
