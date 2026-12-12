"""Turn the owner-supplied manual/box scans into the launcher's "Manual & extras" pages.

Usage: python -I tools/prepare_manual.py <extracted scans folder> [<output folder>]

The scans folder is the extracted "G-Nome Manual & Box Scans & Ref Sheet" archive. Output
defaults to .local/assets/library; build_bundle.py packs that folder as Library/. Pages are
re-encoded as JPEG (the scans are photographs of print, so PNG only costs size) at their
scanned resolution, named so that sorting by name is reading order. library.json lists the
documents; the launcher adapter reads it, so adding or reordering pages needs no code change.
"""
from pathlib import Path
import json
import sys

from PIL import Image

root = Path(__file__).resolve().parents[1]
if len(sys.argv) < 2:
    sys.exit(__doc__)
source = Path(sys.argv[1]).resolve()
output = Path(sys.argv[2]).resolve() if len(sys.argv) > 2 else root / '.local/assets/library'

spreads = [f'Manual/Pages {n} & {n + 1}.png' for n in range(2, 65, 2)]
documents = [
    ('manual', 'Game manual', 'The printed manual from the 1997 box, scanned as two-page spreads',
     ['Manual/Manual Front.png', 'Manual/Table of Contents.png', *spreads, 'Manual/Manual Back.png']),
    ('reference', 'HAWC control reference', 'The keyboard reference card from the box',
     ['Ref Sheet Front.png', 'Ref Sheet Back.png']),
    ('box', 'Box art', 'Front and back of the retail box',
     ['Box Front.png', 'Box Back.png']),
]

missing = [name for _, _, _, pages in documents for name in pages if not (source / name).is_file()]
if missing:
    sys.exit('Missing scans: ' + ', '.join(missing))
if output.exists() and any(output.iterdir()):
    for old in output.rglob('*'):
        if old.is_file() and old.suffix.lower() in {'.jpg', '.json'}:
            old.unlink()
output.mkdir(parents=True, exist_ok=True)

index = []
total = 0
for doc_id, title, description, pages in documents:
    folder = output / doc_id
    folder.mkdir(exist_ok=True)
    names = []
    for number, name in enumerate(pages, 1):
        with Image.open(source / name) as scan:
            scan.load()
            if scan.width * scan.height > 40_000_000:
                sys.exit(f'{name} is implausibly large for a page scan')
            page = scan.convert('RGB')
        target = folder / f'{number:02d}.jpg'
        page.save(target, 'JPEG', quality=88, optimize=True, progressive=True)
        total += target.stat().st_size
        names.append(f'{doc_id}/{target.name}')
    index.append({'id': doc_id, 'title': title, 'description': description, 'pages': names})
(output / 'library.json').write_text(json.dumps({'format': 1, 'documents': index}, indent=2), encoding='utf-8')
print(f'{sum(len(d["pages"]) for d in index)} pages in {len(index)} documents, {total / 1e6:.1f} MB -> {output}')
