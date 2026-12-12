"""Prepare the native static build's local input files; no compatibility DLLs."""
from pathlib import Path
import shutil

root=Path(__file__).resolve().parents[1]
source=root/'.local/disc/G-NOME'
destination=root/'.local/native-original'
destination.mkdir(parents=True,exist_ok=True)
for path in source.iterdir():
    if path.is_file():
        target=destination/path.name
        if not target.exists() or target.stat().st_size!=path.stat().st_size:
            shutil.copy2(path,target)
print('Native game files prepared:',destination)
