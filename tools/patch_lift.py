"""Install a narrow native compositor boundary in freshly generated C.

The original renderer draws into the sprite compose bitmap, then asks the
sprite engine to paint overlays. The native host can retain that completed
camera background while the original engine composes its HUD.
"""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
for path in (root / 'generated/rtlib32_dll').glob('recomp_*.c'):
    text = path.read_text()
    if 'RECOMP_CALL(sub_1003CD49);' not in text:
        continue
    text = text.replace('RECOMP_CALL(sub_1003CD49);', 'RECOMP_CALL(gnome_compose_background);')
    text = 'void gnome_compose_background(void);\n' + text
    path.write_text(text)
    print('Installed native composition boundary:', path.name)
# Every 2D bitmap the sprite engine draws goes through one of its two blitters (2D art modding, native/artmod.c).
for path in (root / 'generated/rtlib32_dll').glob('recomp_*.c'):
    text = path.read_text()
    if 'RECOMP_CALL(sub_100441E0);' not in text and 'RECOMP_CALL(sub_1003FF00);' not in text:
        continue
    text = text.replace('RECOMP_CALL(sub_100441E0);', 'RECOMP_CALL(gnome_blit_a);').replace('RECOMP_CALL(sub_1003FF00);', 'RECOMP_CALL(gnome_blit_b);')
    path.write_text('void gnome_blit_a(void);\nvoid gnome_blit_b(void);\n' + text)
    print('Installed blit boundary:', path.name)
for path in (root / 'generated/render_r32').glob('recomp_*.c'):
    text = path.read_text()
    if 'RECOMP_CALL(sub_10103C7C);' not in text:
        continue
    text = text.replace('RECOMP_CALL(sub_10103C7C);', 'RECOMP_CALL(gnome_texture_bitmap);')
    path.write_text('void gnome_texture_bitmap(void);\n' + text)
    print('Installed texture inspection boundary:', path.name)
# Choosing the (hidden) "MPath MPlayer" provider runs sub_10207516, which loads the disc's Mpn.dll and
# starts MplayNow for Mplayer.com, closed since 2001. native/main.c gn_mplayer_gone makes it a quiet no-op.
for path in (root / 'generated/netgn_r32').glob('recomp_*.c'):
    text = path.read_text()
    if 'RECOMP_CALL(sub_10207516);' not in text:
        continue
    text = text.replace('RECOMP_CALL(sub_10207516);', 'RECOMP_CALL(gn_mplayer_gone);')
    path.write_text('void gn_mplayer_gone(void);\n' + text)
    print('Removed the Mplayer.com launch:', path.name)
# Every script the VM runs goes through ExecScript, called from one place in RunScript 0x1001FCFE
# (GNOME_TRACE_SCRIPTS=<ids>, native/timertrace.c).
for path in (root / 'generated/rtlib32_dll').glob('recomp_*.c'):
    text = path.read_text()
    if 'RECOMP_CALL(sub_1001FDC6);' not in text:
        continue
    text = text.replace('RECOMP_CALL(sub_1001FDC6);', 'RECOMP_CALL(gnome_exec_script);')
    path.write_text('void gnome_exec_script(void);\n' + text)
    print('Installed script boundary:', path.name)
# Script texts are drawn through 0x10020C60; while the screen is faded it draws them against the
# unfaded palette (native/graphics.c gnome_text_render).
for path in (root / 'generated/rtlib32_dll').glob('recomp_*.c'):
    text = path.read_text()
    if 'RECOMP_CALL(sub_10020C60);' not in text:
        continue
    text = text.replace('RECOMP_CALL(sub_10020C60);', 'RECOMP_CALL(gnome_text_render);')
    path.write_text('void gnome_text_render(void);\n' + text)
    print('Installed text boundary:', path.name)
