#!/usr/bin/env python3
"""G-Nome script tool: decompile the game's scripts to text, compile them back, install them as mods.

The game's missions, menus and rules are bytecode scripts (resource type 19) in G-NOME.BIN. This tool turns a
script into readable text that compiles back to the SAME bytes (every one of the game's 2,342 scripts round-trips
byte for byte; `selftest` proves it on your copy), and compiles edited text into a `<id>.gns` file the game loads
in place of the original (native/scriptmod.c):

    <user data>\\Mods\\<mod name>\\Scripts\\<id>.gns       compiled script, raw bytecode
    <user data>\\Mods\\<mod name>\\Scripts\\<id>.gnt       its source (optional, for the next edit)

Commands:
    gnome_script.py selftest                     decompile + compile every script, compare bytes
    gnome_script.py export  <dir> <id|a-b>...    write <id>.gnt sources (e.g. `export work 6040-6060`)
    gnome_script.py show    <id>                 print one script's text
    gnome_script.py compile <file.gnt> [-o out.gns]
    gnome_script.py install <mod name> <file.gnt>...   compile into <user data>\\Mods\\<mod>\\Scripts
    gnome_script.py remove  <mod name> [<id>...]       delete a mod (or some of its scripts)
    gnome_script.py list                         installed script mods
    gnome_script.py find    <text>               scripts whose text contains <text> (ids, calls, numbers)
    gnome_script.py strings [<text>] [-o file]   the game's own strings (objectives, mission names, labels) with
                                                 their ids, in the layout of a text mod; <text> filters them

Text mods (native/scriptmod.c): <user data>\\Mods\\<mod name>\\Text.txt, UTF-8, one line per string the mod
changes: its id, a tab, the new text (`\\n` = line break). Copy lines from `strings` and edit the text, e.g.
    8D81	Obtain the Darken IFF code from the motor pool
A replacement can be any length; nothing in the game's files changes.

--bin <G-NOME.BIN> picks the game data (default: the newest installed runtime under <user data>\\Runtime, or
.local\\native-original). --user-data <dir> picks the mods' root (default GNOME_USER_DATA, then `GNome Data` next
to this repo, then %LOCALAPPDATA%\\GNomeStatic). The tool reads the player's own G-NOME.BIN; nothing of the game
is stored here.

How the bytecode is laid out (read from RTLIB32 ExecStmt 0x1001F1F7 and EvalExpr 0x10003330):
  * a statement is a u16 opcode and a record. Most records have a fixed size (FIXED below); the others are
    0x01 spawn (10 + 4 x argc), 0x5B/0xE3 if (+2 else delta, +6 record length, +10 expression), 0x68 goto
    (+2 delta), 0xAF expr and 0xA1 return (+2 record length, +6 expression), 0xA2 end, 0xDA/0xDB switch and the
    0xDC case records of its table. Records holding an expression are padded to an even length with a zero.
  * jumps are relative to the jumping statement; switch cases are relative to the switch statement.
  * an expression is stack bytecode ending in 0x00 (see EXPR_* below). Calls carry a second number besides the
    argument count (the frame size the callee's frame starts after); it is per call site, so the text keeps it:
    the script's most common value is written once (`frame N` on the `script` line) and calls that differ
    carry `#N`.

Text form (`.gnt`):
    script 1234 frame 3
    @1: if L0 < 20 else @2
        expr G13[L0] = 0
        expr L0++
        goto @1
    @2: end
  `;` starts a comment. Builtin calls are `builtin_0x2a(...)` or their names when a names table is present
  (names.js from the reference repo; optional), plugin calls are `render.GetProperty(...)` (names from the BIN
  itself), script calls `script_77(...)`. Statements without their own syntax are written as their opcode name and
  record bytes in hex, e.g. `timer_start 0c 00 00 00 ...`; edit the bytes in place, keep the count.
"""
import argparse
import glob
import hashlib
import os
import re
import struct
import sys
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)

# ------------------------------------------------------------------------------------------------- the BIN

LOCAL_BASE = 0x13FE   # variable ids from here on are locals of the running script's frame
EXTERN_BASE = 0xFA    # call ids from here on are plugin functions (names in the BIN, keys 10-12)
TYPE_SCRIPT = 19


class Bin:
    """The parts of a 7th Level runtime .BIN this tool needs: the resource table (key 0), the script buffer
    (key 5, where every type 13-22 resource lives) and the plugin function names (keys 10, 11, 12)."""

    def __init__(self, path):
        self.path = path
        with open(path, 'rb') as f:
            self.data = f.read()
        if self.data[:2] != b'7L':
            raise SystemExit('%s: not a 7th Level runtime BIN' % path)
        keys = [struct.unpack_from('<II', self.data, 0x138 + 8 * i) for i in range(14)]
        off, size = keys[0]
        self.res = [struct.unpack_from('<HII', self.data, off + 10 * i) for i in range(size // 10)]
        self.buf_base = keys[5][0]
        cut = lambda k: [s.decode('latin-1') for s in self.data[keys[k][0]:sum(keys[k])].split(b'\0')[:-1]]
        plugins, names = cut(10), cut(11)
        off, size = keys[12]
        which = struct.unpack_from('<%dI' % (size // 4), self.data, off)
        self.externs = ['%s.%s' % (plugins[which[i]] if which[i] < len(plugins) else 'plugin%d' % which[i], n)
                        for i, n in enumerate(names)]
        self.strings_off = keys[4][0]
        self.strings = self.data[keys[4][0]:sum(keys[4])]

    def scripts(self):
        return [i for i, e in enumerate(self.res) if (e[0] & 0xFF) == TYPE_SCRIPT]

    def script(self, rid):
        flags, off, size = self.res[rid]
        if (flags & 0xFF) != TYPE_SCRIPT:
            raise SystemExit('resource %d is not a script (type %d)' % (rid, flags & 0xFF))
        return self.data[self.buf_base + off:self.buf_base + off + size]

    def string(self, ref):
        """A constant string reference (0x8000 | offset into key 4), or None."""
        if not (0x8000 <= ref < 0x8000 + len(self.strings)):
            return None
        o = ref - 0x8000
        end = self.strings.find(b'\0', o)
        return self.strings[o:end].decode('latin-1')


def find_names_js():
    for p in (os.environ.get('GNOME_SCRIPT_NAMES', ''),
              os.path.join(REPO, '.tools', 'gnome-reference', 'web', 'src', 'names.js'),
              os.path.join(REPO, '.local', 'player', 'src', 'names.js')):
        if p and os.path.isfile(p):
            return p
    return None


def load_builtin_names():
    """Builtin (RTLIB32) function names, from the reference repo's names.js when it is on this PC. Optional:
    without it builtins are written builtin_0xNN, which always compiles."""
    p, out = find_names_js(), {}
    if not p:
        return out
    cur = False
    for line in open(p, encoding='utf-8'):
        if line.startswith('export const BUILTINS_INFO'):
            cur = True
        elif line.startswith('};'):
            cur = False
        elif cur:
            m = re.match(r'\s*0x([0-9a-fA-F]+):\s*\[\s*"([A-Za-z_]\w*)"', line)
            if m:
                out[int(m.group(1), 16)] = m.group(2)
    names = Counter(out.values())
    return {k: v for k, v in out.items() if names[v] == 1}


# ------------------------------------------------------------------------------------------------- statements

# Record sizes of the fixed-size statements (opcode included), and a short name for each. Sizes are the ones
# ExecStmt steps over; names describe what the handler does.
FIXED = {
    0x02: (2, 'nop'), 0x04: (8, 'set_resume_script'), 0x0B: (0x1A, 'get_angle'), 0x0D: (8, 'sprite_break_loops'),
    0x0E: (0x2E, 'hover'), 0x10: (0x26, 'click'), 0x11: (0x14, 'set_clip_box'), 0x14: (8, 'sprite_to_background'),
    0x17: (0x20, 'on_collide'), 0x1A: (0xC, 'cos'), 0xCA: (0xC, 'sin'), 0x1B: (4, 'set_cursor'),
    0x1C: (0xC, 'set_mouse_pos'), 0x1E: (0xC, 'debug_print'), 0x23: (6, 'ini_delete_section'),
    0x2B: (0x12, 'sprite_drag'), 0x2C: (0x16, 'text_edit'), 0x36: (0x14, 'goto_scene'), 0x39: (2, 'quit'),
    0x3A: (0x12, 'set_quit_scene'), 0x3C: (6, 'fade_in'), 0x3D: (6, 'fade_out'), 0x3E: (6, 'trace'),
    0x3F: (0x18, 'sprite_get_bounds'), 0x40: (0x28, 'sprite_get_info'), 0x42: (0x12, 'get_date'),
    0x48: (0x32, 'line_intersect'), 0x4D: (0x10, 'sprite_get_pos'), 0x53: (0x12, 'get_time'),
    0x59: (0x1A, 'if_cmp_call'), 0x5C: (0xC, 'if_loaded_call'), 0x5E: (0x1C, 'input_bind'),
    0x60: (0x10, 'input_set_device'), 0x61: (0xC, 'input_set_param'), 0x63: (0x14, 'input_get_state'),
    0x65: (0xC, 'set_slot'), 0x6A: (0xC, 'get_key_state'), 0x6B: (0x12, 'key_bind'), 0x6D: (8, 'timer_stop'),
    0x71: (0xC, 'sprite_set_level'), 0x72: (6, 'line'), 0x74: (8, 'run_later'), 0x75: (8, 'load'),
    0xDF: (8, 'unload'), 0x78: (8, 'set_mouse_filter'), 0x7A: (4, 'mute'), 0x7C: (0x12, 'sprite_offset'),
    0x8A: (8, 'set_pause_script'), 0x8E: (4, 'cd_play'), 0x8F: (0x10, 'midi_play'), 0x91: (0x26, 'wave_play'),
    0x95: (0x12, 'post_script'), 0x99: (0x10, 'random_var'), 0x9A: (0x1E, 'run_random'), 0x9C: (0x10, 'ini_read'),
    0xE4: (0x10, 'ini_write'), 0xA3: (2, 'ini_backup'), 0xA4: (0x1E, 'set_background'), 0xA7: (0x1E, 'run_next'),
    0xA9: (0x22, 'calc'), 0xB3: (0x12, 'palette_set_range'), 0xB4: (8, 'set_palette'), 0xB7: (0xC, 'set_wallpaper'),
    0xB8: (0x12, 'sprite_set_pos'), 0xB9: (0xE, 'sprite_set_queue'), 0xC0: (0x32, 'format'),
    0xC2: (0x12, 'text_set'), 0xC3: (0xC, 'text_set_color'), 0xC4: (0x12, 'timer_start'), 0xC6: (9, 'volume'),
    0xD2: (4, 'cd_stop'), 0xD3: (8, 'midi_stop'), 0xD4: (0xC, 'wave_stop'), 0xD5: (0xE, 'str_cmp'),
    0xD6: (0xE, 'str_cmpi'), 0xD9: (0x12, 'run_list_item'), 0xDE: (0x12, 'sprite_transfer'),
    0xE0: (0x2E, 'ray_box_exit'), 0xE1: (0xC, 'sprite_is_visible'), 0xE6: (0x12, 'set_zoom'),
    0x5A: (0x12, 'if_cmp_goto'),
}
FIXED_BY_NAME = {name: op for op, (_, name) in FIXED.items()}


class Err(Exception):
    pass


def s32(b, o):
    return struct.unpack_from('<i', b, o)[0]


def u32(b, o):
    return struct.unpack_from('<I', b, o)[0]


# ------------------------------------------------------------------------------------------------- expressions

EXPR_BIN = {0x12: '+', 0x13: '-', 0x14: '*', 0x15: '/', 0x16: '%', 0x17: '==', 0x18: '<=', 0x19: '<',
            0x1A: '>=', 0x1B: '>', 0x1C: '!=', 0x1D: '&&&', 0x1E: '|||', 0x1F: '&', 0x20: '|', 0x21: '^',
            0x29: '<<', 0x2A: '>>'}
# 0x1D/0x1E are the logical and/or; on their own (never in the game's scripts) they evaluate both sides and are
# written &&& / |||. The game's && and || are 0x27/0x26 + skip, then 0x1D/0x1E: written && and ||.
BIN_OP = {v: k for k, v in EXPR_BIN.items()}
EXPR_UN = {0x0F: '-', 0x10: '!', 0x11: '~'}
UN_OP = {v: k for k, v in EXPR_UN.items()}
INCS = {0x22: ('++', 'pre'), 0x23: ('++', 'post'), 0x24: ('--', 'pre'), 0x25: ('--', 'post')}
PREC = {'||': 1, '|||': 1, '&&': 2, '&&&': 2, '|': 3, '^': 4, '&': 5, '==': 6, '!=': 6, '<': 7, '<=': 7, '>': 7,
        '>=': 7, '<<': 8, '>>': 8, '+': 9, '-': 9, '*': 10, '/': 10, '%': 10}
COMPOUND = ['+', '-', '*', '/', '%', '&', '|', '^', '<<', '>>']


def decode_expr(buf, pos):
    """Expression bytecode -> tree. Returns (tree, end). Trees are tuples; see encode_expr for the shapes."""
    st = []

    def pop():
        if not st:
            raise Err('expression stack underflow at %#x' % pos)
        return st.pop()

    while True:
        if pos >= len(buf):
            raise Err('expression runs off the end')
        at = pos
        op = buf[pos]
        pos += 1
        if op == 0:
            break
        if op == 0x01:
            st.append(('const', s32(buf, pos))); pos += 4
        elif op == 0x02:
            st.append(('var', u32(buf, pos))); pos += 4
        elif op == 0x04:
            st.append(('addr', u32(buf, pos))); pos += 4
        elif op == 0x03:
            i = pop(); a = pop(); st.append(('index', a, i))
        elif op == 0x05:
            st.append(('deref', pop()))
        elif op == 0x06:
            i = pop(); a = pop(); st.append(('ref', a, i))
        elif op == 0x08:
            v = pop(); a = pop()
            if v[0] == 'bin' and v[2][0] == 'dup' and v[2][1] is a and EXPR_BIN[v[1]] in COMPOUND:
                st.append(('compound', v[1], a, v[3]))
            else:
                st.append(('set', a, v))
        elif op in (0x0D, 0x0E):
            frame, argc = struct.unpack_from('<II', buf, pos); pos += 8
            args = [pop() for _ in range(argc)][::-1]
            st.append(('call' if op == 0x0D else 'script', pop(), frame, args))
        elif op in EXPR_UN:
            st.append(('un', op, pop()))
        elif op in INCS:
            st.append(('inc', op, pop()))
        elif op in (0x26, 0x27):
            skip = u32(buf, pos); pos += 4
            st.append(('sc', op, pop(), at + 1, skip))
        elif op == 0x28:
            if not st:
                raise Err('dup of an empty stack')
            st.append(('dup', st[-1]))
        elif op in EXPR_BIN:
            b = pop(); a = pop()
            if a[0] == 'sc':
                want = 0x27 if op == 0x1D else 0x26 if op == 0x1E else None
                if a[1] != want or at - a[3] != a[4]:
                    raise Err('short-circuit operator of an unusual shape')
                st.append(('logic', '&&' if op == 0x1D else '||', a[2], b))
            else:
                st.append(('bin', op, a, b))
        else:
            raise Err('unknown expression op %#x' % op)
    if len(st) != 1:
        raise Err('expression leaves %d values' % len(st))
    if 'dup' in repr_kinds(st[0]) or 'sc' in repr_kinds(st[0]):
        raise Err('expression uses the stack in an unusual way')
    return st[0], pos


def repr_kinds(t, acc=None):
    acc = set() if acc is None else acc
    if isinstance(t, tuple):
        acc.add(t[0])
        for x in t[1:]:
            if isinstance(x, tuple):
                repr_kinds(x, acc)
            elif isinstance(x, list):
                for y in x:
                    repr_kinds(y, acc)
    return acc


def encode_expr(t, out=None):
    """Tree -> expression bytecode (with the 0x00 end)."""
    top = out is None
    out = bytearray() if top else out
    k = t[0]
    if k == 'const':
        out += b'\x01' + struct.pack('<i', t[1])
    elif k == 'var':
        out += b'\x02' + struct.pack('<I', t[1])
    elif k == 'addr':
        out += b'\x04' + struct.pack('<I', t[1])
    elif k == 'index':
        encode_expr(t[1], out); encode_expr(t[2], out); out.append(0x03)
    elif k == 'deref':
        encode_expr(t[1], out); out.append(0x05)
    elif k == 'ref':
        encode_expr(t[1], out); encode_expr(t[2], out); out.append(0x06)
    elif k == 'set':
        encode_expr(t[1], out); encode_expr(t[2], out); out.append(0x08)
    elif k == 'compound':
        encode_expr(t[2], out); out.append(0x28); encode_expr(t[3], out); out.append(t[1]); out.append(0x08)
    elif k in ('call', 'script'):
        encode_expr(t[1], out)
        for a in t[3]:
            encode_expr(a, out)
        out.append(0x0D if k == 'call' else 0x0E); out += struct.pack('<II', t[2], len(t[3]))
    elif k == 'un':
        encode_expr(t[2], out); out.append(t[1])
    elif k == 'inc':
        encode_expr(t[2], out); out.append(t[1])
    elif k == 'bin':
        encode_expr(t[2], out); encode_expr(t[3], out); out.append(t[1])
    elif k == 'logic':
        encode_expr(t[2], out)
        out.append(0x27 if t[1] == '&&' else 0x26)
        at = len(out); out += b'\0\0\0\0'
        encode_expr(t[3], out)
        struct.pack_into('<I', out, at, len(out) - at)
        out.append(0x1D if t[1] == '&&' else 0x1E)
    else:
        raise Err('cannot encode %r' % (k,))
    if top:
        out.append(0)
    return out


class Names:
    def __init__(self, bf, builtins):
        self.bf = bf
        self.builtins = builtins
        self.by_name = {v: k for k, v in builtins.items()}
        for i, n in enumerate(bf.externs):
            self.by_name.setdefault(n, EXTERN_BASE + i)

    def func(self, fid):
        if fid >= EXTERN_BASE and fid - EXTERN_BASE < len(self.bf.externs):
            return self.bf.externs[fid - EXTERN_BASE]
        if fid in self.builtins:
            return self.builtins[fid]
        return 'builtin_%#x' % fid

    def func_id(self, name):
        m = re.fullmatch(r'builtin_(0x[0-9a-fA-F]+|\d+)', name)
        if m:
            return int(m.group(1), 0)
        if name in self.by_name:
            return self.by_name[name]
        m = re.fullmatch(r'extern_(\d+)', name)
        if m:
            return EXTERN_BASE + int(m.group(1))
        raise Err('unknown function %r' % name)


def var_text(v):
    return 'L%d' % (v - LOCAL_BASE) if v >= LOCAL_BASE else 'G%d' % v


class Printer:
    def __init__(self, names, frame):
        self.names, self.frame = names, frame

    def lvalue(self, a):
        """Text for an address used as an assignment target, or None."""
        if a[0] == 'addr':
            return var_text(a[1])
        if a[0] == 'ref' and a[1][0] == 'addr':
            return '%s[%s]' % (var_text(a[1][1]), self.top(a[2]))
        return None

    def frame_tag(self, n):
        return '' if n == self.frame else '#%d' % n

    def top(self, t):
        return self.p(t, top=True)

    def sub(self, t):
        return self.p(t, top=False)

    def p(self, t, top):
        k = t[0]
        wrap = (lambda s: s) if top else (lambda s: '(' + s + ')')
        if k == 'const':
            return str(t[1])
        if k == 'var':
            return var_text(t[1])
        if k == 'addr':
            return '&' + var_text(t[1])
        if k == 'index':
            if t[1][0] == 'addr':
                return '%s[%s]' % (var_text(t[1][1]), self.top(t[2]))
            return '$index(%s, %s)' % (self.top(t[1]), self.top(t[2]))
        if k == 'ref':
            lv = self.lvalue(t)
            return '&' + lv if lv else '$ref(%s, %s)' % (self.top(t[1]), self.top(t[2]))
        if k == 'deref':
            return '$deref(%s)' % self.top(t[1])
        if k == 'set':
            lv = self.lvalue(t[1])
            if lv:
                return wrap('%s = %s' % (lv, self.top(t[2])))
            return '$set(%s, %s)' % (self.top(t[1]), self.top(t[2]))
        if k == 'compound':
            lv = self.lvalue(t[2]) or '$at(%s)' % self.top(t[2])
            return wrap('%s %s= %s' % (lv, EXPR_BIN[t[1]], self.top(t[3])))
        if k == 'inc':
            sym, where = INCS[t[1]]
            lv = self.lvalue(t[2])
            if lv:
                return sym + lv if where == 'pre' else lv + sym
            return '$%s%s(%s)' % (where, 'inc' if sym == '++' else 'dec', self.top(t[2]))
        if k in ('call', 'script'):
            args = ', '.join(self.top(a) for a in t[3])
            f = t[1]
            if f[0] == 'const':
                name = self.names.func(f[1]) if k == 'call' else 'script_%d' % f[1]
            else:
                name = '$%s[%s]' % ('call' if k == 'call' else 'script', self.top(f))
            return '%s%s(%s)' % (name, self.frame_tag(t[2]), args)
        if k == 'un':
            return '%s(%s)' % (EXPR_UN[t[1]], self.top(t[2]))
        if k == 'bin':
            return wrap('%s %s %s' % (self.sub(t[2]), EXPR_BIN[t[1]], self.sub(t[3])))
        if k == 'logic':
            return wrap('%s %s %s' % (self.sub(t[2]), t[1], self.sub(t[3])))
        raise Err('cannot print %r' % (k,))


TOKEN = re.compile(r'\s*(?:(?P<num>-?0x[0-9a-fA-F]+|-?\d+)|(?P<name>\$?[A-Za-z_][\w.]*)|(?P<hash>#\d+)|'
                   r'(?P<op>\|\|\||&&&|<<=|>>=|\+\+|--|&&|\|\||==|!=|<=|>=|<<|>>|[-+*/%&|^]=|[-+*/%&|^<>=!~()\[\],&]))')


class Parser:
    def __init__(self, text, names, frame):
        self.toks, pos = [], 0
        text = text.rstrip()
        while pos < len(text):
            m = TOKEN.match(text, pos)
            if not m or m.end() == pos:
                raise Err('cannot read %r' % text[pos:pos + 20])
            kind = m.lastgroup
            self.toks.append((kind, m.group(kind)))
            pos = m.end()
        self.i, self.names, self.frame = 0, names, frame

    def peek(self, k=0):
        return self.toks[self.i + k] if self.i + k < len(self.toks) else (None, None)

    def take(self, val=None):
        t = self.peek()
        if val is not None and t[1] != val:
            raise Err('expected %r, found %r' % (val, t[1]))
        self.i += 1
        return t

    def parse(self):
        t = self.assign()
        if self.i != len(self.toks):
            raise Err('unexpected %r' % (self.peek()[1],))
        return t

    def as_addr(self, t):
        if t[0] == 'var':
            return ('addr', t[1])
        if t[0] == 'index' and t[1][0] == 'addr':
            return ('ref', t[1], t[2])
        if t[0] == 'at':
            return t[1]
        raise Err('not something you can assign to')

    def assign(self):
        lhs = self.binary(1)
        k, v = self.peek()
        if v == '=':
            self.take()
            return ('set', self.as_addr(lhs), self.assign())
        if k == 'op' and v.endswith('=') and v[:-1] in COMPOUND:
            self.take()
            return ('compound', BIN_OP[v[:-1]], self.as_addr(lhs), self.assign())
        return lhs

    def binary(self, minp):
        lhs = self.unary()
        while True:
            k, v = self.peek()
            if k != 'op' or v not in PREC or PREC[v] < minp:
                return lhs
            self.take()
            rhs = self.binary(PREC[v] + 1)
            lhs = ('logic', v, lhs, rhs) if v in ('&&', '||') else ('bin', BIN_OP[v], lhs, rhs)

    def unary(self):
        k, v = self.peek()
        if k == 'op' and v in ('-', '!', '~'):
            self.take()
            return ('un', UN_OP[v], self.unary())
        if k == 'op' and v in ('++', '--'):
            self.take()
            return ('inc', 0x22 if v == '++' else 0x24, self.as_addr(self.unary()))
        if k == 'op' and v == '&':
            self.take()
            t = self.postfix()
            return self.as_addr(t)
        return self.postfix()

    def postfix(self):
        t = self.primary()
        while True:
            k, v = self.peek()
            if v in ('++', '--'):
                self.take()
                t = ('inc', 0x23 if v == '++' else 0x25, self.as_addr(t))
            else:
                return t

    def args(self):
        self.take('(')
        out = []
        if self.peek()[1] != ')':
            while True:
                out.append(self.assign())
                if self.peek()[1] == ',':
                    self.take()
                    continue
                break
        self.take(')')
        return out

    def frame_tag(self):
        if self.peek()[0] == 'hash':
            return int(self.take()[1][1:])
        return self.frame

    def primary(self):
        k, v = self.take()
        if k == 'num':
            return ('const', int(v, 0))
        if v == '(':
            t = self.assign()
            self.take(')')
            return t
        if k != 'name':
            raise Err('unexpected %r' % (v,))
        m = re.fullmatch(r'([GL])(\d+)', v)
        if m:
            n = int(m.group(2)) + (LOCAL_BASE if m.group(1) == 'L' else 0)
            if self.peek()[1] == '[':
                self.take()
                i = self.assign()
                self.take(']')
                return ('index', ('addr', n), i)
            return ('var', n)
        if v in ('$index', '$ref', '$set'):
            a = self.args()
            if len(a) != 2:
                raise Err('%s takes two arguments' % v)
            return {'$index': 'index', '$ref': 'ref', '$set': 'set'}[v], a[0], a[1]
        if v == '$at':
            return ('at', self.args()[0])
        if v == '$deref':
            a = self.args()
            return ('deref', a[0])
        if v in ('$preinc', '$postinc', '$predec', '$postdec'):
            a = self.args()
            return ('inc', {'$preinc': 0x22, '$postinc': 0x23, '$predec': 0x24, '$postdec': 0x25}[v], a[0])
        if v in ('$call', '$script'):
            self.take('[')
            f = self.assign()
            self.take(']')
            fr = self.frame_tag()
            return ('call' if v == '$call' else 'script', f, fr, self.args())
        m = re.fullmatch(r'script_(\d+)', v)
        if m:
            fr = self.frame_tag()
            return ('script', ('const', int(m.group(1))), fr, self.args())
        if self.peek()[0] == 'hash' or self.peek()[1] == '(':
            fid = self.names.func_id(v)
            fr = self.frame_tag()
            return ('call', ('const', fid), fr, self.args())
        raise Err('unknown name %r' % v)


# ------------------------------------------------------------------------------------------------- scripts

def walk_stmts(buf):
    """Split a script into (pos, op, length) records, in order."""
    out, pos = [], 0
    while pos < len(buf):
        if pos + 2 > len(buf):
            raise Err('odd byte at the end')
        op = struct.unpack_from('<H', buf, pos)[0]
        if op in FIXED:
            n = FIXED[op][0]
        elif op == 0x01:
            n = 10 + 4 * buf[pos + 9]
        elif op in (0x5B, 0xE3):
            n = s32(buf, pos + 6)
        elif op in (0xAF, 0xA1, 0xDB):
            n = u32(buf, pos + 2)
        elif op == 0x68:
            n = 6
        elif op == 0xA2:
            n = 2
        elif op == 0xDA:
            n = 16
        elif op == 0xDC:
            n = 12
        else:
            raise Err('unknown statement %#x at %#x' % (op, pos))
        if n <= 0 or pos + n > len(buf):
            raise Err('bad record length %d at %#x' % (n, pos))
        out.append((pos, op, n))
        pos += n
    return out


def most_common_frame(buf, stmts):
    c = Counter()

    def visit(t):
        if isinstance(t, tuple):
            if t[0] in ('call', 'script'):
                c[t[2]] += 1
            for x in t[1:]:
                visit(x)
        elif isinstance(t, list):
            for x in t:
                visit(x)
    for pos, op, n in stmts:
        start = {0x5B: 10, 0xE3: 10, 0xAF: 6, 0xA1: 6, 0xDB: 16}.get(op)
        if start is not None:
            try:
                visit(decode_expr(buf, pos + start)[0])
            except Err:
                pass
    return c.most_common(1)[0][0] if c else 0


def expr_record(op, head, expr_bytes):
    """A statement whose record ends in an expression, padded to an even length."""
    body = bytearray(head) + expr_bytes
    if len(body) % 2:
        body.append(0)
    return body


def decompile(bf, names, rid, buf=None):
    buf = bf.script(rid) if buf is None else buf
    stmts = walk_stmts(buf)
    starts = {pos for pos, _, _ in stmts} | {len(buf)}
    frame = most_common_frame(buf, stmts)
    pr = Printer(names, frame)
    targets = set()
    for pos, op, n in stmts:
        if op in (0x5B, 0xE3, 0x5A):
            targets.add(pos + s32(buf, pos + 2))
        elif op == 0x68:
            targets.add(pos + s32(buf, pos + 2))
        elif op in (0xDA, 0xDB):
            targets.add(pos + u32(buf, pos + 6)); targets.add(pos + s32(buf, pos + 10))
    # case records jump relative to their switch: find each switch's table
    case_owner = {}
    for pos, op, n in stmts:
        if op in (0xDA, 0xDB):
            tab, cnt = pos + u32(buf, pos + 6), buf[pos + 14]
            for i in range(cnt):
                case_owner[tab + 12 * i] = pos
                targets.add(pos + s32(buf, tab + 12 * i + 6))
    labels = {}
    for t in sorted(targets):
        if t in starts:
            labels[t] = '@%d' % (len(labels) + 1)

    def target(base, delta):
        t = base + delta
        return labels[t] if t in labels else '%+d' % delta

    def expr(at, end_expected, fixed_len=True):
        """Pretty expression text, or a raw fallback that keeps the bytes."""
        tree, end = decode_expr(buf, at)
        raw = buf[at:end]
        text = pr.top(tree)
        try:
            again = encode_expr(Parser(text, names, frame).parse())
        except Err:
            again = None
        if again != raw:
            text = '$raw ' + raw.hex(' ')
        return text, end

    lines = ['script %d frame %d' % (rid, frame)]
    for pos, op, n in stmts:
        rec = buf[pos:pos + n]
        lab = labels.get(pos)
        if op in (0x5B, 0xE3, 0xAF, 0xA1, 0xDB):
            start = 16 if op == 0xDB else 10 if op in (0x5B, 0xE3) else 6
            text, end = expr(pos + start, None)
            pad = n - (end - pos)
            ok_pad = (end - pos) % 2 == pad and all(b == 0 for b in buf[end:pos + n])
            if op in (0x5B, 0xE3):
                s = '%s %s else %s' % ('if' if op == 0x5B else 'if2', text, target(pos, s32(buf, pos + 2)))
            elif op == 0xAF:
                s = 'expr %s' % text
            elif op == 0xA1:
                s = 'return %s' % text
            else:
                if buf[pos + 15] != 0:
                    raise Err('switch with flag byte %d' % buf[pos + 15])
                s = 'switch %s table %s default %s' % (text, target(pos, u32(buf, pos + 6)),
                                                       target(pos, s32(buf, pos + 10)))
            if not ok_pad:
                raise Err('unusual padding at %#x' % pos)
        elif op == 0x68:
            s = 'goto %s' % target(pos, s32(buf, pos + 2))
        elif op == 0xA2:
            s = 'end'
        elif op == 0xDA:
            v = u32(buf, pos + 2)
            subj = var_text(v) if buf[pos + 15] else str(s32(buf, pos + 2))
            if buf[pos + 15] not in (0, 1):
                raise Err('switch flag %d' % buf[pos + 15])
            s = 'switchv %s table %s default %s' % (subj, target(pos, u32(buf, pos + 6)),
                                                    target(pos, s32(buf, pos + 10)))
        elif op == 0xDC:
            owner = case_owner.get(pos)
            if owner is None or rec[10] not in (0, 1) or rec[11] != 0:
                s = 'case_raw ' + rec[2:].hex(' ')
            else:
                v = var_text(u32(rec, 2)) if rec[10] else str(s32(rec, 2))
                s = 'case %s %s' % (v, target(owner, s32(rec, 6)))
        elif op == 0x5A:
            s = 'if_cmp_goto %s else %s' % (rec[6:].hex(' '), target(pos, s32(buf, pos + 2)))
        elif op == 0x01:
            s = 'spawn ' + rec[2:].hex(' ')
        elif op in FIXED:
            s = FIXED[op][1] + (' ' + rec[2:].hex(' ') if n > 2 else '')
            s += fixed_comment(bf, op, rec)
        else:
            raise Err('op %#x' % op)
        lines.append(('%-6s ' % (lab + ':') if lab else '       ') + s)
    if len(buf) in labels:
        lines.append(labels[len(buf)] + ':')
    return '\n'.join(lines) + '\n'


def fixed_comment(bf, op, rec):
    """A reading aid after fixed records: constant strings they mention (never parsed back)."""
    notes = []
    if op in (0xC0, 0xC2):   # format / text_set: strings at +6 / +10
        for o in (6, 10):
            if o + 4 <= len(rec):
                s = bf.string(u32(rec, o))
                if s:
                    notes.append(repr(s))
    return ('    ; ' + ', '.join(notes)) if notes else ''


# ------------------------------------------------------------------------------------------------- compile

LINE = re.compile(r'^\s*(?:(?P<label>@\w+):)?\s*(?P<body>.*?)\s*$')


def strip_comment(s):
    return s.split(';', 1)[0]


def compile_text(text, names):
    """.gnt text -> (script id, bytes)."""
    rid, frame, items = None, 0, []
    for ln, raw in enumerate(text.splitlines(), 1):
        m = LINE.match(strip_comment(raw))
        label, body = m.group('label'), m.group('body')
        if label:
            items.append(('label', label, ln))
        if not body:
            continue
        word, _, rest = body.partition(' ')
        rest = rest.strip()
        if word == 'script':
            mm = re.fullmatch(r'(\d+)(?:\s+frame\s+(\d+))?', rest)
            if not mm:
                raise Err('line %d: script <id> [frame <n>]' % ln)
            rid, frame = int(mm.group(1)), int(mm.group(2) or 0)
            continue
        items.append(('stmt', word, rest, ln))

    def hexbytes(s, ln):
        try:
            return bytes.fromhex(s)
        except ValueError:
            raise Err('line %d: hex bytes expected' % ln)

    def expr_bytes(s, ln):
        s = s.strip()
        try:
            if s.startswith('$raw'):
                b = hexbytes(s[4:], ln)
                decode_expr(b, 0)
                return b
            return encode_expr(Parser(s, names, frame).parse())
        except Err as e:
            raise Err('line %d: %s' % (ln, e))

    # One pass builds records with placeholders, a second fills the jumps once every label has a position.
    recs, labels, fix = [], {}, []
    pos = 0
    switches = []           # (pos of switch, index into recs) for the case records that follow its table label
    last_switch_for_table = {}
    for it in items:
        if it[0] == 'label':
            if it[1] in labels:
                raise Err('line %d: label %s twice' % (it[2], it[1]))
            labels[it[1]] = pos
            continue
        _, word, rest, ln = it
        rec = None
        if word in ('if', 'if2'):
            mm = re.fullmatch(r'(.*)\s+else\s+(\S+)', rest)
            if not mm:
                raise Err('line %d: if <expr> else <label>' % ln)
            e = expr_bytes(mm.group(1), ln)
            rec = expr_record(0, struct.pack('<HiI', 0x5B if word == 'if' else 0xE3, 0, 0), e)
            struct.pack_into('<i', rec, 6, len(rec))
            fix.append((pos, 2, mm.group(2), pos, ln))
        elif word in ('expr', 'return'):
            e = expr_bytes(rest, ln)
            rec = expr_record(0, struct.pack('<HI', 0xAF if word == 'expr' else 0xA1, 0), e)
            struct.pack_into('<I', rec, 2, len(rec))
        elif word == 'switch':
            mm = re.fullmatch(r'(.*)\s+table\s+(\S+)\s+default\s+(\S+)', rest)
            if not mm:
                raise Err('line %d: switch <expr> table <label> default <label>' % ln)
            e = expr_bytes(mm.group(1), ln)
            rec = expr_record(0, struct.pack('<HIIiBB', 0xDB, 0, 0, 0, 0, 0), e)
            struct.pack_into('<I', rec, 2, len(rec))
            fix.append((pos, 6, mm.group(2), pos, ln)); fix.append((pos, 10, mm.group(3), pos, ln))
            switches.append((pos, mm.group(2), ln))
        elif word == 'switchv':
            mm = re.fullmatch(r'(\S+)\s+table\s+(\S+)\s+default\s+(\S+)', rest)
            if not mm:
                raise Err('line %d: switchv <value|var> table <label> default <label>' % ln)
            v = mm.group(1)
            vm = re.fullmatch(r'([GL])(\d+)', v)
            val, isvar = ((int(vm.group(2)) + (LOCAL_BASE if vm.group(1) == 'L' else 0)) & 0xFFFFFFFF, 1) if vm \
                else (int(v, 0) & 0xFFFFFFFF, 0)
            rec = bytearray(struct.pack('<HIIiBB', 0xDA, val, 0, 0, 0, isvar))
            fix.append((pos, 6, mm.group(2), pos, ln)); fix.append((pos, 10, mm.group(3), pos, ln))
            switches.append((pos, mm.group(2), ln))
        elif word == 'case':
            mm = re.fullmatch(r'(\S+)\s+(\S+)', rest)
            if not mm:
                raise Err('line %d: case <value|var> <label>' % ln)
            v = mm.group(1)
            vm = re.fullmatch(r'([GL])(\d+)', v)
            val, isvar = ((int(vm.group(2)) + (LOCAL_BASE if vm.group(1) == 'L' else 0)), 1) if vm \
                else (int(v, 0) & 0xFFFFFFFF, 0)
            rec = bytearray(struct.pack('<HIiBB', 0xDC, val, 0, isvar, 0))
            fix.append((pos, 6, mm.group(2), ('case', pos), ln))
        elif word == 'case_raw':
            rec = bytearray(struct.pack('<H', 0xDC)) + hexbytes(rest, ln)
        elif word == 'goto':
            rec = bytearray(struct.pack('<Hi', 0x68, 0))
            fix.append((pos, 2, rest, pos, ln))
        elif word == 'end':
            rec = bytearray(struct.pack('<H', 0xA2))
        elif word == 'if_cmp_goto':
            mm = re.fullmatch(r'(.*)\s+else\s+(\S+)', rest)
            rec = bytearray(struct.pack('<Hi', 0x5A, 0)) + hexbytes(mm.group(1), ln)
            fix.append((pos, 2, mm.group(2), pos, ln))
        elif word == 'spawn':
            rec = bytearray(struct.pack('<H', 0x01)) + hexbytes(rest, ln)
            if len(rec) < 10 or len(rec) != 10 + 4 * rec[9]:
                raise Err('line %d: spawn record must be 10 + 4 x argc bytes' % ln)
        elif word in FIXED_BY_NAME or re.fullmatch(r'op_0x[0-9a-fA-F]+', word):
            op = FIXED_BY_NAME[word] if word in FIXED_BY_NAME else int(word[3:], 16)
            if op not in FIXED:
                raise Err('line %d: unknown statement %s' % (ln, word))
            rec = bytearray(struct.pack('<H', op)) + hexbytes(rest, ln)
            if len(rec) != FIXED[op][0]:
                raise Err('line %d: %s needs %d record bytes, has %d' % (ln, word, FIXED[op][0] - 2, len(rec) - 2))
        else:
            raise Err('line %d: unknown statement %r' % (ln, word))
        recs.append(rec)
        pos += len(rec)
    out = bytearray(b''.join(recs))
    # case records jump relative to their switch: the switch whose table label is at or before them
    table_of = sorted((labels.get(t), sp) for sp, t, ln in switches if t in labels)

    def resolve(name, base, ln):
        if name in labels:
            return labels[name] - base
        if re.fullmatch(r'[-+]\d+', name):
            return int(name)
        raise Err('line %d: unknown label %s' % (ln, name))

    for at, off, name, base, ln in fix:
        if isinstance(base, tuple):
            owners = [sp for tp, sp in table_of if tp is not None and tp <= base[1]]
            if not owners:
                raise Err('line %d: case outside a switch table' % ln)
            base = owners[-1]
        struct.pack_into('<i', out, at + off, resolve(name, base, ln))
    # each switch's case count = the run of case records starting at its table
    for sp, t, ln in switches:
        tp = labels.get(t)
        if tp is None:
            raise Err('line %d: unknown table label %s' % (ln, t))
        n = 0
        while tp + 12 * n + 2 <= len(out) and struct.unpack_from('<H', out, tp + 12 * n)[0] == 0xDC:
            n += 1
        out[sp + 14] = n
    if rid is None:
        raise Err('no "script <id>" line')
    return rid, bytes(out)


# ------------------------------------------------------------------------------------------------- files

def user_data(arg=None):
    if arg:
        return arg
    if os.environ.get('GNOME_USER_DATA'):
        return os.environ['GNOME_USER_DATA']
    local = os.path.join(REPO, 'GNome Data')
    if os.path.isdir(local):
        return local
    return os.path.join(os.environ.get('LOCALAPPDATA', '.'), 'GNomeStatic')


def find_bin(arg, ud):
    if arg:
        return arg
    found = glob.glob(os.path.join(ud, 'Runtime', '*', 'Data', 'G-NOME.BIN'))
    if found:
        return max(found, key=os.path.getmtime)
    p = os.path.join(REPO, '.local', 'native-original', 'G-NOME.BIN')
    if os.path.isfile(p):
        return p
    raise SystemExit('G-NOME.BIN not found: pass --bin <path to G-NOME.BIN>')


def parse_ids(specs, bf):
    ids = []
    for s in specs:
        for part in s.split(','):
            if '-' in part:
                a, b = part.split('-')
                ids += [i for i in range(int(a), min(int(b), len(bf.res) - 1) + 1)
                        if (bf.res[i][0] & 0xFF) == TYPE_SCRIPT]
            elif part:
                ids.append(int(part))
    return ids


def mods_dir(ud):
    return os.path.join(ud, 'Mods')


def selftest(bf, names, verbose=False):
    ok = raw_exprs = 0
    bad = []
    for rid in bf.scripts():
        orig = bf.script(rid)
        try:
            text = decompile(bf, names, rid)
            raw_exprs += text.count('$raw')
            rid2, again = compile_text(text, names)
            if rid2 == rid and again == orig:
                ok += 1
            else:
                first = next((i for i in range(min(len(again), len(orig))) if again[i] != orig[i]),
                             min(len(again), len(orig)))
                bad.append((rid, 'differs at byte %#x (%d vs %d bytes)' % (first, len(again), len(orig))))
        except Err as e:
            bad.append((rid, str(e)))
    total = len(bf.scripts())
    print('%d of %d scripts compile back to identical bytes (%d expressions kept as raw bytes)'
          % (ok, total, raw_exprs))
    digest = hashlib.sha1(b''.join(bf.script(r) for r in bf.scripts())).hexdigest()
    print('script bytes sha1 %s (%s)' % (digest, bf.path))
    for rid, why in bad[:30]:
        print('  script %d: %s' % (rid, why))
    return ok == total


def main(argv=None):
    ap = argparse.ArgumentParser(description='G-Nome script decompiler/compiler and script mods')
    ap.add_argument('--bin'); ap.add_argument('--user-data')
    sub = ap.add_subparsers(dest='cmd', required=True)
    sub.add_parser('selftest')
    p = sub.add_parser('export'); p.add_argument('dir'); p.add_argument('ids', nargs='+')
    p = sub.add_parser('show'); p.add_argument('id', type=int)
    p = sub.add_parser('compile'); p.add_argument('file'); p.add_argument('-o')
    p = sub.add_parser('install'); p.add_argument('mod'); p.add_argument('files', nargs='+')
    p = sub.add_parser('remove'); p.add_argument('mod'); p.add_argument('ids', nargs='*', type=int)
    sub.add_parser('list')
    p = sub.add_parser('find'); p.add_argument('text')
    p = sub.add_parser('strings'); p.add_argument('text', nargs='?'); p.add_argument('-o')
    a = ap.parse_args(argv)
    ud = user_data(a.user_data)

    if a.cmd in ('list', 'remove'):
        root = mods_dir(ud)
        if a.cmd == 'list':
            for mod in sorted(os.listdir(root)) if os.path.isdir(root) else []:
                g = sorted(glob.glob(os.path.join(root, mod, 'Scripts', '*.gns')))
                tx = os.path.join(root, mod, 'Text.txt')
                nt = sum(1 for l in open(tx, encoding='utf-8-sig') if l.strip() and not l.lstrip().startswith('#')) \
                    if os.path.exists(tx) else 0
                if g or nt:
                    off = os.path.exists(os.path.join(root, mod, 'disabled'))
                    parts = ([', '.join(os.path.basename(x)[:-4] for x in g)] if g else []) + \
                            (['Text.txt (%d string%s)' % (nt, '' if nt == 1 else 's')] if nt else [])
                    print('%s%s: %s' % (mod, ' (off)' if off else '', '; '.join(parts)))
            return 0
        d = os.path.join(root, a.mod, 'Scripts')
        if not os.path.isdir(d):
            raise SystemExit('no script mod named %r in %s' % (a.mod, root))
        for f in sorted(os.listdir(d)):
            stem, ext = os.path.splitext(f)
            if ext.lower() in ('.gns', '.gnt') and (not a.ids or (stem.isdigit() and int(stem) in a.ids)):
                os.remove(os.path.join(d, f))
                print('removed', os.path.join(d, f))
        return 0

    bf = Bin(find_bin(a.bin, ud))
    names = Names(bf, load_builtin_names())
    if a.cmd == 'selftest':
        return 0 if selftest(bf, names) else 1
    if a.cmd == 'show':
        sys.stdout.write(decompile(bf, names, a.id))
        return 0
    if a.cmd == 'export':
        os.makedirs(a.dir, exist_ok=True)
        ids = parse_ids(a.ids, bf)
        for rid in ids:
            with open(os.path.join(a.dir, '%d.gnt' % rid), 'w', encoding='utf-8', newline='\n') as f:
                f.write(decompile(bf, names, rid))
        print('exported %d scripts to %s' % (len(ids), a.dir))
        return 0
    if a.cmd == 'strings':
        out, o = [], 0
        while o < len(bf.strings):
            end = bf.strings.find(b'\0', o)
            if end < 0:
                end = len(bf.strings)
            s = bf.strings[o:end].decode('cp1252', 'replace')
            if s and (not a.text or a.text.lower() in s.lower()):
                out.append('%04X\t%s' % (0x8000 + o, s.replace('\\', '\\\\').replace('\r', '').replace('\n', '\\n')))
            o = end + 1
        text = '\n'.join(out) + '\n'
        if a.o:
            with open(a.o, 'w', encoding='utf-8', newline='\n') as f:
                f.write('# G-Nome text mod: keep the lines you change, edit the text after the tab.\n' + text)
            print('wrote %d strings to %s' % (len(out), a.o))
        else:
            sys.stdout.buffer.write(text.encode('utf-8'))
        return 0
    if a.cmd == 'find':
        for rid in bf.scripts():
            text = decompile(bf, names, rid)
            hits = [l.strip() for l in text.splitlines()[1:] if a.text in l]
            if hits:
                print('%d: %s' % (rid, hits[0] + ('  (+%d)' % (len(hits) - 1) if len(hits) > 1 else '')))
        return 0
    if a.cmd in ('compile', 'install'):
        files = [a.file] if a.cmd == 'compile' else a.files
        for fn in files:
            try:
                rid, code = compile_text(open(fn, encoding='utf-8').read(), names)
            except Err as e:
                raise SystemExit('%s: %s' % (fn, e))
            if a.cmd == 'compile':
                out = a.o or os.path.splitext(fn)[0] + '.gns'
            else:
                d = os.path.join(mods_dir(ud), a.mod, 'Scripts')
                os.makedirs(d, exist_ok=True)
                out = os.path.join(d, '%d.gns' % rid)
                src = os.path.join(d, '%d.gnt' % rid)
                if os.path.abspath(src) != os.path.abspath(fn):
                    with open(src, 'w', encoding='utf-8', newline='\n') as f:
                        f.write(open(fn, encoding='utf-8').read())
            with open(out, 'wb') as f:
                f.write(code)
            same = code == bf.script(rid)
            print('script %d: %d bytes -> %s%s' % (rid, len(code), out, ' (same as the game\'s)' if same else ''))
        return 0
    return 1


if __name__ == '__main__':
    sys.exit(main())
