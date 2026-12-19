# Making maps for G-Nome

G-Nome comes with a map editor. With it you can change any mission or multiplayer map, or make a new
multiplayer map of your own, play it with friends and share it in the launcher's Mod browser.

You can't break the game's own maps. The editor never writes the game's files. Your changes are kept
separately in `GNome Data\Maps`, and **Restore original** always brings a map back exactly as it shipped.

**Open the editor:** in the launcher, click **Open the map editor** at the top of the **Mods** page, or go to
<https://carl-prewitt.com/gnome-map-editor/> (Edge or Chrome; nothing to install).
The page only hosts the tool: it reads the maps from your own G-Nome folder on your PC, and nothing is
uploaded. A short illustrated tutorial is at <https://carl-prewitt.com/gnome-map-editor/guide.html>.
To use it offline, open `tools/map-editor/index.html` from this repository instead.

![The map editor with Hell on Ice open, the object gallery on the left](docs/screenshots/maps/editor-gallery.jpg)

- [1. Open the editor](#1-open-the-editor)
- [2. Change a map](#2-change-a-map)
- [What objects do on their own](#what-objects-do-on-their-own)
- [Sides and orders](#sides-and-orders)
- [Sky, colours and ground](#sky-colours-and-ground)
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

1. In the launcher, click **Open the map editor** at the top of the **Mods** page. It opens the editor in your
   web browser (**Edge or Chrome**). It is a plain web page: nothing to install, and it contains no game data.
   Offline, open `tools/map-editor/index.html` from this repository instead.
2. Click **Open game files** and choose the **GNome Data** folder next to `GNome.exe`. You can also drop the
   folder onto the page. Your files are read in the page and are never uploaded.
3. Pick a map in the list. It is grouped into Campaign, Multiplayer and Your new maps.

The first time you open the editor, three tips walk you through these steps.

![First run: the editor shows where to start](docs/screenshots/maps/editor-first-run.jpg)

Firefox and Safari work too, but they can only read: when you save, they ask where GNome Data is if they can,
and otherwise download the file for you to put in place.

## 2. Change a map

- **Move:** click an object and drag it. **Snap** in the top bar sets the grid.
- **Turn:** press `R`, which turns it 90 degrees, or `Q` and `E`, which turn it 15 degrees. Ridges, river
  pieces and mesas always turn in quarter turns, so the pieces line up and join.
- **Remove:** press `Del`. Press it again to bring the object back.
- **Add:** drag a picture from **Add objects** onto the map, or click the picture and then click the map.
  Hover over a picture to see the object turn. Use the buttons (Vehicles, Buildings, Terrain, Trees, Items &
  triggers) or the search box to find one, for example "tree", "bridge", "turret" or "Union". **Terrain** holds
  what shapes the land: ridges, mesas, rocks, mountains and river pieces. Pieces made for another environment
  (a desert rock on an ice map) are shown faded at the end: their colours come out wrong on this map.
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

## What objects do on their own

An object you add is not just a picture: the game gives it the same brain it gives the mission's own units.
This is what each kind did in mission 1-1 and on Hell on Ice when left as it is:

| You add | In a campaign mission | In a network game |
|---|---|---|
| A HAWC, tank or soldier | It joins **your** side. It guards where it stands and attacks the mission's enemies and turrets it can see. It doesn't follow you, and the mission's goals don't count it. | It belongs to no player. The host's computer runs it, and it attacks units of other sides near it, turrets included. |
| A rocket tower or gun turret | It fights for its own side: it attacks HAWCs and vehicles of other sides, your added HAWCs too. It ignores a pilot on foot. | The same. Which players it treats as enemies depends on the side the game gave each player. |
| A pop-up turret | It stays shut and does nothing. In the game's missions a control building opens it. | The same. |
| A building | It does nothing. Units of other sides may attack it. | The same. |

So an added HAWC in a mission is an ally, not an enemy, unless you say otherwise. That is what **Sides and
orders** is for.

## Sides and orders

Select a unit, a turret or a building. The **What it does** part of the panel says what it does on its own,
and lets you change it:

- **Side:** *Enemy* fights you and your allies (in a mission it joins the mission's enemies, so the mission's
  kill goals may count it). *Friendly* fights on your side. *Neutral* fights nobody, and nobody fights it.
- **Orders** (HAWCs, tanks and soldiers):
  - *Guard here*: stays near where it starts and attacks anything hostile within **Range**.
  - *Patrol*: drives a route of waypoints, round and round, and stops to fight anything it meets on the way.
    Click **Add waypoints**, then click the map for each stop (each one is an invisible trigger zone);
    `Esc` or **Done adding** stops. The route is drawn while the unit is selected.
  - *Hunt the player*: comes straight for you, wherever you are, and attacks.
  - *Follow the player*: stays close to you.
- Turrets can only *Guard here* or *Hunt the player* (they can't move; hunting means firing at you once you are
  in range). Giving a pop-up turret a side or orders wakes it. Buildings have a side only.

![Sides and orders: an enemy HAWC on patrol, its route drawn on the map](docs/screenshots/maps/editor-unit-orders.jpg)

![In the game: the hunting HAWC comes for the player and fires](docs/screenshots/maps/game-hunter.jpg)

**Sides are IFF codes.** In a mission, two vehicles or turrets only fight when their IFF codes differ (the
game's own hostility check, script 2080; a unit with code 0 fights nobody). So an *Enemy* unit you add has the
mission's enemy code, and once the player dials that code in (the IFF objectives, like *Obtain IFF code from
motor pool* in 1-3 Convoy), your enemy turrets and HAWCs leave the player alone, exactly like the mission's
own units. A pop-up turret then stays shut. Tested in 1-3 with three enemy pop-up turrets beside the road:
with a different code they opened and attacked the passing HAWC; with the player's code they never did. Two
limits: a pilot **on foot** is judged by team, not by IFF code, so turrets still fire at you outside a vehicle;
and when a mission sounds the alarm it changes only its own units' codes (1-3 re-codes the convoy), so your
added units stay quiet unless a script mod changes them too. The **Convoy: the turret field** mod in the Mod
browser does exactly that: twelve pop-up turrets guard the road to the motor pool, they go quiet once you dial
in the convoy's code, and its copy of the alarm script (8793) re-codes them with the convoy, so blowing your
cover wakes the whole field.

In a network game the host's computer runs every unit, as the game always does. *Enemy* fights every player
there, and *Friendly* counts as neutral, because players don't share one side. *Hunt* and *Follow* go for the
nearest player.

### Team maps: lanes, towers and a base to destroy

On a network map, **Side** also offers *Team 1* and *Team 2*. Host with **Deathmatch** and **Team Play** on, and
those units fight for that team: they leave its players alone and attack the other team. Two more settings:

- **Back after (s)**: when the unit is destroyed it is rebuilt where it started, with the same
  side and orders, after that many seconds (like HAWC Regeneration, but for any unit). Leave it at 0 for units that
  stay dead.
- **Its team loses when it is destroyed** (team units): make one building each team's headquarters. Destroy
  the other team's and you win.

Players come back on their own team's side too: team 1 at the start places in the even slots (start 0, 2, 4,
6), team 2 at the odd ones. With two players the host is team 1 and the joiner team 2; with more, choose Team 1
or Team 2 for each player in the lobby (by default players 3 and 4 get teams 3 and 4, which the map's units
treat as enemies).

**Three Lanes** (in the Mod browser) is the example: Merc against Darken on Fields of Fire, three lanes with two
towers each, two HAWCs per lane per side marching on the enemy base and coming back 40 seconds after they fall,
and a headquarters at each end. Open it in the editor to see how it is made.

Units drive straight at where they are going: they don't find a way round. A river or a ridge in between
stops them (on Hell on Ice a hunter paced the river bank opposite its target). Leave a clear run, or a bridge in
line.

## Sky, colours and ground

**This map** in the right-hand panel has **Look**: the sky picture, the colours, the fog and the ground. There
are four environments (desert, ice, green and dark), each with three skies. It works for the game's missions,
for multiplayer maps and for new maps.

![The same mission with the ice look](docs/screenshots/maps/game-look-ice.jpg)

Each environment's trees, rocks, mesas and river pieces are drawn in that environment's own colours. When you
change the look to another environment, the editor offers to swap them for the new environment's twins (same
kind, about the same size). Dark maps have no trees of their own, so trees stay as they are. `Ctrl+Z` undoes
the swap.

![Changing the look offers to swap the scenery](docs/screenshots/maps/editor-look.jpg)

What you can't change:

- **Painting the ground** (grass here, dirt there). The game has no ground map. It covers the whole play
  area with one pattern of four tiles for the environment, so there is nothing to paint. Tiles from another
  environment come out in the wrong colours. To shape the land, place terrain pieces: rivers, rocks, ridges and
  mesas.
- **Hills and valleys.** The ground is flat everywhere: the game has no heights. Ridges, mesas and mountains
  are objects standing on the flat ground.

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

The launcher can do the same without the editor: click **Map mods (restore the game's maps)** at the top of the
**Mods** page. That window lists every map you changed and every new map you made.

- **Restore original** puts back the selected map.
- **Restore all original maps** puts back every changed map at once.
- Untick a map to turn it off without losing it.
- The **Map mods** setting (the tick box further down the Mods page) turns every map change off at once.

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

- `map.json`: the name, description, author, base map, play area, version, and the look and units' orders
  if you set them;
- `map.table`: the objects;
- `thumbnail.png`: a picture of the map.

![Editing a new map: a few objects selected, the This map panel on the right](docs/screenshots/maps/editor-new-map-editing.jpg)

**Big maps online.** A network game names each object with a number from 1 to 255, so on a map with more than
255 objects the game quietly renumbers the ones you added: anything that can be shot or that moves gets a
number below 256, and ground decals, rocks, trees, triggers and markers take the numbers above (they never
travel over the network). So a big map plays the same on every PC as long as it has no more than about 250
units and buildings in all; the log says so if a map has more. Older versions also crashed the host when a network map had more than 40
units and installations (a 1997 bug, now fixed).

The setup screen's list scrolls, so there is room for 32 new maps at a time. The ground and sky come from the map you started from, unless you pick another **Look**. A new map
keeps its look and the units' sides and orders in `map.json`, so everyone who has the map plays it the same.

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
| `Q` / `E` | turn 15 degrees (terrain pieces: 90 degrees) |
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
| `Esc` | deselect, stop placing or adding waypoints |
| `?` | show every control |

## Troubleshooting and questions

**"No game files in that folder."** Choose the `GNome Data` folder next to `GNome.exe`. If you haven't played
yet, start the game once from the launcher first. The editor reads the game files the launcher set up.

**I saved, but the game plays the old map.** Check these in order:

- Did you start the map again? Objects you added appear the next time it starts.
- Is the **Map mods** setting on, on the launcher's Mods page?
- Is the map ticked in the **Map mods (restore the game's maps)** window (the button at the top of the Mods page)?

The game's log (Tools > Open the logs folder) says which file it used, for example
`[maps] table 9378 loaded from ...`, or why it ignored one.

**My friend sees "Missing map".** They need your map at the same version. Send them the zip from **Share**, or
have them install it from the Mod browser. Saving a new map changes its version, so share it again after you
change it.

**Can I change the ground or the sky?** Yes: **Look** in the **This map** panel (see
[Sky, colours and ground](#sky-colours-and-ground)). You can't paint the ground or make hills: the game has
one ground pattern per environment and no heights.

**My team units fight everyone.** Team sides need **Team Play** on when you host; without it they fight
like *Enemy*.

**I added an enemy HAWC but it helps me.** Added units join your side in a mission. Select it and set
**Side** to *Enemy* (see [Sides and orders](#sides-and-orders)).

**My pop-up turret does nothing.** Pop-up turrets wait for a control building to wake them. Give it a side or
orders and it opens.

**Can I make a new single-player mission?** No. Missions are scripts. The editor changes the layout of an
existing mission, and the mission's goals stay the same. If you move an object the mission waits for (a target,
a gate), the mission looks for it in the new place.

**Why are removed objects still listed?** The mission's scripts refer to objects by their row number, so the
editor never renumbers rows. A removed object stays as a crossed-out row, and new objects are added at the end.

**Where is everything saved?** All of it is in `GNome Data\Maps`:

- `Replace\` holds your changes to the game's maps (a `.json` file next to a `.table` holds its look and the
  units' sides and orders);
- `<name>\` holds a new map;
- `Backups\` holds History.

Delete any of them and the game simply uses its own maps.

**Does the editor upload anything?** No. It is a page that runs on your PC. It reads the game files you choose,
and it saves only into `GNome Data\Maps` or as a download.
