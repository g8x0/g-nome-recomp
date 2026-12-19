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
# Every pack resource is loaded through ResLoadResource 0x10045893 (three callers); map mods swap a mission's
# placement table for the editor's (native/mapmod.c gnome_res_load).
for path in (root / 'generated/rtlib32_dll').glob('recomp_*.c'):
    text = path.read_text()
    if 'RECOMP_CALL(sub_10045893);' not in text:
        continue
    text = text.replace('RECOMP_CALL(sub_10045893);', 'RECOMP_CALL(gnome_res_load);')
    path.write_text('void gnome_res_load(void);\n' + text)
    print('Installed resource-load boundary:', path.name)
# Photo mode and the spectator camera (native/freecam.c): RENDER's camera placement 0x10106198 (then the free camera
# replaces it) and its per-object update 0x10128FB2 (skipped while photo mode freezes a single-player world).
for path in (root / 'generated/render_r32').glob('recomp_*.c'):
    text = path.read_text()
    if 'RECOMP_CALL(sub_10106198);' not in text and 'RECOMP_CALL(sub_10128FB2);' not in text:
        continue
    text = text.replace('RECOMP_CALL(sub_10106198);', 'RECOMP_CALL(gnome_view_camera);').replace('RECOMP_CALL(sub_10128FB2);', 'RECOMP_CALL(gnome_object_update);')
    path.write_text('void gnome_view_camera(void);\nvoid gnome_object_update(void);\n' + text)
    print('Installed camera and object-update boundaries:', path.name)
# Every ExecStmt (0x1001F1F7) call in RTLIB32 goes through mapmod.c gnome_exec_stmt: when a statement of the
# network setup screen's map lists ran for a new map's row, string 16 gets that map's name or description.
for path in (root / 'generated/rtlib32_dll').glob('recomp_*.c'):
    text = path.read_text()
    if 'RECOMP_CALL(sub_1001F1F7);' not in text:
        continue
    text = text.replace('RECOMP_CALL(sub_1001F1F7);', 'RECOMP_CALL(gnome_exec_stmt);')
    path.write_text('void gnome_exec_stmt(void);\n' + text)
    print('Installed statement boundary:', path.name)
# Every constant string goes through ResGetConstStr 0x10046941 (one call, in 0x100227EE, plus the dispatch table for
# the other modules); text mods answer with their own words (native/scriptmod.c gnome_const_str).
for path in (root / 'generated/rtlib32_dll').glob('recomp_*.c'):
    text = path.read_text()
    if 'RECOMP_CALL(sub_10046941);' not in text:
        continue
    text = text.replace('RECOMP_CALL(sub_10046941);', 'RECOMP_CALL(gnome_const_str);')
    path.write_text('void gnome_const_str(void);\n' + text)
    print('Installed constant-string boundary:', path.name)
path = root / 'generated/dispatch.c'
text = path.read_text()
if '{0x10046941u, sub_10046941},' in text:
    text = text.replace('{0x10046941u, sub_10046941},', '{0x10046941u, gnome_const_str},')
    path.write_text('void gnome_const_str(void);\n' + text)
    print('Installed constant-string boundary: dispatch.c')
