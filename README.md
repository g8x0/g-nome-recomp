<p align="center">
  <img src="docs/logo.webp" width="560" alt="G-Nome Recompiled logo">
</p>

# G-Nome: Native Recompilation

**G-Nome** (7th Level, 1997) is a Windows 95 combat game: you fight in mechs, in other vehicles and on foot across a four-chapter campaign. This project brings it back to modern Windows by recompiling the game's original x86 code into native C with [pcrecomp](https://github.com/sp00nznet/pcrecomp). Nothing is emulated and the old EXE is not wrapped: the game's own logic, physics, timing, scripts and saves run unchanged, with a modern renderer, launcher, multiplayer and modding on top.

<p align="center">
  <img src="Progress/GNome-hardware3D-combat-1080p.png" width="49%" alt="Mission 1 on the Hardware 3D renderer, a weapon shot in flight toward an enemy walker">
  <img src="docs/screenshots/snowfield-vehicle.jpg" width="37%" alt="Chapter 2 snowfield from a vehicle cockpit, an enemy walker ahead">
</p>

<p align="center">
  <b><a href="https://github.com/rages4calm/g-nome-recomp/releases/latest">Download</a></b> ·
  <a href="#getting-started">Getting started</a> ·
  <a href="https://www.youtube.com/watch?v=Ne-QahQxoAA">Video guide</a> ·
  <a href="#whats-new">What's new</a> ·
  <a href="#every-feature-and-where-to-find-it">All features</a> ·
  <a href="MODDING.md">Modding guide</a> ·
  <a href="https://carl-prewitt.com/gnome-map-editor/">Map editor</a> ·
  <a href="MULTIPLAYER.md">Multiplayer</a> ·
  <a href="#controls">Controls</a> ·
  <a href="https://github.com/rages4calm/g-nome-recomp/issues/new/choose">Report a bug</a> ·
  <a href="#community-and-contact">Discord</a>
</p>

<p align="center"><a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a></p>

> **Beta.** Every campaign and training mission starts and plays, and multiplayer works over the internet, but expect bugs and please report them. See [Status](#status).

**No game files are included**, here or in the download. You need your own copy of the original G-Nome CD; the download copies the game from it the first time it runs. G-Nome is © 7th Level; this project is not affiliated with or endorsed by its rights holders.

## Getting started

<a href="https://www.youtube.com/watch?v=Ne-QahQxoAA"><img src="https://i.ytimg.com/vi/Ne-QahQxoAA/hqdefault.jpg" width="320" align="right" alt="G-Nome Recompiled: Overview and Setup Trailer, a video by DarkShadowRage"></a>

**Prefer to watch?** DarkShadowRage made a [video tour and setup guide](https://www.youtube.com/watch?v=Ne-QahQxoAA) (*G-Nome Recompiled: Overview & Setup Trailer*).

**You need your own G-Nome CD** (the original 1997 US English disc, or a BIN/CUE dump of it).

1. Download `GNome.exe` from the [latest release](https://github.com/rages4calm/g-nome-recomp/releases/latest).
2. Open it. If Windows shows **"Windows protected your PC"**, click **More info**, then **Run anyway** ([why](#good-to-know)).
3. When it asks where your CD is, pick the disc drive (or your `.cue` file). That takes about a minute.
4. Press **Play**.

Everything goes into a **`GNome Data`** folder next to `GNome.exe`: keep the two together. The launcher updates itself from this page when a new version is out.

**Using [RecompLauncher](https://recomplauncher.com)?** Add G-Nome there instead and give it your CD's `.cue` dump: it checks the disc, copies the game once, and Play starts it directly. Renderer, widescreen, frame rate, lighting, window mode, controls and volume are on its settings screen; saves and settings are backed up with the game, and Big Picture mode starts it full screen. Everything stays in the game's `recompdata` folder, G-Nome's own updater is off (RecompLauncher brings each release), and *Open G-Nome's Own Launcher* on the game's page leads to `GNome.exe` for online play by code, the public game list, the Mod browser and button remapping.

Something broke? In the launcher, **Tools > Make a bug report**, then [open an issue](https://github.com/rages4calm/g-nome-recomp/issues/new/choose) and drag the zip in.

## What's new

- **0.1.31**: **invite links**. *Tools > Copy invite link* gives you a link to paste in Discord or any chat. Friends click it and press Join, and G-Nome opens already set to join your game: no code to type, no accounts, no port forwarding.
- **0.1.30**: **see further**: *Draw distance* (up to 3x as far, either renderer), *Full detail at any distance* (HAWCs and buildings keep their close-up models, no more popping), and with Sun shadows on you can turn off *The game's own shadows* to keep only the soft ones. Requested by Leo-Tyrant ([#1](https://github.com/rages4calm/g-nome-recomp/issues/1)) and DarkShadowRage.
- **0.1.29**: **smooth controller**. The sticks now steer and aim smoothly in proportion to how far you push them, instead of stuttering, and the left stick sets your speed directly through the game's own 1997 joystick throttle: push to walk, let go to stop, pull back to reverse (MechWarrior 5 style; *Hold* keeps the classic throttle). New *Controller aim speed* and *Stick dead zone* settings. Thanks to the tester with the Elite 2 controller who reported it.
- **Modding showcase: the GN-HAWC Mk II** (Mod browser, works with 0.1.28): a modern Sentry HAWC made in Blender 5.3 with 1024 x 1024 full-colour textures, about nine times the detail of the 1997 model, walking, fighting and blowing up with the game's own animations. Watch it [walk](https://github.com/rages4calm/g-nome-recomp/releases/download/v0.1.28-beta/hawc-mk2-orbit.mp4) and [fight, with sound](https://github.com/rages4calm/g-nome-recomp/releases/download/v0.1.28-beta/hawc-mk2-fight.mp4); how it was made, step by step: [MODDING.md](MODDING.md#showcase-the-gn-hawc-mk-ii). Model mods now get full-colour textures at any size in Hardware 3D, and a texture bug that drew new textures white is fixed in `tools/gnome_models.py`.
- **0.1.28**: **team maps**: units and buildings can fight for Team 1 or Team 2, come back a while after they are destroyed, and a team's headquarters can decide the game, so you can build lane battles in the [map editor](https://carl-prewitt.com/gnome-map-editor/). Two new mods in the Mod browser: **Three Lanes** (Merc vs Darken, three lanes of towers and marching HAWCs) and **Convoy: the turret field** (DarthBotto's idea: a pop-up turret field on 1-3 that goes quiet once you dial in the convoy's code). The editor now warns when a map has too many units to play online.
- **0.1.27**: a fix for a **1997 crash** that took the host down at the start of any network game with more than 40 tanks, HAWCs and turrets (big custom maps, and co-op missions), **big maps online** (more than 255 objects stay in sync between players), room for **32 new maps** in the setup list, and **text mods**: change mission objectives, mission names and labels with a `Text.txt` ([how](MODDING.md#text-objectives-mission-names-labels)).
- **0.1.26**: **[RecompLauncher](https://recomplauncher.com) support**: add G-Nome there, give it your CD's `.cue` dump, and it sets the game up and plays it, with its main settings on the game's page. Nothing changes for the normal download.
- **0.1.25**: **wide-screen menus** for 2D art mods (a 16:9 menu frame now fills the screen in True widescreen), a fix for menu art that let bits of the original menu show through at every edge, the modding guide first on the launcher's **Mods** page, and `tools/gnome_art.py`, which makes ready-to-paint wide-screen canvases and checks your art folder ([how](MODDING.md#wide-screen-menus-cockpits-and-huds)).
- **0.1.24**: the **public game list** is live (host with *Multiplayer > List my game publicly*, find games with *Tools > Browse public games*), and the on-foot **pilot health readout** can be turned off (*Gameplay > Pilot health on screen*).
- **0.1.23**: the [map editor](https://carl-prewitt.com/gnome-map-editor/), script mods, glTF model mods, the Mod browser, four new multiplayer modes, the co-op campaign, the spectator camera, photo mode, the kill-cam and new lighting.

Every version's notes: [Releases](https://github.com/rages4calm/g-nome-recomp/releases).

## Every feature and where to find it

The launcher has a page for each area. *Page > Setting* below means: that page in the launcher's left column, then that setting.

### Graphics and display

| Feature | Where | Notes |
|---|---|---|
| **Hardware 3D renderer** (Preview): the world drawn on the GPU at your screen's resolution, up to 16x anisotropic filtering and 8x MSAA | *Graphics > 3D renderer* | The **Original** software renderer stays available, pixel for pixel as in 1997 |
| **True widescreen**: more of the world at the sides, cockpit and HUD as designed in the middle | *Display > Wide screens* | Needs Hardware 3D. Also: original 4:3 with bars, or stretch to fill |
| **60 or 120 fps** in missions and multiplayer (the game ran at 30) | *Display > Frame rate* | Animations, eject flights and AI aim keep their original speed |
| **New lighting** (Preview, off): sun shadows, glow, smooth fog, contact shadows | *Graphics* page, one switch each | Hardware 3D. *The game's own shadows* off leaves only the soft sun shadows |
| **Draw distance** up to 3x: the haze and the far edge move out together | *Graphics > Draw distance* | Either renderer; builds on the game's own Detail setting |
| **Full detail at any distance**: no switching to simpler models far away (no popping) | *Graphics > Full detail at any distance* | Either renderer |
| Output filters: sharp bilinear, smooth, original pixels, integer scale, CRT | *Graphics > Output filter* | |
| Fullscreen | **F11**, or *Display > Start fullscreen* | |
| Keep playing when you click away | *Display > Keep playing when you click away* | Off pauses and goes quiet like 1997 |

### Gameplay

| Feature | Where | Notes |
|---|---|---|
| **Smarter AI** in multiplayer, and **smarter campaign partners** | *Gameplay* page | Enemies in the campaign play exactly as in 1997 |
| **Kill-cam**: the last 8 seconds replay when your unit is destroyed | *Gameplay > Kill-cam* | Single player; Space skips |
| **Pilot health on screen** when you are on foot (red at 25%) | *Gameplay > Pilot health on screen* | On by default |
| **Photo mode**: freeze the mission and fly a free camera | **F7** in a mission | F5 saves a PNG to `Pictures\G-Nome` |
| **MechWarrior-style controls**: mouse aim and torso twist, WASD | *Controls > MechWarrior-style mouse and WASD* | See [Controls](#controls) |
| **Controller** (any Xbox-style pad), smooth analog turning, aiming and speed, every button remappable | *Controls* page | Direct or hold throttle, aim speed, dead zone, inverted aim |
| Fixes for 1997 bugs: pilots ejected into ridges and units stuck in walls are freed, recentering lands exactly on centre, IFF codes show from the start | always on | |

### Multiplayer ([MULTIPLAYER.md](MULTIPLAYER.md))

| Feature | Where | Notes |
|---|---|---|
| **Invite links**: paste a link in chat, friends click it to join | *Tools > Copy invite link* | Everyone needs 0.1.31 or later and has opened G-Nome once. *Multiplayer > Open invite links* turns them off on your PC |
| **Online play by code**: the host gets a 6-letter code, friends type it in | *Multiplayer > Online play*, then *Tools > Online game code* | No port forwarding, no VPN, works on Starlink and phone internet |
| **Public game list**, with optional name and password | Host: *Multiplayer > List my game publicly*. Players: *Tools > Browse public games* | |
| Same home network | In the game: *Network > Join* | Host may need *Tools > Allow multiplayer through Windows Firewall* once |
| **Four new modes**: Hijack, Pilots only, Last pilot standing, Hold the beacon | In the game's setup screen: click the *Deathmatch* arrow again | Older versions can join; they play deathmatch |
| **Co-op campaign** (experimental): two players play the story missions | *Multiplayer > Co-op campaign* (host) | Tested with two players |
| **Scoreboard** with kills, deaths and the frag limit | Hold **F6** | |
| **Spectator camera** | **F8**; Space follows the next player, Backspace flies free | |
| Kill messages for AI kills, a King of the Hill countdown, frag limits 1-20 | always on | |

### Modding ([MODDING.md](MODDING.md))

All mod settings are on the launcher's **Mods** page, which also has the buttons **Open the modding guide**, **Mod browser**, **Open the map editor**, **Script mods**, **Map mods** and **How to make maps**. Changes show while the game runs.

| You want to change | How | Guide |
|---|---|---|
| Any texture in the 3D world | Export, repaint or upscale, drop it in `Textures\Replace` | [Textures](MODDING.md#textures) |
| Any 3D model | Export OBJ or glTF, edit in Blender, drop it in | [Models](MODDING.md#models), [glTF](MODDING.md#model-mods-change-the-games-own-models-gltf-and-blender) |
| Menus, cockpit, HUD, gauges, at any resolution | Export, repaint, drop it in `Art\Replace` | [2D art](MODDING.md#2d-art-menus-cockpit-hud) |
| **Wide-screen menus and cockpits** | `tools/gnome_art.py wide` makes the canvas | [Wide-screen](MODDING.md#wide-screen-menus-cockpits-and-huds) |
| Intro and story movies | Drop an upscaled video in `Movies` | [Movies](MODDING.md#movies) |
| Maps: where everything stands, the look, unit orders, new multiplayer maps | **[Map editor in your browser](https://carl-prewitt.com/gnome-map-editor/)** ([5-minute tutorial](https://carl-prewitt.com/gnome-map-editor/guide.html)) | [MAPS.md](MAPS.md) |
| Mission and rule scripts | `tools/gnome_script.py` (all 2,342 scripts decompile and compile back) | [Scripts](MODDING.md#scripts-missions-and-rules) |
| Install other people's mods | *Mods > Mod browser* | [Sharing](MODDING.md#making-and-sharing-a-pack) |

![The GN-HAWC Mk II, a model mod made in Blender, in a fight in mission 1-3](docs/screenshots/models/hawc-mk2-fight.jpg)

*What a model mod can do: the [GN-HAWC Mk II](MODDING.md#showcase-the-gn-hawc-mk-ii) in a fight.*

### Launcher and files

| Feature | Where |
|---|---|
| Game manual, reference card and box art | *Manual & extras* (scans: [Good to know](#good-to-know)) |
| Updates | Offered when the launcher opens; *Tools > Check for updates* |
| Saves somewhere else (OneDrive, Dropbox) | *Saves > Save folder* |
| Playtest recorder: Ctrl+Shift+B marks a bug, Ctrl+Shift+N adds a note | *Diagnostics > Playtest recorder* |
| Bug report zip | *Tools > Make a bug report* |
| Music volume, separate from effects | *Audio* page |

## Controls

| Key | Action | Key | Action |
|---|---|---|---|
| Keypad + / - | Throttle up / down | 1-4 | Fire weapon 1-4 |
| Ctrl+Enter / Enter | Full throttle / stop | Tab / E | Next target / nearest enemy |
| Arrows | Turn and pitch | W | Auto-track target on / off |
| Space | Center torso (turns auto-track off) | Backspace | Eject |
| F1 / F2 | Network chat | Esc | Leave the mission |
| F11 | Fullscreen | F6 (hold) | Scoreboard in a network game |
| F7 | Photo mode (F5 saves a picture) | F8 | Spectator camera in a network game |

**MechWarrior-style controls** (*Controls > MechWarrior-style mouse and WASD*, off by default): the mouse twists the torso and aims, W/S throttle, A/D turn, left and right mouse buttons fire weapons 1 and 2. Auto-Tracking, Auto-Pilot and Next Waypoint move from W, A, S to T, G, N; every other key stays. *Mouse sensitivity* and *Invert mouse aim* are on the same page.

**Controller:** left stick forward and back is your speed (let go to stop, pull back to reverse) and left and right turns the legs; right stick twists the torso and aims the guns, gently or fast depending on how far you push; RT/LT/RB/LB fire weapons 1-4. Prefer the classic throttle that stays where you leave it? *Controls > Controller throttle > Hold*. *Controller aim speed* and *Stick dead zone* are there too.

## Screenshots

| | |
|---|---|
| ![Chapter 2: snowfield seen from the walker cockpit](docs/screenshots/ice-walker.jpg) | ![Chapter 3: infantry in a green valley, from a vehicle cockpit](docs/screenshots/green-valley-infantry.jpg) |
| *2-3 Canyon Maze* | *3-1 Scorp Crossing* |
| ![Chapter 1: a desert outpost from a vehicle cockpit](docs/screenshots/desert-outpost.jpg) | ![Chapter 4: dusk, seen from the walker cockpit](docs/screenshots/dusk-walker.jpg) |
| *1-3 Convoy* | *4-3 War Zone* |
| ![The map editor's object gallery with Hell on Ice open](docs/screenshots/maps/editor-gallery.jpg) | ![A desert mission played with the ice look](docs/screenshots/maps/game-look-ice.jpg) |
| *The map editor: every object with a picture and a name* | *Change a map's look: desert mission 1-1 in ice* |
| ![Scoreboard held with F6 in a three-player deathmatch](docs/screenshots/scoreboard.jpg) | ![HEALTH 67% on foot in a desert canyon](docs/screenshots/pilot-health.jpg) |
| *Hold F6 for the scoreboard* | *On foot, the pilot's health is shown* |

**True widescreen**: the same moment as *4-3 War Zone* at 16:9. The 4:3 picture is unchanged and the world continues past the cockpit.

![4-3 War Zone at 1920x1080 with true widescreen](docs/screenshots/widescreen-dusk-walker.jpg)

<details>
<summary><b>More screenshots</b>: multiplayer, the launcher, maps, King of the Hill</summary>

![Multiplayer lobby with two players](docs/screenshots/multiplayer-lobby.jpg)
![Three players in the same co-op match](docs/screenshots/multiplayer-three-players.jpg)

<p>
  <img src="docs/screenshots/companion-launcher.jpg" width="49%" alt="Companion launcher, Play page">
  <img src="docs/screenshots/companion-multiplayer.jpg" width="49%" alt="Companion launcher, Multiplayer page">
</p>

| | |
|---|---|
| ![Frozen Arena, a map made in the editor, in the game's network map list](docs/screenshots/maps/mp-host-map-list.jpg) | ![The editor's What it does panel: side, orders and a patrol route](docs/screenshots/maps/editor-unit-orders.jpg) |
| *A new map made in the editor, in the game's own map list* | *Give any unit a side and orders, with patrol routes* |
| ![Inside the Citadel: Team 1 holds the Citadel - 0:46](docs/screenshots/king-of-the-hill.jpg) | ![A building on the snow map in Hardware 3D](docs/screenshots/buildings-hardware3d.jpg) |
| *King of the Hill shows who holds the Citadel* | *Buildings render solid in Hardware 3D* |
| ![AI killed Bob](docs/screenshots/ai-kill-message.jpg) | ![Companion launcher, Gameplay page](docs/screenshots/companion-gameplay.jpg) |
| *Kills by AI players are announced* | *The launcher's Gameplay page* |
| ![Chapter 3: an enemy walker in a green valley](docs/screenshots/valley-walker.jpg) | ![Mission 1: an enemy walker exploding](Progress/GNome-hardware3D-kill-explosion-1080p.png) |
| *3-3 Raid on Ur-Ulit* | *A kill in mission 1, Hardware 3D* |

Every screenshot is a real capture of the running game or launcher, with no editing beyond cropping. The scoreboard, health, Citadel and AI-kill shots set up the situation with the game's test switches; the picture itself is the live game. More in [Progress](Progress/README.md).

</details>

## Status

| Area | State |
|---|---|
| Campaign: all 22 missions, chapters 1-4 | **Start and play** on both renderers, no faults ([COVERAGE.md](COVERAGE.md)) |
| Training: T1-T3 | **Start and play** on both renderers |
| Missions played to a win | 1-1, 3-1 and 4-5 unlock the next mission. Chapter 2's missions need a human pilot to finish (escorts, timed objectives) |
| Save and load | **Works** on both renderers |
| Intro movies, briefings, menus | **Work** |
| Hardware 3D renderer | **Preview**: all missions pass and match the original's drawing order |
| Controller | **Works** |
| Multiplayer over the internet | **Works**: three and four players in co-op and deathmatch with AI; online play by code and the public game list tested on the live relay |
| Deathmatch damage, kills, scores | **Works**, with an in-match scoreboard; more testing with 5-8 players welcome |
| Map editor, map and script mods | **Works**: edited and new maps tested in missions and two-player network games |
| Co-op campaign | **Experimental**: all 22 missions tested with two players on one PC |
| Clean-machine testing | **Not done yet** |
| Public download | **Beta**: [GNome.exe](https://github.com/rages4calm/g-nome-recomp/releases/latest), sets itself up from your own CD |

Help wanted: if you own the game, grab the [beta](https://github.com/rages4calm/g-nome-recomp/releases/latest) and [tell us](https://github.com/rages4calm/g-nome-recomp/issues/new/choose) what breaks, especially multiplayer with three or more players.

## Good to know

<details>
<summary><b>"Windows protected your PC", antivirus, music, where files go, manual scans</b></summary>

- **"Windows protected your PC" (SmartScreen).** It shows for new programs that aren't code-signed, not because anything is wrong. Click *More info*, then *Run anyway*. Only do that for a copy downloaded from this repo's Releases page.
- **Antivirus.** A few antivirus programs flag new, unsigned games. If yours quarantines `GNome.exe` or `GNomeNative.exe`, restore it, allow it, and tell us in an issue.
- **Music.** The soundtrack is CD audio. It's copied from a real CD in a drive or a `.cue` dump. A lone `.iso` or mounted image has no music; the game plays fine without it. Run *Game setup* again later to add it.
- **Where things are.** Everything (the game files copied from your CD, saves, settings, logs, mods) goes in **`GNome Data`** next to `GNome.exe`. If that folder can't be written (for example under Program Files), `%LOCALAPPDATA%\GNomeStatic` is used instead. *Tools > Open the mods folder* opens it.
- **Manual.** *Manual & extras* shows the game's README and installer art from your own CD. Scans of the printed manual, reference card and box are available [here (MediaFire)](https://www.mediafire.com/file/rmtgbcjkxwo0y9x/G-Nome_Manual_%26_Box_Scans_%26_Ref_Sheet.zip/file); this project doesn't host them. *Tools > Add the manual scans* adds the zip to Manual & extras.
- **Multiplayer over the internet.** Host: *Multiplayer > Online play > Host an online game*, press Play, then in the game *Network > Host > Internet TCP/IP*. *Tools > Online game code* shows and copies your code. Friends: *Online play > Join an online game*, type the code, press Play, then *Network > Join > Internet TCP/IP*. On the same home network leave *Online play* off. Also possible: the host's address with the port forwarded, UPnP, or a VPN app. More in [MULTIPLAYER.md](MULTIPLAYER.md#playing-over-the-internet).
- **Updates.** The launcher checks GitHub when it opens and offers new versions. An update replaces `GNome.exe` where it is (checked against GitHub's published SHA-256 first) and leaves `GNome Data` alone.

</details>

## For developers

<details>
<summary><b>Building it yourself, and how it works</b></summary>

You need Windows, an image of your own CD in `G-Nome Disc Dump/` (`G_NOME.BIN` + `.CUE`), and Python, Git, CMake with Ninja, the MSVC x86 Build Tools and the .NET 10 SDK.

1. Run `Setup.cmd`. It extracts the game data, generates the C, compiles the native game and builds the launcher.
2. Run `Play.cmd`.
3. `python tools/build_bundle.py --release --output release/GNome.exe` builds the public download (no game files). Without `--release` it builds a private, ready-to-play copy with the game files inside, which must never be published.

`tools/build-native.cmd` rebuilds the native code after a change. Extracted data, generated C and build output stay in ignored local folders.

**How it works**

1. **Recompile.** pcrecomp disassembles each original 32-bit module (`G-NOME.EXE`, RenderWare 2, the network, movie and script modules) and lifts every function to C, running on pcrecomp's runtime, which provides the Windows and DirectX pieces the game uses, DirectPlay included.
2. **Keep the game's brain.** The 7th Level script engine, mission scripts and data are the originals, running as they did in 1997.
3. **Modern output.** Frames go through Direct3D 11. In Hardware 3D mode, RenderWare's polygons are sent to the GPU instead of the software rasteriser. HUD, cockpit and game logic stay the same.
4. **Small G-Nome-side fixes** live in `native/`. Fixes to the toolkit go upstream to pcrecomp, for example [sp00nznet/pcrecomp#272](https://github.com/sp00nznet/pcrecomp/pull/272) for multiplayer (merged).

Start with [HANDOFF.md](HANDOFF.md) for the current state and how to reproduce every test. [VALIDATION.md](VALIDATION.md) has the early test log, [HARDWARE_PREVIEW.md](HARDWARE_PREVIEW.md) covers the GPU renderer, and [docs/MODEL_FORMATS.md](docs/MODEL_FORMATS.md) the model file formats.

</details>

## Community and contact

Discord: **Chrono.Trigger**

Join [**R.A.I.D. — Retro AI Development**](https://discord.gg/Ad9BwSzctP) to follow development, share feedback and discuss retro ports, reverse-engineering and recompilation. I post all my work there.

## Credits

- **[DarkShadowRage](https://www.youtube.com/user/DarkShadowRage2)**: the reason this project exists. He asked for G-Nome to be brought back, supplied the game manual scans, reference card and launcher art, and kept the feedback coming. He also streams on [Twitch](https://www.twitch.tv/darkshadowrage), so go say hi. He also made the [overview and setup video](https://www.youtube.com/watch?v=Ne-QahQxoAA).
- **7th Level**: for making G-Nome in 1997.
- **[pcrecomp](https://github.com/sp00nznet/pcrecomp)** by sp00nznet and contributors: the static recompilation toolkit this is built on.
- **[Companion launcher](https://github.com/rages4calm/companion-launcher)**: the launcher shell.

## Licence

The project's own code is under the [MIT licence](LICENSE). Toolkits it fetches keep their own licences: [pcrecomp](https://github.com/sp00nznet/pcrecomp) (MIT) and [companion-launcher](https://github.com/rages4calm/companion-launcher) (MIT). G-Nome itself, its data, art, music and manual remain the property of their rights holders and are not part of this repository.
