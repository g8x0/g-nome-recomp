"""Create the local player from pinned upstream source, with a small loader patch."""
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
src = ROOT / '.tools/gnome-reference/web'
dest = ROOT / '.local/player'
dest.mkdir(parents=True, exist_ok=True)
shutil.copy2(src / 'index.html', dest / 'index.html')
shutil.copytree(src / 'src', dest / 'src', dirs_exist_ok=True)
main = dest / 'src/main.js'
text = main.read_text(encoding='utf-8')
old = 'names: [],\n      has: () => true,'
if text.count(old) != 1:
    raise RuntimeError('Upstream HTTP loader changed; review integration')
text = text.replace(old, 'names: window.GNOME_DESKTOP?.files || [],\n      has: (n) => (window.GNOME_DESKTOP?.files || []).includes(n.toUpperCase()),')
main.write_text(text, encoding='utf-8')
print('Prepared local desktop player; original upstream checkout unchanged')
