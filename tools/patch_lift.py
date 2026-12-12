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
for path in (root / 'generated/render_r32').glob('recomp_*.c'):
    text = path.read_text()
    if 'RECOMP_CALL(sub_10103C7C);' not in text:
        continue
    text = text.replace('RECOMP_CALL(sub_10103C7C);', 'RECOMP_CALL(gnome_texture_bitmap);')
    path.write_text('void gnome_texture_bitmap(void);\n' + text)
    print('Installed texture inspection boundary:', path.name)
