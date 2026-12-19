"""G-Nome model tool: export the game's 3D models to glTF (.glb) and import glTF back
as model mods the game loads (native/modelimport.c, GNOME_MODEL_MODS).

Reads only the player's own game files (G-NOME.BIN and the G-NOME.### packs); writes
nothing into them. Standard library only (Python 3.8+).

  python tools/gnome_models.py list [--hawcs | --filter TEXT]
  python tools/gnome_models.py export <model id|hawcs|all> [-o folder]
  python tools/gnome_models.py import <file.glb|.gltf> --id <model id> [-o mods folder]
  python tools/gnome_models.py vehicle <new.json> [-o mods folder]      (see MODDING.md)
  python tools/gnome_models.py info <model id>

The game folder is found next to this tool (GNome Data\\Runtime\\*\\Data, .local\\native-original)
or given with --game <folder holding G-NOME.BIN>. Mods go to <user data>\\Models\\Mods
(GNome Data\\Models\\Mods) unless -o says otherwise.

How a model is stored (FORMATS.md in the swarm notes, MODDING.md "Model mods"): a MODL (type 7)
or MPRT (type 8) resource is "MODL", u32 tagged-part count, then u32 opcodes with fixed
arguments that mirror RenderWare 2.0's RWX script: clumpbegin/end nest the clump hierarchy, a
transform before a clumpbegin is that clump's joint matrix (row vectors, translation in the last
row), vertices are 1-based per clump, tag N names a clump "part N" for animations (FRME, type 4),
turret turns (RotateSubClump) and per-part damage. Its textures are the type 2 resource right
after it (model id + 1), 8-bit pictures in the game palette.

Export writes one .glb per model: every clump is a node named partN (tagged) or clumpN, in the
model's rest pose (its idle FRME frame, as the game shows it), textures embedded as PNG, and the
model's FRME clips as glTF animations. Import turns a glTF back into a MODL (and, when it brings
new pictures, a texture list with them quantised to the game palette): nodes named partN keep
their tag, other mesh nodes become untagged clumps that move with their parent.
"""
import argparse
import base64
import glob
import json
import math
import os
from pathlib import Path
import struct
import sys
import zlib

HERE = Path(__file__).resolve().parent

# ----------------------------------------------------------------------------- game files

class Game:
    """G-NOME.BIN's resource table and the packs. Entry = (type, pack, offset, size)."""

    def __init__(self, folder):
        self.folder = Path(folder)
        self.bin = (self.folder / 'G-NOME.BIN').read_bytes()
        if self.bin[:2] != b'7L':
            raise SystemExit(f'{self.folder}: G-NOME.BIN is not a 7th Level resource file')
        toff, tsize = struct.unpack_from('<II', self.bin, 0x138)
        self.entries = []
        for i in range(tsize // 10):
            flags, off, size = struct.unpack_from('<HII', self.bin, toff + i * 10)
            self.entries.append((flags & 0xFF, flags >> 8, off, size))
        poff, psize = struct.unpack_from('<II', self.bin, 0x138 + 6 * 8)
        self.palette = palette_from_236(self.bin[poff:poff + psize])
        self._packs = {}

    def type(self, i):
        return self.entries[i][0] if 0 <= i < len(self.entries) else 0

    def read(self, i):
        t, pack, off, size = self.entries[i]
        if t >= 13:
            raise ValueError(f'resource {i} lives in the script buffer')
        if pack not in self._packs:
            self._packs[pack] = (self.folder / f'G-NOME.{pack:03d}').read_bytes()
        return self._packs[pack][off:off + size]

    def ids(self, *types):
        return [i for i, e in enumerate(self.entries) if e[0] in types and e[3]]


def find_game(arg=None):
    if arg:
        p = Path(arg)
        if (p / 'G-NOME.BIN').is_file():
            return p
        raise SystemExit(f'{p} has no G-NOME.BIN')
    roots = [HERE.parent, HERE.parent.parent, Path.cwd()]
    pats = ['GNome Data/Runtime/*/Data', '.local/native-original', 'Data', '.']
    for r in roots:
        for pat in pats:
            for d in sorted(glob.glob(str(r / pat))):
                if (Path(d) / 'G-NOME.BIN').is_file():
                    return Path(d)
    raise SystemExit('Cannot find the game files (G-NOME.BIN). Pass --game <folder>.')


def user_data(arg=None):
    if arg:
        return Path(arg)
    if os.environ.get('GNOME_USER_DATA'):
        return Path(os.environ['GNOME_USER_DATA'])
    for r in (HERE.parent, HERE.parent.parent, Path.cwd()):
        if (r / 'GNome Data').is_dir():
            return r / 'GNome Data'
    return Path.cwd() / 'GNome Data'

# ----------------------------------------------------------------------------- palette, bitmaps

WIN_LOW = [(0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0), (0, 0, 128), (128, 0, 128), (0, 128, 128),
           (192, 192, 192), (192, 220, 192), (166, 202, 240)]
WIN_HIGH = [(255, 251, 240), (160, 160, 164), (128, 128, 128), (255, 0, 0), (0, 255, 0), (255, 255, 0),
            (0, 0, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255)]


def palette_from_236(data):
    return WIN_LOW + [tuple(data[i:i + 3]) for i in range(0, 944, 4)] + WIN_HIGH


def bitmap_pixels(data):
    """(width, height, palette indices top row first) of a type 1 bitmap."""
    w, h, flags = struct.unpack_from('<III', data, 0)
    body = data[24:]
    if flags & 0x80:                         # RLE: u16 row offsets, rows of ops ending in 0
        rows = struct.unpack_from(f'<{h}H', body, 0)
        out = bytearray(w * h)
        for r, p in enumerate(rows):
            x, base = 0, r * w
            while True:
                c = body[p]; p += 1
                if c == 0:
                    break
                if c < 0x80:
                    out[base + x:base + x + c] = bytes([body[p]]) * c; p += 1; x += c
                else:
                    n = body[p] if c == 0xFF else 0xFF - c
                    if c == 0xFF:
                        p += 1
                    out[base + x:base + x + n] = body[p:p + n]; p += n; x += n
        return w, h, bytes(out)
    raw, p = bytearray(), 0                  # packed: blocks of stored bytes / LZW, DIB rows bottom first
    while True:
        (head,) = struct.unpack_from('<H', body, p); p += 2
        method, size = head & 0xE000, head & 0x1FFF
        if method == 0xE000:
            break
        block = body[p:p + size]; p += size
        if method == 0:
            raw += block
            continue
        bits = {0x4000: 10, 0x6000: 11, 0x8000: 12}[method]
        q = 0
        while q < len(block):
            (n,) = struct.unpack_from('<H', block, q)
            raw += lzw(block[q + 2:q + 2 + n], bits); q += 2 + n
    stride = (w + 3) & ~3
    return w, h, b''.join(bytes(raw[r * stride:r * stride + w]) for r in reversed(range(h)))


def lzw(data, bits):
    end = (1 << bits) - 1
    prefix, suffix, first = [0] * (end + 1), bytearray(end + 1), bytearray(end + 1)
    out, pos, acc, nacc = bytearray(), 0, 0, 0

    def code():
        nonlocal pos, acc, nacc
        while nacc < bits:
            acc = (acc << 8) | (data[pos] if pos < len(data) else 0xFF); pos += 1; nacc += 8
        nacc -= bits
        c = (acc >> nacc) & end; acc &= (1 << nacc) - 1
        return c

    def string(c):
        s = bytearray()
        while c > 0xFF:
            s.append(suffix[c]); c = prefix[c]
        s.append(c); s.reverse()
        return s
    old = code()
    if old == end:
        return out
    out.append(old)
    nxt = 256
    while True:
        c = code()
        if c == end:
            return out
        s = string(c) if c < nxt else string(old) + string(old)[:1]
        out += s
        if nxt < end:
            prefix[nxt], suffix[nxt] = old, s[0]; nxt += 1
        old = c


def texture_list(data):
    """[(path, bitmap bytes)] of a type 2 resource, or None when it is not a texture list."""
    out, p = [], 0
    while p + 12 <= len(data):
        kind, size, plen = struct.unpack_from('<III', data, p)
        end = p + 4 + size
        if kind != 61 or end > len(data) or 12 + plen > 4 + size:
            return None
        out.append((data[p + 12:p + 12 + plen].split(b'\0')[0].decode('latin-1'), data[p + 12 + plen:end]))
        p = end
    return out if p == len(data) else None


def texture_record(path, bitmap):
    """RENDER.R32 walks a texture list in u32 words (0x10103F0B): every record is a multiple of 4 bytes."""
    raw = path.encode('latin-1') + b'\0'
    bitmap += b'\0' * (-(12 + len(raw) + len(bitmap)) % 4)
    return struct.pack('<III', 61, 8 + len(raw) + len(bitmap), len(raw)) + raw + bitmap


def rle_bitmap(w, h, px, res_id=0):
    """A type 1 RLE bitmap (flags 0x80) from palette indices, top row first."""
    rows = []
    for r in range(h):
        row, out, x = px[r * w:(r + 1) * w], bytearray(), 0
        while x < w:
            n = 1
            while x + n < w and n < 127 and row[x + n] == row[x]:
                n += 1
            if n >= 3:
                out += bytes([n, row[x]]); x += n
                continue
            s = x                                # literal run until a run of 3 starts
            while x < w and x - s < 127:          # at most 127: the game's own bitmaps never go past 0x80
                if x + 2 < w and row[x] == row[x + 1] == row[x + 2]:
                    break
                x += 1
            n = x - s
            out += bytes([0xFF - n]) + bytes(row[s:x])
        rows.append(bytes(out) + b'\0')
    table, body, off = [0] * h, b'', 2 * h
    # RTLIB32's decoder (0x100480D0) ignores the offsets: it reads the rows one after another from the
    # end of the table into a bottom-up DIB (so bottom row first) and stops at an empty row: a final 0.
    for r in reversed(range(h)):
        table[r] = off; off += len(rows[r]); body += rows[r]
    body += b'\0'; off += 1
    if off > 0xFFFF:
        raise ValueError('picture too detailed for one RLE bitmap; make it smaller')
    return struct.pack('<IIIiiI', w, h, 0x80, 0, 0, res_id) + struct.pack(f'<{h}H', *table) + body


def png_rgba(w, h, rgba):
    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xFFFFFFFF)
    raw = b''.join(b'\0' + bytes(rgba[y * w * 4:(y + 1) * w * 4]) for y in range(h))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def png_decode(data):
    """(w, h, RGBA bytes) of a PNG: 8-bit grey/RGB/RGBA/palette (+tRNS), non-interlaced."""
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError('only PNG pictures can be imported (save textures as PNG)')
    p, idat, plte, trns = 8, b'', None, None
    while p < len(data):
        (n,) = struct.unpack_from('>I', data, p); t = data[p + 4:p + 8]; d = data[p + 8:p + 8 + n]; p += 12 + n
        if t == b'IHDR':
            w, h, depth, ctype, _, _, inter = struct.unpack('>IIBBBBB', d)
        elif t == b'PLTE':
            plte = d
        elif t == b'tRNS':
            trns = d
        elif t == b'IDAT':
            idat += d
    if depth != 8 or inter:
        raise ValueError('PNG must be 8 bits per channel and not interlaced')
    ch = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    raw, stride = zlib.decompress(idat), w * ch
    out, prev, q = bytearray(), bytearray(stride), 0
    for _ in range(h):
        f = raw[q]; line = bytearray(raw[q + 1:q + 1 + stride]); q += 1 + stride
        for i in range(stride):
            a = line[i - ch] if i >= ch else 0
            b = prev[i]; c = prev[i - ch] if i >= ch else 0
            if f == 1: line[i] = (line[i] + a) & 255
            elif f == 2: line[i] = (line[i] + b) & 255
            elif f == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = line
        for x in range(w):
            if ctype == 6: out += line[x * 4:x * 4 + 4]
            elif ctype == 2: out += line[x * 3:x * 3 + 3] + b'\xff'
            elif ctype == 0: out += bytes([line[x]] * 3) + b'\xff'
            elif ctype == 4: out += bytes([line[x * 2]] * 3) + bytes([line[x * 2 + 1]])
            else:
                k = line[x]
                out += plte[k * 3:k * 3 + 3] + bytes([trns[k] if trns and k < len(trns) else 255])
    return w, h, bytes(out)

# ----------------------------------------------------------------------------- models

IDENTITY = [1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0]
# op: (name, argument kinds). f float, i int, P counted int list, s path when the last int is not 0.
OPS = {0x1A: ('modelbegin', ''), 0x1B: ('modelend', ''), 0x06: ('clumpbegin', ''), 0x07: ('clumpend', ''),
       0x35: ('transformbegin', ''), 0x36: ('transformend', ''), 0x34: ('transform', 'f' * 16),
       0x3B: ('vertex', 'fff'), 0x3C: ('vertexext', 'fff'), 0x12: ('uv', 'ff'), 0x14: ('vertexend', ''),
       0x39: ('triangle', 'iii'), 0x23: ('quad', 'iiii'), 0x1D: ('polygon', 'P'),
       0x08: ('color', 'fff'), 0x2C: ('surface', 'fff'), 0x1C: ('opacity', 'f'), 0x2E: ('texture', 'is'),
       0x2D: ('tag', 'i'), 0x04: ('axisalignment', 'i'), 0x0D: ('geometrysampling', 'i'), 0x0F: ('hints', 'i'),
       0x16: ('lightsampling', 'i'), 0x19: ('materialmodes', 'i'), 0x32: ('texturemodes', 'i')}
CODE = {v[0]: k for k, v in OPS.items()}
SURFACE_OPS = ('color', 'surface', 'opacity', 'texture', 'geometrysampling', 'lightsampling', 'materialmodes',
               'texturemodes')
SURFACE_DEFAULT = dict(color=(0.0, 0.0, 0.0), surface=(0.74, 0.2, 0.2), opacity=1.0, texture='',
                       geometrysampling=4, lightsampling=1, materialmodes=0, texturemodes=None)


def model_ops(data):
    p, ops = 8, []
    while p < len(data):
        (op,) = struct.unpack_from('<I', data, p); p += 4
        if op not in OPS:
            raise ValueError(f'unknown model opcode {op:#x} at {p - 4:#x}')
        name, kinds = OPS[op]
        args = []
        for k in kinds:
            if k == 'f':
                args.append(struct.unpack_from('<f', data, p)[0]); p += 4
            elif k == 'i':
                args.append(struct.unpack_from('<i', data, p)[0]); p += 4
            elif k == 'P':
                (n,) = struct.unpack_from('<I', data, p)
                args.append(list(struct.unpack_from(f'<{n}I', data, p + 4))); p += 4 + 4 * n
            elif k == 's' and args[-1]:
                z = data.index(b'\0', p)
                args.append(data[p:z].decode('latin-1')); p = (z + 4) & ~3
        ops.append((name, args))
    return ops


class Clump:
    def __init__(self, parent, matrix):
        self.parent, self.matrix, self.tag = parent, matrix, 0
        self.hints = self.align = None
        self.verts, self.faces = [], []            # verts (x, y, z, (u, v) | None); faces ([0-based], surface)


def parse_model(data):
    """(part count, [Clump]) of a MODL/MPRT resource. Surfaces are dicts of the SURFACE_OPS state."""
    parts = struct.unpack_from('<I', data, 4)[0]
    clumps, stack, ctm_stack, cur, ctm = [], [], [], -1, IDENTITY
    surf, pending = dict(SURFACE_DEFAULT), None

    def flush():
        nonlocal pending
        if pending is not None:
            x, y, z, uv = pending
            if ctm != IDENTITY:              # a transform inside a clump moves the vertices after it (RWX)
                x, y, z = (x * ctm[0] + y * ctm[4] + z * ctm[8] + ctm[12], x * ctm[1] + y * ctm[5] + z * ctm[9] + ctm[13],
                           x * ctm[2] + y * ctm[6] + z * ctm[10] + ctm[14])
            clumps[cur].verts.append((x, y, z, uv)); pending = None
    for op, a in model_ops(data):
        if op in ('vertex', 'vertexext'):
            flush(); pending = [a[0], a[1], a[2], None]
        elif op == 'uv' and pending is not None:
            pending[3] = (a[0], a[1])
        elif op == 'vertexend':
            flush()
        elif op in ('triangle', 'quad', 'polygon'):
            flush()
            idx = a[0] if op == 'polygon' else a
            clumps[cur].faces.append(([i - 1 for i in idx], tuple(sorted(surf.items()))))
        elif op == 'clumpbegin':
            flush(); clumps.append(Clump(cur, list(ctm))); stack.append((cur, ctm))
            cur, ctm = len(clumps) - 1, IDENTITY
        elif op == 'clumpend':
            flush(); cur, ctm = stack.pop()
        elif op == 'tag': clumps[cur].tag = a[0]
        elif op == 'hints': clumps[cur].hints = a[0]
        elif op == 'axisalignment': clumps[cur].align = a[0]
        elif op == 'transformbegin': ctm_stack.append(ctm)
        elif op == 'transformend': ctm = ctm_stack.pop()
        elif op == 'transform': ctm = list(a)
        elif op == 'texture': surf['texture'] = a[1] if a[0] else ''
        elif op in ('color', 'surface'): surf[op] = tuple(a)
        elif op in SURFACE_OPS: surf[op] = a[0]
    flush()
    return parts, clumps


def write_model(parts, clumps, tag=b'MODL'):
    """MODL bytes from (part count, [Clump]); faces carry surface dicts. Children follow their parent."""
    out = bytearray(tag + struct.pack('<I', parts))

    def op(name, *args):
        out.extend(struct.pack('<I', CODE[name]))
        for v in args:
            out.extend(struct.pack('<f', v) if isinstance(v, float) else struct.pack('<i', v))

    def path(s):
        b = s.encode('latin-1') + b'\0'
        out.extend(b + b'\0' * (-len(b) % 4))
    kids = {}
    for i, c in enumerate(clumps):
        kids.setdefault(c.parent, []).append(i)
    op('modelbegin')

    def emit(i):
        c = clumps[i]
        if c.matrix != IDENTITY:
            op('transformbegin'); op('transform', *[float(v) for v in c.matrix])
        op('clumpbegin')
        if c.hints is not None: op('hints', c.hints)
        if c.tag: op('tag', c.tag)
        if c.align is not None: op('axisalignment', c.align)
        for x, y, z, uv in c.verts:
            if uv is None:
                op('vertex', float(x), float(y), float(z))
            else:
                op('vertexext', float(x), float(y), float(z)); op('uv', float(uv[0]), float(uv[1])); op('vertexend')
        prev = None
        for idx, s in c.faces:
            if s != prev:                  # a full surface block, as the game's own models have before each group
                prev = s
                d = dict(s)
                op('surface', *[float(t) for t in d['surface']]); op('color', *[float(t) for t in d['color']])
                op('opacity', float(d['opacity'])); op('geometrysampling', int(d['geometrysampling']))
                op('lightsampling', int(d['lightsampling']))
                for k in ('materialmodes', 'texturemodes'):   # sticky in the stream: written when they change
                    if d.get(k) is not None and d[k] != state[k]:
                        state[k] = d[k]; op(k, int(d[k]))
                out.extend(struct.pack('<Ii', CODE['texture'], 12 if d['texture'] else 0))
                if d['texture']: path(d['texture'])
            if len(idx) == 3: op('triangle', *[i + 1 for i in idx])
            elif len(idx) == 4: op('quad', *[i + 1 for i in idx])
            else:
                out.extend(struct.pack(f'<II{len(idx)}I', CODE['polygon'], len(idx), *[i + 1 for i in idx]))
        for k in kids.get(i, []):
            emit(k)
        op('clumpend')
        if c.matrix != IDENTITY:
            op('transformend')
    state = dict(SURFACE_DEFAULT)
    for r in kids.get(-1, []):
        emit(r)
    op('modelend')
    return bytes(out)

# ----------------------------------------------------------------------------- FRME, OB3D, tables

def parse_frme(data):
    """[frame][part] 16-float joint matrices; a frame replaces the joint of the clump tagged part + 1."""
    tag, parts, frames, _ = struct.unpack_from('<4sIII', data, 0)
    if tag != b'FRME' or not parts:
        return parts, []
    frames = min(frames, (len(data) - 16) // (48 * parts))
    out = []
    for f in range(frames):
        row = []
        for k in range(parts):
            m = struct.unpack_from('<12f', data, 16 + (f * parts + k) * 48)
            row.append([m[0], m[1], m[2], 0.0, m[3], m[4], m[5], 0.0, m[6], m[7], m[8], 0.0, m[9], m[10], m[11], 1.0])
        out.append(row)
    return parts, out


def parse_object(data):
    """(slots, records, properties) of an OB3D/OPRT. Records: (1|6, ms, script), (2, min, max, type, id),
    (8, model); properties are GetProperty(obj, n) = props[n]."""
    tag, slots = struct.unpack_from('<4sI', data, 0)
    p, recs = 8, []
    while p < len(data):
        (k,) = struct.unpack_from('<I', data, p)
        if k in (1, 6):
            recs.append((k, *struct.unpack_from('<ii', data, p + 4))); p += 12
        elif k == 2:
            recs.append((k, *struct.unpack_from('<ffii', data, p + 4))); p += 20
        elif k == 8:
            recs.append((k, *struct.unpack_from('<i', data, p + 4))); p += 8
        elif k == 7:
            words, n = struct.unpack_from('<II', data, p + 4)
            return tag, slots, recs, list(struct.unpack_from(f'<{n}i', data, p + 12)), words
        else:
            raise ValueError(f'unknown object record {k}')
    return tag, slots, recs, [], 0


def write_object(tag, slots, recs, props, words=None):
    out = bytearray(tag + struct.pack('<I', slots))
    for r in recs:
        if r[0] in (1, 6): out += struct.pack('<Iii', *r)
        elif r[0] == 2: out += struct.pack('<Iffii', *r)
        elif r[0] == 8: out += struct.pack('<Ii', *r)
    if words is None:
        words = 4 * (slots - len(recs))
    out += struct.pack(f'<III{len(props)}i', 7, words, len(props), *props)
    return bytes(out)


def parse_table(data):
    nd = struct.unpack_from('<I', data, 16)[0]
    size = list(struct.unpack_from('<5I', data, 40))[:nd]
    vals = list(struct.unpack_from(f'<{(len(data) - 60) // 4}i', data, 60))
    return size, vals


def table_rows(data):
    size, vals = parse_table(data)
    if len(size) != 2:
        raise ValueError('not a 2D table')
    return [vals[r * size[1]:(r + 1) * size[1]] for r in range(size[0])]


def write_table(data, rows):
    """The table resource `data` with its 2D contents replaced by rows (same column count)."""
    cols = len(rows[0])
    hdr = bytearray(data[:60])
    flat = [v for r in rows for v in r]
    struct.pack_into('<I', hdr, 4, 4 * len(flat))
    struct.pack_into('<5I', hdr, 20, cols, 1, 0, 0, 0)
    struct.pack_into('<5I', hdr, 40, len(rows), cols, 0, 0, 0)
    return bytes(hdr) + struct.pack(f'<{len(flat)}i', *flat)

# ----------------------------------------------------------------------------- what is what

UNIT_KINDS = {141: 'Sentry HAWC', 142: 'Tactical Defense HAWC', 143: 'Heavy Assault HAWC', 144: 'HAWC (144)',
              161: 'Armored Support Vehicle', 181: 'hovercraft (181)', 182: 'Airborne Insurgence Platform'}
CATALOG = 5843


def lab_names(game):
    """Vehicle names from LABTEXT.DAT in LAB order (blocks start with a line ending in HAWC/Vehicle/...)."""
    p = game.folder / 'LABTEXT.DAT'
    if not p.is_file():
        return []
    text = p.read_bytes().decode('latin-1')
    return [l.strip(' \t"$!\x00') for l in text.split('\x00')]


def vehicles(game):
    """[(catalog row, OB3D id, setup script, kind, [model ids])] for every class-100 unit in table 5843."""
    out = []
    for r, row in enumerate(table_rows(game.read(CATALOG))):
        ob = row[0]
        if game.type(ob) not in (9, 10):
            continue
        tag, slots, recs, props, _ = parse_object(game.read(ob))
        if not props or props[0] != 100:
            continue
        out.append((r, ob, row[1], row[3], [m for m in props[1:8] if game.type(m) in (7, 8)]))
    return out


def model_group(game, mid):
    """FRME clips stored with a model (same part count, between the model and the next object), by id."""
    parts = struct.unpack_from('<I', game.read(mid), 4)[0]
    clips = []
    for i in range(mid + 1, min(mid + 80, len(game.entries))):
        t = game.type(i)
        if t in (9, 10):
            break
        if t == 4 and game.entries[i][3] >= 16:
            d = game.read(i)
            if struct.unpack_from('<I', d, 4)[0] == parts:
                clips.append(i)
    return clips


def model_textures(game, mid):
    """[(name, w, h, indices)] of the texture list stored right after a model (id + 1)."""
    if game.type(mid + 1) != 2:
        return []
    lst = texture_list(game.read(mid + 1)) or []
    out = []
    for path, bm in lst:
        w, h, px = bitmap_pixels(bm)
        out.append((path.replace('\\', '/').rsplit('/', 1)[-1].upper(), w, h, px, path))
    return out

# ----------------------------------------------------------------------------- matrices

def matmul(a, b):
    return [sum(a[r * 4 + k] * b[k * 4 + c] for k in range(4)) for r in range(4) for c in range(4)]


def decompose(m):
    """RenderWare row-vector matrix -> glTF (translation, rotation xyzw, scale), or None if it shears."""
    t = [m[12], m[13], m[14]]
    rows = [m[0:3], m[4:7], m[8:11]]
    s = [math.sqrt(sum(c * c for c in r)) or 1.0 for r in rows]
    a = [[rows[i][j] / s[i] for j in range(3)] for i in range(3)]
    det = (a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0])
           + a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]))
    if det < 0:
        s[0] = -s[0]; a[0] = [-c for c in a[0]]
    r = [[a[j][i] for j in range(3)] for i in range(3)]          # column-vector rotation
    tr = r[0][0] + r[1][1] + r[2][2]
    if tr > 0:
        k = math.sqrt(tr + 1.0) * 2
        q = ((r[2][1] - r[1][2]) / k, (r[0][2] - r[2][0]) / k, (r[1][0] - r[0][1]) / k, 0.25 * k)
    elif r[0][0] > r[1][1] and r[0][0] > r[2][2]:
        k = math.sqrt(1.0 + r[0][0] - r[1][1] - r[2][2]) * 2
        q = (0.25 * k, (r[0][1] + r[1][0]) / k, (r[0][2] + r[2][0]) / k, (r[2][1] - r[1][2]) / k)
    elif r[1][1] > r[2][2]:
        k = math.sqrt(1.0 + r[1][1] - r[0][0] - r[2][2]) * 2
        q = ((r[0][1] + r[1][0]) / k, 0.25 * k, (r[1][2] + r[2][1]) / k, (r[0][2] - r[2][0]) / k)
    else:
        k = math.sqrt(1.0 + r[2][2] - r[0][0] - r[1][1]) * 2
        q = ((r[0][2] + r[2][0]) / k, (r[1][2] + r[2][1]) / k, 0.25 * k, (r[1][0] - r[0][1]) / k)
    n = math.sqrt(sum(c * c for c in q)) or 1.0
    q = tuple(c / n for c in q)
    back = compose(t, q, s)
    if max(abs(x - y) for x, y in zip(back, m)) > 1e-4 * max(1.0, max(abs(v) for v in m)):
        return None
    return t, q, s


def compose(t, q, s):
    """glTF TRS -> RenderWare row-vector matrix (= the glTF column-major matrix read row by row)."""
    x, y, z, w = q
    r = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
         [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
         [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]   # column-vector rotation
    # row-vector matrix row i = column i of R scaled by s[i]
    return [r[0][0] * s[0], r[1][0] * s[0], r[2][0] * s[0], 0.0,
            r[0][1] * s[1], r[1][1] * s[1], r[2][1] * s[1], 0.0,
            r[0][2] * s[2], r[1][2] * s[2], r[2][2] * s[2], 0.0,
            t[0], t[1], t[2], 1.0]


def node_matrix(node):
    if 'matrix' in node:
        return [float(v) for v in node['matrix']]
    return compose(node.get('translation', [0, 0, 0]), node.get('rotation', [0, 0, 0, 1]), node.get('scale', [1, 1, 1]))


def near_identity(m):
    return max(abs(a - b) for a, b in zip(m, IDENTITY)) < 1e-6


def inverse(m):
    """Inverse of an affine row-vector matrix."""
    a = [m[0:3], m[4:7], m[8:11]]
    det = (a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0])
           + a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]))
    if abs(det) < 1e-12:
        raise ValueError('a transform squashes a part flat (scale 0)')
    inv = [[(a[(j + 1) % 3][(i + 1) % 3] * a[(j + 2) % 3][(i + 2) % 3] - a[(j + 1) % 3][(i + 2) % 3] * a[(j + 2) % 3][(i + 1) % 3]) / det
            for j in range(3)] for i in range(3)]
    t = [-(m[12] * inv[0][k] + m[13] * inv[1][k] + m[14] * inv[2][k]) for k in range(3)]
    return [inv[0][0], inv[0][1], inv[0][2], 0.0, inv[1][0], inv[1][1], inv[1][2], 0.0,
            inv[2][0], inv[2][1], inv[2][2], 0.0, t[0], t[1], t[2], 1.0]


def apply(m, x, y, z):
    return (x * m[0] + y * m[4] + z * m[8] + m[12], x * m[1] + y * m[5] + z * m[9] + m[13], x * m[2] + y * m[6] + z * m[10] + m[14])


def rest_joints(game, mid, clumps):
    """{tag: joint matrix} the game shows a model in when it stands still: its idle FRME frame (the
    one-frame clip, else frame 0 of the first), else the model's own (bind) joints."""
    joints = {c.tag: c.matrix for c in clumps if c.tag}
    clips = [parse_frme(game.read(i))[1] for i in model_group(game, mid)]
    still = [f for f in clips if len(f) == 1] or [f for f in clips if f]
    if still:
        joints.update({k + 1: m for k, m in enumerate(still[0][0])})
    return joints

# ----------------------------------------------------------------------------- glTF writer

class Gltf:
    def __init__(self):
        self.buf = bytearray()
        self.j = {'asset': {'version': '2.0', 'generator': 'G-Nome tools/gnome_models.py'}, 'scene': 0,
                  'scenes': [{'nodes': []}], 'nodes': [], 'meshes': [], 'materials': [], 'accessors': [],
                  'bufferViews': [], 'buffers': [], 'images': [], 'textures': [], 'samplers': [], 'animations': []}

    def view(self, data, target=None):
        while len(self.buf) % 4:
            self.buf.append(0)
        v = {'buffer': 0, 'byteOffset': len(self.buf), 'byteLength': len(data)}
        if target: v['target'] = target
        self.buf += data
        self.j['bufferViews'].append(v)
        return len(self.j['bufferViews']) - 1

    def accessor(self, values, ctype, comp=5126, target=None, minmax=False):
        width = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}[ctype]
        flat = [v for item in values for v in (item if width > 1 else (item,))]
        fmt = 'f' if comp == 5126 else 'I'
        a = {'bufferView': self.view(struct.pack(f'<{len(flat)}{fmt}', *flat), target), 'componentType': comp,
             'count': len(values), 'type': ctype}
        if minmax:
            cols = list(zip(*values)) if width > 1 else [values]
            a['min'] = [min(c) for c in cols]; a['max'] = [max(c) for c in cols]
        self.j['accessors'].append(a)
        return len(self.j['accessors']) - 1

    def glb(self):
        j = {k: v for k, v in self.j.items() if v != []}
        j['buffers'] = [{'byteLength': len(self.buf)}]
        js = json.dumps(j, separators=(',', ':')).encode()
        js += b' ' * (-len(js) % 4)
        bin_ = bytes(self.buf) + b'\0' * (-len(self.buf) % 4)
        return (struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(bin_)) + struct.pack('<II', len(js), 0x4E4F534A)
                + js + struct.pack('<II', len(bin_), 0x004E4942) + bin_)


def frame_png(w, h, px, palette):
    """RGBA PNG of the first square frame (multi-frame textures stack frames top to bottom)."""
    fh = min(h, w) if h > w and h % w == 0 else h
    rgba = bytearray()
    for i in px[:w * fh]:
        rgba += bytes(palette[i]) + (b'\0' if i == 0 else b'\xff')
    return png_rgba(w, fh, rgba), fh


def surface_key(s):
    return json.dumps(dict(s), sort_keys=True)


def export_model(game, mid, pose='rest'):
    """A .glb for model mid: nodes = clumps (partN / clumpN), textures embedded, FRME clips as animations."""
    data = game.read(mid)
    parts, clumps = parse_model(data)
    texs = {name: (w, h, px) for name, w, h, px, _ in model_textures(game, mid)}
    clips = [(i, parse_frme(game.read(i))[1]) for i in model_group(game, mid)]
    rest = None
    if pose == 'rest':
        still = [f for _, f in clips if len(f) == 1] or [f for _, f in clips if f]
        if still:
            rest = {k + 1: m for k, m in enumerate(still[0][0])}
    g = Gltf()
    J = g.j
    mats, imgs = {}, {}

    def material(s):
        key = surface_key(s)
        if key in mats:
            return mats[key]
        d = dict(s)
        tex = d['texture'].replace('\\', '/').rsplit('/', 1)[-1].upper() if d['texture'] else ''
        pbr = {'baseColorFactor': [*d['color'], d['opacity']], 'metallicFactor': 0.0, 'roughnessFactor': 1.0}
        m = {'name': tex or 'color %.3f %.3f %.3f' % tuple(d['color']), 'pbrMetallicRoughness': pbr,
             'doubleSided': bool(d['materialmodes'] & 8), 'extras': {'gnome': d}}
        if tex and tex in texs:
            pbr['baseColorFactor'] = [1.0, 1.0, 1.0, d['opacity']]
            if tex not in imgs:
                w, h, px = texs[tex]
                png, fh = frame_png(w, h, px, game.palette)
                J['images'].append({'name': tex, 'mimeType': 'image/png', 'bufferView': g.view(png),
                                    'extras': {'gnome': {'frames': h // fh}}})
                J['textures'].append({'source': len(J['images']) - 1, 'sampler': 0})
                imgs[tex] = len(J['textures']) - 1
            pbr['baseColorTexture'] = {'index': imgs[tex]}
            m['alphaMode'] = 'MASK'
        elif d['opacity'] < 1:
            m['alphaMode'] = 'BLEND'
        J['materials'].append(m)
        mats[key] = len(J['materials']) - 1
        return mats[key]

    for ci, c in enumerate(clumps):
        node = {'name': f'part{c.tag}' if c.tag else f'clump{ci}',
                'extras': {'gnome': {k: v for k, v in (('tag', c.tag), ('hints', c.hints), ('align', c.align)) if v is not None}}}
        local = rest.get(c.tag, c.matrix) if rest and c.tag else c.matrix
        if not near_identity(local):
            trs = decompose(local)
            if trs:
                node.update(translation=list(trs[0]), rotation=list(trs[1]), scale=list(trs[2]))
            else:
                node['matrix'] = list(local)
        groups = {}
        for idx, s in c.faces:
            groups.setdefault(s, []).append(idx)
        prims = []
        for s, faces in groups.items():
            pos, uvs, tri, remap = [], [], [], {}
            for idx in faces:
                for i in idx:
                    if i not in remap:
                        remap[i] = len(pos)
                        x, y, z, uv = c.verts[i]
                        pos.append((x, y, z)); uvs.append(uv or (0.0, 0.0))
                for k in range(1, len(idx) - 1):
                    tri.extend((remap[idx[0]], remap[idx[k]], remap[idx[k + 1]]))
            attrs = {'POSITION': g.accessor(pos, 'VEC3', target=34962, minmax=True)}
            if dict(s)['texture']:
                attrs['TEXCOORD_0'] = g.accessor(uvs, 'VEC2', target=34962)
            prims.append({'attributes': attrs, 'indices': g.accessor(tri, 'SCALAR', 5125, 34963), 'material': material(s)})
        if prims:
            J['meshes'].append({'name': node['name'], 'primitives': prims})
            node['mesh'] = len(J['meshes']) - 1
        J['nodes'].append(node)
    for ci, c in enumerate(clumps):
        if c.parent >= 0:
            J['nodes'][c.parent].setdefault('children', []).append(ci)
        else:
            J['scenes'][0]['nodes'].append(ci)
    if J['images']:
        J['samplers'].append({'magFilter': 9728, 'minFilter': 9728})
    by_tag = {c.tag: i for i, c in enumerate(clumps) if c.tag}
    for cid, frames in clips:
        if not frames:
            continue
        times = [f / 15.0 for f in range(max(len(frames), 2))]
        inp = g.accessor(times, 'SCALAR', minmax=True)
        samplers, channels = [], []
        for k in range(parts):
            ni = by_tag.get(k + 1)
            if ni is None:
                continue
            trs = [decompose(frames[min(f, len(frames) - 1)][k]) for f in range(len(times))]
            if any(t is None for t in trs):
                continue
            for path, j, ctype in (('translation', 0, 'VEC3'), ('rotation', 1, 'VEC4'), ('scale', 2, 'VEC3')):
                vals = [tuple(v[j]) for v in trs]
                if path == 'rotation':
                    for f in range(1, len(vals)):
                        if sum(a * b for a, b in zip(vals[f], vals[f - 1])) < 0:
                            vals[f] = tuple(-c for c in vals[f])
                samplers.append({'input': inp, 'output': g.accessor(vals, ctype), 'interpolation': 'LINEAR'})
                channels.append({'sampler': len(samplers) - 1, 'target': {'node': ni, 'path': path}})
        if channels:
            J['animations'].append({'name': f'frme{cid}', 'samplers': samplers, 'channels': channels})
    J['scenes'][0]['name'] = f'model {mid}'
    J['scenes'][0]['extras'] = {'gnome': {'model': mid, 'parts': parts, 'tag': data[:4].decode(),
                                          'pose': 'rest' if rest else 'bind'}}
    return g.glb()

# ----------------------------------------------------------------------------- glTF reader

def read_gltf(path):
    """(json, buffers[bytes], base folder) of a .glb or .gltf."""
    path = Path(path)
    raw = path.read_bytes()
    if raw[:4] == b'glTF':
        p, j, bins = 12, None, []
        while p < len(raw):
            n, kind = struct.unpack_from('<II', raw, p)
            chunk = raw[p + 8:p + 8 + n]; p += 8 + n
            if kind == 0x4E4F534A: j = json.loads(chunk)
            elif kind == 0x004E4942: bins.append(chunk)
        bufs = []
        for i, b in enumerate(j.get('buffers', [])):
            bufs.append(bins[0] if 'uri' not in b and bins else load_uri(b['uri'], path.parent))
        return j, bufs, path.parent
    j = json.loads(raw)
    return j, [load_uri(b['uri'], path.parent) for b in j.get('buffers', [])], path.parent


def load_uri(uri, base):
    if uri.startswith('data:'):
        return base64.b64decode(uri.split(',', 1)[1])
    from urllib.parse import unquote
    return (Path(base) / unquote(uri)).read_bytes()


def accessor_data(j, bufs, ai):
    a = j['accessors'][ai]
    n = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}[a['type']]
    fmt, size = {5126: ('f', 4), 5125: ('I', 4), 5123: ('H', 2), 5121: ('B', 1), 5122: ('h', 2), 5120: ('b', 1)}[a['componentType']]
    if 'bufferView' not in a:
        return [tuple([0] * n)] * a['count'] if n > 1 else [0] * a['count']
    v = j['bufferViews'][a['bufferView']]
    data = bufs[v.get('buffer', 0)]
    off = v.get('byteOffset', 0) + a.get('byteOffset', 0)
    stride = v.get('byteStride') or n * size
    out = []
    for i in range(a['count']):
        vals = struct.unpack_from(f'<{n}{fmt}', data, off + i * stride)
        if a.get('normalized') and fmt != 'f':
            vals = tuple(x / {5121: 255, 5123: 65535, 5120: 127, 5122: 32767}[a['componentType']] for x in vals)
        out.append(vals if n > 1 else vals[0])
    return out


def image_rgba(j, bufs, base, ii):
    im = j['images'][ii]
    if 'bufferView' in im:
        v = j['bufferViews'][im['bufferView']]
        data = bufs[v.get('buffer', 0)][v.get('byteOffset', 0):v.get('byteOffset', 0) + v['byteLength']]
    else:
        data = load_uri(im['uri'], base)
    return png_decode(data)

# ----------------------------------------------------------------------------- import

def quantiser(palette):
    """RGB -> palette index among 10..185: the colours every world palette shares (186-245 are terrain
    and sky, different per mission; 0 is a hole)."""
    cache, cand = {}, [(i, palette[i]) for i in range(10, 186)]

    def q(r, g, b):
        k = (r >> 2, g >> 2, b >> 2)
        if k not in cache:
            cache[k] = min(cand, key=lambda c: (c[1][0] - r) ** 2 * 3 + (c[1][1] - g) ** 2 * 4 + (c[1][2] - b) ** 2 * 2)[0]
        return cache[k]
    return q


def texture_hash(px, w, h):
    """texmod.c's texture name: FNV-1a 64 over width, height and the 8-bit indices, top row first."""
    x = 14695981039346656037
    x = ((x ^ w) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    x = ((x ^ h) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    for b in px:
        x = ((x ^ b) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return x or 1


def fit_size(w, h):
    """Always 128 x 128 (frames stack below): every game texture is 128 wide (128 x 256 is two frames, even the
    plain black shadow is 128 x 128), and a 256 x 256 one is drawn plain white in game (tested 2026-12-19)."""
    return 128, 128          # smaller ones (16 x 16 tested) are drawn white as well


def to_indices(w, h, rgba, palette, frames=1):
    """Palette indices for a new texture: resized to power-of-two sides (nearest), alpha < 50% -> 0 (hole).
    A square picture for a texture with several frames (team colours) is repeated in each frame."""
    tw, th = fit_size(w, h)
    q = quantiser(palette)
    px = bytearray(tw * th)
    for y in range(th):
        sy = y * h // th
        for x in range(tw):
            sx = x * w // tw
            o = (sy * w + sx) * 4
            px[y * tw + x] = 0 if rgba[o + 3] < 128 else q(rgba[o], rgba[o + 1], rgba[o + 2])
    if frames > 1 and th == tw:
        px = px * frames; th *= frames
    return tw, th, bytes(px)


# The folder every texture path in the game data names; a new texture uses it too, so the model and its
# texture list name it the same way.
TEXTURE_DIR = '\\7thlevel\\gnome\\src\\data\\bitmaps\\'


class ImportError_(Exception):
    pass


def import_gltf(game, path, targets, force=False, log=print):
    """{file name: bytes} of the model mod for each target model id from a glTF file."""
    j, bufs, base = read_gltf(path)
    scene = j['scenes'][j.get('scene', 0)] if j.get('scenes') else {'nodes': [i for i in range(len(j['nodes']))]}
    src = (scene.get('extras') or {}).get('gnome', {}).get('model') or targets[0]
    src_tex = model_textures(game, src) if game.type(src) in (7, 8) else []
    images = {}

    def image(ii):
        if ii not in images:
            images[ii] = image_rgba(j, bufs, base, ii)
        return images[ii]
    # Which source texture (by list position) each glTF image still is, if unchanged.
    src_frames = [frame_png(w, h, px, game.palette)[0] for _, w, h, px, _ in src_tex]
    src_rgba = [png_decode(p) for p in src_frames]

    def same_as_source(ii):
        w, h, rgba = image(ii)
        name = (j['images'][ii].get('name') or '').upper()
        order = sorted(range(len(src_tex)), key=lambda k: src_tex[k][0] != name and src_tex[k][0].split('.')[0] != name.split('.')[0])
        for k in order:
            sw, sh, srgba = src_rgba[k]
            if (sw, sh) == (w, h) and all(abs(a - b) <= 2 for a, b in zip(srgba[3::4], rgba[3::4])) and \
                    sum(abs(a - b) for a, b in zip(srgba, rgba)) <= len(rgba):     # PNG re-saves may round
                return k
        return None

    out = {}
    packs = {}
    for tid in targets:
        if game.type(tid) not in (7, 8):
            raise ImportError_(f'resource {tid} is not a model')
        odata = game.read(tid)
        oparts, oclumps = parse_model(odata)
        otex = model_textures(game, tid)
        template = next((s for c in oclumps for _, s in c.faces), tuple(sorted(SURFACE_DEFAULT.items())))
        by_tex = {}
        for c in oclumps:
            for _, s in c.faces:
                d = dict(s)
                if d['texture']:
                    by_tex.setdefault(d['texture'].replace('\\', '/').rsplit('/', 1)[-1].upper(), s)
        hints_by_tag = {c.tag: c.hints for c in oclumps if c.tag}
        new_tex = []                      # (name, w, h, px)
        tex_for_image = {}

        def texture_path(ii, frames_hint):
            if ii in tex_for_image:
                return tex_for_image[ii]
            k = same_as_source(ii)
            if k is not None and src_tex:
                sname = src_tex[k][0]
                hit = next((t for t in otex if t[0] == sname), None)
                if hit is None and k < len(otex):
                    hit = otex[k]                   # the same place in this model's own list (camouflage variants)
                if hit is not None:
                    tex_for_image[ii] = (hit[4], hit[0])
                    return tex_for_image[ii]
            w, h, rgba = image(ii)
            name = f'X{tid:05d}{len(new_tex):02d}.BMP'    # 8.3 with an 8-letter stem, like every game texture
            frames = frames_hint
            tw, th, px = to_indices(w, h, rgba, game.palette, frames)
            new_tex.append((name, tw, th, px))
            # The full-colour picture as a texture-pack replacement (Hardware 3D draws it at its own size instead of
            # the 128 x 128 palette copy). Named like texmod.c names the game's frame: FNV-1a 64 of size + indices.
            fw = tw
            hsh = texture_hash(px[:fw * fw], fw, fw)
            packs[f'{hsh:016X}_{fw}x{fw}.png'] = png_rgba(w, h, rgba)
            log(f'  new texture {name}: {j["images"][ii].get("name", "image " + str(ii))} {w}x{h} -> {tw}x{th}')
            tex_for_image[ii] = (TEXTURE_DIR + name, name)
            return tex_for_image[ii]

        def surface(prim):
            mi = prim.get('material')
            m = j['materials'][mi] if mi is not None and j.get('materials') else {}
            ex = (m.get('extras') or {}).get('gnome')
            pbr = m.get('pbrMetallicRoughness', {})
            col = pbr.get('baseColorFactor', [0.8, 0.8, 0.8, 1.0])
            tinfo = pbr.get('baseColorTexture')
            name = (m.get('name') or '').upper()
            s = dict(by_tex.get(name) or template)
            if ex:
                s.update({k: (tuple(v) if isinstance(v, list) else v) for k, v in ex.items() if k in SURFACE_DEFAULT})
            if tinfo is not None:
                ii = j['textures'][tinfo['index']]['source']
                frames = ((j['images'][ii].get('extras') or {}).get('gnome') or {}).get('frames', 1)
                if src_tex:
                    k = same_as_source(ii)
                    if k is None:                       # a repainted original keeps its frames (team colours)
                        nm = {(j['images'][ii].get('name') or '').upper(), name}
                        k = next((q for q, t in enumerate(src_tex) if t[0] in nm or t[0].split('.')[0] in nm), None)
                    if k is not None:
                        sw, sh = src_tex[k][1], src_tex[k][2]
                        frames = sh // sw if sh > sw and sh % sw == 0 else 1
                p, n = texture_path(ii, frames)
                s['texture'] = p
                if s.get('texturemodes') is None:
                    s['texturemodes'] = dict(by_tex[next(iter(by_tex))]).get('texturemodes') if by_tex else None
                s['color'] = (0.0, 0.0, 0.0) if not ex else s['color']
            else:
                s['texture'] = ''
                s['color'] = tuple(round(c, 4) for c in col[:3])
            s['opacity'] = round(col[3], 4) if m.get('alphaMode') == 'BLEND' else (s['opacity'] if ex else 1.0)
            s['materialmodes'] = (s.get('materialmodes') or 0) | 8 if m.get('doubleSided') else (s.get('materialmodes') or 0) & ~8
            return tuple(sorted(s.items()))

        clumps = []

        worlds = []

        def walk(ni, parent):
            node = j['nodes'][ni]
            c = Clump(parent, node_matrix(node))
            worlds.append(matmul(c.matrix, worlds[parent]) if parent >= 0 else c.matrix)
            ex = (node.get('extras') or {}).get('gnome') or {}
            name = node.get('name', '')
            import re
            mt = re.match(r'part(\d+)(?:\D|$)', name)
            c.tag = int(ex.get('tag') or (mt.group(1) if mt else 0))
            c.hints = ex.get('hints', hints_by_tag.get(c.tag) if c.tag else (clumps[parent].hints if parent >= 0 else 0))
            c.align = ex.get('align')
            clumps.append(c)
            me = len(clumps) - 1
            if 'mesh' in node:
                index = {}
                for prim in j['meshes'][node['mesh']]['primitives']:
                    if prim.get('mode', 4) != 4:
                        log(f'  {name}: primitive mode {prim.get("mode")} skipped (triangles only)'); continue
                    pos = accessor_data(j, bufs, prim['attributes']['POSITION'])
                    uv = accessor_data(j, bufs, prim['attributes']['TEXCOORD_0']) if 'TEXCOORD_0' in prim['attributes'] else None
                    idx = accessor_data(j, bufs, prim['indices']) if 'indices' in prim else list(range(len(pos)))
                    s = surface(prim)
                    textured = bool(dict(s)['texture'])
                    local = []
                    for k in range(len(pos)):
                        key = (tuple(round(v, 5) for v in pos[k]), tuple(round(v, 5) for v in uv[k]) if (uv and textured) else None)
                        if key not in index:
                            index[key] = len(c.verts)
                            c.verts.append((*pos[k], key[1]))
                        local.append(index[key])
                    for t in range(0, len(idx) - 2, 3):
                        f = [local[idx[t]], local[idx[t + 1]], local[idx[t + 2]]]
                        if len(set(f)) == 3:
                            c.faces.append((f, s))
            for ch in node.get('children', []):
                walk(ch, me)
        for r in scene['nodes']:
            walk(r, -1)
        tags = sorted(c.tag for c in clumps if c.tag)
        if tags != list(range(1, oparts + 1)) and not force:
            missing = sorted(set(range(1, oparts + 1)) - set(tags))
            extra = sorted(set(tags) - set(range(1, oparts + 1)))
            dup = sorted({t for t in tags if tags.count(t) > 1})
            raise ImportError_(f'model {tid} has parts 1..{oparts}; the file has '
                               f'{"missing " + str(missing) if missing else ""} {"unknown " + str(extra) if extra else ""} '
                               f'{"repeated " + str(dup) if dup else ""}. Keep one node named partN for every part '
                               '(animations, turret twist and damage find parts by number), or use --force.')
        # Where each clump stands in the game: a part's joint is the model's own (animations replace it
        # each frame, so moving or scaling a part's node in Blender would be lost); a new clump rides its
        # parent unmoved. Vertices are moved so that, in the pose the file was made in (the idle frame,
        # as exported), every clump is exactly where it is in the file.
        bind = {c.tag: c.matrix for c in oclumps if c.tag}
        rest = rest_joints(game, tid, oclumps)
        game_world = []
        for c, wnew in zip(clumps, worlds):
            joint = rest.get(c.tag, IDENTITY) if c.tag else IDENTITY
            gw = matmul(joint, game_world[c.parent]) if c.parent >= 0 else joint
            game_world.append(gw)
            to_game = matmul(wnew, inverse(gw))
            if not near_identity(to_game):
                c.verts = [(*apply(to_game, x, y, z), uv) for x, y, z, uv in c.verts]
            c.matrix = bind.get(c.tag, IDENTITY) if c.tag else IDENTITY
        nv = sum(len(c.verts) for c in clumps); nf = sum(len(c.faces) for c in clumps)
        big = [c for c in clumps if len(c.verts) > 4000]
        if big:
            log(f'  warning: {len(big)} clump(s) over 4000 vertices; the 1997 renderer may be slow')
        out[f'{tid}.modl'] = write_model(oparts, clumps, odata[:4])
        log(f'model {tid}: {len(clumps)} clumps, {oparts} parts, {nv} vertices, {nf} triangles'
            + (f', {len(new_tex)} new texture(s)' if new_tex else ''))
        if new_tex:
            # Keep only the game's own textures this model still uses (often just BLACKMAP for the shadows): a mod
            # then carries none of the game's artwork it does not need, so it can be shared.
            used = {dict(s)['texture'].replace('\\', '/').rsplit('/', 1)[-1].upper() for c in clumps for _, s in c.faces if dict(s)['texture']}
            lst, src = b'', game.read(tid + 1) if game.type(tid + 1) == 2 else b''
            o = 0
            while o + 12 <= len(src):
                tag, size, pl = struct.unpack_from('<3I', src, o)
                if tag != 61:
                    break
                nm = src[o + 12:o + 12 + pl].rstrip(b'\0').decode('latin-1').replace('\\', '/').rsplit('/', 1)[-1].upper()
                if nm in used:
                    lst += src[o:o + 4 + size]
                o += 4 + size
            for name, w, h, px in new_tex:
                lst += texture_record(TEXTURE_DIR + name, rle_bitmap(w, h, px, tid + 1))
            out[f'{tid + 1}.texl'] = lst
    for name, data in packs.items():
        out['pack/' + name] = data
    return out

# ----------------------------------------------------------------------------- command line

def cmd_list(game, a):
    names = lab_names(game)
    if a.hawcs or a.vehicles:
        for row, ob, setup, kind, models in vehicles(game):
            if a.hawcs and kind not in (141, 142, 143, 144):
                continue
            parts = [struct.unpack_from('<I', game.read(m), 4)[0] for m in models]
            print(f'catalog row {row:3}  object {ob}  setup script {setup}  {UNIT_KINDS.get(kind, kind):28}  models '
                  + ' '.join(f'{m}({p})' for m, p in zip(models, parts)))
        print('Models: 3 camouflage variants (desert, ice, grass) in full detail, then medium detail, then far; (n) = parts.')
        return
    for mid in game.ids(7, 8):
        d = game.read(mid)
        parts, clumps = parse_model(d)
        line = f'{mid:5} {d[:4].decode()} parts={parts:3} clumps={len(clumps):3} verts={sum(len(c.verts) for c in clumps):5} ' \
               f'faces={sum(len(c.faces) for c in clumps):5} textures=' + ','.join(t[0] for t in model_textures(game, mid))
        if not a.filter or a.filter.upper() in line.upper():
            print(line)


def resolve_ids(game, spec):
    if spec == 'all':
        return game.ids(7, 8)
    if spec in ('hawcs', 'vehicles'):
        ids = []
        for row, ob, setup, kind, models in vehicles(game):
            if spec == 'vehicles' or kind in (141, 142, 143, 144):
                ids += models
        return ids
    return [int(x) for x in spec.split(',')]


def cmd_export(game, a):
    out = Path(a.output or (user_data(a.user_data) / 'Models' / 'Export' / 'glTF'))
    out.mkdir(parents=True, exist_ok=True)
    for mid in resolve_ids(game, a.ids):
        if game.type(mid) not in (7, 8):
            print(f'{mid}: not a model'); continue
        p = out / f'{mid}.glb'
        p.write_bytes(export_model(game, mid, 'bind' if a.bind_pose else 'rest'))
        print(f'{p}')


def cmd_import(game, a):
    targets = resolve_ids(game, a.id)
    try:
        files = import_gltf(game, a.file, targets, a.force)
    except ImportError_ as e:
        raise SystemExit(f'error: {e}')
    out = Path(a.output or (user_data(a.user_data) / 'Models' / 'Mods' / Path(a.file).stem))
    tex = Path(a.output) / 'Textures' if a.output else user_data(a.user_data) / 'Textures' / 'Replace' / Path(a.file).stem
    out.mkdir(parents=True, exist_ok=True)
    npack = 0
    for name, data in files.items():
        if name.startswith('pack/'):
            tex.mkdir(parents=True, exist_ok=True); (tex / name[5:]).write_bytes(data); npack += 1
            continue
        (out / name).write_bytes(data)
        print(f'wrote {out / name} ({len(data)} bytes)')
    if npack:
        print(f'wrote {npack} full-colour texture(s) to {tex}: Hardware 3D draws these at their own size '
              '(Texture packs on); the Original renderer uses the 128 x 128 palette copies in the model mod.')
    print('The game reads model mods when it loads a model: open the LAB or start a mission (GNOME_MODEL_MODS=0 turns them off).')


def cmd_info(game, a):
    mid = int(a.id)
    d = game.read(mid)
    parts, clumps = parse_model(d)
    print(f'model {mid} ({d[:4].decode()}): {parts} parts, {len(clumps)} clumps')
    for i, c in enumerate(clumps):
        print(f'  clump {i:2} parent {c.parent:2} {("part" + str(c.tag)) if c.tag else "      "} hints={c.hints} '
              f'verts={len(c.verts):4} faces={len(c.faces):4} at ({c.matrix[12]:.3f}, {c.matrix[13]:.3f}, {c.matrix[14]:.3f})')
    print('  textures:', ', '.join(f'{t[0]} {t[1]}x{t[2]}' for t in model_textures(game, mid)))
    print('  clips:', ', '.join(f'{i} ({len(parse_frme(game.read(i))[1])} frames)' for i in model_group(game, mid)))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0], formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', help='folder holding G-NOME.BIN (found automatically)')
    ap.add_argument('--user-data', help='G-Nome user data folder (GNome Data)')
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('list', help='list models (or --hawcs / --vehicles)')
    p.add_argument('--hawcs', action='store_true'); p.add_argument('--vehicles', action='store_true'); p.add_argument('--filter')
    p = sub.add_parser('export', help='export models to .glb')
    p.add_argument('ids', help='model id, comma list, "hawcs", "vehicles" or "all"'); p.add_argument('-o', '--output')
    p.add_argument('--bind-pose', action='store_true', help='the file\'s own pose instead of the idle animation frame')
    p = sub.add_parser('import', help='turn a .glb/.gltf into a model mod')
    p.add_argument('file'); p.add_argument('--id', required=True, help='model id(s) it replaces, e.g. 3072 or 3072,3074,3076')
    p.add_argument('-o', '--output', help='folder for the mod files (default: GNome Data\\Models\\Mods\\<file name>)')
    p.add_argument('--force', action='store_true', help='write it even if the parts do not match')
    p = sub.add_parser('info', help='clumps, parts, textures and clips of a model'); p.add_argument('id')
    a = ap.parse_args(argv)
    game = Game(find_game(a.game))
    {'list': cmd_list, 'export': cmd_export, 'import': cmd_import, 'info': cmd_info}[a.cmd](game, a)


if __name__ == '__main__':
    main()
