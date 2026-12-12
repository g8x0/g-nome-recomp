# Message for the next AI

**Session 6 (2026-12-12, complete):** all 22 missions and 3 training missions reach play on both renderers, with 0 fallbacks and 0 faults (`COVERAGE.md`, `tools/mission_run.py`). The intro-movie skip was the harness's Space timing, now fixed. The game manual is in Companion. Open: the Pre-Briefing row's LAUNCH does nothing (probably by design, unverified). Next candidates: play missions to their end, completion and saves in later chapters, and multiplayer (see MULTIPLAYER.md, the other session's work). See HANDOFF "Claude session 6".

**Session 5 (2026-12-12, complete):** Codex-workaround audit + perf work (game-thread CPU/frame 18.4 -> ~9 ms, lifted code /O2 by default), harness process leak fixed, texture modding for Hardware 3D (export + replacement packs, Companion options, `TEXTURE_MODDING.md`). Package bundle `3451a9eb7ba2ffdb3ec4a428`, gates pass, combat-tested. See HANDOFF "Claude session 5".

**Session 4 update (2026-12-12):** `tools/frame_gate.py` (present-log regression gate; run `gate` on an IDLE machine, exit 3 = inconclusive) and the playtest recorder (`native/playtest.c`, Companion Diagnostics) are in; see HANDOFF.md "Claude session 4". The one-frame black windshield the gate found (WM_PAINT repaint clearing the world bitmap; alt-tab back reproduced it) is FIXED in `gnome_compose_background`; the gate now fails on any gameplay dark flash.

**Session 3 update (2026-12-12):** mission-1 kill confirmed on Hardware 3D via `tools/gnome_bot.py`; native XInput gamepad + Companion Controls page added; see HANDOFF.md "Claude session 3". Always pass `--mission-flow` with `--combat`. Candidate next work: frame-CRC regression gate, playtest recorder with bug marks, eject/on-foot test in a mission whose control mode allows action 27, check later missions for fallbacks.

**Update 2026-12-12 (Claude):** read the two Claude sections at the top of HANDOFF.md first (session 2 adds perspective-correct textures, terrain detail, the real key map and the gameplay-probe findings). Firing flicker, vanishing fallback polygons and a stuck blit offset are fixed; Space is NOT the fire key (held 1-4 are). The preview EXE was rebuilt and verified.

Read [HANDOFF.md](HANDOFF.md) first. It contains the current implementation, evidence, toolkit pins, build commands and TODOs. [.local/HANDOFF.md](.local/HANDOFF.md) is the complete chronological investigation; its earlier failed experiments are superseded by the fixes recorded later. Older root snapshots are preserved in `.local/handoff-snapshots/`.

## What the owner wants

Continue this genuine native static recompilation of G-Nome autonomously. His friend especially wants **actual hardware acceleration, high-resolution 3D and texture filtering**, while preserving original gameplay, physics, mission scripts, animation, controls, simulation timing and saves.

No browser/WebGL deliverable, original EXE plus compatibility wrapper substitute, or player file imports, ROM prompts, compilers or DirectPlay installation. Reuse the actual Companion launcher. The single-file package already contains all required game data, music and runtime. Keep documenting changes, references, evidence and remaining work. No unsolicited subagents, sibling-project changes, original-disc modification or external publishing.

## Current result

The live native D3D11 renderer now draws original transformed/clipped world triangles at the output resolution, with anisotropic 16x filtering and 4x MSAA. Handled software polygon rasterization is disabled in the tested hardware mode. Original 2D sky, cockpit and HUD remain. This is genuine live GPU rendering, beyond the earlier offline replay or software-frame scaling.

Both major prototype defects are fixed: the stippled holes were a one-pixel mismatch between the raster origin and actual GDI blit destination; the green mech came from sampling stacked team-color texture frames as one image. Do not restart those investigations as if they remain unresolved.

Focused tests passed for mission 1, movement, fullscreen switching, pause/resume, native save writing and fresh-process loading. The black screen with yellow PAUSE is original behavior: matching software/GPU captures differ by only six pixels. Do not change it to show the world behind Pause.

**Broader campaign/combat qualification is still outstanding.** Keep the hardware renderer marked Preview and preserve the original renderer fallback.

## What can be opened now

- `GNome-HardwarePreview.exe`: complete single-file preview, 582124544 bytes, bundle `3451a9eb7ba2ffdb3ec4a428`, SHA256 `2ff11ca7...0aa` (rebuilt 2026-12-12, session 5: + texture modding (Hardware 3D packs/export), optimised lifted + host code, env cache, 8-bit GPU uploads, resolve cache, import routing, on top of session 4's frame gate log, playtest recorder, repaint fix). A copied executable with an empty cache verified all 164 hashes and launched the actual bundled GPU mission. Graphics -> Hardware 3D (Preview) -> Apply -> Play. Original is still the default until broader qualification.
- `GNome.exe`: preserved older baseline, bundle `8a8a432dc2946b9a79dce747`. `Play.cmd` still opens this baseline. Do not silently replace it.
- `Game/GNome.exe`: updated development Companion. Saved bilinear/2x MSAA settings were verified in the launched native runtime; the copied preview package also verified anisotropic/4x MSAA.
- `Progress/GNome-hardware3D-experimental-1080p.png`: real 1920x1080 GPU backbuffer showing a close-up red/grey mech, filtered terrain and original cockpit/HUD. No AI editing or external resizing. The separate older baseline PNG shows scaled software rendering; label them accurately.

Package metadata is `.local/bundle/package.json`; baseline metadata is `.local/bundle/baseline-package.json`. The source code (only) is public at https://github.com/rages4calm/g-nome-recomp, at the owner's request (2026-12-12): commit code, tools and docs there, but never game data, `generated/`, `.local/`, scans or bundles (the .gitignore keeps them out). The workspace currently has no root Git repository.

## Next work, in order

1. Mission-1 firing and projectiles pass (`--combat`). Next: hits, explosions/smoke sprites, a kill, damage to the player, additional missions/biomes, different vehicles, on-foot/ejection views, transparency/particles/shadows and team/animated texture changes. Preserve original visibility and gameplay semantics.
2. Review unsupported viewport fallback, particularly a full 640x480 on-foot view whose GDI destination may be clipped at the right/bottom. A failed GPU begin must not show a stale retained scene. This is a review lead, not an observed mission-1 failure.
3. Verify original mixed Z-buffer/painter ordering and material behavior. Current GPU depth is a prototype based on camera Z. Do not declare all effects faithful from the first mission alone.
4. Measure CPU/GPU time and frame pacing on a controlled, identical scene. Only host GPU helpers use /O2; lifted game code stays /Od. Do not change simulation speed to improve frame rate.
5. Test GPU normal quit/restart, a clean machine, audio/movie synchronization, campaign and multiplayer before promoting the default or publishing. Keep the no-import packaging contract.

## Important implementation details

`native/rw_gpu_live.c` is the live adapter. `native/rw_gpu.c` contains driver wrappers and optional capture. `native/gpu_replay.c`, `tools/prepare_gpu_replay.py` and `tools/build-gpu-replay.cmd` are offline qualification tools, excluded from the player package. `tools/prepare_present.py` generates per-title presenter copies without modifying the pinned toolkit checkout.

Driver callbacks ending in x86 `ret 8` require popping **12 guest bytes**, including the return address. An earlier eight-byte pop caused a crash and was corrected.

World raster source `(32,69)` displays at `(33,70)` in this cockpit. `LPtoDP` supplies the actual GDI destination; retained commands, the under-layer and the world mask move together. Remembering this delta avoids drawing the scene twice every frame.

RW texture offsets: `+4` is the selected frame's pixel pointer, `+8` is frame count, `+0xC` is selected frame, and `+0x14` is the raster. Two stacked 128x128 frames must be sampled as one selected 128x128 frame, with a frame-aware cache key and UV normalization. Original flat lighting uses palette lookup tables rather than a simple RGB multiplier. Full ABI addresses are in HANDOFF.md.

Companion option IDs: `graphics.renderer`, `graphics.texture-filter`, `graphics.msaa`. Hardware selection enables `GNOME_GPU3D=1` and `GNOME_GPU3D_SKIP_SOFTWARE=1`. The settings path ends in:

`Companion/g-nome-static/1997-en/original/unseeded/settings.json`

Do not omit `unseeded`; the first test fixture did and accidentally tested the Original fallback. Corrected `companion-gpu-launch-v2` verified hardware mode and non-default filter/MSAA values. The toolkit may clamp unsupported MSAA requests.

## Testing and documentation discipline

Use `tools/hidden_run.py` plus `tools/native_probe.py` on a private Windows desktop, with `PCRECOMP_MUTE=1`, `GNOME_NATIVE_PROBE=isolated`, `NATIVE32_HEADLESS=gnome-test` and scratch profiles. Never switch the owner's input desktop or send physical input. Await builds before tests. Terminate only the bounded test's own process tree.

`exit.json` distinguishes an intentional bounded kill (`returncode=1`, `terminated_by_probe=true`) from a natural exit or crash. A harness returning zero alone is not gameplay proof.

Use `--showcase` for a throttle-only mech approach. Up/Down tilt the gun, +/- change throttle, Left/Right turn, and held keys 1-4 fire weapon mounts 1-4 (`--combat`, which needs `--mission-flow` too). Space only skips cinematics. A connected XInput pad also drives the game (`native/gamepad.c`); `GNOME_PAD_SIM` scripts one for tests. `--pause-only` pauses at 22 seconds and resumes at 27. `PRESENT_SHOT` and `PRESENT_SHOT_AT` capture the actual backbuffer. `GNOME_TEST_BUNDLE` selects a copied executable for `--via-bundle` tests.

All current tests and builds have been collected; no project process is intentionally running. Keep HANDOFF.md concise and current, append full investigation history to .local/HANDOFF.md, and use explicit UTF-8 or atomic writes. A prior cp1252 write failure was recovered; the detailed chronology was never lost.
