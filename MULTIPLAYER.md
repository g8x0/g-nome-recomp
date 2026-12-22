# Bringing G-Nome multiplayer back

Research notes, 2026-12-12. Constraint from the owner and the streamer: **nobody pays anything**, including the players, the project and any server.

## Playing over the internet

### Invite links (easiest, from 0.1.31)

1. **Host:** *Tools > Copy invite link*, and paste the link in Discord or any chat. Press *Host now* there (or set *Multiplayer > Online play* to Host and press Play), then in the game *Network > Host > Internet TCP/IP*.
2. **Friends:** click the link, press *Join* on the page, and let the browser open G-Nome. It asks before it starts; then in the game *Network > Join > Internet TCP/IP*, and pick the host's game.

Friends need G-Nome 0.1.31 or later and must have opened it once, which is when Windows learns to open the links. If they have several copies, the one opened last is used. The link carries the host's online game code, so it works as long as the code does: anyone who has it can join while you host, and *Tools > Online game code > Make a new code* retires it. *Multiplayer > Open invite links* turns links off on your PC. They use the same relay as playing by code, below.

### Online play by code (recommended, from 0.1.14)

Works from any connection, Starlink and phone internet included, with no port forwarding, no VPN and no accounts. Everyone needs G-Nome 0.1.14 or later.

1. **Host:** in the launcher, *Multiplayer > Online play > Host an online game*. *Tools > Online game code* shows your 6-letter code and copies it: send it to your friends. It stays the same each time you host, and the same tool makes a new one.
2. **Host:** press Play, then in the game *Network > Host > Internet TCP/IP*, set up the game, and wait in the lobby.
3. **Friends:** *Multiplayer > Online play > Join an online game*, type the code in *Online game code*, press Play, then *Network > Join > Internet TCP/IP*. The host's game appears in the list.

How it works: each game opens one encrypted connection out to G-Nome's relay (a Cloudflare Worker, source in [`relay/`](relay/)), which passes the game's DirectPlay messages between the host and the joiners who used the same code. Nothing comes in from outside, so routers and carrier-grade NAT don't matter. The relay keeps and logs nothing about players. A two-player match measured about 180 messages a minute into the relay. Cloudflare's free plan allows 100,000 requests a day and counts 20 incoming WebSocket messages as one, so that is about 9 requests a minute: roughly 185 hours of two-player games a day, shared by every game being played. Bigger games send more, since the host's traffic grows with each player (an estimate: about 60 hours a day for four players). The relay uses WebSocket hibernation, so its other daily limit, running time, is only charged while it handles a message and is not the one reached first. If the day's allowance runs out, games fail until it resets at midnight UTC; nothing is charged.

**Public games (from 0.1.23):** a host can also turn on *Multiplayer > List my game publicly* (with an optional *Public game name* and *Public game password*). While it hosts, anyone can see it in *Tools > Browse public games* (name, map, mode, players, version, password yes/no; never an address) and press *Join*: the launcher asks the relay for the code (and the password, if set) and starts G-Nome joining it. Games from another G-Nome version are shown greyed out and can't be joined. The log shows `[online] listed on the public game list (id)`. The list needs an update to the relay that the project owner deploys (see [`relay/README.md`](relay/README.md)); until then *Tools > Browse public games* says the list isn't switched on yet, and playing by code works as before.

### Co-op campaign (from 0.1.23)

Two players can play one of the 22 story missions together (tested with two; more players are untested).

1. **Host:** in the launcher, *Multiplayer > Co-op campaign (when I host)*: pick the mission. Press Play, then *Network > Host*, and pick any map on the setup screen. The game you host plays the campaign mission instead.
2. **Friends:** join as usual (by code, a public game or an address). They need nothing else: the host's choice is used. Every player needs 0.1.23 or later; an older copy would play the mission on its own.

Each friend gets their own HAWC beside the host's. The host's computer decides what the enemies do and when the mission is won or lost. *Off (multiplayer maps)* hosts the normal multiplayer maps.

### Watching a match

In a network game, **F8** switches to the spectator camera: the match goes on for everyone else while you watch with a free camera and a big scoreboard. Space follows the next player (the mouse orbits, W/S closer and further), Backspace goes back to the free camera, Tab hides or shows the scoreboard, F5 saves a picture, and F8 or Esc goes back to your own view. It is on the launcher's *Controls* page (*Photo mode and spectator camera*). The kill-cam (*Gameplay > Kill-cam*) is single player only for now.

The game's log (`GNome Data\Logs\runtime-*.log`) shows each step: `[online] hosting the online game K7Q2MX`, `player 1 joined over the internet`; on the joiner `connected to the relay`, `found the host's game`, or `no game is hosted with that code yet`.

### Other ways

Notes from the first game between two homes (2026-12-13), before online play existed:

**First, can the host take connections from the internet at all?** Not if their internet provider shares one public address between many customers ("CGNAT"). Starlink does this, so do phone and 5G home internet and some cable and fibre providers. Port forwarding can't help then, however it is set up. Use Tailscale below. Tailscale also avoids touching the router, so it is the easiest way for everyone.

### With Tailscale (recommended, free)

1. Everyone installs [Tailscale](https://tailscale.com/download) and signs in.
2. The host invites the other players to their Tailscale network: in the [admin console](https://login.tailscale.com/admin/users), *Users > Invite users*, and send them the link. Each player opens it, accepts, and switches the Tailscale app to the host's network.
3. The host's Tailscale address starts with `100.`. It is shown in the Tailscale app, and in the admin console under *Machines*.
4. The host runs *Tools > Allow multiplayer through Windows Firewall* in the launcher once, then hosts: *Network > Host > Internet TCP/IP*.
5. Each joiner types the host's `100.x.x.x` address in the launcher, *Multiplayer > Join a game at*, presses Play, and goes to *Network > Join > Internet TCP/IP*. The host's game appears in the list.

Tailscale's default rules let every machine on the network reach every port of every other, so there is nothing more to open. If you changed those rules, allow TCP and UDP on the game's port.

### With port forwarding

The host's router forwards the port (default **47700**), **TCP and UDP**, to the host's PC, or the host ticks *Multiplayer > Open the port on my router when hosting* (UPnP). Joiners type the host's public address or a host name (a No-IP name works) in *Join a game at*. *Tools > What do I tell players?* shows the address and port to give out.

### When the joiner sees no game

- **Everyone must use the same *Network port*.** A host on 6073 and a joiner on 47700 never find each other.
- **A port checker only answers while the game is hosting**, that is, while the host sits in the lobby.
- **"Filtered" in a port scan** means something dropped the packets before they reached the host's PC: the router's forward is missing or points at the wrong PC, or the provider uses CGNAT. **"Closed"** means the packets reached the PC but nothing was listening, so the game was not hosting yet.
- **The log says what happened.** Each run writes `GNome Data\Logs\runtime-<number>.log`:
  - joiner: `[dplay] looking for games at <address>, port <port>` shows where it searched;
  - host: `[dplay] a player at <address> is looking for games (answered: yes)` means the joiner's search arrived, and `[dplay] connection from <address>` means they joined.
  - If the host's log never mentions the joiner, the joiner's packets never arrived: it's the network, not the game.

## What the game did in 1997

Evidence from the disc and the manual, pages 16–19:

- **Up to 8 players.** Two game types: **Deathmatch** (free-for-all or teams, frag limit 1–10 or unlimited) and **Cooperative**.
- Host options: AI players, HAWC regeneration, and a lobby with chat. The game supplies its own trivia topics when the chat goes quiet (`TRIVIA.DAT`/`TRIVIA.IDX`).
- The host launches the game when every player is set to Go, and can reject a player or abort.
- The game's network module is `NETGN.R32`. It talks to **DirectPlay** (`DPLAYX.dll`, DirectX 3.0a) through its own wrappers: `DPCreateSession`, `DPEnumSessions`, `DPJoinSession`, `DPCreatePlayer`, `DPEnumPlayers`, `DPInitSerialAddress` and so on.
  - The manual lists every DirectPlay "protocol" of the time: TCP/IP, IPX/SPX, modem and serial cable.
  - For internet play the joiner typed in the host's IP address. There was no server browser.
- The second provider is **"MPath MPlayer"**. `NETGN.R32` loads `Mpn.dll` on demand, which runs `MPLAYNOW.EXE`. `MPLAYNOW.INI` contains just `mode=WEB_LAUNCH` and `www.mplayer.com/cgi-bin/mplayer-set-up.sh?distribution=14N`, so it was only a launcher for the Mplayer.com website.
  - Mplayer.com ran from late 1996 until early 2001, when it was folded into GameSpy Arcade ([Wikipedia](https://en.wikipedia.org/wiki/MPlayer.com)). GameSpy itself shut down in 2014.
  - **That provider is dead and cannot be revived. It should be removed or replaced** (see below).
- The netcode was built for a 9600-baud modem (manual p.18), so the traffic is tiny, around 1 KB/s per player. That matters: even relaying every byte costs next to nothing.

## What our build already has

- pcrecomp ships `dplay32` (`.tools/pcrecomp/runtime/native32/dplay32.c`). It is a DirectPlay rewrite over TCP, first written for the X-Wing vs. TIE Fighter recompilation and extended for Galactic Battlegrounds.
- G-Nome's `native/main.c` already routes `DPLAYX.dll#1/#2/#4` to it, so **no Windows DirectPlay is needed**.
- How it works:
  - The host listens on port 47700 (TCP and UDP).
  - Joiners find sessions by LAN broadcast, on 127.0.0.1, at the address typed into the game, or via `PCRECOMP_DPLAY_HOST`.
  - The host relays all traffic in a star.
  - Not supported: host migration, DirectPlay session passwords, voice. (The public game list has its own optional password, checked by the relay.)
- Verified today in the native build with no DirectPlay installed: Network → Host, Join and Protocol all open. The provider list shows "Internet TCP/IP Connection For DirectPlay" (ours) and "MPath MPlayer" (dead).
- **Not verified yet:** an actual hosted game with a second player.

## Test results: two copies on one PC (2026-12-12)

The test ran two G-Nome copies on one hidden desktop over loopback (`tools/net_duo.py`, port 47791), on a separate build in `build/native-mp`.

**Bugs found and fixed (all in G-Nome's own `native/main.c`; `.tools/pcrecomp` is unchanged):**

1. **Picking "Internet TCP/IP" crashed the game.**
   - NETGN's `DPInit` asks the lobby's `EnumAddressTypes` which address the provider needs. The pinned dplay32 leaves that method unsupported.
   - Fix: G-Nome patches in a version that answers `DPAID_INet`. The same method should go upstream to pcrecomp.
2. **The stack ended up 4 bytes off after creating the lobby.**
   - `DirectPlayLobbyCreateA` takes 5 arguments, so the shim must pop 24 bytes. It popped 28.
   - NETGN's stack frame hid the error until its saved registers came back wrong, and the script runtime crashed on return.
3. **A second copy quit at startup.**
   - G-NOME.EXE's `WinMain` calls `FindWindowA("VIEW_CLASS")` and exits if a game window already exists.
   - `GNOME_MULTI_INSTANCE=1` makes that lookup miss, so two copies can run on one PC (testing, or a same-PC LAN game). By default the original behaviour is unchanged.

**Hosting checklist (0.1.10):**

- Choosing PROTOCOL > Internet TCP/IP only picks the connection and returns to the NETWORK screen (black panel): in 1997 DirectPlay's own box asked for an address here; this build takes it from the launcher instead.
- The host: *Tools > Allow multiplayer through Windows Firewall* once (`desktop/Firewall.cs`, elevated `--firewall <port>`). It adds port rules, TCP and UDP, every network type, and removes inbound block rules Windows saved for G-Nome's runtimes. The runtime is unpacked to a new folder (`GNome Data\Runtime\<id>`) for every version, so Windows' own per-program Allow is lost on each update and its prompt can hide behind a fullscreen game.
- *Tools > What do I tell players?* (`desktop/Hosting.cs`): port, LAN address, firewall state, and on request the internet address (one request to Cloudflare's `/cdn-cgi/trace`), copied to the clipboard.
- Over the internet the host's router must forward the port, TCP and UDP (discovery is UDP, the game is TCP), or the host uses UPnP or a VPN. A port check only answers while the game is hosting (in the lobby).

**What then worked, end to end:**

- **Host:** Network → Host → Internet TCP/IP, then the game name and the player's call sign, then the setup screen. The setup screen has maps (Last Defense, RedHot Bottleneck, King of the Hill), Deathmatch/Cooperative, Team Play, AI Players, HAWC Regeneration and Frag Limit. DONE opens the lobby.
  - pcrecomp's log: `hosting "Gnome Test"`, `Open create`, `CreatePlayer "Host"`.
- **Joiner:** Network → Join → Internet TCP/IP. The hosted game appears under Games Available, found by local broadcast. Clicking it and typing a call sign runs `DPJoinSession` and `DPCreatePlayer`. The lobby lists both players, and the game's trivia chat appears on both machines.
- **Lobby:** clicking a field cycles its value: team, race (Union…), vehicle (Sentry…), status WAIT/GO. Changing the team resets the status to WAIT. The host has LAUNCH, REJECT, ABORT and SETUP; the joiner has ABORT and SETUP.
- **LAUNCH:** both copies load Last Defense into their own cockpits at different spawn points, with no faults.
  - During play, the joiner received a steady stream of game messages from the host: about 120 in 40 s (types 0x15, 0x1A, 0x13, 0x0F). The host received some back.
  - On the joiner, *target nearest enemy* (E) marks a target off-screen, and Tab cycles brackets onto a mech.

**Combat test (same day, frag limit 1):**
- **Weapon fire crosses the network, one for one.** Each shot sends one `NetDPSendCreDO` (create a projectile on the other machines). In claude-mp26, each side sent 100 shots and the other side received exactly 100 type-4 messages; in mp28, 140 sent and 140 received.
- **Each player sees the other.**
  - The joiner's HUD puts a red enemy bracket on the host with a live range readout (1019 m).
  - Off-screen, a yellow arrow points the way.
  - The host's lobby lists "Joiner" by name. So the empty name in pcrecomp's `node 2 joined ()` log line is only pcrecomp's label, not the game's.
- **No hit landed yet:**
  - The script turns, drives and fires blind. Spawn points and facings differ between runs, so the shots went into terrain and no `NetDPSendDamage` or kill message was sent. In mp28, the joiner drove into a hillside.
  - Proving damage, a kill and the score screen needs aiming that follows the screen: a person, or a driver that steers by the HUD's target arrow.

**Aiming driver (`script_probe.py` action `aim <seconds>`, runs claude-mp29–mp34):**
- **How it works:** it reads the newest present shot about every 0.4 s and finds the enemy bracket by its shape. The shape test is two equal red verticals with inward serifs and a hollow middle. Pure-red base textures and explosions fooled a colour-only test.
- **What it does:** it turns toward the bracket, or toward the edge arrow when the target is off-screen. Once centred, it holds the throttle and fires. A tap of + does nothing, because the game reads held keys each frame. When the view stops changing it turns aside and walks clear. Each decision is logged to `<side>/aim.jsonl`.
- **What it proved on Last Defense:**
  - The joiner locks the host (projectile target `24E1` = the host's mech) and closes from 1311 m to about 750–840 m.
  - At that range it is held up by terrain between the spawn points, and the turn-aside step doesn't get it past.
  - Impacts land at the bracket. The only `NetDPSendDamage` (sent by the host, object `2584`/`2586`, 298 points) were for a structure, not the host's mech.
- **RedHot Bottleneck:** the mechs end up close enough to see each other, but "target nearest enemy" (E) never selects the other player there. On Last Defense the host's E never selected the joiner either; only the joiner's did. Worth checking by hand: E may only pick enemies within radar range, or by team.
- **Still unproven:** player damage, a kill and the score screen. A two-person playtest settles them in minutes.

**Still to check:**
- Seeing the other player's mech move on screen, firing and damage, and the score screen at the end.
- Co-op.
- Two real PCs on a LAN, and over a virtual LAN (Tailscale/ZeroTier).
- More than 2 players.
- Join timing: the joiner's script spends 1 s of every 4 s scanning for sessions. A click on the list only joined when it landed outside a scan, so measure whether players can lose clicks this way.

Tools for this: `tools/net_duo.py`, plus `tools/script_probe.py` (each copy is matched to its own window; `dclick`; `ran_to_end` in the summary). `GNOME_NETTRACE=1` logs every call the script makes to NETGN's `DP*` exports, with a 2-second summary of `DPSendMsg`/`DPReceiveMsg` traffic. `PCRECOMP_DPLOG=1` now writes unbuffered.

## Later fixes and tests (2026-12-12, evening)

- **MPath MPlayer is hidden.** NETGN appends that entry itself after DirectPlay's list (`Mpn.dll`, the Mplayer.com service, closed in 2001). `native/main.c` skips its `RtRunMsg` while `DPEnumProviders` runs and still reports success, so the menu shows "Internet TCP/IP Connection For DirectPlay" only (`.local/validation/claude-mp38`).
- **Join clicks.** The Join screen refreshed its list with a blocking 1-second `DPEnumSessions` every few seconds. G-Nome caps that wait at 300 ms (hosts on a LAN or VPN answer far sooner). Clicking a game once it is listed joined every time (`claude-mp43`, `claude-mp44`). A click in the same instant the game first appears can still miss; clicking again works.
- **Three players, co-op with AI.** Host plus two joiners on one PC, Cooperative (the default mode) with AI Players turned on, Last Defense: the host counted 3 players and all three reached the cockpit (`claude-mp47`; `tools/net_duo.py --third`).
- **UPnP.** `native/upnp.c` uses Windows' own UPnP NAT client: when this copy hosts and `GNOME_UPNP=1`, it asks the router to forward the port (TCP and UDP) to this PC and removes the forward at exit. `GNOME_UPNP=check` only reports whether a router answers. On the test PC no router answered, so the forwarding itself is untested.
- **Companion Multiplayer page.** "Join a game at" (an address or several, sets `PCRECOMP_DPLAY_HOST`), "Network port" (`PCRECOMP_DPLAY_PORT`, default 47700), and "Open the port on my router when hosting" (`GNOME_UPNP`, off by default).
- **Upstream.** `upstream/pcrecomp-dplay32-enum-address-types.patch` is the lobby `EnumAddressTypes` fix for pcrecomp's `dplay32`. It was merged upstream as pcrecomp `0209135` ([sp00nznet/pcrecomp#272](https://github.com/sp00nznet/pcrecomp/pull/272), 2026-12-13). G-Nome still pins pcrecomp `e3a44f0`, so the copy in `native/main.c` stays until the pin moves past `0209135`; then it and this patch file can go.

Still needs people: deathmatch damage, kills and the score screen between humans; a router with UPnP on. (Two PCs over Tailscale between two homes: done 2026-12-13, below.) Invite codes (stage 4) were built two days later as online play through a relay (below).

## Online play through a relay (2026-12-14)

Port forwarding failed and the owner would not require VPN software, so the internet path is built in. Researched first (17 projects): every port that connects players without a VPN ends in a relay, because hole punching alone cannot be relied on when both players are behind carrier-grade NAT (Starlink). NineBreaker-PC uses Epic Online Services; cps2recomp a Cloudflare Worker for codes plus Cloudflare TURN; ssbu-recomp its own relay on an Oracle VM; the owner's own Zelda co-op a Cloudflare Quick Tunnel from the host. Chosen: a Cloudflare Worker with one Durable Object per code (free plan, one account, the project owner's; players have none). It is MIT, needs no SDK, and its address never changes.

- **Relay** (`relay/src/index.js`, deployed as `g-nome-relay.gnome-play.workers.dev`): `/room/CODE/host` and `/room/CODE/join` WebSockets. Joiner frames are `[type][payload]`, host frames `[type][peer][payload]` (OPEN, DATA, CLOSE, QUERY, ANSWER, PING). One host per code, up to 15 joiners; a joiner with no host gets 404. Hibernatable WebSockets, SQLite-backed class (the free plan's only kind). Its routing checks (13) pass locally under `wrangler dev` and against the live Worker.
- **Bridge** (`native/online.c`, in the game process, WinHTTP's WebSocket, no new library): the pinned dplay32 is unchanged. A joiner's bridge listens on a free loopback port P (TCP and UDP) and points the game's search there (`PCRECOMP_DPLAY_HOST=127.0.0.1`, `PCRECOMP_DPLAY_PORT=P`); the host's answer comes back with its last DWORD (the port) set to P. The host's bridge asks the host game's UDP port on 127.0.0.1 for each question and opens one loopback TCP connection to it per joiner. It reconnects to the relay on its own, sends a ping every 20 s, and logs messages per minute.
- **Launcher**: *Multiplayer > Online play* (`GNOME_ONLINE=host:CODE` / `join:CODE`), *Online game code*, and *Tools > Online game code* (the host's code lives in `GNome Data\Online\host-code.txt`). `GNOME_ONLINE_RELAY` overrides the relay address.
- **Tests**: `tools/net_duo.py` now takes per-copy settings (`NET_DUO_HOST_GNOME_ONLINE=...`). Two copies on one PC, with no direct path between them (the joiner searched only its bridge's port), went lobby, chat, launch, Last Defense with both cockpits live and the host's mech in the joiner's view, then the score screen: first through a local relay, then through the live one. Traffic over the whole match: host about 150 messages a minute out and 25 in, joiner about 30 out and 140 in.
- **Two real homes (2026-12-14)**: DarkShadowRage hosted and Sphintus Koyote joined by code, both in the same lobby, on the first try.
- **Not yet tested**: more than two players through the relay, a relay drop in the middle of a match (the bridge reconnects, but DirectPlay's connection ends).

## First game between two homes (2026-12-13)

- **Port forwarding failed, Tailscale worked.** A port scan of the first host showed the port "filtered" from outside (the router's forward never took effect), and Starlink, which they use, shares addresses between customers (CGNAT), which rules out hosting through it anyway. Both joined one Tailscale network. The joiner found the game by the host's `100.x` address (`a player at 100.x.x.x is looking for games`, then `connection from 100.x.x.x`), and they played a match and left normally. The runtime log showed no faults and no GPU fallbacks.
- **The menu went silent after a network game: fixed.** The front end's background loop (wave 8398, started by script 8315) is unloaded when a mission starts. Leaving single player (script 5998) and the "game over" message (6001) start it again. But the routes that end at the network score screen, a lost connection or the host's abort (7737, 7943) never call 8315. Going by its scripts, the 1997 game went silent the same way. `native/main.c` (`menu_ambience`) watches NETGN's `DPDeInit`, which every one of those routes calls. A second and a half later, once no mission is running (`Pause3D` state not 1), it plays the loop exactly as 8315 does, unless the loop is already loaded. Verified on both copies of a two-copy match: the sound level after the score screen held at 0.07-0.17 instead of 0. Leaving a lobby, which never stops the loop, was left alone: one loop, no restart.

## Game modes (native/modes.c, 2026-12-14)

On the setup screen, with **Deathmatch** selected, click the DEATHMATCH arrow again to step through the modes. While a mode other than plain Deathmatch is chosen, its rules replace the map description.

| Mode | Rules |
|---|---|
| **Deathmatch** | The 1997 game. |
| **Hijack** | Board a rival's HAWC and stay in it for 30 s: you score 1 point and the HAWC becomes yours. Getting out or dying first ends the attempt. Kills show but do not score. The frag limit is the number of points needed to win. |
| **Pilots only** | Every HAWC is taken out of the match at the start, so everyone fights on foot. Kills score as usual. |
| **Last pilot standing** | Each player has as many lives as the frag limit (3 when it is Unlimited). A safe zone shrinks around the middle of the spawn points. Outside it, a pilot is hit every 2 s and a HAWC is destroyed after 10 s. The HUD line shows the zone and your lives. The last player (or team) left wins. |
| **Hold the beacon** | Stand alone within 120 units of the middle of the map to earn 1 point every 10 s. The HUD line gives the beacon's distance and bearing, and who holds it. Kills do not score. |

**How it works**

- Message 1008 (the host's setup) grows from 9 words to 10. Word 9 is `'GNM' << 8 | mode`.
- The host alone decides points, lives and the zone, and sends them to every copy as in-game message 1090. Each copy then writes the points into score table 7929, which the F6 board and the end screen read.
- Every copy applies the same frag-limit countdown (G2039) as 5947, so the scorer wins and everyone else loses.

**Unpatched copies**

- **Unpatched joiner:** it reads the first 9 words of the longer 1008 as before, ignores 1090, and plays plain Deathmatch for itself. Its HAWCs stay usable, its kills count, and it never sees mode points.
- **Patched joiner with an unpatched host:** it receives a 36-byte 1008 and plays plain Deathmatch.

Every player needs this build to play a mode, and the setup text says so.

**Switches**

- `GNOME_GAME_MODES=0` keeps the 1997 setup and rules.
- `GNOME_TRACE_MODES=1` logs every decision.
- `GNOME_TEST_MODES` (test runs only) scripts boarding, getting out, dying and moving, for example `board:rival@40,out@85`.

## Rollback netcode?

Asked after the first game. Rollback (as in fighting games and in [this Gauntlet Dark Legacy port](https://github.com/sabishii-bit/Gauntlet-Dark-Legacy-PC-Port)) sends only each player's inputs. Every PC runs the whole game from them, guesses the inputs that haven't arrived, and when a guess was wrong it restores a saved copy of the game state from a few frames back and replays to now.

Why it does not carry over to G-Nome:

- **The Gauntlet port is a different kind of project.** It is a C++ rewrite of the game (its `src/game` has the combat, enemies and levels as its own code). The game state is its own C++ values, which its `LocalStateHistory` copies every frame. Gauntlet was also a same-screen co-op game, so all four players' inputs already fed one simulation. Its rollback code (`src/game/rollback`, `src/game/netplay`) is written around that engine. It is GPL-3.0, while this project is MIT.
- **G-Nome's 1997 multiplayer works the other way round.** Each PC runs its own mech, and the game sends state: positions, shots (`NetDPSendCreDO`, one message per shot), and damage. Your own mech never waits for the network, so there is no input lag to hide. The other players' mechs are shown where their last message put them.
- **Rollback would mean replacing the game's netcode, not adding to it.** Every PC would have to run every mech and the AI from inputs alone, frame-exact. Measured on 2026-12-12, the front end replays identically, but gameplay does not (it reads real time and its own random numbers). The whole game state would also need saving and restoring many times a second: the script VM, RenderWare's scene, the heap, and the sound and video that a replay must not play twice.

If remote mechs jump or stutter in real games, smoothing them out between messages is the fix that fits this game's design. That work starts with logs from a game where it happened.

## Modern options, all free

| Option | What the player does | Works through home routers? | Cost | Effort |
|---|---|---|---|---|
| **A. LAN / direct IP** (have it) | Join by LAN broadcast, or type the host's IP | LAN yes. Internet only if the host forwards port 47700 | Free | Already built; needs testing |
| **B. Automatic port opening (UPnP)** | Nothing: the host's router is asked to open 47700 | Most home routers; not CGNAT, not routers with UPnP off | Free (miniupnpc, BSD licence) | Small |
| **C. Virtual LAN app** (Tailscale, ZeroTier, Radmin VPN) | Both install the app and join a network, then use LAN or IP join | Almost always: those apps punch through NAT and relay when they can't | Free personal plans ([Tailscale](https://tailscale.com/pricing?plan=personal): 6 users, non-commercial; [ZeroTier](https://www.zerotier.com/pricing.md): 10 devices) | None: documentation only |
| **D. Built-in invite codes** (OpenTTD style) | The host clicks Host and gets a code like `GN-7QX4`; friends type it in | Direct hole-punching covers roughly 70–90% of pairs; a relay covers the rest | Free within free tiers (details below) | Medium to large |
| **E. Embedded ZeroTier** (DevilutionX style) | Nothing: the game joins a ZeroTier network by itself | Yes: ZeroTier's own public infrastructure relays | Free to use, **but** see the licence notes | Large |
| **F. Epic Online Services P2P** | Nothing visible | Yes: free Epic relays | Free, but needs an Epic developer account and a closed-source SDK | Large |
| **G. Steam networking** | Needs Steam | Yes | **Steam Direct fee per app**, and we can't put the game on Steam anyway | Ruled out |

### How others do it

- **DevilutionX** (Diablo source port): three modes, *ZeroTier*, *TCP client/server* (forward TCP 6112) and offline.
  - In ZeroTier mode "no external configuration … should be necessary". Games are found by multicast over the ZeroTier network, and are "not hosted on any server" ([wiki](https://github-wiki-see.page/m/diasurgical/devilutionX/wiki/Multiplayer); code in [Source/dvlnet](https://github.com/diasurgical/DevilutionX/tree/master/Source/dvlnet)).
- **sm64coopdx**: *CoopNet* (public and private lobbies on a server the team runs) or *Direct Connection* ("forward a port in your router or use Hamachi", UDP 7777) ([wiki](https://github.com/coop-deluxe/sm64coopdx/wiki/Hosting-and-joining)).
  - CoopNet only exists because someone pays for and maintains that server. Our constraint rules that out unless it runs on a free tier.
- **OpenTTD**: invite codes through a *Game Coordinator*. It tries a direct connection, then STUN hole-punching both ways, then falls back to a TURN relay ([docs](https://github.com/OpenTTD/OpenTTD/blob/60e1362477a4644e8a910397d26921a23487e11d/docs/game_coordinator.md)).
  - The coordinator is open source (GPL-2.0, [repo](https://github.com/OpenTTD/game-coordinator)). This is the best model for option D.
- **N64 static recompilations** (Zelda64Recomp and similar): I found no online multiplayer in any of them. Only local split-screen, e.g. the Excitebike 64 recomp. G-Nome's recomp sibling, X-Wing vs. TIE Fighter, is where `dplay32` came from, so we're on the same path as the most advanced PC recomps.

### Free-tier facts behind option D

- **STUN** (finding your public address): free and unlimited at `stun.cloudflare.com` ([Cloudflare](https://developers.cloudflare.com/realtime/turn/faq/)); Google's public STUN servers are free too.
- **Lobby / invite-code server**: Cloudflare Workers with Durable Objects is on the free plan: 100,000 requests a day, failing (not billing) when exceeded ([limits](https://developers.cloudflare.com/durable-objects/platform/pricing)). A lobby only exchanges a few messages per game, so this is far more than enough.
- **Relay for the 10–30% who can't punch through** (strict or carrier-grade NAT), by preference:
  1. **The host relays.** `dplay32` is already a star, so only the host needs to be reachable. If the host has UPnP (B) or punches through to each joiner, nobody else needs a relay. Free.
  2. **A small self-hosted relay** on Oracle Cloud's Always Free tier: Arm VM plus 10 TB a month of free outbound traffic ([Oracle](https://docs.oracle.com/iaas/Content/FreeTier/resourceref.htm)). At about 1 KB/s per player, that is millions of player-hours.
     - Caveat: signing up needs a card for verification, even though nothing is charged.
  3. Cloudflare's TURN service: the free 1,000 GB/month is shared with their SFU. Outside that, TURN is $0.05/GB ([pricing](https://developers.cloudflare.com/realtime/sfu/pricing)). Usable, but it needs a billing account, so it's the least "free" of the three.

### Why not embed ZeroTier (E) right away

- libzt is under the **Business Source License 1.1**: free for non-commercial use, not OSI open source ([LICENSE](https://www.github.com/zerotier/libzt/blob/main/LICENSE.txt)). Its change date to Apache 2.0 varies by release.
- ZeroTier moved its core to MPL-2.0 in 1.16.0 (Aug 2025) ([changelog](https://docs.zerotier.com/changelog/2025/08/21/zt1-v1.16.0)), but it's unclear whether libzt is covered.
- G-Nome's repository is MIT, so shipping a BSL dependency would need care. It also pulls a userspace TCP/IP stack into the game.
- It stays a fallback if D proves too much work.

## Recommendation

*The plan as written on 2026-12-12. Since then stages 1 to 5 have been done in another form: MPath MPlayer is hidden, UPnP and the launcher's Multiplayer page exist, invite codes became online play through a relay (2026-12-14), and the public game list came in 0.1.23.*

Do it in stages. Each stage is useful by itself and costs nothing:

1. **Prove the multiplayer that's already there** (no new code):
   - Two G-Nome instances on one PC over loopback, then two PCs on a LAN.
   - Host, join, chat, launch a deathmatch and a co-op game, play to the end and look at the score screen.
   - Then the same through Tailscale or ZeroTier between two homes. That immediately gives streamers a working (if manual) way to play.
   - Fix whatever breaks: player IDs, timing, the game's own assumptions about DirectPlay messages.
2. **Replace "MPath MPlayer" in the provider list** with **"Online (invite code)"**.
   - Until stage 4 lands, hide it entirely so nobody clicks into a dead `Mpn.dll`.
   - Remove the IPX, modem and serial wording from the game's own help where we can.
3. **UPnP + direct IP**:
   - The host's router is asked to open port 47700 automatically, and the Companion shows the host's public IP to copy.
   - The Companion launcher gets a **Multiplayer** section: player name, Host/Join, an address box, and a "test my connection" button.
4. **Invite codes**:
   - A tiny open-source lobby on Cloudflare's free tier, plus STUN hole-punching in `dplay32`, with a UDP transport beside the TCP one. Host relays as the first fallback.
   - Optional: a community relay on Oracle Always Free for the strict-NAT minority, if anyone volunteers to run it.
5. Later, optional: a public game list on the same lobby server.

Stages 1–3 can be done entirely in this repository. Stage 4 touches `dplay32`, which lives in the pinned pcrecomp checkout (owner rule: keep it unchanged). Changes there should go upstream to pcrecomp as a pull request, or into a G-Nome-side transport, whichever the owner prefers. Other pcrecomp games (X-Wing vs. TIE Fighter, Galactic Battlegrounds) would benefit from the upstream route as well.
