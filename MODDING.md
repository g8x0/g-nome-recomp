# Modding G-Nome

G-Nome can draw your own art instead of the 1997 originals:

| What | Replaces | Needs |
|---|---|---|
| **Textures** | the pictures on the 3D world: mechs, terrain, buildings, sky details | Hardware 3D |
| **Models** | the 3D shapes themselves: mechs, vehicles, buildings, trees, rocks | Hardware 3D |
| **2D art** | menus, buttons, the cockpit, HUD panels and gauges, portraits, radar; also **wider-than-4:3 cockpits and HUDs** | either renderer (wider-than-4:3 needs Hardware 3D) |
| **Movies** | the intro and story videos | either renderer |

Everything works the same way: **export** what the game draws, **edit** it at any resolution, **drop** it in a
`Replace` folder. The game picks it up while it runs.

Nothing is changed in the game's files. Delete a file from `Replace` (or turn its pack off in the launcher) and
the original is back.

- [Before you start](#before-you-start)
- [Textures](#textures)
- [Models](#models)
- [2D art: menus, cockpit, HUD](#2d-art-menus-cockpit-hud)
- [Wide-screen cockpits and HUDs](#wide-screen-cockpits-and-huds)
- [Movies](#movies)
- [Making and sharing a pack](#making-and-sharing-a-pack)
- [Troubleshooting](#troubleshooting)
- [Reference: folders, names, switches](#reference)

---

## Before you start

1. For texture and model mods, set **Graphics > 3D renderer** to **Hardware 3D**: they are drawn by the GPU
   renderer, and the Original renderer always shows the 1997 3D. **2D art works with either renderer.** On
   Original, the game's 640x480 picture (its software 3D included) is the background and your pictures are drawn
   over it at your screen's resolution; this switches on when the game starts with at least one picture in
   `Art\Replace` (add the first one, then restart; after that, changes show while you play).
2. Open the **Mods** page. Every mod option is there, plus buttons that open the right folders.
3. All mod folders live in **`GNome Data`**, next to `GNome.exe`:

```
GNome Data\
  Textures\Export\     textures the game drew (when "Export textures" is on)
  Textures\Replace\    your textures
  Models\Export\       models the game drew (when "Export models" is on), one folder per model
  Models\Export\Snapshots\   whole scenes (Ctrl+Shift+E in a mission)
  Models\Replace\      your models
  Art\Export\          2D pictures the game drew (when "Export 2D art" is on)
  Art\Replace\         your 2D pictures
  Movies\              your movies
```

### How things are named

The game's files have no useful names for single pictures or models, so G-Nome names each one by its
**contents**: 16 hexadecimal digits, like `0605C8DADBE2F3A1`, followed by its size for pictures
(`0605C8DADBE2F3A1_128x128.png`).

- The same texture, model or picture has the **same name in every mission, every run, on every PC**.
- Your replacement only has to **start with those 16 digits**. Everything after them is yours:
  `0605C8DADBE2F3A1_128x128.png`, `0605C8DADBE2F3A1 hawc hull 4x.png` and `0605C8DADBE2F3A1-v2.png` all work.
- Inside `Replace` you can use any folders you like (up to 8 deep), so a pack can be organised as
  `Replace\My HD Pack\mechs\...`.
- If two files start with the same 16 digits, the first one found is used and the log says so.

### Changes show up while you play

Save a file into any `Replace` folder (textures, models or 2D art) and the game reloads that folder within half a
second: no restart. Keep the game windowed next to your editor and save.

---

## Textures

**Export.** Mods > *Export textures* on, play the parts of the game you want, then turn it off again (it costs a
little speed). Every texture you saw is in `Textures\Export` as a PNG.

**Edit.** Open one in any editor. Make it as big as you like: 2x, 4x, 8x the original, as long as it keeps the
same shape (a 128x128 texture stays square). Keep the file name's first 16 digits.

- **Holes:** pixels with alpha below 50% are holes (the original used colour 0 for that: windows, fences,
  foliage edges). Keep them where the original has them.
- **Lighting:** don't paint lighting or shadows in that the game didn't have. The game darkens and tints every
  polygon itself (by distance, by light), and applies that to your texture too.
- **Keep the layout:** the game maps the texture with the original's coordinates, so a detail a quarter of the
  way across must stay a quarter of the way across.
- **Format:** PNG is best. JPG, BMP, TIFF and DDS also load: anything Windows can open.

**Use.** Save it into `Textures\Replace` (any folder inside). It appears at once.

**How close is the lighting?** The game lights a polygon by remapping its palette; a replacement gets the same
light as a colour tint per lighting level. A pack of the game's own textures at 4x differs from no pack by about
2 levels in 255 on average.

**Animated textures** (screens, fire, water) are exported one file per frame. Replace each frame you want.

---

## Models

Every 3D object in G-Nome is made of RenderWare *clumps*. A walker is several of them (legs, hips, torso,
arms, weapons) that the game moves separately; a rock or a building is one. **You replace clumps.** Your
replacement moves, turns and animates exactly as the original part did, because the game keeps moving the
original. Only its drawing is swapped.

### Export

1. Mods > *Export models* on.
2. Play. Every model drawn is written once to `Models\Export\<name>\`:

   ```
   Models\Export\A4C14B6CE2EFC9DE\
     model.obj                      the shape, in the model's own space
     model.mtl                      its materials
     EC73634232995CF0_128x128.png   its textures, named like texture-pack textures
   ```

   and listed in `Models\Export\models.csv`: name, vertex and polygon counts, the parent clump (the part it hangs
   from: a walker's arm hangs from its torso), its size, and when it was first seen.

3. **Which one is which?** In a mission, press **Ctrl+Shift+E**. Everything in view is written to
   `Models\Export\Snapshots\scene-<date>-<time>.obj`, placed where it stands in the world, **each object named
   by its model name**. Open the snapshot in Blender, click the thing you want, and its name is the folder to
   open in `Models\Export`.

### Edit (Blender)

1. **File > Import > Wavefront (.obj)** `model.obj`. In the importer's options set **Forward axis: -Z** and
   **Up axis: Y**. (These are Blender's defaults; what matters is that you export with the same two settings.)
2. Model your replacement **on top of the original**: same place, same size, same facing. The original's
   position is the part's pivot, so a replacement that drifts away from it will swing around the wrong point.
   Keep the original in a hidden collection as a guide.
3. UV-map and texture it. New textures can be any size; put them next to the `.obj` (or in a folder below it).
   **Give a texture you paint a new file name.** A texture still named like the export
   (`EC73634232995CF0_128x128.png`) means *the game's texture*: see below.
4. **File > Export > Wavefront (.obj)** with:
   - **Forward axis: -Z**, **Up axis: Y** (the same as the import)
   - **Limit to: Selected only** (select only your replacement, not the hidden original)
   - **Geometry:** UV coordinates on, Normals on, *Triangulated mesh* optional (any polygon works),
     *Apply modifiers* on
   - **Materials: Export** on, *Path mode: Copy* or *Relative* (so the .mtl points at your textures)
5. Name it starting with the model's name: `A4C14B6CE2EFC9DE.obj` or `A4C14B6CE2EFC9DE hd rock.obj`, and save
   it with its `.mtl` and textures into `Models\Replace` (a folder per model keeps things tidy).

### What a replacement can use

- Any number of vertices and triangles, any polygon size (split into triangles on load).
- Materials from the `.mtl`: **`map_Kd`** (the texture: any image Windows opens; alpha below 50% is a hole),
  **`Kd`** (a colour, multiplied with the texture), **`d`** / **`Tr`** (opacity below 1 blends).
  Other material settings are ignored.
- **The game's own materials.** A material whose texture file is still named by its texture name (as exported),
  or an exported `solid_RRGGBB` colour you have not changed, wears what the original object wears **in the
  mission being played**: that mission's colours, the texture's animation, and any texture-pack replacement for
  it. One shape is often shared by missions that paint it differently (the same ground is sand in one mission
  and snow in another), so a reshaped model keeps the right look everywhere. If a mission's object wears a
  different texture from the one you exported, the material in the same place in the `.mtl` is used. The PNG
  beside the export is a picture for your 3D program, in the colours of the mission it was exported in.
- Normals: used if the file has them (`vn`). If not, smooth normals are made.
- Lighting is the game's: each frame your model is lit from how the game lit the original's polygons that
  frame, by direction, so it darkens with distance and turns with the light like everything around it.
  Smooth normals give smooth shading, which the 1997 flat shading never had.

### What a replacement cannot change

- **Collision and gameplay:** hits, walking, blocking are the original's. A much bigger replacement will
  look like shots pass through its new parts.
- **New moving parts:** your model moves as one piece, as its clump did. To change a walker's legs, replace
  each leg clump.
- **What is visible:** the game decides when a model is on screen from the original. A replacement much larger
  than the original can pop in at the edges of the view.

### Tips

- Start small: export a rock, scale it 1.5x in Blender, export it, and watch it change in the game.
- The same clump is often reused (all trees of a kind, every enemy of a type), so one replacement changes them
  all.
- A file whose material names don't match its `.mtl` still loads; the log names the missing material.

---

## 2D art: menus, cockpit, HUD

Everything 2D the game composes (menu screens and buttons, the cockpit frame, HUD panels, weapon and ammo
gauges, the loading screen) is a picture drawn by its sprite engine. Each can be replaced by a picture of any
resolution, with real alpha for soft edges. Text the game prints (mission briefings, chat, numbers) and the
Windows mouse pointer are not pictures and stay as they are.

**Export.** Mods > *Export 2D art* on, then visit the menus and missions you want. Every picture is written once
to `Art\Export` as `<name>_<w>x<h>.png` (transparent where the game draws nothing), and listed in
`Art\Export\art.csv` with **where on the 640x480 screen it was first drawn** and on which kind of screen
(menus, mission, paused/still). A screen is usually one 640x480 picture (the menu frame, a cockpit, the
loading screen) with smaller pictures drawn over it (buttons, gauges, a panel that lights up); art.csv gives
each one's position, so you can see how they stack.

**Edit.** Scale it up by any amount, keeping its shape (a 640x96 panel at 3x is 1920x288). Keep the first 16
digits of the name. Use real alpha for edges and glass: it is blended.

**Use.** Save into `Art\Replace`. It appears at once.

How it is drawn:

- At **full screen resolution**: a 4x picture on a 1440p screen is drawn sharp, not scaled up from 640x480.
- **On top of the 3D, under anything the game draws over it later.** If the game draws text, a needle or
  a blinking light over your panel, that still shows. If the game draws your picture in a new place, yours
  moves with it.
- **Mission fades and flashes carry over:** when the game darkens or flashes a mission screen through its
  palette, your picture darkens and flashes the same way. During the short fade between menu screens, the
  original picture shows; yours is back as soon as the fade ends.
- **Transparency is the original's:** where the original is see-through (the inside of a menu button, a
  canopy window), whatever is behind it shows, in the original and in yours.
- Your picture only shows where the original drew something. Painting outside the original's shape has no
  effect, except for wide-screen extensions (next section).

---

## Wide-screen cockpits and HUDs

With **Display > Wide screens > True widescreen**, missions fill a 16:9 (or wider) screen: you see more of
the world at the sides, and the 4:3 cockpit sits in the middle. A 2D replacement can fill the sides too.

**The rule:** a replacement is drawn at the original's **height**. If it is **wider than the original's shape**,
the extra width is added **to both sides equally**.

So for a cockpit drawn as one 640x480 picture:

| Your picture | It covers |
|---|---|
| 2560x1920 (4:3, 4x) | the 4:3 middle, as the original |
| 3414x1920 (16:9 at the same height) | a full 16:9 screen |
| 4480x1920 (21:9) | a full 21:9 screen |

Work out the width as `original height x (your height / original height) x screen shape`, or simply: make the
picture's height an exact multiple of the original's, and its width that height times 16/9 (or 21/9).

**Pieces at the sides.** For a panel that should only grow one way (a left gauge cluster that extends
leftwards), add **`_anchor-right`** to its file name: its right edge stays where the original's was and it grows
to the left. **`_anchor-left`** keeps the left edge and grows to the right.

Inside the 4:3 picture an extension is covered by whatever the game draws there (the cockpit frame, other
panels), so it only shows in the side areas. Where two extended pieces overlap, the one the game draws later is
on top.

**What shows where:**

- *True widescreen*: the extension is drawn into the sides.
- *Original 4:3*: the extension is cut off at the 4:3 picture's edges, so the same pack works for everyone.
- *Stretch to fill*: the whole 4:3 picture, yours included, is stretched; the extension is cut off.
- Menus are always 4:3.

---

## Movies

Put a video in `Movies` named after the movie it replaces:

| Name | Movie |
|---|---|
| `DREAM` | the intro |
| `G-NOME` | the title |
| `NEWS`, `WILKINS` | story videos |
| `CREDITS` | the credits |

As `.mp4`, `.mkv`, `.webm`, `.m4v`, `.mov`, `.avi` or `.wmv`, at any resolution and frame rate Windows can play
(H.264 and HEVC in an .mp4 are the safest). The game's own soundtrack and timing are kept: your video is shown
in the movie's place, timed from when the game starts it, and skipping still works. The original movie area is
640x400 inside a 4:3 screen, so a 16:10 video fills it exactly. Turn them off with Mods > *Movie mods*.

---

## Making and sharing a pack

A pack is just folders that go into the `Replace` folders:

```
My HD Pack\
  README.txt                   what it changes, your credits
  Textures\Replace\My HD Pack\...
  Models\Replace\My HD Pack\...
  Art\Replace\My HD Pack\...
  Movies\...
```

Players unzip it into `GNome Data` (next to `GNome.exe`) and say yes to merging the folders. Removing your
`My HD Pack` folders removes the pack.

- Ship only what you made or changed. Unchanged exports of the game's own art are the game's, not yours.
- Several packs can be installed at once. Where two replace the same thing, the first found wins.

---

## Troubleshooting

**Nothing changes.**
- Textures and models: is **Graphics > 3D renderer** set to **Hardware 3D**?
- 2D art on the Original renderer: was a picture already in `Art\Replace` when the game started?
- Is the pack option on in **Mods**?
- Does the file name start with exactly the 16 digits of the export? Copy them from the exported file.
- Check the log: **Tools > Open the logs folder**, newest `runtime-*.log`. On start it says how many
  replacements it found:
  `[texmod] packs on: 12 replacement textures`, `[models] packs on: 3 replacement models`,
  `[art] packs on: 5 replacement pictures`. The first time one is used it says
  `replaced by <your file>`, or `could not load` and why.

**My model is in the wrong place, sideways or mirrored.** Export from Blender with the same axis settings you
imported with (Forward -Z, Up Y), and don't move, rotate or apply transforms to the original's position.

**My model is too dark or too bright.** It is lit like the original. Check its normals face outwards (Blender:
Overlays > Face orientation, blue is outside).

**A texture or picture has a black or coloured fringe.** Its edge pixels are half transparent over a colour.
Bleed the edge colour outwards under the transparent pixels.

**The game is slower with Export on.** Exporting writes files as new things appear; turn it off once you have
what you need.

---

## Reference

### Launcher options (Mods page)

| Option | Does | Switch |
|---|---|---|
| Texture packs | draws `Textures\Replace` | `GNOME_TEXTURE_PACKS=0/1` |
| Export textures | writes `Textures\Export` | `GNOME_TEXTURE_DUMP=1` |
| Model packs | draws `Models\Replace` | `GNOME_MODEL_PACKS=0/1` |
| Export models | writes `Models\Export` | `GNOME_MODEL_EXPORT=1` |
| 2D art packs | draws `Art\Replace` | `GNOME_ART_PACKS=0/1` |
| Export 2D art | writes `Art\Export` | `GNOME_ART_EXPORT=1` |
| Movie mods | plays `Movies` | `GNOME_MOVIE_MODS=0/1` |

### Keys

| Key | In | Does |
|---|---|---|
| Ctrl+Shift+E | a mission | scene snapshot to `Models\Export\Snapshots` |

### For tools and testing

| Switch | Does |
|---|---|
| `GNOME_MODEL_SNAPSHOT_AT=<s>` | a snapshot `<s>` seconds after the first 3D scene |
| `GNOME_TRACE_MODELS=1` | logs each model exported |
| `GNOME_TRACE_ART=1` | logs each 2D picture exported |
| `GNOME_TRACE_MOVIES=1` | logs movie decoding |
| `GNOME_USER_DATA=<folder>` | where `Textures`, `Models`, `Art` and `Movies` are (default: `GNome Data`) |

### How names are made

- **Textures and 2D pictures:** 64-bit FNV-1a over the width, height and the 8-bit palette index of every
  pixel; written as 16 upper-case hex digits, then `_<w>x<h>`.
- **Models:** 64-bit FNV-1a over the vertex and polygon counts, every vertex's object-space position (as stored)
  and every polygon's vertex list. Textures and placement are not part of it.

### Model files

`model.obj` is in the clump's object space with Y up, the units the game uses, one `vt` per vertex
(RenderWare 2 keeps one UV per vertex) and polygons grouped by material. Materials are named
`tex_<texture name>` for textured polygons and `solid_<RRGGBB>` for flat-coloured ones.
