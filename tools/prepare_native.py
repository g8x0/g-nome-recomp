"""Prepare the native static build's local input files; no compatibility DLLs."""
from pathlib import Path
import shutil

root=Path(__file__).resolve().parents[1]
source=root/'.local/disc/G-NOME'
destination=root/'.local/native-original'
destination.mkdir(parents=True,exist_ok=True)
# The Mplayer.com client (closed 2001): not installed, and removed if an older run copied it.
DEAD={'MPN.DLL','MPLAYNOW.EXE','MPLAYNOW.INI'}
for name in DEAD:
    (destination/name).unlink(missing_ok=True)
for path in source.iterdir():
    if path.is_file() and path.name.upper() not in DEAD:
        target=destination/path.name
        if not target.exists() or target.stat().st_size!=path.stat().st_size:
            shutil.copy2(path,target)
print('Native game files prepared:',destination)
