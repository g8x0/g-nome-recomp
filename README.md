# G-Nome: Native Recompilation

**G-Nome** (7th Level, 1997) is a Windows 95 combat game: you fight in mechs, in other vehicles and on foot across a four-chapter campaign. This project brings it back to modern Windows by recompiling the game's original x86 code into native C with [pcrecomp](https://github.com/sp00nznet/pcrecomp). It doesn't emulate the game or wrap the old EXE. The game's own logic, physics, timing, scripts and save files run unchanged, and on top of that come a Direct3D 11 presenter, an optional GPU renderer and a modern launcher.

> **Work in progress.** Every campaign and training mission starts and plays on both renderers, and LAN multiplayer works again, but this is not a finished release yet. See [Status](#status).

<p align="center">
  <img src="Progress/GNome-hardware3D-combat-1080p.png" width="49%" alt="Mission 1 on the Hardware 3D renderer, a weapon shot in flight toward an enemy walker">
  <img src="docs/screenshots/snowfield-vehicle.jpg" width="37%" alt="Chapter 2 snowfield from a vehicle cockpit, an enemy walker ahead">
</p>

**No game files are included**, in this repository or in the download. You need your own copy of the original G-Nome CD; the download copies the game from it the first time you run it ([Getting started](#getting-started)). G-Nome is © 7th Level; this project is not affiliated with or endorsed by its rights holders.

## Features

**Runs natively**
- The game's own x86 modules (`G-NOME.EXE`, RenderWare 2, the network, movie and script modules) are statically recompiled to C and built as one native Windows program.
- No emulator, no DOSBox, no Windows 95 compatibility shims, no DirectPlay install, no disc in the drive.
- Gameplay, physics, timing and saves are untouched: everything the game decides is still the 1997 code deciding it.

**Looks better**
- Direct3D 11 presentation at any window size or fullscreen (F11), with the original 4:3 picture preserved.
- Output filters: sharp bilinear, smooth, original pixels, integer scale and CRT.
- **Hardware 3D (Preview)** renderer, which draws the world geometry on the GPU at your screen's resolution:
  - texture filtering up to 16x anisotropic;
  - up to 8x MSAA;
  - perspective-correct textures;
  - extra terrain detail.
- The **Original** software renderer stays available, pixel for pixel as it was.
- **True widescreen**: more of the world at the sides, cockpit and HUD as designed in the middle. Or stretch to fill, or the original 4:3.
- Hardware 3D draws in the same order as the original renderer, so ravines, hill edges and shadows look as they did in 1997 and buildings stay solid.
- **60 or 120 fps** in missions and in multiplayer (the 1997 game ran at 30), with eject flights, hatch animations and AI aiming kept at their original speed.
- Menus and still screens run at your monitor's refresh rate.
- **New lighting (Preview, Hardware 3D, off by default)**: sun shadows, glow on fire and explosions, smooth per-pixel fog and contact shadows, each switched on separately on the launcher's *Graphics* page.

**Built to be modded** ([the modding guide](MODDING.md))
- **Textures**: export every texture you see as a PNG, repaint or upscale it, drop it in.
- **3D models**: export every model as OBJ + textures for Blender, and replace it with your own, at any detail. It still moves, animates and is lit by the game.
- **2D art**: export and replace menus, the cockpit, HUD panels and gauges at any resolution with soft edges, including **wide-screen cockpits and HUDs** that fill a 16:9 screen.
- **Movies**: drop in an upscaled intro or story video at any resolution and frame rate.
- **Maps**: a **[map editor in your browser](https://carl-prewitt.com/gnome-map-editor/)** with a picture gallery of every object. Change any mission or multiplayer map, choose its look (desert, ice, green or dark), give units a side and orders (guard, patrol, hunt, follow), or make **new multiplayer maps** that show up in the game's own map list. The game's own maps can always be restored. See [MAPS.md](MAPS.md).
- **Scripts**: all 2,342 of the game's mission and rule scripts can be decompiled to readable text, changed and compiled back (`tools/gnome_script.py`).
- **glTF models**: export the game's models to glTF for Blender and import your own back (`tools/gnome_models.py`, [MODEL_FORMATS](docs/MODEL_FORMATS.md)).
- **Mod browser**: install, update and remove shared mods in one click from the launcher's *Mods* page; every download is checked against its published fingerprint.
- Changes show up while the game runs; no restart.

**Plays better**
- **Smarter AI** (launcher *Gameplay* page, on by default): in multiplayer, AI players steer around terrain, lead their shots and stay in sync on every player's screen instead of driving into hills. In the campaign, only your AI partners get smarter: they follow your path (across bridges too) and aim better, while enemies play exactly as in 1997. Either can be switched back to the original AI.
- **Photo mode (F7)**: freezes the mission and frees the camera: mouse to look, W/A/S/D and Q/E to fly, Z/X to zoom, F5 saves a PNG to `Pictures\G-Nome`.
- **Kill-cam** (single player, launcher *Gameplay* page): when your unit is destroyed, the last seconds replay from behind your killer or circling your unit. Space skips it.
- **Health readout on foot**: when you leave your HAWC, the pilot's health shows in the helmet view (it turns red at 25%). *Gameplay > Pilot health on screen* turns it off.
- Fixes for things the 1997 game got wrong: a pilot ejected into a ridge or a unit stuck in a wall is freed; recentering (Space) lands exactly on centre and turns auto-tracking off; IFF codes show from the start of a mission.
- Xbox-style controller support, with optional inverted aim.
- Optional MechWarrior-style controls: mouse aim and torso twist, WASD movement, mouse buttons fire. See [Controls](#controls).
- Native audio through XAudio2, with music volume separate from effects and dialogue.
- The launcher remembers its size and position, and the game leaves your Windows volume where you set it.
- Saves, settings and logs live in a `GNome Data` folder next to `GNome.exe`, so the whole thing can sit on any drive or be backed up in one go. The launcher's **Save folder** setting can put your saves, their names and your campaign progress anywhere instead, such as a OneDrive or Dropbox folder to share them between PCs.

**Multiplayer is back**
- The game's TCP/IP multiplayer works again: host, join, the lobby (team, race, vehicle) and launching into a match. Three and four players on separate PCs have played over the internet, with AI players.
- **In-match scoreboard**: hold **F6** to see every pilot's kills and deaths, and the frag limit. The 1997 game only showed scores after the match.
- **Kill messages for AI kills** ("AI killed Bob"), a **King of the Hill countdown** ("Team 1 holds the Citadel - 0:42"; the original showed nothing until someone won), and frag limits from 1 to 20.
- **Four new game modes**, picked by clicking the *Deathmatch* arrow again on the setup screen: **Hijack** (steal an enemy HAWC and hold it), **Pilots only** (no HAWCs, on-foot battles), **Last pilot standing** (limited lives and a shrinking zone) and **Hold the beacon** (stand at the beacon to score). Players on older versions can still join; they play plain deathmatch.
- **Co-op campaign (experimental)**: two players play the story missions together. The host picks the mission on the launcher's *Multiplayer* page (*Co-op campaign*, off by default); the joiner gets their own pilot and HAWC, enemies and objectives are shared, and a win unlocks the next mission. Tested with two players.
- **Spectator camera (F8)**: watch the match. Space follows the next player, Backspace flies free, Tab shows the scoreboard.
- **Public game list**: tick *Multiplayer > List my game publicly* when hosting, and anyone can find and join it from *Tools > Browse public games*, with an optional password.
- Fixes to the original lobby: a joiner can always pick a team in co-op and team games.
- The dead "MPath MPlayer" service (Mplayer.com, closed in 2001) is hidden.
- **Online play by code**: the host gets a 6-letter code, friends type it in the launcher, and that's it. No port forwarding, no VPN, no accounts, and it works on Starlink and phone internet. The game's traffic goes through G-Nome's own free relay on Cloudflare.
- Also possible: the host's address or host name typed into the launcher (with the port forwarded), automatic port opening on the host's router (UPnP), or a VPN app such as Tailscale or ZeroTier.
- The research and test results are in [MULTIPLAYER.md](MULTIPLAYER.md).

**A real launcher**
- The [Companion launcher](https://github.com/rages4calm/companion-launcher) handles graphics, display, controls, gameplay, audio, multiplayer and diagnostics settings.
- The scanned game manual, keyboard reference card and box art can be read from inside the launcher.
- A built-in playtest recorder: Ctrl+Shift+B marks a bug with a screenshot and clip, Ctrl+Shift+N adds a note, and Ctrl+Shift+M copies a report.

## Screenshots

| | |
|---|---|
| ![Chapter 2: snowfield seen from the walker cockpit](docs/screenshots/ice-walker.jpg) | ![Chapter 3: infantry in a green valley, from a vehicle cockpit](docs/screenshots/green-valley-infantry.jpg) |
| *2-3 Canyon Maze* | *3-1 Scorp Crossing* |
| ![Chapter 1: a desert outpost from a vehicle cockpit](docs/screenshots/desert-outpost.jpg) | ![Chapter 4: dusk, seen from the walker cockpit](docs/screenshots/dusk-walker.jpg) |
| *1-3 Convoy* | *4-3 War Zone* |
| ![Chapter 3: an enemy walker in a green valley, from a heavy walker cockpit](docs/screenshots/valley-walker.jpg) | ![Mission 1: an enemy walker exploding](Progress/GNome-hardware3D-kill-explosion-1080p.png) |
| *3-3 Raid on Ur-Ulit* | *A kill in mission 1, Hardware 3D* |

**True widescreen:** the same moment as *4-3 War Zone* above at 16:9. The 4:3 picture is unchanged and the world continues past the cockpit on both sides.

![4-3 War Zone at 1920x1080 with true widescreen](docs/screenshots/widescreen-dusk-walker.jpg)

**Multiplayer:** the lobby, then three copies of the game in the same co-op match.

![Multiplayer lobby with two players](docs/screenshots/multiplayer-lobby.jpg)
![Three players in the same co-op match](docs/screenshots/multiplayer-three-players.jpg)

**Companion launcher**

<p>
  <img src="docs/screenshots/companion-launcher.jpg" width="49%" alt="Companion launcher, Play page">
  <img src="docs/screenshots/companion-multiplayer.jpg" width="49%" alt="Companion launcher, Multiplayer page">
</p>

**New in 0.1.23: maps and mods**

| | |
|---|---|
| ![The map editor's object gallery with Hell on Ice open](docs/screenshots/maps/editor-gallery.jpg) | ![Frozen Arena, a map made in the editor, in the game's network map list](docs/screenshots/maps/mp-host-map-list.jpg) |
| *The map editor: every object with a picture and a readable name* | *A new map made in the editor, in the game's own map list* |
| ![The editor's What it does panel: side, orders and a patrol route](docs/screenshots/maps/editor-unit-orders.jpg) | ![A desert mission played with the ice look](docs/screenshots/maps/game-look-ice.jpg) |
| *Give any unit a side and orders, with patrol routes* | *Change a map's look: the desert mission 1-1 in ice* |

**New in 0.1.18 to 0.1.22**

| | |
|---|---|
| ![Scoreboard held with F6 in a three-player deathmatch](docs/screenshots/scoreboard.jpg) | ![HEALTH 67% on foot in a desert canyon](docs/screenshots/pilot-health.jpg) |
| *Hold F6 for the scoreboard: kills against the frag limit, and deaths* | *On foot, the pilot's health is shown* |
| ![Inside the Citadel: Team 1 holds the Citadel - 0:46](docs/screenshots/king-of-the-hill.jpg) | ![A building on the snow map in Hardware 3D](docs/screenshots/buildings-hardware3d.jpg) |
| *King of the Hill shows who holds the Citadel and for how long* | *Buildings render solid again in Hardware 3D* |
| ![AI killed Bob](docs/screenshots/ai-kill-message.jpg) | ![Companion launcher, Gameplay page](docs/screenshots/companion-gameplay.jpg) |
| *Kills by AI players are announced* | *The launcher's Gameplay page: smarter AI* |

Every screenshot is a real capture of the running game or launcher (Hardware 3D), with no editing beyond cropping to the 4:3 picture. The scoreboard, health, Citadel and AI-kill shots set up the situation with the game's test switches (forced kills, test damage, test boarding); the picture itself is the live game. More, with notes on how each was taken, are in [Progress](Progress/README.md).

## Status

| Area | State |
|---|---|
| Campaign: all 22 missions, chapters 1-4 | **Start and play** on both renderers, no faults ([COVERAGE.md](COVERAGE.md)) |
| Training: T1-T3 | **Start and play** on both renderers |
| Missions played to a win | 1-1, 3-1 and 4-5: the game unlocks the next mission and shows its briefing. Chapter 2's missions need a human pilot to finish (escorts, timed objectives) |
| Save and load | **Works** on both renderers |
| Intro movies, briefings, menus | **Work** |
| Hardware 3D renderer | **Preview**: all missions pass and match the original renderer's drawing order; played on stream in multiplayer |
| Controller | **Works** |
| LAN multiplayer, 2-3 players on one PC | **Works**: lobby, launch, players see each other, weapon fire replicates, AI players |
| Multiplayer between PCs over the internet | **Works**: three and four players in co-op and deathmatch with AI, played on stream (December 2026); online play by code also tested through the live relay |
| Deathmatch damage, kills, score screen | **Works**, with an in-match scoreboard (F6); more testing with 5-8 players welcome |
| Map editor, map and script mods | **Works**: edited and new maps tested in missions and two-player network games |
| Co-op campaign | **Experimental**: all 22 missions tested with two players on one PC; not yet with three, or between PCs |
| Clean-machine testing | **Not done yet** |
| Public download | **Beta**: [GNome.exe](https://github.com/rages4calm/g-nome-recomp/releases/latest), sets itself up from your own CD |

Help wanted: if you own the game, grab the [beta](https://github.com/rages4calm/g-nome-recomp/releases/latest) and [tell us](https://github.com/rages4calm/g-nome-recomp/issues/new/choose) what breaks, especially multiplayer with three or more players.

## Getting started

**You need your own G-Nome CD** (the original 1997 US English disc, or a BIN/CUE dump of it). The download has none of the game's files in it. It copies them from your disc once, the first time you run it.

1. Download `GNome.exe` from the [latest release](https://github.com/rages4calm/g-nome-recomp/releases/latest).
2. Open it. If Windows shows **"Windows protected your PC"**, click **More info**, then **Run anyway** ([why](#windows-protected-your-pc)).
3. When it asks where your CD is, pick the disc drive (or your `.cue` file). That takes about a minute.
4. Press **Play**.

Something broke? In the launcher open **Tools > Make a bug report**, then [open an issue](https://github.com/rages4calm/g-nome-recomp/issues/new/choose) and drag the zip in.

### Good to know

<a id="windows-protected-your-pc"></a>
- **"Windows protected your PC" (SmartScreen).** It shows for new programs that aren't code-signed, not because anything is wrong. Click *More info*, then *Run anyway*. Only do that for a copy downloaded from this repo's Releases page.
- **Antivirus.** A few antivirus programs flag new, unsigned games. If yours quarantines `GNome.exe` or `GNomeNative.exe`, restore it, allow it, and tell us in an issue.
- **Music.** The soundtrack is CD audio. It's copied from a real CD in a drive or a `.cue` dump. A lone `.iso` or mounted image has no music; the game plays fine without it, just silently. Run *Game setup* again later to add it.
- **Multiplayer over the internet.** Host: *Multiplayer > Online play > Host an online game*, press Play, then in the game *Network > Host > Internet TCP/IP*. *Tools > Online game code* shows your code and copies it. Friends: *Online play > Join an online game*, type the code in *Online game code*, press Play, then *Network > Join > Internet TCP/IP*. Nothing else to set up. On the same home network, leave *Online play* off: *Network > Join* finds the game by itself (the host may need *Tools > Allow multiplayer through Windows Firewall* once). More in [MULTIPLAYER.md](MULTIPLAYER.md#playing-over-the-internet).
- **Where things are.** Everything (the game files copied from your CD, saves, settings, logs) goes in a **`GNome Data`** folder right next to `GNome.exe`. Keep the two together. If that folder can't be written (for example under Program Files), it uses `%LOCALAPPDATA%\GNomeStatic` instead. Saves can also go anywhere you like: *Saves > Save folder*.
- **Manual.** *Manual & extras* in the launcher shows the game's README and the installer art from your own CD. Scans of the printed manual, reference card and box are available [here (MediaFire)](https://www.mediafire.com/file/rmtgbcjkxwo0y9x/G-Nome_Manual_%26_Box_Scans_%26_Ref_Sheet.zip/file); this project doesn't host them. Download the zip, then *Tools > Add the manual scans* adds it to Manual & extras. The launcher itself never downloads or uploads them.
- **Controller.** Any Xbox-style pad works. Every button and trigger can be remapped on the launcher's *Controls* page.
- **Playing in a window or on another monitor.** *Display > Keep playing when you click away* keeps the game running, with its music, when you click elsewhere. It is on for new installs from 0.1.14; turn it off to pause and go quiet like the 1997 game.
- **Wide screens.** *Display > Wide screens*: the original 4:3 picture with bars, *Stretch to fill*, or *True widescreen*, which shows more of the world at the sides (and above and below the cockpit at the sides) with the 4:3 cockpit and HUD in the middle. True widescreen needs *Graphics > 3D renderer > Hardware 3D*; targeting and the HUD work exactly as in 4:3.
- **Mods.** Textures, 3D models, 2D art and movies: see [MODDING.md](MODDING.md).
- **Maps.** Change any mission or multiplayer map, or make a new multiplayer map, play it with friends and share it: **[open the map editor in your browser](https://carl-prewitt.com/gnome-map-editor/)** (Edge or Chrome, nothing to install; [5-minute tutorial](https://carl-prewitt.com/gnome-map-editor/guide.html)), and see [MAPS.md](MAPS.md). The page only hosts the tool: it reads the maps from your own G-Nome folder and uploads nothing. The same editor is in `tools/map-editor` for offline use. The launcher's *Mods* page opens the editor, the Mod browser and *Map mods* (turn maps on or off, or restore the originals).
- **Updates.** From 0.1.3 on, the launcher checks GitHub when it opens and offers new versions. An update replaces `GNome.exe` where it is (checked against GitHub's published SHA-256 first) and leaves `GNome Data` alone. *Tools > Check for updates* checks on demand.
- **It's a beta.** Expect bugs, and please report them.

### Building it yourself

For developers. You need Windows, an image of your own CD in `G-Nome Disc Dump/` (`G_NOME.BIN` + `.CUE`), and Python, Git, CMake with Ninja, the MSVC x86 Build Tools and the .NET 10 SDK.

1. Run `Setup.cmd`. It extracts the game data, generates the C, compiles the native game and builds the launcher.
2. Run `Play.cmd`.
3. `python tools/build_bundle.py --release --output release/GNome.exe` builds the public download (no game files). Without `--release` it builds a private, ready-to-play copy with the game files inside, which must never be published.

`tools/build-native.cmd` rebuilds the native code after a change. Extracted data, generated C and build output stay in ignored local folders.

### Controls

| Key | Action | Key | Action |
|---|---|---|---|
| Keypad + / - | Throttle up / down | 1-4 | Fire weapon 1-4 |
| Ctrl+Enter / Enter | Full throttle / stop | Tab / E | Next target / nearest enemy |
| Arrows | Turn and pitch | W | Auto-track target on / off |
| Space | Center torso (turns auto-track off) | Backspace | Eject |
| F1 / F2 | Network chat | Esc | Leave the mission |
| F11 | Fullscreen | F6 (hold) | Scoreboard in a network game |
| F7 | Photo mode (F5 saves a picture) | F8 | Spectator camera in a network game |

**MechWarrior-style controls** (launcher: *Controls > MechWarrior-style mouse and WASD*, off by default), like MechWarrior Online and MechWarrior 5: the mouse twists the torso and aims, W/S throttle, A/D turn, left and right mouse buttons fire weapons 1 and 2. Auto-Tracking, Auto-Pilot and Next Waypoint move from W, A, S to T, G, N; every other key stays. The pointer is held in the game during a mission and let go in menus or when you switch windows. *Mouse sensitivity* (1-20) and *Invert mouse aim* are on the same page.

## How it works

1. **Recompile.** pcrecomp disassembles each original 32-bit module and lifts every function to C. The C runs on pcrecomp's runtime, which provides the Windows and DirectX pieces the game uses, DirectPlay included.
2. **Keep the game's brain.** The 7th Level script engine, mission scripts and data are the originals, running as they did in 1997.
3. **Modern output.** Frames go through Direct3D 11. In Hardware 3D mode, RenderWare's polygons are sent to the GPU instead of the software rasteriser. HUD, cockpit and game logic stay exactly the same.
4. **Small G-Nome-side fixes** live in `native/`. Fixes to the toolkit itself go upstream to pcrecomp, for example [sp00nznet/pcrecomp#272](https://github.com/sp00nznet/pcrecomp/pull/272) for multiplayer (merged).

Developers: start with [HANDOFF.md](HANDOFF.md) for the current state, exact toolkit revisions and how to reproduce every test. [VALIDATION.md](VALIDATION.md) has the test log, and [HARDWARE_PREVIEW.md](HARDWARE_PREVIEW.md) covers the GPU renderer.

## Credits

- **[DarkShadowRage](https://www.youtube.com/user/DarkShadowRage2)**: the reason this project exists. He asked for G-Nome to be brought back, supplied the game manual scans, reference card and launcher art, and kept the feedback coming. He also streams on [Twitch](https://www.twitch.tv/darkshadowrage), so go say hi.
- **7th Level**: for making G-Nome in 1997.
- **[pcrecomp](https://github.com/sp00nznet/pcrecomp)** by sp00nznet and contributors: the static recompilation toolkit this is built on.
- **[Companion launcher](https://github.com/rages4calm/companion-launcher)**: the launcher shell.

## Licence

The project's own code is under the [MIT licence](LICENSE). Toolkits it fetches keep their own licences: [pcrecomp](https://github.com/sp00nznet/pcrecomp) (MIT) and [companion-launcher](https://github.com/rages4calm/companion-launcher) (MIT). G-Nome itself, its data, art, music and manual remain the property of their rights holders and are not part of this repository.
