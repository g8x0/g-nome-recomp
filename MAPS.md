# Making maps for G-Nome

G-Nome comes with a map editor. With it you can change any mission or multiplayer map, or make a new
multiplayer map of your own, play it with friends and share it in the launcher's Mod browser.

You can't break the game's own maps. The editor never writes the game's files. Your changes are kept
separately in `GNome Data\Maps`, and **Restore original** always brings a map back exactly as it shipped.

**Open the editor: <https://carl-prewitt.com/gnome-map-editor/>** (Edge or Chrome; nothing to install).
The page only hosts the tool: it reads the maps from your own G-Nome folder on your PC, and nothing is
uploaded. A short illustrated tutorial is at <https://carl-prewitt.com/gnome-map-editor/guide.html>.
To use it offline, open `tools/map-editor/index.html` from this repository instead.

![The map editor with Hell on Ice open, the object gallery on the left](docs/screenshots/maps/editor-gallery.jpg)

- [1. Open the editor](#1-open-the-editor)
- [2. Change a map](#2-change-a-map)
- [3. Save and play](#3-save-and-play)
- [4. Restore the original](#4-restore-the-original)
- [5. Make a new multiplayer map](#5-make-a-new-multiplayer-map)
- [6. Play it with friends](#6-play-it-with-friends)
- [7. Share it through the Mod browser](#7-share-it-through-the-mod-browser)
- [Controls](#controls)
- [Troubleshooting and questions](#troubleshooting-and-questions)

There is also a short illustrated tutorial next to the editor:
[`tools/map-editor/guide.html`](tools/map-editor/guide.html).

## 1. Open the editor

1. Open `tools/map-editor/index.html` in **Edge or Chrome**. It is a plain web page: it opens straight from
   the folder, needs no install and no internet, and contains no game data.
2. Click **Open game files** and choose the **GNome Data** folder next to `GNome.exe`. You can also drop the
   folder onto the page. Your files are read in the page and are never uploaded.
3. Pick a map in the list. It is grouped into Campaign, Multiplayer and Your new maps.

The first time you open the editor, three tips walk you through these steps.

![First run: the editor shows where to start](docs/screenshots/maps/editor-first-run.jpg)

Firefox and Safari work too, but they can only read: when you save, they ask where GNome Data is if they can,
and otherwise download the file for you to put in place.

## 2. Change a map

- **Move:** click an object and drag it. **Snap** in the top bar sets the grid.
- **Turn:** press `R`, which turns it 90 degrees, or `Q` and `E`, which turn it 15 degrees.
- **Remove:** press `Del`. Press it again to bring the object back.
- **Add:** drag a picture from **Add objects** onto the map, or click the picture and then click the map.
  Hover over a picture to see the object turn. Use the buttons (Vehicles, Buildings, Scenery, Rivers, Items &
  triggers) or the search box to find one, for example "tree", "bridge", "turret" or "Union".
- **Several at once:** hold `Shift` or `Ctrl` and click to select more objects, or `Shift`+drag on empty
  ground to draw a box around them. Drag one of them and they all move together. `Ctrl+C` copies the
  selection and `Ctrl+V` pastes it where the mouse is.
- **Undo:** press `Ctrl+Z`. `Ctrl+Y` redoes.

Objects have readable names, such as "Union Sentry HAWC", "Electro-chemical Power Plant" or "Tree (ice)". To
see an object's row number and catalog number, hover over it.

The **Selected** panel takes exact numbers and has **Put back**, which returns one object to where the game had
it. Click **3D** (or press `Tab`) to look at the map in perspective.

On multiplayer maps, the yellow **start** markers are where players begin. You can move them, but you can't
remove them.

## 3. Save and play

Press **Save** (`Ctrl+S`). The status line says where the change is kept, and **Play this map** explains how
to start that map in the game.

- **Missions:** start the mission. If the mission is already running, a save moves, turns and removes objects
  at once. Objects you added appear the next time the mission starts.
- **Multiplayer maps:** host a network game and choose the map.

![Play this map explains where to find your map in the game](docs/screenshots/maps/editor-play.jpg)

Every save keeps the version before it. **History** lists the last 20 versions, and **Revert to this version**
brings one back.

![History after two saves](docs/screenshots/maps/editor-history.jpg)

## 4. Restore the original

**Restore original** in the editor puts the map back as the game ships it. Before anything changes, the editor
lists what you would lose ("1 object moved, 1 object removed"). Your version goes into History, so you can still
get it back.

![Restore original lists what goes before anything changes](docs/screenshots/maps/editor-restore.jpg)

The launcher can do the same without the editor: **Tools > Map mods**. That window lists every map you
changed and every new map you made.

- **Restore original** puts back the selected map.
- **Restore all original maps** puts back every changed map at once.
- Untick a map to turn it off without losing it.
- **Mods > Map mods** turns every map change off at once.

![The launcher's Map mods window](docs/screenshots/maps/launcher-map-mods.jpg)

When the game starts, it checks each changed map. A file that is damaged, or that has fewer objects than the
map it changes, is ignored: the game plays its own map and writes why in the log.

## 5. Make a new multiplayer map

A new map sits next to the game's own maps on the network setup screen. The game's own maps stay as they are.

1. Open one of the multiplayer maps and click **Save as new map**, or click **New map**.
2. Give the map a name and a one-line description, which players see when they pick it.
3. **Start from** chooses which game map's rules and look your map uses: its goals, teams, timers, sky and
   ground. Hell on Ice, Desert Fury, Fields of Fire and Fog of War are deathmatch maps. Last Defense,
   RedHot Bottleneck and King of the Hill are team maps.
4. **Begin with** either keeps that map's layout or clears its scenery. Clearing the scenery removes trees,
   rocks, ridges and river pieces, but keeps the buildings, the units and the start points.
5. Edit the map. The **This map** panel changes the name, the description and the play area (the dashed line).
6. Press **Save new map**.

![Save as a new map](docs/screenshots/maps/editor-new-map.jpg)

The map is saved as a folder, `GNome Data\Maps\<name>\`, which holds:

- `map.json`: the name, description, author, base map, play area and version;
- `map.table`: the objects;
- `thumbnail.png`: a picture of the map.

![Editing a new map: a few objects selected, the This map panel on the right](docs/screenshots/maps/editor-new-map-editing.jpg)

There is room for 3 new deathmatch maps and 4 new team maps at a time, because the setup screen has room for 8
rows. The ground and sky always come from the map you started from.

## 6. Play it with friends

1. In the game, choose **NETWORK > HOST**, then **SETUP**. Your map is in the list under the game's own maps.

   ![Frozen Arena in the host's map list](docs/screenshots/maps/mp-host-map-list.jpg)

2. Everyone who joins needs the same map, at the same version. The game checks this. A friend who doesn't
   have the map, or has an older version of it, sees **Missing map** in the list, with a note telling them to
   get the map from the launcher (Mods > Mod browser) or from you.

   ![A friend without the map sees Missing map](docs/screenshots/maps/mp-missing-map.jpg)

3. Launch. Everyone plays your layout.

   ![Host and friend playing the new map](docs/screenshots/maps/mp-playing.jpg)

## 7. Share it through the Mod browser

Open your new map in the editor and click **Share** in the **This map** panel. Share gives you two things:

- **The zip.** A friend can unzip it into `GNome Data\Maps\<name>`.
- **The Mod browser entry.** This is the `kind: "maps"` entry for the mod index, with the zip's SHA-256 and
  size already filled in.

To list the map for everyone, attach the zip to a GitHub release, put the release's address in the entry's
`url`, and open a pull request that adds the entry to [`mods/index.json`](mods/index.json). See
[MODDING.md, Sharing through the Mod browser](MODDING.md#sharing-through-the-mod-browser) for the details.
Players then install the map in one click, and the launcher puts it in `GNome Data\Maps\<id>\`.

![Share: the zip and the index entry](docs/screenshots/maps/editor-share.jpg)

When you change a shared map, save it and share it again. Each save of a new map raises its version
(1.0.0, 1.0.1 and so on). Players with the old version see **Missing map** until they update.

## Controls

| Key or mouse | What it does |
|---|---|
| click, drag | select, move (everything selected moves together) |
| `Shift` / `Ctrl` + click | add an object to the selection, or take it out |
| `Shift` + drag on empty ground | select everything in a box |
| drag from the gallery | place a new object |
| `R` / `Shift+R` | turn 90 degrees |
| `Q` / `E` | turn 15 degrees |
| `Del` | remove, or bring back |
| `Ctrl+C` / `Ctrl+V` | copy / paste at the mouse |
| `Ctrl+Z` / `Ctrl+Y` | undo / redo |
| `Ctrl+S` | save |
| `W` `A` `S` `D` / arrows | move the camera (Top: pan; 3D: move level) |
| hold the right button (3D) | look around; `W` `S` fly, `A` `D` sideways, `E`/`Space` up, `Q`/`Ctrl` down, wheel sets the speed |
| wheel | zoom towards the mouse |
| middle drag | pan |
| `Alt` + left drag (3D) | orbit |
| `Shift` | move three times faster |
| `F` | frame the selection |
| `Tab` | switch between Top and 3D |
| `Esc` | deselect, stop placing |
| `?` | show every control |

## Troubleshooting and questions

**"No game files in that folder."** Choose the `GNome Data` folder next to `GNome.exe`. If you haven't played
yet, start the game once from the launcher first. The editor reads the game files the launcher set up.

**I saved, but the game plays the old map.** Check these in order:

- Did you start the map again? Objects you added appear the next time it starts.
- Is **Mods > Map mods** on in the launcher?
- Is the map ticked in **Tools > Map mods**?

The game's log (Tools > Open the logs folder) says which file it used, for example
`[maps] table 9378 loaded from ...`, or why it ignored one.

**My friend sees "Missing map".** They need your map at the same version. Send them the zip from **Share**, or
have them install it from the Mod browser. Saving a new map changes its version, so share it again after you
change it.

**Can I change the ground or the sky?** Not yet. A new map uses the ground, sky and rules of the map it starts
from. You choose those with **Start from**.

**Can I make a new single-player mission?** No. Missions are scripts. The editor changes the layout of an
existing mission, and the mission's goals stay the same. If you move an object the mission waits for (a target,
a gate), the mission looks for it in the new place.

**Why are removed objects still listed?** The mission's scripts refer to objects by their row number, so the
editor never renumbers rows. A removed object stays as a crossed-out row, and new objects are added at the end.

**Where is everything saved?** All of it is in `GNome Data\Maps`:

- `Replace\` holds your changes to the game's maps;
- `<name>\` holds a new map;
- `Backups\` holds History.

Delete any of them and the game simply uses its own maps.

**Does the editor upload anything?** No. It is a page that runs on your PC. It reads the game files you choose,
and it saves only into `GNome Data\Maps` or as a download.
