# G-Nome native recompilation

An open-source project to bring **G-Nome** (7th Level, 1997), a Windows 95 mech/on-foot combat game, back to modern Windows: its x86 code is statically recompiled to native C, rendered through Direct3D 11 with an optional GPU renderer (high resolution, texture filtering, MSAA, texture-replacement packs), and launched from a [Companion](https://github.com/rages4calm/companion-launcher) launcher that also carries the scanned manual. Gameplay, physics, timing and saves are kept as the original.

**No game files are included.** This repository holds only the project's own code, tools and notes. The game's data, its executables, the C generated from them, the manual and box scans, and any build containing them stay on the developer's machine and are never published. To build it you need your own copy of the original G-Nome CD. G-Nome is © 7th Level; this project is not affiliated with or endorsed by its rights holders.

The project's own code is under the [MIT licence](LICENSE). Toolkits it fetches keep their own licences: [pcrecomp](https://github.com/sp00nznet/pcrecomp) (MIT) and [companion-launcher](https://github.com/rages4calm/companion-launcher) (MIT).

Work in progress: this statically recompiles the original game's native x86 modules using [pcrecomp](https://github.com/sp00nznet/pcrecomp), preserving its 7th Level script VM and supplied game data. The runtime presents through native Direct3D 11. The launcher uses [Companion](https://github.com/rages4calm/companion-launcher).

**This is not a qualified release yet.** Native mission1 renders correct terrain, sky and cockpit on an RTX5070. Movement, pause/resume, fullscreen, native save writing and fresh-process loading have passed focused checks. Combat, campaign and clean-machine validation remain; see [VALIDATION.md](VALIDATION.md). The hardware preview now draws world geometry on the GPU with texture filtering and MSAA. Its first-mission checks passed; broader gameplay validation remains. The original software renderer remains available as a fallback.

Locally, `tools/build_bundle.py` produces a self-contained **GNome.exe**: open it, then Play. That build includes the game data, music and native runtime. First launch automatically prepares its runtime cache. No file import, disc mounting, browser, compiler or DirectPlay setup is required. Saves and settings live in `%LOCALAPPDATA%/GNomeStatic`, separately from the versioned runtime cache.

Developers rebuilding from the supplied `G-Nome Disc Dump/G_NOME.BIN` and matching CUE can run `Setup.cmd` to extract data, generate C, compile native code and publish the development Companion. Build tools: Python, Git, CMake/Ninja, MSVC x86 Build Tools and .NET10 SDK. `tools/build-native.cmd` rebuilds native changes; `python tools/build_bundle.py` creates the single-file root GNome.exe. `Play.cmd` prefers that bundle. Extracted files, generated code and build outputs remain ignored local files. Because a bundle contains the game itself, bundles are never attached to GitHub releases.

For model changes or recovery, start with [HANDOFF.md](HANDOFF.md), then `.local/HANDOFF.md` (a local-only file, not in the public repository) for the detailed investigation. They contain current TODOs, exact toolkit revisions, reproduction commands, links and limitations.

The local [hardware preview](HARDWARE_PREVIEW.md) is `GNome-HardwarePreview.exe`. Choose **Hardware 3D (Preview)** under Graphics to enable GPU geometry, texture filtering and MSAA. The separate `GNome.exe` baseline is preserved; `Play.cmd` still opens it. See [NEXT_AI_MESSAGE.md](NEXT_AI_MESSAGE.md) for the next AI's takeover instructions.
