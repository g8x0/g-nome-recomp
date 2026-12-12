"""Rebase and lift the supplied G-Nome native modules using pinned pcrecomp."""
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PC = ROOT / '.tools/pcrecomp'
MODULES = ['G-NOME.EXE', 'RTLIB32.DLL', 'RENDER.R32', 'NETGN.R32',
           'SMACKER.R32', 'SMACKW32.DLL', 'RWL20.DLL',
           'RWDL8A20.DLL', 'RWDL8B20.DLL', 'RWDL8C20.DLL', 'RWDL8D20.DLL']


def run(*args, log=None):
    result = subprocess.run([sys.executable, *map(str, args)], cwd=ROOT,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if log:
        Path(log).write_text(result.stdout, encoding='utf-8')
    if result.returncode:
        print(result.stdout)
        raise SystemExit(result.returncode)
    return result.stdout


def main():
    reports = ROOT / '.local/analysis'
    reports.mkdir(parents=True, exist_ok=True)
    print(run(PC / 'tools/pe/rebase.py', ROOT / '.local/disc/G-NOME',
              ROOT / '.local/rebased', *MODULES, '--json', reports / 'module-bases.json'))
    bases = json.loads((reports / 'module-bases.json').read_text())
    combined = []
    declarations = []
    summaries = []
    for name in MODULES:
        tag = name.replace('.', '_').replace('-', '_').lower()
        dest = ROOT / 'generated' / tag
        funcs = reports / f'{tag}-functions.json'
        print(f'Lifting {name}...', flush=True)
        run(PC / 'tools/lift/translator.py', ROOT / '.local/rebased' / name,
            '--all', '--split', '200', '--output', dest, '--functions-json', funcs,
            '--pe-json', reports / f'{tag}-pe.json', log=reports / f'{tag}-lift.log')
        rows = json.loads(funcs.read_text())
        for row in rows:
            addr = row['address_int']
            combined.append((addr, row['name']))
            declarations.append(f'void {row["name"]}(void);')
        # There must be one process-wide dispatch table, sorted across modules.
        (dest / 'recomp_dispatch.c').unlink()
        summaries.append(dict(module=name, base=bases[name], functions=len(rows)))
        print(f'  {len(rows)} recovered functions', flush=True)
    if len({a for a, _ in combined}) != len(combined):
        raise RuntimeError('Overlapping module function addresses')
    gen = ROOT / 'generated'
    (gen / 'all_funcs.h').write_text('#pragma once\n' + '\n'.join(declarations) + '\n')
    (gen / 'dispatch.c').write_text('#include "recomp_types.h"\n' + '\n'.join(declarations)
        + '\nconst recomp_dispatch_entry_t recomp_dispatch_table[] = {\n'
        + ''.join(f'{{0x{a:08X}u, {n}}},\n' for a, n in sorted(combined))
        + f'}};\nconst uint32_t recomp_dispatch_count = {len(combined)};\n')
    (gen / 'modules.h').write_text('static native32_module_t modules[] = {\n'
        + ''.join(f'{{"{n}", {b}u}},\n' for n, b in bases.items()) + '};\n')
    (reports / 'lift-summary.json').write_text(json.dumps(summaries, indent=2))


if __name__ == '__main__':
    main()
