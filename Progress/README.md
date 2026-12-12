# Native G-Nome progress screenshot

GNome-native-gameplay-1080p.png is a lossless PNG of the native Direct3D11 backbuffer, captured at1920x1080 on an NVIDIA RTX5070. Actual statically recompiled game, original mission1 with a close-up mech, cockpit/HUD intact, original4:3aspect preserved with side bars.

The current renderer scales the original scene raster. This demonstrates native runtime/presentation progress; high-resolution3Dgeometry and replacement textures are not implemented. No AI image editing, external sharpening, resizing or added overlays.

Source evidence: .local/validation/native-showcase-close/runtime.log and GNome-native-gameplay-1080p.bmp. Captured2026-12-07 using toolkit PRESENT_SHOT/PRESENT_SHOT_AT on a private test desktop.

## First kill on hardware3D (2026-12-12, session 3)

GNome-hardware3D-kill-explosion-1080p.png: the mission-1 walker exploding after repeated weapon-1 hits, fired by the closed-loop test bot (`.local/validation/claude-bot3/shot-78.bmp`). GNome-hardware3D-hit-to-kill-sequence.png: four frames from the same run (hit flash, last hit, explosion, wreck smoke), cropped and halved for a contact sheet. Real backbuffer captures, no other editing.

## Enhanced hardware3D (2026-12-12, session 2)

GNome-hardware3D-enhanced-1080p.png: rebuilt preview package, perspective-correct textures plus terrain detail, weapon-1 shot in flight. GNome-terrain-detail-before.png / -after.png: consecutive 1080p frames, detail off then on (`GNOME_GPU_ENH_SPLIT=2`), cropped to the view. Real backbuffer captures, no editing.

## Hardware3D combat screenshot (2026-12-12)

GNome-hardware3D-combat-1080p.png: actual 1920x1080 D3D11 backbuffer from the rebuilt single-file preview (`.local/validation/claude-preview-package/shot-05.bmp`), mission 1 with a red weapon-1 projectile in flight toward the walker, 16x anisotropic, 4x MSAA, software polygons skipped. Taken after the firing-flicker fix. No editing or resizing.

## Experimental hardware3D screenshot

GNome-hardware3D-experimental-1080p.png is actual native1920x1080 D3D11backbuffer from gpu-live-texture-frames: GPU-rasterized original world triangles,16xanisotropic textures,4xMSAA; handledsoftwarepolygon drawing disabled. Original2Dsky/cockpit/HUD remain. Correctteamtextureframe selection and actualGDIblit alignment fixes included. Not an AI image or external upscale. Prototype requires moremission/combat/save/load qualification; currentrootbundledreleasecandidate stillusesstableoriginalsoftware3D fallback. Originalsimulation unchanged.
