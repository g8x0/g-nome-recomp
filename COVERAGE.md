# Mode and mission coverage

Last run: 2026-12-12, on a private hidden desktop. The mission runs used that day's 16:21 build. The final build (runtime MD5 `c4406f5ad2ae4ecd7258bf29615277e0`) differs from it only by a fix on the Network screen, and it passed both frame gates.

Every mission was started through the real menus, the way a player starts one. With the cheat from the manual (Ctrl+F1, `Redtop Trod`), the route is GAME > NEW > MISSION, then the row, the briefing, Enter and LAUNCH. Training uses GAME > NEW > TRAINING and needs no cheat. In each mission the test holds throttle and fires weapon 1 every 3 s for 45 s. "Presents" counts frames shown in play (render state 1). "Fallbacks" counts polygons the GPU path declined, which is always 0 on Original. "Faults" counts `[fault]` lines in the runtime log. Every run below was still alive when the test stopped it.

Reproduce with:

```
python tools/mission_run.py <output folder> --renderer hardware|original [--missions all|training|1-2,4-6]
```

## Missions and training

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

**Pre-Briefing** (the first row of the mission list) plays the animated Union Intelligence Agency intro, then the 1-1 briefing. LAUNCH on that page does nothing, even when clicked 3 to 30 s after the page appears, and no fault is logged. The entry has no mission of its own; 1-1 is the next row. This is probably by design, but it is unverified against the original game.

## Front end

| Screen | Result |
|---|---|
| Intro movie (`dream.smk`) | plays, and Space skips it. The 2026-12-12 "skipped intro" was the test harness pressing Space before the movie had opened on a slow start. Fixed in `tools/native_probe.py`. |
| GAME > NEW > CAMPAIGN | briefing, then LAUNCH, then play. |
| GAME > NEW > TRAINING | HAWC Refresher, Advanced HAWC and G-Nome Tactics each start play directly. |
| GAME > NEW > MISSION | all 23 rows reachable with the scroll arrows. |
| GAME > CREDITS | `credits.smk` plays. |
| GAME > SAVE / LOAD | save after a mission and load in a fresh process were verified earlier (`--save-write`, `--load-save`). |
| LAB | Vehicles, Structures, Personnel and Weapons, with rotating 3D models and stats for each faction. |
| OPTIONS | Interface (key mapping table), Difficulty, Sound (CD music, SFX/dialogue) and Detail. |
| NETWORK | Host, Join and Protocol open and list the DirectPlay providers. Network play itself is tracked separately in MULTIPLAYER.md. |
