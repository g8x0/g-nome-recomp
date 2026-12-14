// G-Nome game data for the map editor: G-NOME.BIN, the G-NOME.### packs, type 11 tables, OB3D objects,
// MODL/MPRT models, bitmaps and textures, and the missions found in the scripts. Every format is described
// in FORMATS.md next to this file. Nothing here writes game files; the editor saves map mods only.
//
// Works in the browser and in Node (tests): give GameData a `read(name)` that returns a Uint8Array.
// A plain script (no modules), so index.html opens straight from disk; Node gets it through require().
(function (root) {
"use strict";

const KEYS = 0x138;

class GameData {
  /** @param {(name: string) => Promise<Uint8Array>} read */
  constructor(read) { this.read = read; this.packs = new Map(); this.models = new Map(); this.textures = new Map(); }

  async open() {
    const b = await this.read("G-NOME.BIN");
    if (b[0] !== 0x37 || b[1] !== 0x4c) throw new Error("G-NOME.BIN is not a 7th Level resource file");
    this.bin = b;
    const dv = new DataView(b.buffer, b.byteOffset, b.byteLength);
    this.keys = [];
    for (let i = 0; i < 14; i++) this.keys.push([dv.getUint32(KEYS + 8 * i, true), dv.getUint32(KEYS + 8 * i + 4, true)]);
    const [ioff, isize] = this.keys[0];
    this.count = isize / 10;
    this.type = new Uint8Array(this.count); this.pack = new Uint8Array(this.count);
    this.offset = new Uint32Array(this.count); this.size = new Uint32Array(this.count);
    for (let i = 0; i < this.count; i++) {
      const p = ioff + 10 * i;
      this.type[i] = b[p]; this.pack[i] = b[p + 1];
      this.offset[i] = dv.getUint32(p + 2, true); this.size[i] = dv.getUint32(p + 6, true);
    }
    this.scriptBase = this.keys[5][0];
    this.headerPalette = this.key(6);
    return this;
  }
  key(k) { const [o, s] = this.keys[k]; return this.bin.subarray(o, o + s); }

  /** Resource bytes. Types 13-22 live in the .BIN's script buffer, the rest in pack files. */
  async res(id) {
    if (!(id >= 0 && id < this.count)) throw new Error(`no resource ${id}`);
    const t = this.type[id];
    if (t >= 13 && t <= 22) { const o = this.scriptBase + this.offset[id]; return this.bin.subarray(o, o + this.size[id]); }
    const n = this.pack[id];
    if (!this.packs.has(n)) this.packs.set(n, this.read(`G-NOME.${String(n).padStart(3, "0")}`));
    const pk = await this.packs.get(n);
    return pk.subarray(this.offset[id], this.offset[id] + this.size[id]);
  }

  async table(id) { if (this.type[id] !== 11) throw new Error(`resource ${id} is not a table`); return parseTable(await this.res(id)); }

  /** Missions: every script that calls script_2515(corners) and script_2523(mission, table, environment). */
  async missions() {
    const out = [];
    for (let id = 0; id < this.count; id++) {
      if (this.type[id] !== 19) continue;
      const calls = scriptCalls(await this.res(id));
      const c = calls.find((k) => k.script === 2515 && k.args.length === 4);
      const p = calls.find((k) => k.script === 2523 && k.args.length === 3);
      if (!c || !p || this.type[p.args[1]] !== 11) continue;
      const [x1, x0, z1, z0] = c.args;
      out.push({ start: id, mission: p.args[0], table: p.args[1], env: p.args[2], bounds: { x0, x1, z0, z1 } });
    }
    return out.sort((a, b) => a.mission - b.mission);
  }

  /** OB3D/OPRT object definition: entries and property list (property 0 class, 1 model). */
  async object(id) { return parseObject(await this.res(id)); }

  /** MODL/MPRT model, parsed, with its textures resolved (null if the id is not a model). */
  async model(id) {
    if (this.models.has(id)) return this.models.get(id);
    const job = (async () => {
      if (this.type[id] !== 7 && this.type[id] !== 8) return null;
      const m = parseModel(await this.res(id));
      // RENDER.R32 loads the type 2 resource right after a model first (FUN_10003f0b); same names elsewhere
      // may hold other (smaller) pictures.
      for (const mat of m.materials) if (mat.texture) mat.bitmap = await this.textureNamed(mat.texture, id + 1);
      return m;
    })();
    this.models.set(id, job);
    return job;
  }

  /** Index of texture names over every type 2 resource (built once). */
  async textureIndex() {
    if (this.texIndex) return this.texIndex;
    this.texIndex = new Map();
    for (let id = 0; id < this.count; id++) {
      if (this.type[id] !== 2) continue;
      for (const r of textureRecords(await this.res(id))) if (!this.texIndex.has(r.name)) this.texIndex.set(r.name, { id, ...r });
    }
    return this.texIndex;
  }
  async textureNamed(name, near = 0) {
    const key = `${name}@${near}`;
    if (this.textures.has(key)) return this.textures.get(key);
    let rec = null;
    if (near && this.type[near] === 2) { const d = await this.res(near); rec = textureRecords(d).find((r) => r.name === name); if (rec) rec = { id: near, ...rec }; }
    if (!rec) rec = (await this.textureIndex()).get(name) ?? null;
    let bm = null;
    if (rec) { const d = await this.res(rec.id); try { bm = decodeBitmap(d.subarray(rec.offset, rec.offset + rec.length)); } catch { bm = null; } }
    this.textures.set(key, bm);
    return bm;
  }
  async bitmap(id) { return this.type[id] === 1 ? decodeBitmap(await this.res(id)) : null; }

  /** 256-entry RGB palette from a 236 x RGBX palette resource (slots 10-245), Windows colours around it. */
  async palette(id) {
    const raw = id ? await this.res(id) : this.headerPalette;
    return palette256(raw);
  }
}

/* ---------- type 11 tables ---------- */
function parseTable(bytes) {
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const dims = dv.getUint32(16, true), stride = [], size = [];
  for (let k = 0; k < dims; k++) { stride.push(dv.getUint32(20 + 4 * k, true)); size.push(dv.getUint32(40 + 4 * k, true)); }
  const n = (bytes.length - 60) >> 2, data = new Int32Array(n);
  for (let i = 0; i < n; i++) data[i] = dv.getInt32(60 + 4 * i, true);
  return { id: dv.getUint32(12, true), dims, stride, size, data, header: bytes.slice(0, 60) };
}
function tableRows(t) {
  const rows = [];
  for (let r = 0; r < t.size[0]; r++) rows.push(Array.from(t.data.subarray(r * t.stride[0], r * t.stride[0] + (t.size[1] ?? 1))));
  return rows;
}
/** A 2-D table back to the game's bytes (the original header with the sizes, strides and length updated). */
function writeTable(header, id, rows, cols) {
  const out = new Uint8Array(60 + 4 * rows.length * cols);
  out.set(header.subarray(0, 60));
  const dv = new DataView(out.buffer);
  dv.setUint32(0, 0, true);                       // authoring-tool pointer: the loader sets it
  dv.setUint32(4, 4 * rows.length * cols, true);  // data bytes
  dv.setUint32(8, 0, true);
  dv.setUint32(12, id, true);
  dv.setUint32(16, 2, true);
  for (let k = 0; k < 5; k++) { dv.setUint32(20 + 4 * k, 0, true); dv.setUint32(40 + 4 * k, 0, true); }
  dv.setUint32(20, cols, true); dv.setUint32(24, 1, true);
  dv.setUint32(40, rows.length, true); dv.setUint32(44, cols, true);
  rows.forEach((row, r) => { for (let c = 0; c < cols; c++) dv.setInt32(60 + 4 * (r * cols + c), row[c] | 0, true); });
  return out;
}

/* ---------- scripts: constant-argument calls in plain expression statements ---------- */
// Statement 0xAF = {u16 op, u32 length, expression}. Expression bytecode: 01 i32 push, 0F negate,
// 12-16 + - * / %, 0E u32 locals u32 argc calls the script whose id is below the arguments.
function scriptCalls(s) {
  const dv = new DataView(s.buffer, s.byteOffset, s.byteLength), calls = [];
  let p = 0;
  while (p + 6 <= s.length && dv.getUint16(p, true) === 0xaf) {
    const len = dv.getUint32(p + 2, true);
    if (len < 7 || p + len > s.length) break;
    const st = []; let q = p + 6, ok = true;
    while (q < p + len && ok) {
      const op = s[q++];
      if (op === 0) break;
      if (op === 1) { st.push(dv.getInt32(q, true)); q += 4; }
      else if (op === 0x0f) st.push(-st.pop());
      else if (op >= 0x12 && op <= 0x16) { const b = st.pop(), a = st.pop(); st.push(op === 0x12 ? a + b : op === 0x13 ? a - b : op === 0x14 ? a * b : op === 0x15 ? Math.trunc(a / b) : a % b); }
      else if (op === 0x0e) { const argc = dv.getUint32(q + 4, true); q += 8; const args = st.splice(st.length - argc, argc); const id = st.pop(); calls.push({ script: id, args }); st.push(0); }
      else ok = false;                               // anything else: not a constant call
      if (st.some((v) => v === undefined || Number.isNaN(v))) ok = false;
    }
    p += len;
  }
  return calls;
}

/* ---------- OB3D / OPRT ---------- */
function parseObject(bytes) {
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const words = (bytes.length - 8) >> 2, u = (i) => (i < words ? dv.getInt32(8 + 4 * i, true) : 0), f = (i) => (i < words ? dv.getFloat32(8 + 4 * i, true) : 0);
  const count = dv.getUint32(4, true), entries = [];
  let props = [], tag = 0, p = 0;
  for (let n = 0; n < count && p < words; n++) {
    const k = u(p);
    if (k === 1) { entries.push({ kind: 1, a: u(p + 1), b: u(p + 2) }); p += 3; }
    else if (k === 2) { entries.push({ kind: 2, min: f(p + 1), max: f(p + 2), type: u(p + 3), value: u(p + 4) }); p += 5; }
    else if (k === 6) { entries.push({ kind: 6, a: u(p + 1), script: u(p + 2) }); p += 3; }
    else if (k === 8) { entries.push({ kind: 8, a: u(p + 1) }); p += 2; }
    else if (k === 7) { tag = u(p + 1); const m = u(p + 2); for (let i = 0; i < m; i++) props.push(u(p + 3 + i)); break; }
    else break;
  }
  return { entries, props, tag, cls: props[0] ?? 0, model: props[1] ?? 0 };
}

/* ---------- MODL / MPRT models (RWX script opcodes) ---------- */
const ARGS = { 0x1a: 0, 0x1b: 0, 0x06: 0, 0x07: 0, 0x35: 0, 0x36: 0, 0x34: 16, 0x3b: 3, 0x39: 3, 0x23: 4, 0x08: 3, 0x2c: 3, 0x1c: 1, 0x2d: 1, 0x04: 1, 0x0d: 1, 0x0f: 1, 0x16: 1, 0x19: 1, 0x32: 1, 0x12: 2, 0x14: 0 };
const FLOATS = new Set([0x34, 0x3b, 0x08, 0x2c, 0x1c, 0x12]);

function parseModel(bytes) {
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  let p = 8;
  const clumps = [], materials = [], stack = [];
  let cur = null, mat = { color: [0.2, 0.2, 0.2], texture: "", opacity: 1, double: false }, matIndex = -1, pending = null, lastVert = null;
  const material = () => {
    if (matIndex < 0) { matIndex = materials.length; materials.push({ ...mat, color: [...mat.color] }); }
    return matIndex;
  };
  const touch = () => { matIndex = -1; };
  while (p + 4 <= bytes.length) {
    const op = dv.getUint32(p, true); p += 4;
    if (op === 0x2e) {                                    // texture: int, then a NUL-terminated path padded to 4
      const has = dv.getUint32(p, true); p += 4;
      let name = "";
      if (has) { let e = p; while (e < bytes.length && bytes[e]) e++; name = String.fromCharCode(...bytes.subarray(p, e)); p = (e + 1 + 3) & ~3; }
      mat.texture = bmpName(name); touch(); continue;
    }
    if (op === 0x1d) {                                    // polygon: n, n indices
      const n = dv.getUint32(p, true); p += 4; const ix = []; for (let i = 0; i < n; i++) ix.push(dv.getInt32(p + 4 * i, true)); p += 4 * n;
      if (cur) for (let i = 1; i + 1 < n; i++) cur.tris.push([ix[0] - 1, ix[i] - 1, ix[i + 1] - 1, material()]);
      continue;
    }
    if (op === 0x3c) {                                    // vertex with extras: x y z, then 0x12 u v, then 0x14
      const v = { x: dv.getFloat32(p, true), y: dv.getFloat32(p + 4, true), z: dv.getFloat32(p + 8, true), u: 0, v: 0 }; p += 12;
      while (p + 4 <= bytes.length) {
        const e = dv.getUint32(p, true); p += 4;
        if (e === 0x14) break;
        if (e === 0x12) { v.u = dv.getFloat32(p, true); v.v = dv.getFloat32(p + 4, true); p += 8; } else { p -= 4; break; }
      }
      cur?.verts.push(v); continue;
    }
    if (!(op in ARGS)) throw new Error(`model: unknown opcode 0x${op.toString(16)} at ${p - 4}`);
    const n = ARGS[op], a = [];
    for (let i = 0; i < n; i++) a.push(FLOATS.has(op) ? dv.getFloat32(p + 4 * i, true) : dv.getInt32(p + 4 * i, true));
    p += 4 * n;
    switch (op) {
      case 0x06: { const c = { parent: cur, matrix: pending ?? identity(), verts: [], tris: [], tag: 0 }; pending = null; clumps.push(c); stack.push(cur); cur = c; break; }
      case 0x07: cur = stack.pop() ?? null; break;
      case 0x34: pending = a; break;
      case 0x3b: cur?.verts.push({ x: a[0], y: a[1], z: a[2], u: 0, v: 0 }); break;
      case 0x39: cur?.tris.push([a[0] - 1, a[1] - 1, a[2] - 1, material()]); break;
      case 0x23: if (cur) { const m = material(); cur.tris.push([a[0] - 1, a[1] - 1, a[2] - 1, m], [a[0] - 1, a[2] - 1, a[3] - 1, m]); } break;
      case 0x08: mat.color = [a[0], a[1], a[2]]; touch(); break;
      case 0x1c: mat.opacity = a[0]; touch(); break;
      case 0x19: mat.double = (a[0] & 8) !== 0; touch(); break;
      case 0x2d: if (cur) cur.tag = a[0]; break;
      case 0x35: case 0x36: break;
      default: break;
    }
  }
  // world matrix of each clump: own transform, inside its parent's space (row vectors: v * M)
  for (const c of clumps) c.world = c.parent ? mul(c.matrix, c.parent.world) : c.matrix;
  const box = { min: [Infinity, Infinity, Infinity], max: [-Infinity, -Infinity, -Infinity] };
  for (const c of clumps) for (const v of c.verts) {
    const w = xform(c.world, v);
    v.wx = w[0]; v.wy = w[1]; v.wz = w[2];
    for (let k = 0; k < 3; k++) { box.min[k] = Math.min(box.min[k], w[k]); box.max[k] = Math.max(box.max[k], w[k]); }
  }
  return { clumps, materials, box };
}
function bmpName(path) { const i = Math.max(path.lastIndexOf("\\"), path.lastIndexOf("/")); return path.slice(i + 1).toUpperCase().replace(/\.BMP$/, ""); }
const identity = () => [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1];
function mul(a, b) { const o = new Array(16).fill(0); for (let r = 0; r < 4; r++) for (let c = 0; c < 4; c++) for (let k = 0; k < 4; k++) o[4 * r + c] += a[4 * r + k] * b[4 * k + c]; return o; }
function xform(m, v) { return [v.x * m[0] + v.y * m[4] + v.z * m[8] + m[12], v.x * m[1] + v.y * m[5] + v.z * m[9] + m[13], v.x * m[2] + v.y * m[6] + v.z * m[10] + m[14]]; }

/* ---------- textures (type 2) and bitmaps (type 1) ---------- */
function textureRecords(d) {
  const dv = new DataView(d.buffer, d.byteOffset, d.byteLength), out = [];
  let p = 0;
  while (p + 12 <= d.length) {
    const kind = dv.getUint32(p, true), size = dv.getUint32(p + 4, true), plen = dv.getUint32(p + 8, true);
    // size counts from the size field itself to the end of the record
    if (kind !== 61 || p + 4 + size > d.length || plen + 8 > size) break;
    const path = String.fromCharCode(...d.subarray(p + 12, p + 12 + plen)).replace(/\0.*$/, "");
    out.push({ name: bmpName(path), offset: p + 12 + plen, length: size - 8 - plen });
    p += 4 + size;
  }
  return out;
}
function decodeBitmap(bytes) {
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const w = dv.getUint32(0, true), h = dv.getUint32(4, true), flags = dv.getUint32(8, true), body = bytes.subarray(24);
  if (!w || !h || w > 4096 || h > 4096) throw new Error("bad bitmap");
  const px = new Uint8Array(w * h);
  if (flags & 0x80) {                                     // RLE rows
    for (let r = 0; r < h; r++) {
      let p = body[2 * r] | (body[2 * r + 1] << 8), x = 0;
      for (;;) {
        const c = body[p++];
        if (!c || p > body.length) break;
        if (c < 0x80) { px.fill(body[p++], r * w + x, r * w + Math.min(w, x + c)); x += c; }
        else { const n = c === 0xff ? body[p++] : 0xff - c; px.set(body.subarray(p, p + Math.min(n, w - x)), r * w + x); p += n; x += n; }
      }
    }
  } else {                                                // packed: DIB rows, padded to 4, bottom row first
    const raw = unpack(body), stride = (w + 3) & ~3;
    for (let r = 0; r < h; r++) px.set(raw.subarray(r * stride, r * stride + w), (h - 1 - r) * w);
  }
  return { width: w, height: h, pixels: px };
}
function unpack(body) {
  const parts = []; let p = 0, total = 0;
  for (;;) {
    if (p + 2 > body.length) break;
    const head = body[p] | (body[p + 1] << 8); p += 2;
    const method = head & 0xe000, size = head & 0x1fff;
    if (method === 0xe000) break;
    const block = body.subarray(p, p + size); p += size;
    if (method === 0) { parts.push(block); total += block.length; continue; }
    const bits = { 0x4000: 10, 0x6000: 11, 0x8000: 12 }[method];
    if (!bits) throw new Error("bad packing");
    for (let q = 0; q + 2 <= block.length;) { const n = block[q] | (block[q + 1] << 8); const o = lzw(block.subarray(q + 2, q + 2 + n), bits); parts.push(o); total += o.length; q += 2 + n; }
  }
  const out = new Uint8Array(total); let o = 0; for (const x of parts) { out.set(x, o); o += x.length; }
  return out;
}
function lzw(data, bits) {
  const end = (1 << bits) - 1, prefix = new Int32Array(end + 1), suffix = new Uint8Array(end + 1), out = [];
  let pos = 0, acc = 0, nacc = 0;
  const code = () => { while (nacc < bits) { acc = ((acc << 8) | (data[pos++] ?? 0)) & 0xffffff; nacc += 8; } nacc -= bits; const c = (acc >> nacc) & end; acc &= (1 << nacc) - 1; return c; };
  const str = (c) => { const s = []; while (c > 0xff) { s.push(suffix[c]); c = prefix[c]; } s.push(c); return s.reverse(); };
  let old = code(); if (old === end) return new Uint8Array(0);
  out.push(old);
  let next = 256;
  for (;;) {
    const c = code(); if (c === end || pos > data.length + 4) break;
    let s; if (c < next) s = str(c); else { s = str(old); s.push(s[0]); }
    for (const v of s) out.push(v);
    if (next < end) { prefix[next] = old; suffix[next] = s[0]; next++; }
    old = c;
  }
  return Uint8Array.from(out);
}
const WIN_LO = [[0, 0, 0], [128, 0, 0], [0, 128, 0], [128, 128, 0], [0, 0, 128], [128, 0, 128], [0, 128, 128], [192, 192, 192], [192, 220, 192], [166, 202, 240]];
const WIN_HI = [[255, 251, 240], [160, 160, 164], [128, 128, 128], [255, 0, 0], [0, 255, 0], [255, 255, 0], [0, 0, 255], [255, 0, 255], [0, 255, 255], [255, 255, 255]];
function palette256(raw) {
  const out = new Uint8Array(768);
  WIN_LO.forEach((c, i) => out.set(c, 3 * i));
  for (let i = 0; i < 236 && 4 * i + 3 <= raw.length; i++) out.set(raw.subarray(4 * i, 4 * i + 3), 3 * (10 + i));
  WIN_HI.forEach((c, i) => out.set(c, 3 * (246 + i)));
  return out;
}

const api = { GameData, parseTable, tableRows, writeTable, scriptCalls, parseObject, parseModel, bmpName, textureRecords, decodeBitmap, palette256 };
if (typeof module === "object" && module.exports) module.exports = api; else root.GNomeData = api;
})(typeof globalThis !== "undefined" ? globalThis : this);
