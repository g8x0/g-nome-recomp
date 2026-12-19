# Modding G-Nome

G-Nome can draw your own art instead of the 1997 originals:

| What | Replaces | Needs |
|---|---|---|
| **Textures** | the pictures on the 3D world: mechs, terrain, buildings, sky details | Hardware 3D |
| **Models** | the 3D shapes themselves: mechs, vehicles, buildings, trees, rocks | Hardware 3D |
| **2D art** | menus, buttons, the cockpit, HUD panels and gauges, portraits, radar; also **wider-than-4:3 cockpits and HUDs** | either renderer (wider-than-4:3 needs Hardware 3D) |
| **Movies** | the intro and story videos | either renderer |
| **Maps** | where each mission's buildings, units and terrain pieces stand (the map editor) | either renderer |

Everything works the same way: **export** what the game draws, **edit** it at any resolution, **drop** it in a
`Replace` folder. The game picks it up while it runs.

Nothing is changed in the game's files. Delete a file from `Replace` (or turn its pack off in the launcher) and
the original is back.

- [Quick start: your first mod in 5 minutes](#quick-start-your-first-mod-in-5-minutes)
- [Before you start](#before-you-start)
- [Textures](#textures)
- [Models](#models)
- [2D art: menus, cockpit, HUD](#2d-art-menus-cockpit-hud)
- [Wide-screen menus, cockpits and HUDs](#wide-screen-menus-cockpits-and-huds)
- [Movies](#movies)
- [Scripts: missions and rules](#scripts-missions-and-rules)
- [Maps: the map editor](#maps-the-map-editor)
- [Making and sharing a pack](#making-and-sharing-a-pack)
- [Troubleshooting](#troubleshooting)
- [Reference: folders, names, tools, switches](#reference)

---

## Quick start: your first mod in 5 minutes

This replaces the main menu's frame with your own picture. Every other kind of mod works the same way:
**export, edit, drop in.**

1. In the launcher open the **Mods** page, tick **Export 2D art**, click **Apply settings**, press **Play**.
2. Wait for the main menu (GAME, NETWORK, LAB, OPTIONS, EXIT), then quit the game.
3. **Tools > Open the mods folder**, then open `Art\Export`. The menu frame is the 640x480 picture that looks
   like the menu: `F8CDC884AECA570F_640x480.png` on the English CD. (`art.csv` in the same folder lists every
   picture with its size and where it was drawn.)
4. Open it in any paint program, make it bigger (for example 1920x1440, keep the 4:3 shape), paint on it, and
   save it as a PNG into `Art\Replace`. **The file name must start with the same 16 digits**; after that, name
   it as you like: `F8CDC884AECA570F my menu.png`.
5. Press **Play**. Your menu is there. With the game open, save again and it updates within a second.

Turn **Export 2D art** off again when you have what you need.

**Not working?** Run the checker; it says, file by file, what the game will do with your pictures:

```
python tools/gnome_art.py check --user-data "D:\Games\G-Nome\GNome Data"
```

The `tools` folder is in this repository (**Code > Download ZIP** on GitHub, unzip anywhere). It needs
[Python 3](https://www.python.org/downloads/) and, for `gnome_art.py`, `pip install pillow`. Point
`--user-data` at the `GNome Data` folder next to your `GNome.exe`.

**Next:** a wide-screen menu, see [Wide-screen menus, cockpits and HUDs](#wide-screen-menus-cockpits-and-huds).

---

## Before you start

1. For texture and model mods, set **Graphics > 3D renderer** to **Hardware 3D**: they are drawn by the GPU
   renderer, and the Original renderer always shows the 1997 3D. **2D art works with either renderer.** On
   Original, the game's 640x480 picture (its software 3D included) is the background and your pictures are drawn
   over it at your screen's resolution; this switches on when the game starts with at least one picture in
   `Art\Replace` (add the first one, then restart; after that, changes show while you play).
2. Open the **Mods** page. Every mod setting is there, and at the top of the page six buttons: **Open the modding guide**
   (this page), **Mod browser**, **Open the map editor**, **Script mods**, **Map mods (restore the game's maps)**
   and **How to make maps**. **Tools > Open the mods
   folder** opens `GNome Data`.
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
  Models\Mods\         model mods (made with tools\gnome_models.py)
  Movies\              your movies
  Maps\Replace\        your map layouts (the map editor saves here)
  Maps\<name>\         new multiplayer maps (and maps from the Mod browser)
  Maps\Backups\        the map editor's History
  Mods\<mod>\Scripts\  script mods (made with tools/gnome_script.py)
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

## Model mods: change the game's own models (glTF and Blender)

*Model packs* above swap how a clump is drawn and only in Hardware 3D. A **model mod** goes one step further:
it replaces the model **resource** the game loads, so the game builds your shape as if it were its own. It
shows in **both renderers** and in the LAB, its parts walk, twist and take damage, and it can add new pieces
(an antenna, a bigger gun) and new textures. `tools\gnome_models.py` (Python 3, nothing to install) does the
conversion; it reads the game files of your own install.

**1. Find the model.** `python tools\gnome_models.py list --hawcs` shows every walker with its models:

    catalog row   0  object 2618  setup script 2619  Sentry HAWC   models 2583(20) 2585(20) 2587(20) 2589(18) ...

Each unit has seven models: three close-up ones (desert, ice and grass colours), three simpler ones for the
middle distance and one for far away; the number in brackets is how many moving parts it has.
`list --vehicles` adds the other vehicles, `list --filter text` searches, `info 2583` shows one model's
parts, textures and animations.

**2. Export.** `python tools\gnome_models.py export 2583 -o work` writes `work\2583.glb`: every part as its own
object in the game's hierarchy (`part1`, `part2` ... are the parts the game moves; `clumpN` are fixed pieces),
standing in its rest pose, with its textures and its walk and turn animations. `export hawcs` exports every
walker, `export all` everything; `--bind-pose` gives the raw joint pose instead of the standing one.

**3. Edit in Blender** (File > Import > glTF 2.0):

- Move, scale, recolour or reshape the parts. Paint the textures (Image Editor, then Image > Pack, or keep
  them next to the file). A changed texture becomes a new one; unchanged ones stay the game's own.
- Add new objects as **children of a part** (select the new object, then the part, Ctrl+P > Object): they move
  with it. A new object at the top level stays fixed to the body.
- **Keep the part objects** and their names (`part1` ... `partN`); the game animates them by number. Delete
  the animations or leave them, they are not read back.
- File > Export > glTF 2.0, format *glTF Binary (.glb)*. Tick *Apply Modifiers*; untick *Animation*.

**4. Import.** `python tools\gnome_models.py import work\2583.glb --id 2583` writes the mod to
`GNome Data\Models\Mods\2583\` (`2583.modl`, and `2584.texl` when textures changed). Give several ids to use it
for every colour: `--id 2583,2585,2587` (each keeps its own colours where you did not paint).

Every new texture is written twice: an 8-bit 128 x 128 copy in the game palette inside the mod (what the
Original renderer draws), and your picture **at its own size and in full colour** as a texture pack in
`GNome Data\Textures\Replace\<file name>\`, which Hardware 3D draws instead. Paint at 1024 x 1024 or more and
that is what players see. The `.texl` keeps only the game's own textures your model still uses (usually just
`BLACKMAP.BMP`, the shadows), so the mod carries none of the game's artwork and can be shared.

The middle and far models have fewer parts and number some of them differently; export one (`export 2589`) to
see its parts, rename your objects to match and import it too, or a unit far away still shows the old model.
For the Sentry HAWC: the middle models (2589/2591/2593) have no separate toes (`part12`/`part13` are the feet,
make the toes children of them), the chin gun is `part14`/`part15` and the three shadows `part16`-`part18`; the
far model (2595) is the same without shadows.

**5. Play.** Open the LAB or start a mission. The log says
`[model-mods] resource 2583 (type 7) from ...\2583.modl`. The *Model mods* setting on the Mods page turns them all off
(`GNOME_MODEL_MODS=0`); delete a folder to remove one mod. Files are read each time the game loads a model, so
going back to the LAB shows a new version.

Rules the tool checks for you: the parts must be the original's (`part1` to `partN`, none missing; `--force`
skips the check, and the animations then move the wrong pieces), the game's copy of each texture is 128 x 128
(every game texture is 128 wide; a bigger or smaller one draws plain white, so the tool always scales), and
polygons need at most one texture each.

Use textures for colours too. A material with only a colour and no picture comes out washed out in the 8-bit
renderer (its palette shading is built for textures), so give a plain part a small one-colour image instead:
a 64 x 64 swatch is plenty.

What a model mod does not change: collision boxes and the size the game thinks a unit is, speed, armour and
weapons (those are in the unit's setup script, see *Scripts* below), and the name in the LAB. A brand-new unit
next to the existing ones is not possible yet.

### Showcase: the GN-HAWC Mk II

![The GN-HAWC Mk II in mission 1-3, Hardware 3D with its full-colour textures](docs/screenshots/models/hawc-mk2-game.jpg)

A modern Sentry HAWC built for this guide in Blender 5.3 and put in the game with the steps above: about
4,750 vertices against the original's 512, 17 moving parts on the original skeleton, so it walks, turns, fights
and blows up with the game's own animations and effects. The armour is a CC0 photo texture (Poly Haven, by Rob
Tuytel) with painted panel lines, rivets, wear, hazard stripes and a unit number, at 1024 x 1024; missile pods,
twin autocannons, a six-barrel chin gun, a reactor with heat sinks and pistons at every leg joint are all
geometry. It replaces all seven Sentry models (close, middle and far, in every colour).

| | |
|---|---|
| ![Fighting a Tactical Defense HAWC](docs/screenshots/models/hawc-mk2-fight.jpg) | ![Cycles render in Blender](docs/screenshots/models/hawc-mk2-render.jpg) |
| *In a fight (mission 1-3, given orders with the map editor's Sides and orders)* | *The same model rendered in Blender* |
| ![The palette copy in Hardware 3D without the texture pack](docs/screenshots/models/hawc-mk2-palette.jpg) | ![The Original renderer](docs/screenshots/models/hawc-mk2-original-renderer.jpg) |
| *Without its texture pack: the 128 x 128 palette copies* | *The 1997 Original renderer, 640 x 480* |

Videos: [walking, the camera circling it](https://github.com/rages4calm/g-nome-recomp/releases/download/v0.1.28-beta/hawc-mk2-orbit.mp4)
and [a fight, with the game's sound](https://github.com/rages4calm/g-nome-recomp/releases/download/v0.1.28-beta/hawc-mk2-fight.mp4).
Install it from the Mod browser (*GN-HAWC Mk II*); `tools/examples/hawc-mk2/` has the Blender and texture scripts
that made it, to read or start from.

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
- **A screen is made of pieces, and you replace each piece.** The menu frame is one picture; the buttons, the
  lit side panels and their labels (HOST, JOIN...) are others, drawn over it at fixed places. Replacing the
  frame does not replace them: if your frame moves things around, the game's original pieces still appear at
  their old places, on top of your art. Repaint each piece too (they are all in `Art\Export` and `art.csv`), or
  keep your frame's layout where the original's is. `gnome_art.py wide` draws every piece's place for you.

---

## Wide-screen menus, cockpits and HUDs

The game has no wide-screen art of its own: every screen is 4:3. With **Display > Wide screens > True
widescreen** (and **Graphics > 3D renderer > Hardware 3D**) the screen around it is yours: a 2D replacement that
is wider than the original fills the sides, in **menus** and in **missions** (where you also see more of the
world at the sides).

### The easy way: a ready-made canvas

1. Turn on **Mods > Export 2D art** and visit the screens you want (the menus, a mission). Quit the game.
2. Run:

   ```
   python tools/gnome_art.py wide --user-data "D:\Games\G-Nome\GNome Data"
   ```

   (`--scale 3` is the default: 1440 pixels high. `--aspect 21:9` for ultra-wide.) For every full-screen picture
   it writes three files to `Art\Templates`:

   | File | What it is |
   |---|---|
   | `<name> canvas 2560x1440.png` | **paint on this**: the original, scaled up, in the middle; the sides are empty |
   | `<name> guide 2560x1440.png` | the same size: **yellow** = the game's 4:3 screen, **green** = every piece the game draws on top (buttons, lights, gauges: they stay where they are, and that is where players click) |
   | `<name> pieces.txt` | the numbered pieces: their names, sizes and places, to repaint them too |

3. Paint the sides as you like. In the middle, keep everything inside the green boxes where it is.
4. Save the canvas into `Art\Replace` (keep the 16 digits at the start of the name).
5. Play with **True widescreen** on. `python tools/gnome_art.py check` tells you what it will cover.

![The guide for the main menu: the 4:3 screen in yellow, the game's pieces in green, the sides free](docs/screenshots/modding/wide-menu-guide.jpg)

### Why the layout in the middle has to stay

The game knows nothing about your art. It still draws its own pieces (each button, each lit panel and its
label) at their 1997 places, and the mouse clicks land there. A frame that moves the columns outwards or
widens the inner screen looks right until the game draws its buttons on top of it. Two ways to get the look you
want:

- **Keep the layout, change the style.** Repaint the frame and each piece in HD, in the same places, and add
  anything at the sides.
- **Hide a piece.** A fully transparent replacement for a piece makes it disappear, and your frame shows
  there instead. Pieces that animate (the shimmering blue side panels) are one picture per frame: hide every
  one listed at that place in `pieces.txt`. Only hide decoration: a hidden button is still clicked in the same
  place, so if your frame paints its own buttons, paint them over the game's.

Moving buttons, or where they are clicked, is not possible.

### The rule for sizes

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
- *Original* renderer: always 4:3 (the extension is cut off).
- **Menus** are drawn wide only while a wide picture is on screen; a menu without one stays 4:3, as in 1997.
- During the short fade between two menu screens the original 4:3 picture shows (see 2D art above).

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

## Scripts: missions and rules

Everything a mission does (where units start, how many enemies there are, what wins or loses it, timers, the HUD
read-outs) is one of the game's 2,342 **scripts**, bytecode inside `G-NOME.BIN`. `tools/gnome_script.py` turns a
script into text you can read and edit, and compiles it back; the game then runs your version instead.

**Export.** `python tools/gnome_script.py export work 8737` writes `work\8737.gnt` (any ids or ranges:
`export work 8700-8760`). `find <text>` lists the scripts whose text contains something (`find G2432`,
`find script_2245`). The tool reads your own `G-NOME.BIN` (the newest one in `GNome Data\Runtime`, or `--bin`).

**Edit.** Mission 1-1 (Renegade Mercs), script 8737, switches off enemies by difficulty:

```
       expr G2432 = 5
       switch G2114 table @4 default @5
@1:    expr script_2133(G33[3], 0)      ; easy: three of the five mercs switched off
       expr script_2133(G33[1], 0)
       expr script_2133(G33[4], 0)
       expr G2432 = 2                   ; kills needed to win
       goto @5
```

Delete the `script_2133` lines and set `G2432 = 5` and every difficulty fights all five. The text form:

- one statement per line; `@n:` labels mark jump targets (`if <expr> else @n`, `goto @n`, `switch ... table @t
  default @d` with its `case <value> @n` lines). Add or remove lines freely: jumps are recomputed.
- `Gn` globals, `Ln` the script's arguments and locals; C operators (`=`, `+=`, `++`, `&&`, `==` ...).
- `render.GetProperty(...)` calls the 3D engine, `script_2245()` another script, `builtin_0x2a(...)` the
  runtime (named when the reference repo's names.js is on the PC). `#n` after a call name is the call's frame
  size; leave it, or copy it from a neighbouring call. The `script <id> frame <n>` line gives the default.
- other statements are their name and record bytes in hex (`timer_start 0c 00 ...`); change bytes, not their
  count. `;` starts a comment.

**Install.** `python tools/gnome_script.py install "All the mercs" work\8737.gnt` compiles it into
`GNome Data\Mods\All the mercs\Scripts\8737.gns` (and keeps the `.gnt` beside it). Start the game: the log
says `[scriptmod] script 8737 replaced by mod 'All the mercs'`. `compile` alone checks a file, `list` shows what
is installed, `remove "All the mercs"` deletes it and the game's own script runs again.

**On and off.** The *Script mods (missions and rules)* setting on the Mods page turns them all off. The
**Script mods** button at the top of the Mods page opens a window that lists each mod with a tick box (an
unticked mod gets a file named `disabled` in its folder). Nothing in the game's files changes.

- Every copy in a **network game** runs its own scripts: all players need the same script mods.
- `python tools/gnome_script.py selftest` decompiles and recompiles every script of your BIN and checks the bytes
  are identical (all 2,342 are).
- A `.gns` that does not split into whole statements, or whose id is not a script, is skipped with a log line.

### Text: objectives, mission names, labels

The game's own words are 541 strings: every mission objective ("Obtain IFF code from motor pool"), mission name
("1-3: Convoy"), menu label and HUD word. A mod changes any of them with a `Text.txt` in its folder, next to (or
instead of) `Scripts`, so a reworked mission can say what it now asks for.

**Find the string.** `python tools/gnome_script.py strings convoy` prints every string containing "convoy" with
its id; `strings -o all.txt` writes them all to a file.

```
8DB7	Join Darken convoy to Chansk
96AD	1-3: Convoy
```

**Change it.** `GNome Data\Mods\<mod name>\Text.txt`, UTF-8: one line per string you change, the id, a tab, the
new words. Keep only the lines you change. `\n` is a line break, `#` starts a comment line.

```
# Convoy, reworked: the turret field stands down once you have the code
8D81	Dial in the Darken IFF code from the motor pool
96AD	1-3: Convoy (turret field)
```

A new text can be longer than the old one; nothing in the game's files changes. The log says
`[textmod] mod '<name>': 2 strings`. Text mods follow the same rules as script mods: the *Script mods* setting
and the **Script mods** window turn them off and on, the first mod (by name) to change a string wins, and every
player in a network game should have the same ones.

## Maps: the map editor

G-Nome has no height map or level file: every mission is the flat ground plus a list of objects (buildings,
units, ridges, river and road pieces, rocks, triggers) in one table of the game's data, one row per object.
`tools/map-editor` edits that list. [`FORMATS.md`](tools/map-editor/FORMATS.md) there describes every format.
**For players, [MAPS.md](MAPS.md) is the step-by-step guide** (with screenshots): open, edit, save, play,
restore, make a new multiplayer map, play it with friends and share it. This section is the short reference.

**Open.** In the launcher, **Open the map editor** at the top of the Mods page opens
<https://carl-prewitt.com/gnome-map-editor/> in Edge or Chrome. Offline, open `tools/map-editor/index.html` from
this repository instead (it is plain HTML and JavaScript, needs no server and contains no game data). Click **Open game files** and
choose the `GNome Data` folder next to `GNome.exe`, or drop the folder on the page. Your files are read in the
page and never uploaded. Firefox and Safari work too, read only: saving there downloads the file.

**Edit.** Pick a mission. **Top** shows the map from above, **3D** in perspective, with the game's own models
and textures. Click an object to select it and drag it to move it (Snap sets the grid); `R` / `Shift+R` turn it
90 degrees, `Q` / `E` 15 degrees, `Del` removes it (and brings it back). Pick something under **Add objects**
and click the map to place it, or drag it in from the gallery; `Shift`/`Ctrl`+click and `Shift`+drag select several,
`Ctrl+C` / `Ctrl+V` copy and paste. `Ctrl+Z` / `Ctrl+Y` undo and redo. The selected object's panel takes exact
numbers and has **Put back**.

**Camera.** `W` `A` `S` `D` (or the arrows) move: in Top they pan the map, in 3D they move level. Hold the right
button in 3D to look around and fly like a game editor: `W` / `S` along the view, `A` / `D` sideways, `E` or
`Space` up, `Q` or `Ctrl` down, the wheel sets the speed. `Shift` is three times faster. The wheel zooms towards
the cursor, middle-drag pans, `Alt` + left-drag orbits (3D), `F` frames the selected object, `Tab` switches
views and `?` shows every control. Keys move the camera only while the map has focus, never while you type.

**Save.** **Save** (`Ctrl+S`) writes `Maps\Replace\<table> <mission>.table` into `GNome Data` (in
Firefox and Safari: a download to put there). Start the mission: the log says
`[maps] table 8894 loaded from ...`. While a single-player mission is running, saving moves, turns and removes
objects at once (`[maps] row 27 ... moved`); added objects and a changed object type appear when the mission
next starts. Every save keeps the previous file in `Maps\Backups\<table>\` (the last 20, the editor's
**History**). **Restore original** moves the mod there (after showing what goes), so the shipped map is back and
your version can still be brought back. The launcher's **Map mods (restore the game's maps)** button, at the top of
the Mods page, lists every changed map and new map,
turns each on or off (a changed map becomes `.table.off`, a new map gets a `disabled` file) and restores one or all.
At load the game checks a mod against the game's own table (same layout, at least as many rows, catalog rows that
exist); one that fails is ignored and the log says why.

**New multiplayer maps.** **New map** / **Save as new map** saves a folder `Maps\<name>\` with `map.json`
(`name`, `description`, `author`, `base` = the network mission whose rules and look it uses, `corners`
`[x0, x1, z0, z1]`, `version`), `map.table` and `thumbnail.png`. The game lists it on the network setup screen
under the game's maps (room for 3 deathmatch and 4 team maps) and sends the host's choice as a code made from a
hash of `map.json` and `map.table`; a player without that exact map sees **Missing map** in the setup screen and a
window at launch telling them to get it (if they launch anyway they see the base map's layout, not the host's). **Share** in the editor makes the zip and the Mod browser entry (`kind: "maps"`).

- Rows are never renumbered: the mission's scripts name objects by row (objectives, waypoints, reinforcements),
  so a removed object stays as a skipped row and a new one is added at the end. Moving an object a script
  waits for (a target, a gate) changes where it is, not what the mission expects of it.
- Row 1 is the player's unit; where the player starts and looks is set by the mission's script.
- The *Map mods* setting on the Mods page turns them all off. A folder under `Maps` holding a file named
  `disabled` is skipped.
  In a network game every player needs the same map mods; nothing is moved live during one.
- A map mod for a mission is one file; any folder under `Maps` works (a Mod browser `maps` mod installs into
  `Maps\<mod>`). Where two files are for the same mission, `Maps\Replace` wins, then folders in name order.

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

### Sharing through the Mod browser

**Mod browser**, at the top of the Mods page, lists community mods from
[`mods/index.json`](mods/index.json) in this repository and installs, updates or removes each in one click. To list
yours:

1. Zip it. What the zip holds depends on the entry's `kind`:
   - `textures`, `models`, `art`, `model-mods`: the files themselves (one folder around them is fine). They go
     into `Textures\Replace\<id>`, `Models\Replace\<id>`, `Art\Replace\<id>` or `Models\Mods\<id>`.
   - `movies`: the videos, at the top of the zip. They go into `Movies`.
   - `maps`: a map mod's `.table` (and its `.json`), or a new map's `map.json`, `map.table` and `thumbnail.png`.
     They go into `Maps\<id>`. The map editor's **Share** makes this zip.
   - `scripts`: the `.gns` files, with or without a `Scripts` folder around them. They go into
     `Mods\<id>\Scripts`. A `Text.txt` at the top of the zip goes into `Mods\<id>`.
   - `pack`: laid out like `GNome Data` (the tree above: `Textures\Replace\...`, `Models\Replace\...`,
     `Models\Mods\...`, `Art\Replace\...`, `Movies\...`, `Maps\...`, `Mods\...`).
   - `missions` installs into `Missions\<id>`, but this version of G-Nome does not load it yet.
2. Attach the zip to a GitHub release (yours or a fork's) and note its SHA-256
   (PowerShell: `Get-FileHash my-pack.zip`).
3. Open a pull request adding an entry to `mods/index.json`, like
   [`mods/index.example.json`](mods/index.example.json); the format is
   [`mods/index.schema.json`](mods/index.schema.json). `id` is permanent (it is the folder the mod installs into);
   a new `version` or `sha256` shows as an update.

The launcher refuses a download whose SHA-256 or size differs from the index, never writes outside the mod's own
folder, records every file it installed in `GNome Data\Mods\installed.json` and removes exactly those. For
testing, `GNOME_MOD_INDEX` (an https address, or a file on this PC) makes the launcher read another list.

---

## Troubleshooting

**Nothing changes.** First run `python tools/gnome_art.py check` (2D art): it lists every picture in
`Art\Replace`, whether its name is right and what it will cover.
- Textures and models: is **Graphics > 3D renderer** set to **Hardware 3D**?
- 2D art on the Original renderer: was a picture already in `Art\Replace` when the game started?
- Is the pack option on in **Mods**?
- Does the file name start with exactly the 16 digits of the export? Copy them from the exported file.
- Check the log: **Tools > Open the logs folder**, newest `runtime-*.log`. On start it says how many
  replacements it found:
  `[texmod] packs on: 12 replacement textures`, `[models] packs on: 3 replacement models`,
  `[art] packs on: 5 replacement pictures`. The first time one is used it says
  `replaced by <your file>`, or `could not load` and why.

**My picture loads, but the original menu (buttons, panels) shows on top of it.** That is by design: your
picture replaces one piece, and the game draws its other pieces over it at their places. Repaint those pieces too,
or keep your layout where the original's is. See
[Why the layout in the middle has to stay](#why-the-layout-in-the-middle-has-to-stay).

**My wide picture is cut to 4:3.** Set **Display > Wide screens > True widescreen** and **Graphics > 3D renderer
> Hardware 3D**, and play in a 16:9 window or fullscreen (F11). A 4:3 window has no sides to fill.

**My picture is squeezed.** It is narrower than the original's shape. `gnome_art.py check` says so; keep the
original's width:height, or make it wider.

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

### Launcher settings and buttons (Mods page)

| Option | Does | Switch |
|---|---|---|
| Texture packs | draws `Textures\Replace` | `GNOME_TEXTURE_PACKS=0/1` |
| Export textures | writes `Textures\Export` | `GNOME_TEXTURE_DUMP=1` |
| Model packs | draws `Models\Replace` | `GNOME_MODEL_PACKS=0/1` |
| Export models | writes `Models\Export` | `GNOME_MODEL_EXPORT=1` |
| Model mods | loads `Models\Mods` (both renderers) | `GNOME_MODEL_MODS=0/1` |
| Script mods (missions and rules) | runs `Mods\<mod>\Scripts` and uses `Mods\<mod>\Text.txt` | `GNOME_SCRIPT_MODS=0/1` |
| 2D art packs | draws `Art\Replace` | `GNOME_ART_PACKS=0/1` |
| Export 2D art | writes `Art\Export` | `GNOME_ART_EXPORT=1` |
| Movie mods | plays `Movies` | `GNOME_MOVIE_MODS=0/1` |
| Map mods | uses `Maps` (the map editor's layouts) | `GNOME_MAP_MODS=0/1` |
| **Mod browser** (button) | installs, updates and removes community mods | |
| **Open the map editor** (button) | opens the map editor in your browser | |
| **Script mods** (button) | turns each script and text mod on or off | |
| **Map mods (restore the game's maps)** (button) | turns each map on or off, restores the originals | |
| **How to make maps** (button) | opens [MAPS.md](MAPS.md) | |
| **Open the modding guide** (button) | opens this guide | |

### Tools

All in this repository's `tools` folder; Python 3. Each prints its help with `-h`.

| Tool | Does |
|---|---|
| `gnome_art.py wide` | wide-screen canvases, guides and piece lists for every exported full-screen picture (needs `pip install pillow`) |
| `gnome_art.py check` | what the game will do with each picture in `Art\Replace` |
| `gnome_script.py` | decompile, compile and install mission and rule scripts ([Scripts](#scripts-missions-and-rules)); `strings` lists the game's words for [text mods](#text-objectives-mission-names-labels) |
| `decomp_names.py` | names every 1997 address the native code uses from the [decompilation](https://github.com/rages4calm/g-nome-decompilation) ([docs/DECOMP_ADDRESSES.md](docs/DECOMP_ADDRESSES.md)) |
| `gnome_models.py` | glTF export and import of the game's models ([Model mods](#model-mods-change-the-games-own-models-gltf-and-blender)) |
| `map-editor/index.html` | the map editor for offline use (the same as the [hosted one](https://carl-prewitt.com/gnome-map-editor/)) |

### Keys

| Key | In | Does |
|---|---|---|
| Ctrl+Shift+E | a mission | scene snapshot to `Models\Export\Snapshots` |

### For tools and testing

| Switch | Does |
|---|---|
| `GNOME_MODEL_SNAPSHOT_AT=<s>` | a snapshot `<s>` seconds after the first 3D scene |
| `GNOME_TRACE_MODELS=1` | logs each model exported |
| `GNOME_TRACE_MODEL_MODS=1` | logs every resource the game loads (id, type, pack, size) |
| `GNOME_TRACE_ART=1` | logs each 2D picture exported |
| `GNOME_TRACE_MOVIES=1` | logs movie decoding |
| `GNOME_USER_DATA=<folder>` | where `Textures`, `Models`, `Art` and `Movies` are (default: `GNome Data`) |
| `GNOME_MAP_LIVE=0` | map mods only when a mission starts, never moved while it runs |
| `GNOME_TRACE_MAPS=1` | logs every table loaded and where the player starts |
| `GNOME_SCRIPT_MODS=0` | the game's own scripts and words only (launcher: the *Script mods (missions and rules)* setting) |
| `GNOME_TEXT_MODS=0` | the game's own words only, script mods still on |
| `GNOME_TRACE_STRINGS=1` | logs each string a text mod answers for |
| `GNOME_MAP_UNITS=0` | map mods without their sides and orders |
| `GNOME_MOD_INDEX=<url>` | the Mod browser reads this list instead of `mods/index.json` on GitHub (tests) |

### How names are made

- **Textures and 2D pictures:** 64-bit FNV-1a over the width, height and the 8-bit palette index of every
  pixel; written as 16 upper-case hex digits, then `_<w>x<h>`.
- **Models:** 64-bit FNV-1a over the vertex and polygon counts, every vertex's object-space position (as stored)
  and every polygon's vertex list. Textures and placement are not part of it.

### Model files

`model.obj` is in the clump's object space with Y up, the units the game uses, one `vt` per vertex
(RenderWare 2 keeps one UV per vertex) and polygons grouped by material. Materials are named
`tex_<texture name>` for textured polygons and `solid_<RRGGBB>` for flat-coloured ones.
