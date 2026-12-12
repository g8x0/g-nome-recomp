"""Inventory/extract the supplied mixed-mode disc without mounting or running it."""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('iso_peek', ROOT / '.tools/pcrecomp/tools/assets/iso_peek.py')
iso = importlib.util.module_from_spec(spec)
spec.loader.exec_module(iso)


class RawReader:
    def __init__(self, path):
        self.file = open(path, 'rb')

    def read(self, offset, size):
        result = bytearray()
        while size:
            sector, within = divmod(offset, 2048)
            self.file.seek(sector * 2352)
            raw = self.file.read(2352)
            if len(raw) != 2352 or raw[:12] != b'\x00' + b'\xff' * 10 + b'\x00' or raw[15] != 1:
                raise ValueError(f'Invalid Mode 1 data sector {sector}')
            count = min(size, 2048 - within)
            result.extend(raw[16 + within:16 + within + count])
            offset += count
            size -= count
        return bytes(result)


def main():
    parser = argparse.ArgumentParser(__doc__)
    parser.add_argument('--extract', action='store_true')
    args = parser.parse_args()
    reader = RawReader(ROOT / 'G-Nome Disc Dump/G_NOME.BIN')
    entries = iso.walk(reader)
    output = ROOT / '.local/disc'
    manifest = []
    for name, offset, size in entries:
        record = dict(path=name, offset=offset, size=size)
        if args.extract:
            dest = (output / name).resolve()
            if not dest.is_relative_to(output.resolve()):
                raise ValueError(name)
            data = reader.read(offset, size)
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(data)
            record['sha256'] = hashlib.sha256(data).hexdigest()
        manifest.append(record)
        print(f'{size:12} {name}')
    report = ROOT / '.local/analysis/disc-manifest.json'
    report.parent.mkdir(parents=True, exist_ok=True)
    report.write_text(json.dumps(manifest, indent=2))
    print(f'{len(entries)} files; {sum(e[2] for e in entries)} bytes')


if __name__ == '__main__':
    main()
