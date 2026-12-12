"""Report a GNOME_PROFILE run (native/profiler.c).

  python tools/profile_report.py <prefix> [--map build/native-ninja/GNomeNative.map] [--top 30]

Host samples are resolved through the MSVC linker map: each instruction
address goes to the public symbol at or below it (lifted functions are named
sub_<VA>, so they name the guest code too); addresses outside the exe are
grouped by the system DLL that holds them (unknown here, shown as a range).
Guest samples are the lifted function that was running (g_cur_func), which
stays the caller while it is inside an import such as GDI.
"""
import bisect
import re
import sys
from collections import Counter
from pathlib import Path


def load_map(path):
    syms = []
    pat = re.compile(r'^\s*[0-9A-Fa-f]{4}:[0-9A-Fa-f]{8}\s+(\S+)\s+([0-9A-Fa-f]{8})\s')
    for line in Path(path).read_text(errors='replace').splitlines():
        m = pat.match(line)
        if m:
            syms.append((int(m.group(2), 16), m.group(1)))
    syms.sort()
    return [a for a, _ in syms], [n for _, n in syms]


def load(path):
    head, rows = '', []
    for line in Path(path).read_text().splitlines():
        if line.startswith('#'):
            head = line
        elif line.strip():
            k, c = line.split()
            rows.append((int(k, 16), int(c)))
    return head, rows


def group(name):
    if name.startswith('_sub_') or name.startswith('sub_'):
        return 'lifted guest code'
    for pre, g in (('_gpu3d', 'gpu3d (toolkit)'), ('_gnome_gpu', 'G-Nome GPU adapter'), ('_present', 'presenter'),
                   ('_native32', 'native32 runtime'), ('_mach_', 'native32 runtime'), ('_recomp', 'recomp runtime')):
        if name.startswith(pre):
            return g
    return 'other host'


def main():
    a = sys.argv[1:]
    if not a:
        print(__doc__); return 2
    prefix = a[0]
    mp = a[a.index('--map') + 1] if '--map' in a else 'build/native-ninja/GNomeNative.map'
    top = int(a[a.index('--top') + 1]) if '--top' in a else 30
    addrs, names = load_map(mp)
    lo, hi = addrs[0], addrs[-1] + 0x100000
    head, host = load(prefix + '-host.txt')
    _, guest = load(prefix + '-guest.txt')
    n = sum(c for _, c in host) or 1
    print(head)
    by_sym, by_group = Counter(), Counter()
    for eip, c in host:
        if lo <= eip < hi:
            i = bisect.bisect_right(addrs, eip) - 1
            s = names[i] if i >= 0 else '?'
        else:
            s = f'[outside exe {eip & 0xFFF00000:08X}]'
        by_sym[s] += c
        by_group[s if s.startswith('[') else group(s)] += c
    print(f'\nWhere the game thread was (host instruction pointer), {n} gameplay samples:')
    for g, c in by_group.most_common(12):
        print(f'  {100*c/n:5.1f}%  {g}')
    print(f'\nTop {top} host symbols:')
    for s, c in by_sym.most_common(top):
        print(f'  {100*c/n:5.1f}%  {s}')
    gn = sum(c for _, c in guest) or 1
    print(f'\nTop {top} guest functions (g_cur_func, includes imports they called):')
    for va, c in sorted(guest, key=lambda r: -r[1])[:top]:
        print(f'  {100*c/gn:5.1f}%  {va:08X}')


if __name__ == '__main__':
    sys.exit(main())
