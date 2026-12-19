#!/usr/bin/env python3
"""Name every 1997 code address the native layer uses, from the G-Nome decompilation.

native/*.c and the lift patchers hook, call and read the recompiled modules at fixed addresses (0x1001F1F7,
0x1014026C, ...). This lists each one with the function of the decompilation that holds it, so a reader can
open 7th Level's code behind any patch: https://github.com/rages4calm/g-nome-decompilation (Ghidra 12.2 + REA
pseudocode of G-NOME.EXE, RTLIB32.DLL, RENDER.R32, NETGN.R32 and SMACKER.R32).

    python tools/decomp_names.py <decompilation folder> [-o docs/DECOMP_ADDRESSES.md]

The recompiled modules are rebased (generated/modules.h): RENDER.R32 at 0x10100000, NETGN.R32 at 0x10200000,
SMACKER.R32 at 0x10300000; the decompilation keeps their own base, 0x10000000. G-NOME.EXE and RTLIB32.DLL keep
theirs. An address inside a function's range gets that function (and the offset into it); one inside no
function is data (a global, a table) and is listed as such.
"""
import argparse
import bisect
import os
import re
import sys

REPO = 'https://github.com/rages4calm/g-nome-decompilation/blob/main'
# recomp base, decompilation base, image span
MODULES = [('G-NOME.EXE', 0x00400000, 0x00400000, 0x00100000),
           ('RTLIB32.DLL', 0x10000000, 0x10000000, 0x00100000),
           ('RENDER.R32', 0x10100000, 0x10000000, 0x00100000),
           ('NETGN.R32', 0x10200000, 0x10000000, 0x00100000),
           ('SMACKER.R32', 0x10300000, 0x10000000, 0x00100000)]
SOURCES = ['native', 'tools/patch_lift.py', 'tools/prepare_present.py']
HEX = re.compile(r'0x([0-9A-Fa-f]{6,8})[uU]?\b')
# Ghidra's main pass first, then the passes that recovered functions it missed (ExecStmt 0x1001F1F7 is only in
# the code-block pass).
PASSES = ['decompiled', 'decompiled-rea-seeded', 'decompiled-rea-deep', 'decompiled-rea-codeblocks',
          'decompiled-rea-orphans', 'decompiled-extra']


def load_functions(root, mod):
    funcs, seen = [], set()
    for ps in PASSES:
        funcs += load_pass(root, ps, mod, seen)
    funcs.sort()
    return funcs


def load_pass(root, ps, mod, seen):
    d = os.path.join(root, ps, mod, 'functions')
    funcs = []
    if not os.path.isdir(d):
        return funcs
    for fn in sorted(os.listdir(d)):
        if fn in seen:
            continue
        if not fn.endswith('.c'):
            continue
        m = re.search(r'0x([0-9a-fA-F]+)\.c$', fn)
        if not m:
            continue
        name, rngs, start = None, [], int(m.group(1), 16)
        with open(os.path.join(d, fn), encoding='utf-8', errors='replace') as f:
            for _ in range(24):                     # a split function has a range line per piece
                line = f.readline()
                if line.startswith('// name: '):
                    name = line[9:].strip()
                elif line.startswith('// range: '):
                    m = re.match(r'// range: 0x([0-9a-f]+)-0x([0-9a-f]+)', line)
                    if m:
                        rngs.append((int(m.group(1), 16), int(m.group(2), 16)))
        if name and rngs:
            seen.add(fn)
            funcs += [(lo, hi, name, ps + '/' + mod + '/functions/' + fn, start) for lo, hi in rngs]
    return funcs


def module_of(a):
    for mod, base, dbase, span in MODULES:
        if base <= a < base + span:
            return mod, a - base + dbase
    return None, None


def uses(project):
    found = {}
    paths = []
    for s in SOURCES:
        p = os.path.join(project, s)
        if os.path.isdir(p):
            paths += [os.path.join(p, f) for f in sorted(os.listdir(p)) if f.endswith(('.c', '.cpp', '.h'))]
        elif os.path.isfile(p):
            paths.append(p)
    for p in paths:
        rel = os.path.relpath(p, project).replace('\\', '/')
        with open(p, encoding='utf-8', errors='replace') as f:
            for ln, line in enumerate(f, 1):
                for m in HEX.finditer(line):
                    a = int(m.group(1), 16)
                    mod, _ = module_of(a)
                    if mod and (a >= 0x10000000 or len(m.group(1)) >= 6):
                        found.setdefault(a, []).append('%s:%d' % (rel, ln))
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('decomp', help='a clone of g-nome-decompilation')
    ap.add_argument('-o', '--out', default='docs/DECOMP_ADDRESSES.md')
    a = ap.parse_args()
    project = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    funcs = {mod: load_functions(a.decomp, mod) for mod, *_ in MODULES}
    if not any(funcs.values()):
        sys.exit('no decompiled/<module>/functions/*.c under %s' % a.decomp)
    starts = {mod: [f[0] for f in fl] for mod, fl in funcs.items()}
    rows, named = [], 0
    for addr, where in sorted(uses(project).items()):
        mod, d = module_of(addr)
        fl = funcs[mod]
        i = bisect.bisect_right(starts[mod], d) - 1
        hit = None                                  # passes overlap: the innermost (latest-starting) range that holds it
        while i >= 0 and not hit:
            if fl[i][0] <= d <= fl[i][1]:
                hit = fl[i]
            elif d - fl[i][0] > 0x4000:
                break
            i -= 1
        if hit:
            off = d - hit[4]
            where_in = ' +0x%X' % off if off > 0 else ' (a separate piece of it)' if off < 0 else ''
            label = '[`%s`](%s/%s)%s' % (hit[2], REPO, hit[3], where_in)
            named += 1
        else:
            label = 'outside any function (data, or a bound)'
        shown = ', '.join(where[:4]) + (' (+%d)' % (len(where) - 4) if len(where) > 4 else '')
        rows.append('| `0x%08X` | %s `0x%X` | %s | %s |' % (addr, mod, d, label, shown))
    os.makedirs(os.path.dirname(os.path.join(project, a.out)), exist_ok=True)
    with open(os.path.join(project, a.out), 'w', encoding='utf-8', newline='\n') as f:
        f.write('# 1997 addresses the native layer uses\n\n'
                'Every fixed address in `native/`, `tools/patch_lift.py` and `tools/prepare_present.py`, with the\n'
                'function of the [G-Nome decompilation](https://github.com/rages4calm/g-nome-decompilation) that\n'
                'holds it (Ghidra 12.2 pseudocode: not 7th Level\'s source, and `FUN_` names are Ghidra\'s). The\n'
                'recompiled RENDER, NETGN and SMACKER are rebased; the second column is the address in the\n'
                'decompilation. Made by `python tools/decomp_names.py <clone of the decompilation>`; run it again\n'
                'after adding an address.\n\n'
                '| Address | Decompilation | Function | Used in |\n|---|---|---|---|\n')
        f.write('\n'.join(rows) + '\n')
    print('%d addresses, %d inside a decompiled function -> %s' % (len(rows), named, a.out))


if __name__ == '__main__':
    main()
