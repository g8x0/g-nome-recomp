# G-Nome model formats

What the game's 3D data looks like, how a walker (HAWC) is put together, and where its numbers live. Found by
reading the recompiled code (`generated/rtlib32_dll`, `generated/render_r32`) and every resource of
`G-NOME.BIN`, and proven by round trips (`tools/gnome_models.py`, `native/modelimport.c`). Addresses are the
recompiled layout: RTLIB32.DLL 0x10000000, RENDER.R32 0x10100000, RWL20.DLL 0x10400000.

## Engine

RenderWare **2.0** (RWL20.DLL), not the later .dff era: models are **RWX scripts** stored as binary opcodes
instead of text. There are no loose model files; everything is a resource in `G-NOME.BIN` + `G-NOME.###`.

## Resources

- `G-NOME.BIN`: the u32 pair at 0x138 is {offset, size} of the resource table: 9,440 entries of
  `{u16 pack << 8 | type, u32 offset, u32 size}` (10 bytes), data in pack file `G-NOME.<pack>`.
- RTLIB32 keeps the table at resource file +0x19C (pages of 6,500 entries: `page[id / 6500] + (id % 6500) * 10`,
  entry `{u8 type, u8 pack, u32 offset, u32 size}`), looked up by 0x10044D1B (24 call sites). The count at
  +0x458 is 14,940: the 9,440 real entries plus 5,500 spare slots that `CopyResource` fills (the LAB loads
  copies 9441/9442 of the shown unit). The real count is the header copy at +0x2A0+0x13C, / 10.
- **ResLoadResource** 0x10045893, stdcall `(resource file, id, u32 *size)` returns a buffer from 0x1002B72A
  (GlobalAlloc + Lock; freed with 0x1002B6C1). For tables (type 11) it sets `buf[0] = buf + 0x3C`,
  `buf[8] = 1`. Called through the import table by RENDER.R32 and directly (7 calls) inside RTLIB32.

| Type | Tag | What |
|---|---|---|
| 2 | (u32 61) | texture list of a model, always the resource right after it |
| 4 | `FRME` | animation clip |
| 7 / 8 | `MODL` / `MPRT` | model |
| 9 / 10 | `OB3D` / `OPRT` | object definition |
| 11 | | table (unit catalogue 5843, part health, weapons) |
| 13-21 | | script bytecode (see `tools/gnome_script.py`) |

## MODL (types 7 and 8)

`"MODL"`, u32 number of tagged parts, then u32 opcodes each followed by its arguments (floats are f32):

| Op | RWX | Args |
|---|---|---|
| 1A / 1B | ModelBegin / End | |
| 06 / 07 | ClumpBegin / End | |
| 35 / 36 | TransformBegin / End | |
| 34 | Transform | 16 f (row vectors, translation in the last row) |
| 3B | Vertex | x y z |
| 3C ... 12 ... 14 | Vertex with UV | x y z, `12` u v, `14` |
| 39 / 23 / 1D | Triangle / Quad / Polygon | 1-based indices (1D: count + list) |
| 08 / 2C / 1C | Color / Surface / Opacity | r g b / ambient diffuse specular / a |
| 2E | Texture | int (12 = named, 0 = none) + NUL-terminated path padded to 4 |
| 2D | Tag | part number |
| 04, 0D, 0F, 16, 19, 32 | AxisAlignment, GeometrySampling, Hints, LightSampling, MaterialModes (8 = double-sided), TextureModes | |

A transform **before** a ClumpBegin is that clump's joint (relative to its parent); a transform **inside** a
clump before its vertices moves the vertices (1,753 cases). Every face group carries a full surface block in
this order: surface, color, opacity, geometrysampling, lightsampling, [materialmodes], [texturemodes], texture;
a clump starts with hints, then its tag. RENDER.R32 is strict about this: a writer that emitted only changed
values crashed the game, one that keeps this order loads fine. Winding is counter-clockwise like glTF.

Texture paths are `\7thlevel\gnome\src\data\bitmaps\NAME.BMP`; only the name matters, it is matched
(lstrcmpiA) against the names registered from the texture list.

## Texture list (type 2)

Records `{u32 61, u32 size, u32 path_len, path (NUL included), bitmap}`; the next record starts at
`record + 4 + size`. RENDER.R32 0x10103F0B walks the list as u32 words, so **every record is a multiple of 4
bytes**, and 0x101039CF registers each one under the file name after the last `\` (all game names are 8 + 3).
Bitmap: `{w, h, flags (0x80 = RLE, 0x40 ...), x, y, resource id}`, then for RLE a table of h u16 row offsets and
the rows, **bottom row first**. Ops: `00` end of row, `01-7F n v` run of n, `80-FE` `0xFF - c` literals, `FF n`
n literals. ResExpandBitmapRec (RTLIB32 0x100452E3 -> 0x100480D0) ignores the offset table: it reads rows back
to back into a bottom-up DIB and stops at an empty row, so the data must **end with one extra 0** (every game
bitmap does). A list without it corrupts the heap (0xC0000374 shortly after). Pictures 128 x 256 are two square
frames, the team colour variants. **Every picture is 128 wide**: a new texture of 256 x 256 or 16 x 16 in a mod's list is
drawn plain white in both renderers (tested 2026-12-19), so gnome_models.py writes 128 x 128 and puts the
full-size picture in a texture pack (texmod.c names it by the FNV-1a 64 of width, height and the indices, top
row first). Pixels are indices in the game palette (colours 10-185 are the same in every
world; 186-245 change with the terrain).

## FRME (type 4)

`"FRME"`, u32 parts, u32 frames, u32 0, then frames x parts x 12 floats (3 x 3 rotation rows, translation).
Frame f, part k replaces the joint of the clump tagged k + 1. Walk cycles, turret twist and idle are clips.

## OB3D (types 9 and 10)

A list of records: 1 / 6 `{ms, script}` timers, 2 `{min, max, type, id}` level-of-detail band, 8 `{model}`,
7 `{words, n, props}` properties. Vehicles (`props[0]` = class 100) list seven models in props 1-7: high detail
desert / ice / grass, the same three in medium detail, and one far model; prop 8 is the animation count,
prop 39 the LAB copy, 79 / 99 the model and clip RenderToBitmap uses in the LAB.

## How a HAWC is put together

1. The unit catalogue, table 5843 (197 rows of 5 u32): `[object, setup script, 3, kind, index]`; kind 141
   Sentry, 142 Tactical Defense, 143 Heavy Assault, 144 (a fourth walker), 161 ASV, 181 / 182 hover and air.
   `gnome_models.py list --hawcs` prints it.
2. The object (OB3D) picks the model by distance and world colour.
3. The model is a hierarchy of clumps. Tagged clumps (1..N) are the moving parts: hips, legs, feet, torso,
   arms, guns; untagged clumps are fixed pieces of their parent. Example: Darken Sentry 2852, 17 parts; Union
   Sentry 3072, 27 parts.
4. Textures: the next resource (2853 for 2852).
5. The setup script adds the clips (`addAnimation` with FRME ids per level of detail, e.g. 3086-3106 for 3072),
   and the game poses the joints of the tagged clumps from them every frame: walking, turning the torso,
   recoil (which clip drives the torso twist was not traced).

## Where a vehicle's numbers live

Not in the model. Each catalogue row's setup script (e.g. 3119 for the Union Sentry, via 3108) sets them with
properties and helper scripts: `SetProperty 40` (17,000), shields via script 2056 (props 97 / 94 / 134),
energy via 2057 (98 / 95 / 135), 2070 (props 21 / 20), `SetMaxAngularAccel`, `SetMaxAngularVelocity`,
`SetMaxAccel`, speed limits via 2074 (props 28 / 30 / 26 / 25), weapons tables via scripts 1656 / 2305, part
health tables via 2283, `SetModelDimensions` (collision size). The LAB text (name, class, nickname, speed,
shield, energy, height, weight, armament) is `LABTEXT.DAT`, separate from the real numbers. Script mods
(`tools/gnome_script.py`) can change these today.
