// WebGL view for the map editor: the game's own models and textures, top-down (orthographic) or in 3D.
// World units are the scripts' (1/100 of RenderWare's): models are scaled by 100 when uploaded.
// A yaw of a hundredths of a degree turns +Z towards +X (RENDER.R32 ObjectYaw), so a model point
// (x, z) lands at (x cos a + z sin a, -x sin a + z cos a).
(function (root) {
"use strict";

const VS = `attribute vec3 p; attribute vec2 uv; attribute float shade;
uniform mat4 vp; uniform vec4 place; uniform float lift;
varying vec2 vuv; varying float vshade; varying float vdepth;
void main() {
  float c = cos(place.w), s = sin(place.w);
  vec3 w = vec3(place.x + p.x * c + p.z * s, place.y + p.y + lift, place.z - p.x * s + p.z * c);
  gl_Position = vp * vec4(w, 1.0);
  vuv = uv; vshade = shade; vdepth = gl_Position.w;
}`;
const FS = `precision mediump float;
uniform sampler2D tex; uniform vec4 tint; uniform vec3 fog; uniform float fogFar; uniform float textured;
varying vec2 vuv; varying float vshade; varying float vdepth;
void main() {
  vec4 c = textured > 0.5 ? texture2D(tex, vuv) : vec4(1.0);
  if (c.a < 0.5) discard;
  vec3 col = c.rgb * tint.rgb * vshade;
  float f = fogFar > 0.0 ? clamp(vdepth / fogFar, 0.0, 1.0) : 0.0;
  gl_FragColor = vec4(mix(col, fog, f * f * 0.6), 1.0);
}`;

class View3D {
  constructor(canvas) {
    this.canvas = canvas;
    const gl = canvas.getContext("webgl", { antialias: true, preserveDrawingBuffer: true });
    if (!gl) throw new Error("WebGL is not available");
    this.gl = gl;
    const sh = (type, src) => { const s = gl.createShader(type); gl.shaderSource(s, src); gl.compileShader(s); if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s)); return s; };
    const pr = gl.createProgram();
    gl.attachShader(pr, sh(gl.VERTEX_SHADER, VS)); gl.attachShader(pr, sh(gl.FRAGMENT_SHADER, FS)); gl.linkProgram(pr);
    this.pr = pr;
    this.a = { p: gl.getAttribLocation(pr, "p"), uv: gl.getAttribLocation(pr, "uv"), shade: gl.getAttribLocation(pr, "shade") };
    this.u = {}; for (const n of ["vp", "place", "lift", "tex", "tint", "fog", "fogFar", "textured"]) this.u[n] = gl.getUniformLocation(pr, n);
    this.meshes = new Map();   // key -> [{buf, count, tex}]
    this.white = this.texture({ width: 1, height: 1, pixels: new Uint8Array([255]) }, (() => { const p = new Uint8Array(768); p.fill(255); return p; })());
    this.cam = { mode: "top", cx: 0, cz: 0, scale: 0.05, yaw: 0.6, pitch: 0.75, dist: 6000, ty: 0 };
    this.vp = new Float32Array(16);
  }

  /** Upload a palette bitmap as RGBA (index 0 transparent). */
  texture(bm, pal, key) {
    const gl = this.gl, { width: w, height: h, pixels } = bm, rgba = new Uint8Array(w * h * 4);
    for (let i = 0; i < w * h; i++) { const c = pixels[i]; rgba[4 * i] = pal[3 * c]; rgba[4 * i + 1] = pal[3 * c + 1]; rgba[4 * i + 2] = pal[3 * c + 2]; rgba[4 * i + 3] = c ? 255 : 0; }
    const t = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, t);
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, w, h, 0, gl.RGBA, gl.UNSIGNED_BYTE, rgba);
    const pot = (n) => (n & (n - 1)) === 0;
    if (pot(w) && pot(h)) { gl.generateMipmap(gl.TEXTURE_2D); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.REPEAT); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.REPEAT); }
    else { gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE); }
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
    return t;
  }

  /** Build GPU meshes for a parsed model; `override` replaces every texture (SetModelTexture). */
  upload(key, model, pal, override = null) {
    if (this.meshes.has(key)) return this.meshes.get(key);
    const gl = this.gl, groups = new Map(), light = norm([0.35, 0.85, 0.4]);
    const texOf = new Map();
    for (const c of model.clumps) for (const [a, b, d, mi] of c.tris) {
      const vs = [c.verts[a], c.verts[b], c.verts[d]];
      if (vs.some((v) => !v)) continue;
      const mat = model.materials[mi] ?? { color: [0.6, 0.6, 0.6] };
      const bm = override ?? mat.bitmap ?? null;
      const gk = bm ? (override ? "override" : mat.texture) : `c${mat.color.join(",")}`;
      if (!groups.has(gk)) groups.set(gk, { bm, color: bm ? [1, 1, 1] : mat.color.map((x) => Math.min(1, x * 1.6 + 0.1)), data: [] });
      const g = groups.get(gk);
      const P = vs.map((v) => [v.wx * 100, v.wy * 100, v.wz * 100]);
      const n = norm(cross(sub(P[1], P[0]), sub(P[2], P[0])));
      const shade = 0.55 + 0.45 * Math.abs(dot(n, light));
      const fh = bm ? bm.height : 1, fw = bm ? bm.width : 1, frames = bm && fh > fw ? Math.floor(fh / fw) : 1;
      for (let k = 0; k < 3; k++) g.data.push(P[k][0], P[k][1], P[k][2], vs[k].u, (vs[k].v) / frames, shade);
    }
    const out = [];
    for (const g of groups.values()) {
      const buf = gl.createBuffer();
      gl.bindBuffer(gl.ARRAY_BUFFER, buf);
      gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(g.data), gl.STATIC_DRAW);
      let tex = this.white;
      if (g.bm) { if (!texOf.has(g.bm)) texOf.set(g.bm, this.texture(g.bm, pal)); tex = texOf.get(g.bm); }
      out.push({ buf, count: g.data.length / 6, tex, textured: !!g.bm, color: g.color });
    }
    this.meshes.set(key, out);
    return out;
  }

  resize() {
    const c = this.canvas, d = window.devicePixelRatio || 1, w = Math.round(c.clientWidth * d), h = Math.round(c.clientHeight * d);
    if (c.width !== w || c.height !== h) { c.width = w; c.height = h; }
  }

  /** View-projection for the current camera. */
  matrix() {
    const c = this.cam, W = this.canvas.width, H = this.canvas.height, d = window.devicePixelRatio || 1;
    if (c.mode === "top") {
      // Looking down -Y with +Z up the screen; right-handed, so +X runs to the left (as the game draws it).
      const sx = (2 * c.scale * d) / W, sz = (2 * c.scale * d) / H;
      const m = new Float32Array(16);
      m[0] = -sx; m[9] = sz; m[6] = -1 / 100000; m[15] = 1;
      m[12] = c.cx * sx; m[13] = -c.cz * sz; m[14] = 0;
      // column-major: x' = -sx (x - cx); y' = sz (z - cz); depth from y
      this.vp = m; this.eye = null;
      return m;
    }
    const eye = [c.cx + Math.sin(c.yaw) * Math.cos(c.pitch) * c.dist, c.ty + Math.sin(c.pitch) * c.dist, c.cz + Math.cos(c.yaw) * Math.cos(c.pitch) * c.dist];
    const view = lookAt(eye, [c.cx, c.ty, c.cz], [0, 1, 0]);
    const proj = perspective(0.9, W / H, 20, 200000);
    this.vp = mulm(proj, view); this.eye = eye;
    return this.vp;
  }

  /** Draw: instances = [{meshes, x, y, z, yaw (radians), tint, lift}] */
  draw(instances, bg, fog) {
    const gl = this.gl;
    this.resize();
    gl.viewport(0, 0, this.canvas.width, this.canvas.height);
    gl.clearColor(bg[0], bg[1], bg[2], 1); gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    gl.enable(gl.DEPTH_TEST); gl.depthFunc(gl.LEQUAL); gl.disable(gl.CULL_FACE);
    gl.useProgram(this.pr);
    gl.uniformMatrix4fv(this.u.vp, false, this.matrix());
    gl.uniform3fv(this.u.fog, bg); gl.uniform1f(this.u.fogFar, this.cam.mode === "top" ? 0 : fog);
    gl.uniform1i(this.u.tex, 0); gl.activeTexture(gl.TEXTURE0);
    for (const it of instances) {
      gl.uniform4f(this.u.place, it.x, it.y, it.z, it.yaw);
      gl.uniform1f(this.u.lift, it.lift ?? 0);
      for (const m of it.meshes) {
        const t = it.tint ?? [1, 1, 1];
        gl.uniform4f(this.u.tint, m.color[0] * t[0], m.color[1] * t[1], m.color[2] * t[2], 1);
        gl.uniform1f(this.u.textured, m.textured ? 1 : 0);
        gl.bindTexture(gl.TEXTURE_2D, m.tex);
        gl.bindBuffer(gl.ARRAY_BUFFER, m.buf);
        gl.enableVertexAttribArray(this.a.p); gl.vertexAttribPointer(this.a.p, 3, gl.FLOAT, false, 24, 0);
        gl.enableVertexAttribArray(this.a.uv); gl.vertexAttribPointer(this.a.uv, 2, gl.FLOAT, false, 24, 12);
        gl.enableVertexAttribArray(this.a.shade); gl.vertexAttribPointer(this.a.shade, 1, gl.FLOAT, false, 24, 20);
        gl.drawArrays(gl.TRIANGLES, 0, m.count);
      }
    }
  }

  /** World point -> CSS pixels (null behind the camera). */
  project(x, y, z) {
    const m = this.vp, X = m[0] * x + m[4] * y + m[8] * z + m[12], Y = m[1] * x + m[5] * y + m[9] * z + m[13], Wc = m[3] * x + m[7] * y + m[11] * z + m[15];
    if (Wc <= 0.0001) return null;
    return [(X / Wc * 0.5 + 0.5) * this.canvas.clientWidth, (1 - (Y / Wc * 0.5 + 0.5)) * this.canvas.clientHeight];
  }
  /** CSS pixel -> ray {o, d} in world space. */
  ray(px, py) {
    const inv = invert(this.vp), nx = (px / this.canvas.clientWidth) * 2 - 1, ny = 1 - (py / this.canvas.clientHeight) * 2;
    const a = unproject(inv, nx, ny, -1), b = unproject(inv, nx, ny, 1);
    return { o: a, d: norm(sub(b, a)) };
  }
  /** CSS pixel -> point on the ground plane y = h. */
  ground(px, py, h = 0) {
    const { o, d } = this.ray(px, py);
    if (Math.abs(d[1]) < 1e-6) return null;
    const t = (h - o[1]) / d[1];
    return t < 0 ? null : [o[0] + d[0] * t, o[2] + d[2] * t];
  }
}

const sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const norm = (a) => { const l = Math.hypot(a[0], a[1], a[2]) || 1; return [a[0] / l, a[1] / l, a[2] / l]; };
function lookAt(e, t, up) {
  const z = norm(sub(e, t)), x = norm(cross(up, z)), y = cross(z, x);
  return new Float32Array([x[0], y[0], z[0], 0, x[1], y[1], z[1], 0, x[2], y[2], z[2], 0, -dot(x, e), -dot(y, e), -dot(z, e), 1]);
}
function perspective(fovy, aspect, n, f) {
  const t = 1 / Math.tan(fovy / 2), m = new Float32Array(16);
  m[0] = t / aspect; m[5] = t; m[10] = (f + n) / (n - f); m[11] = -1; m[14] = (2 * f * n) / (n - f);
  return m;
}
function mulm(a, b) { const o = new Float32Array(16); for (let c = 0; c < 4; c++) for (let r = 0; r < 4; r++) { let s = 0; for (let k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k]; o[c * 4 + r] = s; } return o; }
function unproject(inv, x, y, z) { const v = [x, y, z, 1], o = [0, 0, 0, 0]; for (let r = 0; r < 4; r++) for (let k = 0; k < 4; k++) o[r] += inv[k * 4 + r] * v[k]; return [o[0] / o[3], o[1] / o[3], o[2] / o[3]]; }
function invert(m) {
  const a = Array.from(m), inv = new Array(16);
  inv[0] = a[5] * a[10] * a[15] - a[5] * a[11] * a[14] - a[9] * a[6] * a[15] + a[9] * a[7] * a[14] + a[13] * a[6] * a[11] - a[13] * a[7] * a[10];
  inv[4] = -a[4] * a[10] * a[15] + a[4] * a[11] * a[14] + a[8] * a[6] * a[15] - a[8] * a[7] * a[14] - a[12] * a[6] * a[11] + a[12] * a[7] * a[10];
  inv[8] = a[4] * a[9] * a[15] - a[4] * a[11] * a[13] - a[8] * a[5] * a[15] + a[8] * a[7] * a[13] + a[12] * a[5] * a[11] - a[12] * a[7] * a[9];
  inv[12] = -a[4] * a[9] * a[14] + a[4] * a[10] * a[13] + a[8] * a[5] * a[14] - a[8] * a[6] * a[13] - a[12] * a[5] * a[10] + a[12] * a[6] * a[9];
  inv[1] = -a[1] * a[10] * a[15] + a[1] * a[11] * a[14] + a[9] * a[2] * a[15] - a[9] * a[3] * a[14] - a[13] * a[2] * a[11] + a[13] * a[3] * a[10];
  inv[5] = a[0] * a[10] * a[15] - a[0] * a[11] * a[14] - a[8] * a[2] * a[15] + a[8] * a[3] * a[14] + a[12] * a[2] * a[11] - a[12] * a[3] * a[10];
  inv[9] = -a[0] * a[9] * a[15] + a[0] * a[11] * a[13] + a[8] * a[1] * a[15] - a[8] * a[3] * a[13] - a[12] * a[1] * a[11] + a[12] * a[3] * a[9];
  inv[13] = a[0] * a[9] * a[14] - a[0] * a[10] * a[13] - a[8] * a[1] * a[14] + a[8] * a[2] * a[13] + a[12] * a[1] * a[10] - a[12] * a[2] * a[9];
  inv[2] = a[1] * a[6] * a[15] - a[1] * a[7] * a[14] - a[5] * a[2] * a[15] + a[5] * a[3] * a[14] + a[13] * a[2] * a[7] - a[13] * a[3] * a[6];
  inv[6] = -a[0] * a[6] * a[15] + a[0] * a[7] * a[14] + a[4] * a[2] * a[15] - a[4] * a[3] * a[14] - a[12] * a[2] * a[7] + a[12] * a[3] * a[6];
  inv[10] = a[0] * a[5] * a[15] - a[0] * a[7] * a[13] - a[4] * a[1] * a[15] + a[4] * a[3] * a[13] + a[12] * a[1] * a[7] - a[12] * a[3] * a[5];
  inv[14] = -a[0] * a[5] * a[14] + a[0] * a[6] * a[13] + a[4] * a[1] * a[14] - a[4] * a[2] * a[13] - a[12] * a[1] * a[6] + a[12] * a[2] * a[5];
  inv[3] = -a[1] * a[6] * a[11] + a[1] * a[7] * a[10] + a[5] * a[2] * a[11] - a[5] * a[3] * a[10] - a[9] * a[2] * a[7] + a[9] * a[3] * a[6];
  inv[7] = a[0] * a[6] * a[11] - a[0] * a[7] * a[10] - a[4] * a[2] * a[11] + a[4] * a[3] * a[10] + a[8] * a[2] * a[7] - a[8] * a[3] * a[6];
  inv[11] = -a[0] * a[5] * a[11] + a[0] * a[7] * a[9] + a[4] * a[1] * a[11] - a[4] * a[3] * a[9] - a[8] * a[1] * a[7] + a[8] * a[3] * a[5];
  inv[15] = a[0] * a[5] * a[10] - a[0] * a[6] * a[9] - a[4] * a[1] * a[10] + a[4] * a[2] * a[9] + a[8] * a[1] * a[6] - a[8] * a[2] * a[5];
  const det = a[0] * inv[0] + a[1] * inv[4] + a[2] * inv[8] + a[3] * inv[12];
  return inv.map((v) => v / (det || 1));
}

root.GNomeView3D = View3D;
})(globalThis);
