# Hardware 3D preview

Open **GNome-HardwarePreview.exe**. In **Graphics**, choose **Hardware 3D (Preview)**, keep **Anisotropic 16x** and **4x MSAA**, apply settings, then Play.

The single executable includes the native runtime, game data and music. No importing files, disc mounting, compiler or DirectPlay setup is required. First launch prepares its runtime cache automatically. Saves/settings remain separate under LocalAppData/GNomeStatic.

This preview renders original world geometry on the GPU at the output resolution, with filtered textures and smoother polygon edges. Original cockpit/HUD/gameplay logic remain. Original is available as the renderer fallback. The separate GNome.exe baseline is preserved.

Focused mission1, controls/fullscreen/pause, save/load and copied-package tests passed on an RTX5070. Broader campaign/combat/vehicle/on-foot and clean-machine checks are still outstanding. No public release has been published.

Share image: [GPU gameplay](Progress/GNome-hardware3D-experimental-1080p.png). Developer state: [handoff](HANDOFF.md), [AI takeover](NEXT_AI_MESSAGE.md).
