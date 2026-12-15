# Validation log (historical)

*Development checks up to 2026-12-12, before the public betas, newest first. They describe the build of that day,
not the current release. Current mission coverage, including 0.1.23, is in [COVERAGE.md](COVERAGE.md).*

- 2026-12-12 session 6: `claude-cov-hw` + `claude-cov-hw-train` + `claude-cov-sw`: missions 1-1..4-6 and training T1-T3 all reach play, 0 fallbacks, 0 faults, alive after 45 s, on both renderers (Pre-Briefing has no playable mission). Intro-skip harness fix: `GNOME_PROBE_SPACE_AFTER` 0/1/3 gave 0/1/12 movie draws. Gates `hardware-20` (0 novel) and `original-11` pass on runtime c4406f5a. Bundle e836584488ac398becbda141 `--smoke-test` passed, 10 pages incl. manual/reference/box (`claude-bundle-smoke`).
- 2026-12-12 session 5c: texture modding. Export `claude-texdump3` (26 textures correct); identity pack `claude-tex-ident` vs `claude-tex-base` mean diff 1.9/255; HD pack `claude-tex-hd` visible, lighting intact; gates `hardware-18/19`, `original-9/10` pass; package `claude-preview-package11` (bundle 3451a9eb7ba2ffdb3ec4a428) via Companion: 10 replaced, 16 exported, 0 fallbacks. `hardware-9` skipped the intro movie once (unexplained, not reproduced).
- 2026-12-12 session 5b: lifted code /O2 by default. A/B pacing /Od 10.9-13.1 vs /O2 8.8-9.1 ms CPU a frame; gates `hardware-8`, `original-5/6/7` pass; save byte-identical to /Od; load shots within /Od's own run-to-run noise; package `claude-preview-package10` (bundle 73d5fad344f76ff980f51848) hardware combat, 0 fallbacks.
- 2026-12-12 session 5: performance build (CPU/frame 18.4 -> 11.3 ms, `claude-pacing-hw` vs `claude-prof4-hw`). `claude-prof4-hw` gate pass; Original front end identical to old build (`claude-prof-sw`, 0 novel both ways); save `claude-o2-save` (SGNOME0.SAV 576 B) + load `claude-o2-load` into GPU mission 1. hidden_run process leak fixed (forced-timeout test `claude-jobkill`: 0 left). Gates `hardware-7` and `original-4` PASS (new `.local/frame-gate/original.json`). Package `claude-preview-package9` (bundle 494be1ed0a43de53d04e0374): Hardware 3D, 600 frames, 0 fallbacks, combat shots correct.
- 2026-12-12 session 4: frame gate baseline from `claude-plog-A/B`; A, B, `claude-diag-hw-presents.csv`, `claude-dark-hw.csv` pass; mutated log FAILS as intended; `.local/frame-gate/runs/hardware-1/2` INCONCLUSIVE (machine at 99% CPU from other processes). Recorder verified on both renderers and via Companion (bundle 0e8c6a53). Black-windshield repaint bug fixed: alt-tab repaint A/B `claude-paint-old` (2 dark) vs `claude-paint-fix-sw`/`-hw` (0 dark, 4 repaints each); gate `hardware-3` pass, 0 flashes; package `claude-preview-package6` (bundle 514f6e94d962dd416da0de45) reaches GPU combat, 0 fallbacks.

- 2026-12-12 session 3: `claude-bot3` hardware 3D mission-1 kill (hits, explosion, wreck smoke), `fallbacks=0`. `claude-pad1` simulated gamepad turns and fires. `claude-preview-package4` copied bundle 66af602c5f1b558873312640, empty cache, real controller attached: 12 clean combat frames; zero winmm joystick calls traced. `claude-companion-pad` smoke test: Controls page present.

**2026-12-12 (Claude, session 2):** new render-only options perspective-correct textures and terrain detail (default on in hardware mode) are verified in the rebuilt package (`claude-preview-package2`). No hit, kill or eject has been reproduced yet: blind probes miss, and Backspace is not eject.

**2026-12-12 (Claude):** hardware combat in mission 1 passes after a fix: firing used to flash the bare sky on alternate frames (between-scene presents in state 3 were not given the GPU scene). 40-frame and packaged 20-frame firing series are complete, with projectiles visible; pause pixel-identical to before. Correction: fire is held 1-4, not Space. Details: HANDOFF.md.

As of 2026-12-12 (session 1): the hardware preview passes focused mission-1 rendering, control/fullscreen/pause, save/load, Companion settings and copied-package checks. Earlier green/stippled prototype defects recorded below are fixed. This remains a preview; campaign, combat, other vehicles/on-foot views and clean-machine validation are outstanding.

- Copied `GNome-HardwarePreview.exe`, empty cache: all 164 hashes passed; actual bundled mission launched on RTX5070 with software polygon skip, anisotropic filtering and 4x MSAA. Evidence: `hardware-preview-package`.
- Saved Companion choices reached the runtime: bilinear/2x MSAA in `companion-gpu-launch-v2`; anisotropic/4x MSAA in the copied package.
- Hardware save writing and fresh-process loading passed in `gpu-save-write` / `gpu-save-load`; loaded mission screenshot reviewed.
- Matched stationary software/GPU Pause screens differ by six pixels. Black world with yellow PAUSE is original behavior. Movement, pause/resume and fullscreen checks passed in `gpu-live-filtered-controls`.
- Corrected GPU close-up screenshot: `Progress/GNome-hardware3D-experimental-1080p.png`. Separate original baseline executable and image are preserved.
- All current tests/builds collected. Current implementation and remaining TODOs: [HANDOFF.md](HANDOFF.md).

## Earlier validation record (before 2026-12-12)

### Validation as recorded then

At the time: a development build, not ready for distribution or campaign play.

## Native compilation and startup

- All 11 lifted native modules compile into `build/native-ninja/GNomeNative.exe` with MSVC x86.
- Imports bind with zero unresolved entries along the tested startup/mission route.
- DEP is forced for the game child; latest logs report DEP=3, permanent=1. Original mapped executable sections are non-executable in static mode. `--all-native` and `--native-module` are diagnostic comparison modes only.
- The active `Game/GNome.exe` is the native Companion launcher; the rejected browser build is archived under `.local/abandoned/browser-Game`.

## Rendering

- Original menu artwork colors corrected after a DIB palette-index decoding bug.
- Native Direct3D11 presenter verified with WARP and NVIDIA GeForce RTX5070 on an isolated Windows desktop. Hardware mission/movement capture reviewed at native-hardware-controls/frame-960.bmp.
- Full static mission1 capture now shows correct terrain, sky, cockpit and HUD. Fixed a redundant background clear and synchronized RenderWare's stale menu palette with the active mission palette. These are default behavior; diagnostic opt-outs permit A/B checks. Movement is verified; combat remains unqualified.
- Current output is GPU presentation of the original software raster. Higher-resolution GPU triangle rendering, widescreen camera changes, MSAA and interpolated motion have not been implemented or qualified.

## Dependencies and gameplay

- DirectPlay imports use pcrecomp's native replacement. A mission-route module check reports no loaded `dplayx.dll`; a machine without the Windows feature and multiplayer behavior are not yet tested.
- CD tracks02–20 extracted as validated PCM WAV. Native music request translation to XAudio2.9 starts track17 in-game. Muted selftest passes sample progression, pause stability, resume/end and completion notification. Audible listening and complete soundtrack/game-event coverage unqualified.
- Native Save menu writes a576-byte SGNOME0.SAV and matching save name to an isolated profile. Fresh-process loading passed in native-save-load/phase-28.bmp; original source save placeholders remain unchanged. Movement verified with synthetic input; combat, full campaign and normal shutdown remain unqualified.
- Saves, INI files, key maps and presenter settings are profile-local; registry writes use a per-profile sandbox. Latest host imports only Windows DLLs, without MSVCP140/VCRUNTIME140.
- Smacker destination sign extension corrected; intro frames now visible. Full movie fidelity/audio synchronization remains unqualified.
- Earlier JavaScript reference tests are research evidence only and do not establish native correctness.

## Test method

`tools/native_probe.py`, launched through `tools/hidden_run.py`, uses an invisible Windows desktop, scratch user-data directory and muted audio. It posts messages only to that test instance. Captures are raw renderer BMPs; window screenshots may omit Direct3D output. The probe intentionally terminates its own process tree at its time limit. Observer exit0 means the harness completed, not that the game passed. `exit.json` records the child outcome.

## Single-file Companion package

- `tools/build_bundle.py` embeds164files: native runtime, pristine extracted disc data,19music WAVs,12rebased mappings and toolkit licenses. Self-contained .NET10; no player SDK or file import.
- Current bundle ID `f18f5bfbdf5776ea854eaaa7`,598877184bytes. SHA256 `290eb07fcf9abc07ee6dcd96e9a7966abf8eb9fb29036e0d920374bedcbdcb63`. Metadata: `.local/bundle/package.json`.
- Copied only GNome.exe into bundle-native-play; empty scratch cache automatically installed and verified all164hashes (`verification.json`). First verify4.718seconds. All runtime/data/map paths point into that cache.
- That copied executable launched native mission1 through Companion's launch plan:47second hardware run, NVIDIA RTX5070, DEP3/permanent1,0unresolved imports and dplayx0. Correct phase-28.bmp reviewed; pause render_state4 then resumed1/3. Fullscreen toggles exercised. Code1 is intentional bounded taskkill.
- Console-free startup regression fixed by opening runtime.log only in the held gameplay child after native32_hold_image; bootstrap no longer locks the child's file. Native-gui-child-log mission/control evidence also passed.
- Bundle Companion4page smoke passed navigation/draft/revert/dirty-Play checks without launching a game. Packaged save/write and fresh-process load passed in bundle-save-write and bundle-save-load; phase-28.bmp reviewed. Both launch the copied single-file bundle with existing cache and isolated profiles.

Evidence and detailed reproduction commands are under `.local/validation` and `.local/HANDOFF.md`.

- Latest bundle after log hardening: ID `8a8a432dc2946b9a79dce747`,598881280bytes, SHA256 `a22d84f52aaef1522567b5d7fad784573bb19c1a6daf5e3f98a430fadcdd4fd9`. Copied-exe empty-cache allhash check and natural window-close passed in bundle-final; exit0, terminated_by_probe=false. Earlier f18f... mission/save/load proofs still apply to the preceding build; native current source also has mission captures.
- Input qualification correction: Up/Down tilt the gun; +/- throttle. Ground-facing control captures resulted from held Up in the test. Key1 injection was not proof of firing; original mapped fire is Space. **[Wrong; corrected 2026-12-12: held 1-4 fire, Space skips cinematics.]**

- Locked-log fallback verified: native-locked-log holds runtime.log exclusively while game launches; normal close exits0 without forced termination. Normal launch uses runtime-PID.log.
- Share image Progress/GNome-native-gameplay-1080p.png is the actual1920x1080 D3D11 backbuffer, close-up mech/landscape/cockpit. native-showcase-close/runtime.log records capture; no resizing or AI edits. Current scene remains original raster scaled by GPU.

## Experimental hardware3D development (opt-in only)

- native/rw_gpu_live.c now renders actual RenderWare2 triangles/textures on native D3D11 under GNOME_GPU3D=1. Isolated replay203polygons223triangles12textures at2304x1080 RTX5070; live1080p mission run survived47s.
- GNOME_GPU3D_SKIP_SOFTWARE=1 skips handled software polygon rasterization. First attempt exposed guest-stack pop bug; corrected to12bytes (return+twoargs). Fixed gpu-live-no-software-v2 survived47s; actualfilteredGPUgeometry visible.
- NOT QUALIFIED: greenmechmaterial artifacts and heavy stippled holes in GPU-only image. Hybridshadow appearsmorecomplete becauseoriginalworldcovers gaps. Keep defaultsoftware fallback and rootbundle unchanged.
- Retained drawing commands permit2D-onlypause/resize updates without advancing simulation. gpu-live-retained-controls47s survived fullscreen andpause state4/resume1; visualfidelity stillbroken. Evidence andexactnextsteps in HANDOFF.md. No user-facing GPUoption/defaultrelease yet.

### Hardware3D defect fixes supersede earlier failures

- ActualGDIworldblit target33,70 differedfrom raster source32,69. LPtoDP mapping plusalignedretainedcommands/masks removes stippledholes. Verified gpu-live-auto-blit, no diagnosticoffsetenv.
- RWSetTextureFrame binary confirms sampleruses texture+4 currentframepointer; +8 framecount, +C selectedindex. Two128x128 teamframes werewronglyuploaded as128x256. Perframeheight/currentpointer/cachekey fix removesgreenmechcolor artifacts.
- gpu-live-texture-frames47s GPUskip1 completed;1920x1080 backbuffer reviewedcomplete scene/correctmechcolors/filteredtextures/cockpit/HUD. New Progress/GNome-hardware3D-experimental-1080p.png proof. Still opt-in andnotcampaignqualified. Rootbundleunchanged.
- Latestsource remembersblitdelta toavoid doubleworlddraw eachframe; onlyhostGPUhelpers use/O2; generatedgamecode remains/Od. Currentpostfixcontroltestpending.
