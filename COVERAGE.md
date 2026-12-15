# Mode and mission coverage

## 0.1.23 (2026-12-15)

- **Campaign and training:** all 25 missions (1-1 to 4-6 and T1-T3) reach play on both renderers, Hardware 3D and
  Original, with 0 faults (`tools/mission_run.py`, as in the table below).
- **Co-op campaign:** two copies on one PC over loopback, host and joiner, all 22 story missions.
- **Deathmatch:** two copies on one PC over loopback.
- **Kill-cam:** a forced-death run on 1-1 (the test switch `GNOME_TEST_DIE` destroys the player's unit).
- **Script mods:** a mod replacing script 2619 loads and runs on 1-1.

The sections below are the earlier, more detailed runs of 2026-12-12, kept as they were recorded.

## The first full run (2026-12-12)

Last run: 2026-12-12, on a private hidden desktop. The mission runs used that day's 16:21 build. The final build (runtime MD5 `c4406f5ad2ae4ecd7258bf29615277e0`) differs from it only by a fix on the Network screen, and it passed both frame gates.

Every mission was started through the real menus, the way a player starts one. With the cheat from the manual (Ctrl+F1, `Redtop Trod`), the route is GAME > NEW > MISSION, then the row, the briefing, Enter and LAUNCH. Training uses GAME > NEW > TRAINING and needs no cheat. In each mission the test holds throttle and fires weapon 1 every 3 s for 45 s. "Presents" counts frames shown in play (render state 1). "Fallbacks" counts polygons the GPU path declined, which is always 0 on Original. "Faults" counts `[fault]` lines in the runtime log. Every run below was still alive when the test stopped it.

Reproduce with:

```
python tools/mission_run.py <output folder> --renderer hardware|original [--missions all|training|1-2,4-6]
```

### Missions and training (2026-12-12)

| Entry | Hardware 3D (Preview) | Original |
|---|---|---|
| Pre-Briefing | no play (see notes) | no play (see notes) |
| 1-1 Renegade Mercs | pass: 1642 presents, 0 fallbacks, 0 faults | pass: 1717 presents, 0 fallbacks, 0 faults |
| 1-2 Drawbridge | pass: 1639 presents, 0 fallbacks, 0 faults | pass: 1665 presents, 0 fallbacks, 0 faults |
| 1-3 Convoy | pass: 1636 presents, 0 fallbacks, 0 faults | pass: 1663 presents, 0 fallbacks, 0 faults |
| 1-4 LATLON | pass: 1634 presents, 0 fallbacks, 0 faults | pass: 1690 presents, 0 fallbacks, 0 faults |
| 1-5 Rescue! | pass: 1639 presents, 0 fallbacks, 0 faults | pass: 1667 presents, 0 fallbacks, 0 faults |
| 2-1 Dropship Rendezvous | pass: 1620 presents, 0 fallbacks, 0 faults | pass: 1685 presents, 0 fallbacks, 0 faults |
| 2-2 River Race | pass: 1648 presents, 0 fallbacks, 0 faults | pass: 1676 presents, 0 fallbacks, 0 faults |
| 2-3 Canyon Maze | pass: 1620 presents, 0 fallbacks, 0 faults | pass: 1676 presents, 0 fallbacks, 0 faults |
| 2-4 Egger | pass: 1611 presents, 0 fallbacks, 0 faults | pass: 1679 presents, 0 fallbacks, 0 faults |
| 2-5 The Citadel Approach | pass: 1633 presents, 0 fallbacks, 0 faults | pass: 1535 presents, 0 fallbacks, 0 faults |
| 2-6 Battle in the Clouds | pass: 1205 presents, 0 fallbacks, 0 faults | pass: 1330 presents, 0 fallbacks, 0 faults |
| 3-1 Scorp Crossing | pass: 1626 presents, 0 fallbacks, 0 faults | pass: 1680 presents, 0 fallbacks, 0 faults |
| 3-2 CommArray at Ur-Kinsk | pass: 1663 presents, 0 fallbacks, 0 faults | pass: 1675 presents, 0 fallbacks, 0 faults |
| 3-3 Raid on Ur-Ulit | pass: 1625 presents, 0 fallbacks, 0 faults | pass: 1682 presents, 0 fallbacks, 0 faults |
| 3-4 Ur-Alr | pass: 1673 presents, 0 fallbacks, 0 faults | pass: 1680 presents, 0 fallbacks, 0 faults |
| 3-5 Ion-Strike | pass: 1628 presents, 0 fallbacks, 0 faults | pass: 1672 presents, 0 fallbacks, 0 faults |
| 4-1 Captured! | pass: 1631 presents, 0 fallbacks, 0 faults | pass: 1679 presents, 0 fallbacks, 0 faults |
| 4-2 Scorp Defense | pass: 1658 presents, 0 fallbacks, 0 faults | pass: 1666 presents, 0 fallbacks, 0 faults |
| 4-3 War Zone | pass: 1632 presents, 0 fallbacks, 0 faults | pass: 1661 presents, 0 fallbacks, 0 faults |
| 4-4 General Delivery | pass: 1646 presents, 0 fallbacks, 0 faults | pass: 1654 presents, 0 fallbacks, 0 faults |
| 4-5 Sheridan's Lair | pass: 1568 presents, 0 fallbacks, 0 faults | pass: 1660 presents, 0 fallbacks, 0 faults |
| 4-6 Mano-a-Mano | pass: 1654 presents, 0 fallbacks, 0 faults | pass: 1674 presents, 0 fallbacks, 0 faults |
| T1 HAWC Refresher | pass: 1571 presents, 0 fallbacks, 0 faults | pass: 1696 presents, 0 fallbacks, 0 faults |
| T2 Advanced HAWC | pass: 1576 presents, 0 fallbacks, 0 faults | pass: 1700 presents, 0 fallbacks, 0 faults |
| T3 G-Nome Tactics | pass: 1608 presents, 0 fallbacks, 0 faults | pass: 1677 presents, 0 fallbacks, 0 faults |

**Pre-Briefing** (the first row of the mission list) plays the animated Union Intelligence Agency intro, then the 1-1 briefing. LAUNCH on that page does nothing, and no fault is logged. **This is by design, confirmed from the game's own data:** in the mission table (resource 6984) row 0 has a briefing (6985, 7231) but its mission-script column is 0, while rows 1-22 each name one (8744 ... 9263). The briefing loader, script 7258, arms the launch control (`run_list_item`, `SpriteMsg(7305, 18, 0)`) only when the selected row `G2141 > 0`, so row 0 never gets one. The row is the campaign's opening briefing, not a mission.

## Missions played to a win (2026-12-12)

Last run: 2026-12-12, Hardware 3D (Preview), build `build/native-ninja` (runtime MD5 `c4406f5ad2ae4ecd7258bf29615277e0`).

One mission per chapter was played until the game itself ended it as won. The evidence for each win:
- render state leaves play;
- the game shows the next mission's briefing on its own;
- the game writes the unlock to the profile: `[G-Nome] PdaMNum` in `7THLEVEL.INI` goes from row+1 to row+2 (script 6008, which runs only after a win: script 2250 sets `G1845 = 3` when the outcome `G1827` is 2).

| Mission | Result | Play time to the win | Unlock (PdaMNum) | Next briefing shown |
|---|---|---|---|---|
| 1-1 Renegade Mercs | won | 25 s | 2 -> 3 | 1-2 Drawbridge |
| Chapter 2 (all six tried) | not won; see below | | unchanged | |
| 3-1 Scorp Crossing | won | 72 s | 13 -> 14 | 3-2 CommArray at Ur-Kinsk |
| 4-5 Sheridan's Lair | won | 45 s | 22 -> 23 | 4-6 Mano-a-Mano |

How `tools/mission_win.py` wins a mission:
1. It starts each run with a fresh profile whose `PdaMNum` is row+1, the state after the earlier missions are won. That makes the mission under test the newest unlocked row.
2. On the main menu it types three of the manual's cheats into the Ctrl+F1 box:
   - Rotted Drop: Ctrl+F destroys the current target (script 1958, through the normal kill path, script 2078).
   - Had A Nude On: Ctrl+I makes the player invulnerable.
   - Half Libel: Ctrl+B jumps to the selected nav point, or onto the target (script 1946).

   It does not use Redtop Trod, because that sets the unlock count to 23 in memory and would hide the unlock being checked.
3. It starts the mission from GAME > NEW > MISSION, then repeats this loop:
   - S (Next Waypoint) and Ctrl+B, to jump to the mission's next nav point;
   - Tab (Next Target) and Ctrl+F, four times.

   The mission's own goal scripts decide the win. For example:
   - 1-1 wins after 2-5 crewed enemy kills (hook 8740);
   - 3-1 wins when G381 is destroyed and the player then reaches nav point 2 (hooks 9060, 9062);
   - 4-5 wins when G3 is destroyed (hook 9255).

Missions this loop does not win, and why. None of these runs was a crash: each stayed alive with 0 faults, and each ended either still in play or in the game's own loss, which re-shows the same briefing and leaves `PdaMNum` unchanged.

**Chapter 2: no mission was won by script.** All six were tried. Each mission's own win or loss hook rules out the cheat loop:
- **2-1 Dropship Rendezvous** (hook 8888). Destroying `G381` wins only while `G2463` is 0, and hook 8892 sets `G2463 = 1` as soon as a unit comes within 4000 of `G381`. G381 is nav point 2, so jumping there spoils the win. From nav point 1 (`--jumps 1`), G381 is out of Tab's sensor range. A win needs a pilot to fire from between sensor range and 4000.
- **2-2 River Race**. Nav point 1 (`G625[2]`) carries the win (property 2 = script 8919 -> 2245). Ctrl+B put the player on it repeatedly over 150 s (the shots show each jump), and it never fired, unlike 3-1's arrival trigger. The race presumably has to be driven along the river to arm it.
- **2-3 Canyon Maze** (hook 8938). The win is contact between `G33[0]` and the escorted unit `G5`, a delivery the player cannot make by cheat.
- **2-4 Egger** (hook 8973). The win needs escort `G1214[0]` within 2000 of `G5`. The run ended as a loss after 28 s of play.
- **2-5 The Citadel Approach**. It registers no nav points (script 8989 never calls script 452), so the player never moves. It needs 10 hostile kills (`G2471`), and the enemies stay out of Tab's sensor range. Destroying `G2` or `G5` loses.
- **2-6 Battle in the Clouds** (hooks 9021, 9032). A win needs the player to reach nav point 3, or more than 7 kills. It lost after 16 s with the fire loop (Tab also selects the defended Citadel buildings and the wingmen). Jumps alone (`--no-fire`) lost after 27 s. Hook 9021 loses when wingman `G2` or `G5` is destroyed while the player is not aboard, and script 9031 has a timed loss (2249).

**Other missions tried:**
- **3-2 CommArray at Ur-Kinsk** and **4-2 Scorp Defense** ended as losses. Ctrl+F on Tab's targets also destroys units the mission needs alive, because Tab cycles every unit in range, friendly or not (script 2000).

Chapter 2 is therefore covered by play-to-load (the earlier section) but not by a win. Winning it needs real piloting, which cannot be scripted blind on a hidden desktop without a target position readout.

## Save and load in chapter 3 (2026-12-12)

`claude-mwin-save3`: 3-1 was won (PdaMNum 13 -> 14), and the front end moved on to the 3-2 briefing. The run then used GAME > SAVE, slot 1, with the name `WIN 12`. The game wrote `Saves/SGNOME0.SAV` (576 bytes) and `SAVEGAME_0=WIN 12` in the INI. The save's first value, `G2119`, is 13: the 3-2 row. Script 6291 writes it, followed by every mission's objective marks.

`claude-mwin-load3`: in a fresh process with a copy of that profile, GAME > LOAD, slot 1, opened the **3-2: CommArray at Ur-Kinsk** briefing. LAUNCH then started 3-2 in play. 3-2 is the mission after the one won before saving.

Reproduce with:

```
python tools/mission_win.py <output> --missions 1-1,3-1,4-5 [--play 150]
python tools/mission_win.py <output> --missions 3-1 --play 150 --save
python tools/mission_win.py <output2> --load <output>/12-3-1/profile
```

## Front end (2026-12-12)

| Screen | Result |
|---|---|
| Intro movie (`dream.smk`) | plays, and Space skips it. The 2026-12-12 "skipped intro" was the test harness pressing Space before the movie had opened on a slow start. Fixed in `tools/native_probe.py`. |
| GAME > NEW > CAMPAIGN | briefing, then LAUNCH, then play. |
| GAME > NEW > TRAINING | HAWC Refresher, Advanced HAWC and G-Nome Tactics each start play directly. |
| GAME > NEW > MISSION | all 23 rows reachable with the scroll arrows. |
| GAME > CREDITS | `credits.smk` plays. |
| GAME > SAVE / LOAD | save after a chapter 3 win and load in a fresh process: see "Save and load in chapter 3". |
| LAB | Vehicles, Structures, Personnel and Weapons, with rotating 3D models and stats for each faction. |
| OPTIONS | Interface (key mapping table), Difficulty, Sound (CD music, SFX/dialogue) and Detail. |
| NETWORK | Host, Join and Protocol open and list the DirectPlay providers. Network play itself is tracked separately in MULTIPLAYER.md. |
