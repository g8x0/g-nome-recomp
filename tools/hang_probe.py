"""Look inside a live, stuck GNomeNative.exe without stopping it for long.

    python tools/hang_probe.py <pid> [--map build/native-ninja/GNomeNative.map] [--samples 20]

For every thread it reports CPU time, and over a few samples (each one a brief
SuspendThread / Wow64GetThreadContext / ResumeThread) where the instruction
pointer is, resolved through the linker map.  It also reads the runtime's
`g_cur_func` (the lifted guest function the game thread is in) and a few game
globals (render state, guest esp).  Read-only apart from the brief suspends.
"""
import argparse
import bisect
import ctypes
import ctypes.wintypes as W
import struct
import sys
import time
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from profile_report import load_map  # noqa: E402

k32 = ctypes.WinDLL('kernel32', use_last_error=True)
psapi = ctypes.WinDLL('psapi', use_last_error=True)


class WOW64_CONTEXT(ctypes.Structure):
    _fields_ = [('ContextFlags', W.DWORD), ('Dr', W.DWORD * 6), ('FloatSave', ctypes.c_byte * 112),
                ('SegGs', W.DWORD), ('SegFs', W.DWORD), ('SegEs', W.DWORD), ('SegDs', W.DWORD),
                ('Edi', W.DWORD), ('Esi', W.DWORD), ('Ebx', W.DWORD), ('Edx', W.DWORD), ('Ecx', W.DWORD), ('Eax', W.DWORD),
                ('Ebp', W.DWORD), ('Eip', W.DWORD), ('SegCs', W.DWORD), ('EFlags', W.DWORD), ('Esp', W.DWORD), ('SegSs', W.DWORD),
                ('Ext', ctypes.c_byte * 512)]


class THREADENTRY32(ctypes.Structure):
    _fields_ = [('dwSize', W.DWORD), ('cntUsage', W.DWORD), ('th32ThreadID', W.DWORD), ('th32OwnerProcessID', W.DWORD),
                ('tpBasePri', W.LONG), ('tpDeltaPri', W.LONG), ('dwFlags', W.DWORD)]


def threads(pid):
    snap = k32.CreateToolhelp32Snapshot(4, 0)
    e = THREADENTRY32(); e.dwSize = ctypes.sizeof(e); out = []
    ok = k32.Thread32First(snap, ctypes.byref(e))
    while ok:
        if e.th32OwnerProcessID == pid:
            out.append(e.th32ThreadID)
        ok = k32.Thread32Next(snap, ctypes.byref(e))
    k32.CloseHandle(snap)
    return out


def thread_cpu(h):
    c, x, k, u = (W.FILETIME() for _ in range(4))
    k32.GetThreadTimes(h, ctypes.byref(c), ctypes.byref(x), ctypes.byref(k), ctypes.byref(u))
    f = lambda t: (t.dwHighDateTime << 32 | t.dwLowDateTime) / 1e7
    return f(k) + f(u)


def pe_exports(path):
    """(rva, name) for a DLL's exports, read from the file (no pefile needed)."""
    try:
        b = Path(path).read_bytes()
    except OSError:
        return []
    o = struct.unpack_from('<I', b, 0x3C)[0]
    nsec = struct.unpack_from('<H', b, o + 6)[0]; optsz = struct.unpack_from('<H', b, o + 20)[0]
    opt = o + 24; magic = struct.unpack_from('<H', b, opt)[0]
    dd = opt + (96 if magic == 0x10B else 112)
    erva = struct.unpack_from('<I', b, dd)[0]
    secs = [struct.unpack_from('<IIII', b, opt + optsz + i * 40 + 8) for i in range(nsec)]  # vsize, va, rawsize, rawptr
    def off(rva):
        for vs, va, rs, rp in secs:
            if va <= rva < va + max(vs, rs):
                return rva - va + rp
        return None
    e = off(erva) if erva else None
    if e is None:
        return []
    n_names, funcs, names, ords = struct.unpack_from('<IIII', b, e + 24)
    funcs, names, ords = off(funcs), off(names), off(ords)
    out = []
    for i in range(n_names):
        nm = off(struct.unpack_from('<I', b, names + i * 4)[0]); ordi = struct.unpack_from('<H', b, ords + i * 2)[0]
        rva = struct.unpack_from('<I', b, funcs + ordi * 4)[0]
        out.append((rva, b[nm:b.index(0, nm)].decode('ascii', 'replace')))
    return sorted(out)


def modules(hp):
    """[(base, size, path)] for every module of the (32-bit) process."""
    mods = (W.HMODULE * 1024)(); need = W.DWORD()
    psapi.EnumProcessModulesEx(hp, mods, ctypes.sizeof(mods), ctypes.byref(need), 3)  # LIST_MODULES_ALL
    out = []
    class MI(ctypes.Structure):
        _fields_ = [('base', ctypes.c_void_p), ('size', W.DWORD), ('entry', ctypes.c_void_p)]
    for m in mods[:need.value // ctypes.sizeof(W.HMODULE)]:
        if not m:
            continue
        name = ctypes.create_unicode_buffer(520); mi = MI()
        psapi.GetModuleFileNameExW(hp, ctypes.c_void_p(m), name, 520)
        psapi.GetModuleInformation(hp, ctypes.c_void_p(m), ctypes.byref(mi), ctypes.sizeof(mi))
        path = name.value
        # a 32-bit process's System32 paths are really SysWOW64
        if '\\system32\\' in path.lower():
            path = path[:path.lower().index('\\system32\\')] + '\\SysWOW64\\' + path[path.lower().index('\\system32\\') + 10:]
        out.append((mi.base or m, mi.size, path))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('pid', type=int)
    ap.add_argument('--map', default='build/native-ninja/GNomeNative.map')
    ap.add_argument('--samples', type=int, default=20)
    a = ap.parse_args()
    addrs, names = load_map(a.map)
    pref = 0x60000000
    hp = k32.OpenProcess(0x0410, False, a.pid)  # QUERY_INFORMATION | VM_READ
    if not hp:
        sys.exit(f'OpenProcess failed: {ctypes.get_last_error()}')
    mods = (W.HMODULE * 1)(); need = W.DWORD()
    psapi.EnumProcessModulesEx(hp, mods, ctypes.sizeof(mods), ctypes.byref(need), 1)  # LIST_MODULES_32BIT
    base = mods[0] or pref
    slide = base - pref

    def rd(addr, n=4):
        buf = ctypes.create_string_buffer(n); got = ctypes.c_size_t()
        if not k32.ReadProcessMemory(hp, ctypes.c_void_p(addr), buf, n, ctypes.byref(got)):
            return None
        return buf.raw

    mods = modules(hp); exp_cache = {}

    def sym(va):
        p = va - slide
        i = bisect.bisect_right(addrs, p) - 1
        if i >= 0 and p - addrs[i] < 0x100000 and base <= va < base + 0x20000000:
            return f'{names[i]}+{p - addrs[i]:X}'
        for mb, ms, path in mods:
            if mb <= va < mb + ms:
                if path not in exp_cache:
                    exp_cache[path] = pe_exports(path)
                ex = exp_cache[path]; rva = va - mb
                j = bisect.bisect_right([r for r, _ in ex], rva) - 1
                mod = Path(path).name
                return f'{mod}!{ex[j][1]}+{rva - ex[j][0]:X}' if j >= 0 else f'{mod}+{rva:X}'
        return f'{va:08X}'

    def glob(name):
        try:
            return addrs[names.index(name)] + slide
        except ValueError:
            return None

    print(f'pid {a.pid} image base {base:08X} (slide {slide:+X})')
    tids = threads(a.pid)
    hs = {t: k32.OpenThread(0x005A, False, t) for t in tids}  # SUSPEND_RESUME|GET_CONTEXT|QUERY_INFORMATION
    cpu0 = {t: thread_cpu(h) for t, h in hs.items()}
    hits = {t: Counter() for t in tids}
    curf = Counter()
    last_esp = {}
    gcur = glob('_g_cur_func')
    for _ in range(a.samples):
        for t, h in hs.items():
            if k32.SuspendThread(h) == 0xFFFFFFFF:
                continue
            ctx = WOW64_CONTEXT(); ctx.ContextFlags = 0x10001  # WOW64_CONTEXT_CONTROL
            if k32.Wow64GetThreadContext(h, ctypes.byref(ctx)):
                hits[t][sym(ctx.Eip)] += 1
                last_esp[t] = ctx.Esp
            k32.ResumeThread(h)
        if gcur:
            v = rd(gcur)
            if v:
                curf[f'{struct.unpack("<I", v)[0]:08X}'] += 1
        time.sleep(0.05)
    span = a.samples * 0.05
    for t, h in hs.items():
        busy = (thread_cpu(h) - cpu0[t]) / span
        print(f'\nthread {t}: total cpu {thread_cpu(h):.0f} s, busy now {busy:.0%}')
        for s, n in hits[t].most_common(6):
            print(f'  {n:3d}  {s}')
        if last_esp.get(t):
            raw = rd(last_esp[t], 2048) or b''
            frames = []
            for o in range(0, len(raw) - 3, 4):
                v = struct.unpack_from('<I', raw, o)[0]
                nm = sym(v)
                if nm != f'{v:08X}' and '+0' != nm[-2:]:
                    frames.append(nm)
                if len(frames) >= 14:
                    break
            if frames:
                print('  stack (code addresses found on it, newest first):')
                for f in frames:
                    print('     ', f)
    print('\ng_cur_func samples:', ', '.join(f'{k} x{n}' for k, n in curf.most_common(6)))
    st = rd(0x1013CF40, 2)
    print('render state MEM16(0x1013CF40) is not host memory; read via the guest window if mapped:', st.hex() if st else 'unmapped')


if __name__ == '__main__':
    main()
