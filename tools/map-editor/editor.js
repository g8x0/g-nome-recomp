// G-Nome map editor: open a map from the player's own game files, move / add / delete its objects, and save the
// result where the game looks for it (native/mapmod.c):
// - a map that ships with the game is changed by an override, GNome Data\Maps\Replace\<table> <name>.table; the
//   game's files are never written, every save keeps the version before it (Maps\Backups, the last 20) and
//   "Restore original" deletes the override (after keeping it in the history too);
// - a new multiplayer map is a folder, GNome Data\Maps\<name>\ with map.json, map.table and thumbnail.png, that
//   the game lists on the network setup screen next to its own maps, and that "Share" packs for the Mod browser.
// A map can also carry settings the table has no column for (native/mapmod.c part 4): its look (a row of table
// 2512: sky, palette, fog, ground) and, per unit row, a side and orders. A map mod keeps them in
// Replace\<table> <name>.json next to its .table, a new map in map.json ("look", "units").
(function () {
"use strict";
const { GameData, parseTable, tableRows, writeTable } = window.GNomeData, View3D = window.GNomeView3D;
const { describe, races, CATEGORIES } = window.GNomeNames, Pack = window.GNomePack;

const NAMES = ["Pre-Briefing",
  "1-1 Renegade Mercs", "1-2 Drawbridge", "1-3 Convoy", "1-4 LATLON", "1-5 Rescue!",
  "2-1 Dropship Rendezvous", "2-2 River Race", "2-3 Canyon Maze", "2-4 Egger", "2-5 The Citadel Approach", "2-6 Battle in the Clouds",
  "3-1 Scorp Crossing", "3-2 CommArray at Ur-Kinsk", "3-3 Raid on Ur-Ulit", "3-4 Ur-Alr", "3-5 Ion-Strike",
  "4-1 Captured!", "4-2 Scorp Defense", "4-3 War Zone", "4-4 General Delivery", "4-5 Sheridan's Lair", "4-6 Mano-a-Mano"];
// Network maps: the setup screen's lists (7595 deathmatch, 7596 team) and the mission numbers in tables 7599 / 7600.
const NET = { 43: ["Hell on Ice", "deathmatch"], 80: ["Desert Fury", "deathmatch"], 45: ["Fields of Fire", "deathmatch"], 46: ["Fog of War", "deathmatch"],
  41: ["Last Defense", "team"], 44: ["RedHot Bottleneck", "team"], 47: ["King of the Hill", "team"] };
const ENV = ["desert", "ice", "green", "dark"];
const BACKGROUND = [[222, 198, 148], [248, 255, 249], [43, 105, 17], [60, 66, 56]];   // script 2514's SetBackgroundColor
const GROUND = [2414, 2435, 2456, 2477];                                                 // tile OPRTs per environment (scripts 2418/2439/2460/2481)
const ROCK = [2482, 2483, 2484, 2485];                                                   // class 250's SetModelTexture by environment (script 2523)
const COLS = 7;                                                                          // catalog, object id, x, z, height flag, yaw, skip
const KEEP = 20;                                                                         // versions kept per map
const SCENERY = new Set([237, 250, 251, 252, 253, 255]);                                 // classes "clear the scenery" skips
const TERRAIN = new Set([250, 251, 252]);                                                 // laid on the 600 grid, turned in quarters
// Looks: rows of table 2512 (script 2514): backdrop, palette, fog; column 6 the environment. One per sky picture.
const LOOKS = [[0, "Desert, sky 1"], [2, "Desert, sky 2"], [3, "Desert, sky 3"], [4, "Ice, sky 1"], [5, "Ice, sky 2"], [6, "Ice, sky 3"],
  [8, "Green, sky 1"], [9, "Green, sky 2"], [10, "Green, sky 3"], [12, "Dark, sky 1"], [13, "Dark, sky 2"], [14, "Dark, sky 3"]];
const SIDES = [["", "As the game sets it"], ["enemy", "Enemy"], ["friendly", "Friendly"], ["neutral", "Neutral"], ["team1", "Team 1"], ["team2", "Team 2"]];
const TEAM_COLOURS = { team1: "#4da3ff", team2: "#ffa94d" };
const ORDERS = [["", "On its own"], ["guard", "Guard here"], ["patrol", "Patrol"], ["hunt", "Hunt the player"], ["follow", "Follow the player"]];

const $ = (s) => document.querySelector(s);
const esc = (s) => String(s).replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
const st = {
  data: null, source: null, missions: [], packages: [], catalog: [], mission: null, rows: [], orig: [], header: null, pal: null,
  sel: -1, multi: new Set(), placing: -1, undo: [], redo: [], dirty: false, snap: 75, meshes: new Map(), ground: [], drag: null, hover: -1,
  override: null, cat: "all", clip: null, cursorG: null, route: -1, extra: { look: null, units: new Map() }, meshKey: "0",
};
let view, overlay, octx;

/* ---------------- file sources ---------------- */
// Everything runs in the page: the player's files are read from their own PC and never uploaded, and the
// editor ships no game data. Three ways in, each with a small file system over GNome Data\Maps:
// 1. A folder picked with the File System Access API (Edge, Chrome): "GNome Data" or the game folder. Saves go
//    straight to Maps (where a running game picks the change up), with history.
// 2. A folder from <input webkitdirectory> or dropped on the page (every browser): read only. A save asks once
//    for the GNome Data folder where the browser can, otherwise it downloads the file to put in place.
// 3. ?data=<folder>&save=<url>, same origin only: a local test server (and a launcher window) serving the files.
function dirFS(maps) {
  const walk = async (path, create) => {
    let d = maps; const parts = path.split("/").filter(Boolean), name = parts.pop();
    for (const p of parts) d = await d.getDirectoryHandle(p, { create });
    return [d, name];
  };
  return {
    kind: "folder", writable: true,
    async list(dir) {
      const out = [];
      try { const [d, n] = await walk(dir ? dir + "/x" : "x", false); for await (const [name, h] of d.entries()) out.push({ name, dir: h.kind === "directory" }); void n; }
      catch { /* none yet */ }
      return out;
    },
    async read(path) { try { const [d, n] = await walk(path, false); return new Uint8Array(await (await (await d.getFileHandle(n)).getFile()).arrayBuffer()); } catch { return null; } },
    async write(path, bytes) { const [d, n] = await walk(path, true); const w = await (await d.getFileHandle(n, { create: true })).createWritable(); await w.write(bytes); await w.close(); },
    async remove(path) { const [d, n] = await walk(path, false); await d.removeEntry(n, { recursive: true }); },
  };
}
function serverFS(url) {
  const q = (k, v) => `${url}?${k}=${encodeURIComponent(v)}`;
  return {
    kind: "server", writable: true,
    async list(dir) { const r = await fetch(q("list", dir)); return r.ok ? r.json() : []; },
    async read(path) { const r = await fetch(q("path", path)); return r.ok ? new Uint8Array(await r.arrayBuffer()) : null; },
    async write(path, bytes) { const r = await fetch(q("path", path), { method: "PUT", body: bytes }); if (!r.ok) throw new Error(await r.text()); },
    async remove(path) { await fetch(q("path", path), { method: "DELETE" }); },
  };
}
// Read-only: the files that came with the folder; a save first asks for GNome Data (then 1.), or downloads.
function readonlyFS(files) {
  const fs = {
    kind: "readonly", writable: false,
    async list(dir) {
      const pre = dir ? dir + "/" : "", seen = new Map();
      for (const p of files.keys()) if (p.startsWith(pre)) { const rest = p.slice(pre.length), i = rest.indexOf("/"); seen.set(i < 0 ? rest : rest.slice(0, i), i >= 0); }
      return [...seen].map(([name, dir]) => ({ name, dir }));
    },
    async read(path) { const f = files.get(path); return f ? new Uint8Array(await f.arrayBuffer()) : null; },
    async write(path, bytes) {
      if (window.showDirectoryPicker && !fs.declined) {
        try {
          const root = await window.showDirectoryPicker({ id: "gnome-data", mode: "readwrite" });
          const maps = await root.getDirectoryHandle("Maps", { create: true });
          Object.assign(st.source, { fs: dirFS(maps) }); return st.source.fs.write(path, bytes);
        } catch (e) { if (e.name !== "AbortError") throw e; fs.declined = true; }
      }
      download(path.split("/").pop(), bytes);
      files.set(path, new File([bytes], path));
      fs.downloaded = path;
    },
    async remove(path) { files.delete(path); fs.removedByHand = path; },
  };
  return fs;
}
function download(name, bytes, type = "application/octet-stream") {
  const a = document.createElement("a"), url = URL.createObjectURL(new Blob([bytes], { type }));
  a.href = url; a.download = name; document.body.append(a); a.click(); a.remove(); setTimeout(() => URL.revokeObjectURL(url), 10000);
}

async function dirSource(root) {
  const sub = async (d, name) => { try { return await d.getDirectoryHandle(name); } catch { return null; } };
  const has = async (d, name) => { try { await d.getFileHandle(name); return true; } catch { return false; } };
  let game = null;
  if (await has(root, "G-NOME.BIN")) game = root;
  const data = !game && await sub(root, "Data"); if (data && await has(data, "G-NOME.BIN")) game = data;
  const runtime = await sub(root, "Runtime");
  if (!game && runtime) {
    let best = null, when = 0;
    for await (const [, h] of runtime.entries()) {
      if (h.kind !== "directory") continue;
      const d = await sub(h, "Data"); if (!d || !(await has(d, "G-NOME.BIN"))) continue;
      const f = await (await d.getFileHandle("G-NOME.BIN")).getFile();
      if (!best || f.lastModified > when) { best = d; when = f.lastModified; }
    }
    game = best;
  }
  if (!game) throw new Error("No game files in that folder. Choose the \"GNome Data\" folder next to GNome.exe.");
  const files = new Map();
  for await (const [name, h] of game.entries()) if (h.kind === "file") files.set(name.toUpperCase(), h);
  // GNome Data holds Runtime and Maps; a bare game folder gets its Maps asked for at the first save.
  const fs = runtime ? dirFS(await root.getDirectoryHandle("Maps", { create: true })) : readonlyFS(new Map());
  return { label: root.name, read: async (n) => { const h = files.get(n.toUpperCase()); if (!h) throw new Error(`missing ${n}`); return new Uint8Array(await (await h.getFile()).arrayBuffer()); }, fs };
}
// Files with their paths ([{path, file}]): G-NOME.BIN and its packs from the newest Data folder among them,
// and what is under a Maps folder (overrides, new maps, history) to keep editing it.
function filesSource(list, label) {
  const dirOf = (p) => p.replace(/\\/g, "/").replace(/[^/]*$/, "");
  let game = null, when = -1;
  for (const { path, file } of list)
    if (/(^|\/)G-NOME\.BIN$/i.test(path) && file.lastModified > when) { game = dirOf(path); when = file.lastModified; }
  if (game === null) throw new Error("No game files there. Choose the \"GNome Data\" folder next to GNome.exe.");
  const files = new Map(), maps = new Map();
  for (const { path, file } of list) {
    const p = path.replace(/\\/g, "/"), m = /(?:^|\/)Maps\/(.+)$/i.exec(p);
    if (dirOf(p) === game) files.set(file.name.toUpperCase(), file);
    else if (m) maps.set(m[1], file);
  }
  return { label, read: async (n) => { const f = files.get(n.toUpperCase()); if (!f) throw new Error(`missing ${n}`); return new Uint8Array(await f.arrayBuffer()); }, fs: readonlyFS(maps) };
}
async function dropSource(items) {
  const handles = [], entries = [];
  for (const it of items) {
    if (it.kind !== "file") continue;
    if (it.getAsFileSystemHandle) handles.push(it.getAsFileSystemHandle());   // both now: the items empty after the event
    const e = it.webkitGetAsEntry?.(); if (e) entries.push(e);
  }
  for (const h of await Promise.all(handles)) if (h?.kind === "directory") return dirSource(h);
  const out = [];
  const walk = async (e, path) => {
    if (e.isFile) { out.push({ path: path + e.name, file: await new Promise((ok, no) => e.file(ok, no)) }); return; }
    const r = e.createReader();
    for (;;) { const batch = await new Promise((ok, no) => r.readEntries(ok, no)); if (!batch.length) break; for (const c of batch) await walk(c, `${path}${e.name}/`); }
  };
  for (const e of entries) await walk(e, "");
  return filesSource(out, entries[0]?.name ?? "dropped files");
}
function urlSource(base, save) {
  const same = (u) => !u || new URL(u, location.href).origin === location.origin;
  if (!same(base) || !same(save)) throw new Error("?data= and ?save= must be on this site");
  const b = base.endsWith("/") ? base : base + "/";
  return { label: base, read: async (n) => { const r = await fetch(b + n); if (!r.ok) throw new Error(`${n}: ${r.status}`); return new Uint8Array(await r.arrayBuffer()); }, fs: save ? serverFS(save) : readonlyFS(new Map()) };
}

/* ---------------- what is saved where ---------------- */
const fsx = () => st.source.fs;
const stamp = () => { const d = new Date(), p = (n) => String(n).padStart(2, "0"); return `${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())} ${p(d.getHours())}${p(d.getMinutes())}${p(d.getSeconds())}`; };
const historyKey = () => (st.mission.kind === "package" ? st.mission.pkg.dir : String(st.mission.table));
const currentPath = () => (st.mission.kind === "package" ? `${st.mission.pkg.dir}/map.table` : st.override && `Replace/${st.override}`);
async function findOverride(table) {
  const names = (await fsx().list("Replace")).filter((f) => !f.dir && /\.table$/i.test(f.name) && parseInt(f.name, 10) === table && /^\d+\D/.test(f.name));
  return names[0]?.name ?? null;
}
async function listPackages() {
  const out = [];
  for (const d of await fsx().list("")) {
    if (!d.dir || /^(Replace|Backups)$/i.test(d.name)) continue;
    const j = await fsx().read(`${d.name}/map.json`); if (!j) continue;
    try { const meta = JSON.parse(new TextDecoder().decode(j)); if (NET[meta.base]) out.push({ dir: d.name, meta, off: !!(await fsx().read(`${d.name}/disabled`)) }); }
    catch { /* not ours */ }
  }
  return out;
}
/** Keep the file at `path` as a version of this map (newest first, KEEP of them). */
async function keepVersion(path, what) {
  const fs = fsx(), bytes = path && await fs.read(path);
  if (!bytes || !fs.writable) return;
  const key = historyKey(), at = stamp(), json = settingsPath(path);
  await fs.write(`Backups/${key}/${at} ${what}.table`, bytes);
  const settings = json && await fs.read(json);                     // the look and the units' orders go with it
  if (settings) await fs.write(`Backups/${key}/${at} ${what}.json`, settings);
  const all = (await fs.list(`Backups/${key}`)).filter((f) => !f.dir && /\.table$/i.test(f.name)).map((f) => f.name).sort().reverse();
  for (const old of all.slice(KEEP)) { await fs.remove(`Backups/${key}/${old}`); const j = `Backups/${key}/${old.replace(/\.table$/i, ".json")}`; if (await fs.read(j)) await fs.remove(j); }
}
/** Where the settings of the map whose table is at `path` live: map.json for a new map, <name>.json beside a mod. */
function settingsPath(path) {
  if (!path) return null;
  if (st.mission?.kind === "package") return `${st.mission.pkg.dir}/map.json`;
  return path.replace(/\.table$/i, ".json");
}
async function history() {
  const box = $("#history");
  if (!st.mission) return;
  const fs = fsx();
  if (!fs.writable) { box.innerHTML = `<p class="hint">History needs the GNome Data folder opened in Edge or Chrome (Open game files).</p>`; $("#histCount").textContent = ""; return; }
  const all = (await fs.list(`Backups/${historyKey()}`)).filter((f) => !f.dir && /\.table$/i.test(f.name)).map((f) => f.name).sort().reverse();
  $("#histCount").textContent = all.length ? `${all.length} kept` : "";
  if (!all.length) { box.innerHTML = `<p class="hint">Every save keeps the version before it (the last ${KEEP}). Nothing kept for this map yet.</p>`; return; }
  box.innerHTML = `<ol>${all.map((n, i) => { const m = /^(\d{4}-\d\d-\d\d) (\d\d)(\d\d)(\d\d) ?(.*)\.table$/.exec(n);
    return `<li>${m ? `${m[1]} ${m[2]}:${m[3]}` : esc(n)} <span class="hint">${m ? esc(m[5]) : ""}</span> <button class="link" data-v="${i}">Revert to this version</button></li>`; }).join("")}</ol>`;
  box.querySelectorAll("button[data-v]").forEach((b) => (b.onclick = () => revertTo(all[Number(b.dataset.v)])));
}
async function revertTo(name) {
  const bytes = await fsx().read(`Backups/${historyKey()}/${name}`);
  if (!bytes) return;
  const ok = await ask("Revert to this version?", `<p>The map goes back to the version saved ${esc(name.replace(/\.table$/, ""))}.</p><p class="hint">What is there now is kept in the history first, so you can come back to it.</p>`, "Revert");
  if (!ok) return;
  const path = currentPath() ?? `Replace/${defaultOverrideName()}`;
  await keepVersion(currentPath(), "before revert");
  await fsx().write(path, bytes);
  const json = await fsx().read(`Backups/${historyKey()}/${name.replace(/\.table$/i, ".json")}`);
  if (st.mission.kind === "package") {                              // a new map: only its look and units go back
    const m = st.mission.pkg.meta; delete m.look; delete m.units;
    if (json) { try { const o = JSON.parse(new TextDecoder().decode(json)); if (o.look !== undefined) m.look = o.look; if (o.units) m.units = o.units; } catch { /* keep none */ } }
    await fsx().write(`${st.mission.pkg.dir}/map.json`, new TextEncoder().encode(JSON.stringify(m, null, 2) + "\n"));
    await fillMaps(); $("#mission").value = st.mission.value;          // re-read the new maps, this one included
  } else if (json) await fsx().write(settingsPath(path), json);
  else if (await fsx().read(settingsPath(path))) await fsx().remove(settingsPath(path));
  if (st.mission.kind === "shipped") st.override = path.slice("Replace/".length);
  st.dirty = false;
  await reloadCurrent();
  status("Reverted. Start the mission (or the network game) to play this version.", "good");
}

/* ---------------- loading ---------------- */
async function open(source) {
  status("Reading the game files...");
  st.source = source;
  st.data = await new GameData(source.read).open();
  status("Finding maps...");
  st.missions = await st.data.missions();
  const cat = await st.data.table(5843);
  st.catalog = await Promise.all(tableRows(cat).map(async ([res, init, kind, cls, type], i) => {
    let model = 0, tex = "", max = null;
    if (st.data.type[res] === 9 || st.data.type[res] === 10) {
      try {
        model = (await st.data.object(res)).model ?? 0;
        const m = model ? await st.data.model(model) : null;
        if (m) { tex = m.materials.map((x) => x.texture).find((t) => t && t !== "BLACKMAP") ?? ""; max = m.box.max.map((v, k) => (v - m.box.min[k]) * 100); }
      } catch { /* drawn as a box */ }
    }
    return { row: i, res, init, kind, cls, type, model, tex, max };
  }));
  races(st.catalog).forEach((r, i) => { st.catalog[i].race = r; Object.assign(st.catalog[i], describe(st.catalog[i])); });
  await fillMaps();
  $("#source").textContent = `${source.label}${source.fs.kind === "readonly" ? " (read only: saves ask where GNome Data is, or download)" : ""}`;
  for (const id of ["#newMap", "#save"]) $(id).disabled = false;
  cats(); gallery();
  document.body.classList.add("ready");
  coach.after("open");
  const q = new URLSearchParams(location.search);
  const want = q.get("pkg") ? `p:${q.get("pkg")}` : `t:${Number(q.get("table")) || st.missions.find((m) => m.mission === 1)?.table || st.missions[0]?.table}`;
  $("#mission").value = want;
  await choose(want);
  // ?sel=<row>&zoom=<pixels per unit>&mode=3d : open on one object (the launcher and tests use this)
  const focus = Number(q.get("sel"));
  if (focus > 0 && st.rows[focus]) {
    view.cam.cx = st.rows[focus][2]; view.cam.cz = st.rows[focus][3];
    if (q.get("zoom")) view.cam.scale = Number(q.get("zoom"));
    select(focus);
    if (q.get("mode") === "3d") setMode("3d");
  }
}
const missionName = (m) => NET[m.mission]?.[0] ?? NAMES[m.mission] ?? `Mission ${m.mission}`;
async function fillMaps() {
  st.packages = await listPackages();
  const sel = $("#mission"); sel.innerHTML = "";
  const group = (label) => { const g = document.createElement("optgroup"); g.label = label; sel.append(g); return g; };
  const opt = (g, value, text) => { const o = document.createElement("option"); o.value = value; o.textContent = text; g.append(o); };
  const camp = group("Campaign"), net = group("Multiplayer (as the game ships them)"), mine = group("Your new maps");
  for (const m of st.missions) {
    if (NET[m.mission]) opt(net, `t:${m.table}`, `${NET[m.mission][0]} (${NET[m.mission][1]})`);
    else opt(camp, `t:${m.table}`, missionName(m));
  }
  for (const p of st.packages) opt(mine, `p:${p.dir}`, `${p.meta.name} (${NET[p.meta.base][1]}, new)${p.off ? " - turned off" : ""}`);
  if (!st.packages.length) { const o = document.createElement("option"); o.disabled = true; o.textContent = "none yet: New map..."; mine.append(o); }
  sel.disabled = false;
}
async function choose(value) {
  if (st.dirty && !(await ask("Leave this map?", "<p>Your changes to this map are not saved yet.</p>", "Discard changes"))) { $("#mission").value = st.mission?.value ?? ""; return; }
  st.dirty = false;
  if (value.startsWith("p:")) await loadPackage(value.slice(2)); else await loadShipped(Number(value.slice(2)));
}
async function reloadCurrent() { if (st.mission.kind === "package") await loadPackage(st.mission.pkg.dir); else await loadShipped(st.mission.table); }

async function loadShipped(table) {
  const m = st.missions.find((x) => x.table === table);
  if (!m) return;
  status(`Loading ${missionName(m)}...`);
  st.orig = tableRows(await st.data.table(table));
  st.header = (await st.data.res(table)).slice(0, 60);
  st.override = await findOverride(table);
  let rows = st.orig.map((r) => [...r]);
  st.extra = { look: null, units: new Map() };
  if (st.override) {
    try { const mt = parseTable(await fsx().read(`Replace/${st.override}`)); if (mt.id === table && mt.size[1] === COLS) rows = tableRows(mt); }
    catch (e) { status(`Could not read ${st.override}: ${e.message}`, "bad"); }
    const j = await fsx().read(settingsPath(`Replace/${st.override}`));
    if (j) { try { readSettings(JSON.parse(new TextDecoder().decode(j))); } catch { status(`Could not read the settings beside ${st.override}`, "bad"); } }
  }
  st.mission = { ...m, baseEnv: m.env, kind: "shipped", name: missionName(m), net: NET[m.mission]?.[1] ?? null, value: `t:${table}` };
  await show(rows);
  status(`${st.mission.name}: ${st.rows.length - 1} objects${st.override ? ", with your changes" : ", as the game ships it"}.`);
}
async function loadPackage(dir, fresh = null) {
  const p = fresh ?? st.packages.find((x) => x.dir === dir);
  if (!p) return;
  const base = st.missions.find((x) => x.mission === p.meta.base);
  st.orig = tableRows(await st.data.table(base.table));
  st.header = (await st.data.res(base.table)).slice(0, 60);
  st.override = null;
  st.extra = { look: null, units: new Map() }; readSettings(p.meta);
  let rows = p.rows ?? st.orig.map((r) => [...r]);
  if (!p.rows) { const b = await fsx().read(`${dir}/map.table`); if (b) { const t = parseTable(b); if (t.size[1] === COLS) rows = tableRows(t); } }
  const [x0, x1, z0, z1] = p.meta.corners ?? [base.bounds.x0, base.bounds.x1, base.bounds.z0, base.bounds.z1];
  st.mission = { ...base, baseEnv: base.env, bounds: { x0, x1, z0, z1 }, kind: "package", name: p.meta.name, net: NET[p.meta.base][1], pkg: { dir, meta: p.meta, fresh: !!fresh }, value: `p:${dir}` };
  await show(rows);
  if (fresh) {
    st.dirty = true; modBadge();
    const g = $("#mission optgroup:last-of-type"), o = document.createElement("option");
    o.value = st.mission.value; o.textContent = `${p.meta.name} (not saved yet)`; g.append(o); $("#mission").value = o.value;
  }
  status(`${p.meta.name}: your ${st.mission.net} map on ${NET[p.meta.base][0]}'s rules, ${st.rows.length - 1} objects.`);
}
async function show(rows) {
  st.rows = rows; st.sel = -1; st.multi.clear(); st.undo = []; st.redo = []; st.dirty = false;
  await applyLook();
  frameMap();
  list(); inspect(); mapinfo(); banner(); modBadge(); history(); gallery();
}
/** Palette, fog, background and ground of the map's look (its own, or the one the map sets). */
async function applyLook() {
  const m = st.mission, looks = tableRows(await st.data.table(2512));
  const row = st.extra.look !== null && looks[st.extra.look] ? looks[st.extra.look] : looks.find((r) => r[6] === m.baseEnv) ?? [0, 0, 2000, 0, 0, 0, m.baseEnv];
  m.env = row[6] ?? m.baseEnv;
  st.pal = await st.data.palette(row[1]);
  st.meshKey = `${m.env}/${row[1]}`;
  st.fog = row[2] > 100 ? row[2] * 3 : 0;
  st.bg = BACKGROUND[m.env] ?? [80, 80, 80];
  await buildGround();
  await Promise.all(st.rows.slice(1).map((r) => meshFor(r[0])));
}
/* ---------------- settings: look and units ---------------- */
function readSettings(j) {
  if (Number.isInteger(j?.look) && j.look >= 0 && j.look < 16) st.extra.look = j.look;
  for (const u of Array.isArray(j?.units) ? j.units : []) {
    if (!Number.isInteger(u?.row) || u.row < 1) continue;
    st.extra.units.set(u.row, { side: SIDES.some(([k]) => k && k === u.side) ? u.side : "", do: ORDERS.some(([k]) => k && k === u.do) ? u.do : "",
      radius: Number.isInteger(u.radius) ? u.radius : 0, path: Array.isArray(u.path) ? u.path.filter((n) => Number.isInteger(n) && n > 0) : [],
      respawn: Number.isInteger(u.respawn) && u.respawn >= 5 && u.respawn <= 600 ? u.respawn : 0, core: u.core === true });
  }
}
/** The settings to save: only what differs from the game. */
function settingsOut() {
  const units = [];
  for (const [row, u] of [...st.extra.units].sort((a, b) => a[0] - b[0])) {
    if (!st.rows[row] || (!u.side && !u.do)) continue;
    const o = { row }; if (u.side) o.side = u.side; if (u.do) o.do = u.do;
    if (u.radius && (u.do === "guard" || u.do === "patrol")) o.radius = u.radius;
    if (u.do === "patrol" && u.path.length) o.path = u.path.filter((n) => st.rows[n]);
    if (u.respawn && u.side && st.mission.net && !u.core) o.respawn = u.respawn;
    if (u.core && u.side?.startsWith("team")) o.core = true;
    units.push(o);
  }
  const out = {};
  if (st.extra.look !== null) out.look = st.extra.look;
  if (units.length) out.units = units;
  return out;
}
const unitOf = (i) => st.extra.units.get(i) ?? { side: "", do: "", radius: 0, path: [], respawn: 0, core: false };
function setUnit(i, f) {
  remember();
  const u = { ...unitOf(i), path: [...unitOf(i).path] }; f(u);
  if (!u.side && !u.do) st.extra.units.delete(i); else st.extra.units.set(i, u);
  refresh();
}
/** A unit, turret or building the game's AI runs (catalog kind 3 below class 240), not a player's place. */
function isUnit(i) {
  const c = st.catalog[st.rows[i]?.[0]];
  return !!c && c.kind === 3 && c.cls < 240 && !(i === 1 && !st.mission.net) && !spawnRows().has(i);
}
function unitDefault(c) {
  if (c.cls === 234) return "Left as it is, a pop-up turret stays shut and does nothing: in the game's missions a control building wakes it. Give it a side or orders to wake it.";
  if (c.cls >= 200) return [221, 224, 231].includes(c.cls)
    ? "Left as it is, it fights for its own side: it shoots at HAWCs and other vehicles (yours too once you are in one), not at pilots on foot."
    : "A building: it has no weapons. Its side decides who attacks it.";
  return st.mission.net
    ? "Left as it is, the host's game runs it: it attacks the nearest unit of another side that it can see."
    : "Left as it is, it joins your side: it carries your IFF code and attacks the mission's enemies (and turrets) it can see. The mission's goals don't know about it.";
}
/** Look changed to another environment: offer the new environment's own trees, rocks and river pieces. */
function envOfCat(c) { return c?.env ? ENV.indexOf(c.env) : -1; }
function counterpart(c, env) {
  const code = (x) => (x.tex || "").toUpperCase().slice(1).replace(/\d+$/, "");
  const pool = st.catalog.filter((x) => x.cls === c.cls && x.res && envOfCat(x) === env);
  if (!pool.length) return null;
  const own = st.catalog.filter((x) => x.cls === c.cls && x.res && envOfCat(x) === envOfCat(c));
  if (own.length === pool.length) return pool[own.indexOf(c)];          // river sets: the same nine pieces in the same order
  const size = (x) => (x.max ? x.max[0] * x.max[1] * x.max[2] : 0);
  const same = pool.filter((x) => code(x) === code(c) && (x.tex || "").slice(1) === (c.tex || "").slice(1));
  if (same.length) return same[0];
  return pool.slice().sort((a, b) => Math.abs(Math.log((size(a) + 1) / (size(c) + 1))) - Math.abs(Math.log((size(b) + 1) / (size(c) + 1))))[0];
}
async function setLook(v) {
  const before = st.mission.env;
  remember();
  st.extra.look = v === "" ? null : Number(v);
  const looks = tableRows(await st.data.table(2512));
  const env = st.extra.look === null ? st.mission.baseEnv : looks[st.extra.look][6];
  const foreign = st.rows.map((r, i) => [i, st.catalog[r[0]]]).filter(([i, c]) => i > 0 && !st.rows[i][6] && envOfCat(c) >= 0 && envOfCat(c) !== env);
  if (env !== before && foreign.length) {
    const swap = await ask(`Swap the scenery for ${ENV[env]}?`, `<p>${foreign.length} trees, rocks or river pieces on this map are made for another environment. Their pictures use that environment's colours, which come out wrong in ${ENV[env]}.</p><p>Swap each for the nearest ${ENV[env]} piece (same kind, about the same size)? Pieces with no ${ENV[env]} twin stay. <kbd>Ctrl Z</kbd> undoes it.</p>`, "Swap them", "Keep them");
    let n = 0;
    if (swap) for (const [i, c] of foreign) { const t = counterpart(c, env); if (t) { st.rows[i][0] = t.row; n++; } }
    if (swap) status(`Swapped ${n} of ${foreign.length} pieces for ${ENV[env]} ones.`, "good");
  }
  await applyLook(); refresh(); mapinfo(); gallery();
}
function frameMap() {
  const b = st.mission.bounds, cx = (b.x0 + b.x1) / 2, cz = (b.z0 + b.z1) / 2;
  Object.assign(view.cam, { cx, cz, scale: Math.min(view.canvas.clientWidth / (b.x1 - b.x0 + 2400), view.canvas.clientHeight / (b.z1 - b.z0 + 2400)), dist: Math.max(b.x1 - b.x0, b.z1 - b.z0) * 0.8 });
  draw();
}

async function meshFor(catRow, v = view, cache = st.meshes) {
  const key = `${catRow}@${st.meshKey}`;
  if (cache.has(key)) return cache.get(key);
  const c = st.catalog[catRow];
  let mesh = null, box = null;
  if (c?.model) {
    try {
      const m = await st.data.model(c.model);
      if (m) {
        const rock = c.cls === 250 ? await st.data.bitmap(ROCK[st.mission?.env ?? 0]) : null;
        mesh = v.upload(key, m, st.pal, rock);
        box = { min: m.box.min.map((x) => x * 100), max: m.box.max.map((x) => x * 100) };
      }
    } catch (e) { console.warn("model", c.model, e); }
  }
  const r = { mesh, box: box ?? { min: [-150, 0, -150], max: [150, 150, 150] } };
  cache.set(key, r);
  return r;
}
async function buildGround() {
  // Script 2418 (and its ice / green / dark twins): columns of 600 from the west corner, two tiles per column pair.
  st.ground = [];
  const base = GROUND[st.mission.env], b = st.mission.bounds, tiles = [];
  for (let k = 0; k < 4; k++) {
    const o = await st.data.object(base + k), m = o.model && await st.data.model(o.model);
    tiles.push(m ? view.upload(`ground${base + k}@${st.meshKey}`, m, st.pal) : []);
  }
  for (let x = b.x0; x < b.x1; x += 1200) {
    for (let z = b.z0; z < b.z1; z += 1200) { st.ground.push({ meshes: tiles[0], x, y: 0, z, yaw: 0 }); st.ground.push({ meshes: tiles[2], x, y: 0, z: z + 600, yaw: 0 }); }
    for (let z = b.z0; z < b.z1; z += 1200) { st.ground.push({ meshes: tiles[1], x: x + 600, y: 0, z, yaw: 0 }); st.ground.push({ meshes: tiles[3], x: x + 600, y: 0, z: z + 600, yaw: 0 }); }
  }
}

/* ---------------- drawing ---------------- */
const rad = (y) => (y / 100) * Math.PI / 180;
const isSel = (i) => i === st.sel || st.multi.has(i);
function boxOf(r) { return st.meshes.get(`${r[0]}@${st.meshKey}`)?.box ?? { min: [-150, 0, -150], max: [150, 150, 150] }; }
function footprint(r) {
  const b = boxOf(r), a = rad(r[5]), c = Math.cos(a), s = Math.sin(a);
  return [[b.min[0], b.min[2]], [b.max[0], b.min[2]], [b.max[0], b.max[2]], [b.min[0], b.max[2]]].map(([x, z]) => [r[2] + x * c + z * s, r[3] - x * s + z * c]);
}
function draw() {
  if (!st.mission) return;
  const inst = [...st.ground];
  st.rows.forEach((r, i) => {
    if (i === 0 || r[6]) return;
    const info = st.meshes.get(`${r[0]}@${st.meshKey}`);
    if (!info?.mesh) return;
    inst.push({ meshes: info.mesh, x: r[2], y: 0, z: r[3], yaw: rad(r[5]), tint: isSel(i) ? [1.25, 1.35, 0.8] : null, lift: 1 });
  });
  view.draw(inst, st.bg.map((v) => v / 255), st.fog);
  drawOverlay();
}
function drawOverlay() {
  const W = overlay.clientWidth, H = overlay.clientHeight, d = window.devicePixelRatio || 1;
  if (overlay.width !== Math.round(W * d)) { overlay.width = Math.round(W * d); overlay.height = Math.round(H * d); }
  octx.setTransform(d, 0, 0, d, 0, 0); octx.clearRect(0, 0, W, H);
  const P = (x, z, y = 0) => view.project(x, y, z);
  const poly = (pts, close = true) => { const q = pts.map(([x, z]) => P(x, z)); if (q.some((p) => !p)) return false; octx.beginPath(); q.forEach((p, k) => (k ? octx.lineTo(p[0], p[1]) : octx.moveTo(p[0], p[1]))); if (close) octx.closePath(); return true; };
  const b = st.mission.bounds;
  octx.lineWidth = 1.5; octx.setLineDash([6, 5]); octx.strokeStyle = "rgba(255,255,255,0.7)";
  if (poly([[b.x0, b.z0], [b.x1, b.z0], [b.x1, b.z1], [b.x0, b.z1]])) octx.stroke();
  octx.setLineDash([]);
  const spawns = spawnRows();
  st.rows.forEach((r, i) => {
    if (i === 0) return;
    const c = st.catalog[r[0]], cls = c?.cls ?? 0, changed = !sameRow(r, st.orig[i]);
    const spawn = spawns.has(i), you = i === 1 && !st.mission.net;
    if (r[6] && !spawn) {                                           // removed: a small cross, louder when it is the one in hand
      const p = P(r[2], r[3]), k = isSel(i) || i === st.hover ? 5 : 3;
      if (p) { octx.strokeStyle = isSel(i) || i === st.hover ? "#ff5a4d" : "rgba(255,90,77,0.45)"; octx.lineWidth = 1.5; octx.beginPath(); octx.moveTo(p[0] - k, p[1] - k); octx.lineTo(p[0] + k, p[1] + k); octx.moveTo(p[0] + k, p[1] - k); octx.lineTo(p[0] - k, p[1] + k); octx.stroke(); }
      return;
    }
    const noModel = !st.meshes.get(`${r[0]}@${st.meshKey}`)?.mesh;
    if (isSel(i) || i === st.hover || noModel || changed || you || spawn) {
      octx.lineWidth = isSel(i) ? 2.5 : 1.5;
      octx.strokeStyle = isSel(i) ? "#c8ff3c" : you || spawn ? "#ffd23c" : cls === 500 ? "#ff5ad2" : cls >= 550 && cls < 560 ? "#5ad2ff" : changed ? "#9fe0ff" : "rgba(255,255,255,0.6)";
      if (poly(footprint(r))) octx.stroke();
    }
    if (you || i === st.sel || spawn) {                             // facing arrow
      const a = rad(r[5]), L = 500, p0 = P(r[2], r[3]), p1 = P(r[2] + Math.sin(a) * L, r[3] + Math.cos(a) * L);
      if (p0 && p1) { octx.strokeStyle = octx.fillStyle = i === st.sel ? "#c8ff3c" : "#ffd23c"; octx.lineWidth = 2; octx.beginPath(); octx.moveTo(p0[0], p0[1]); octx.lineTo(p1[0], p1[1]); octx.stroke(); octx.beginPath(); octx.arc(p1[0], p1[1], 3, 0, 7); octx.fill(); }
      if ((you || spawn) && p0) { octx.fillStyle = "#ffd23c"; octx.font = "600 11px system-ui, sans-serif"; octx.fillText(spawn ? `start ${spawns.get(i)}` : "you start here", p0[0] + 8, p0[1] - 8); }
    }
  });
  for (const [i, u] of st.extra.units) {                              // a patrol's route, drawn when it is in hand
    if (u.do !== "patrol" || !u.path.length || !(isSel(i) || st.route === i) || !st.rows[i]) continue;
    const pts = [st.rows[i], ...u.path.map((n) => st.rows[n]).filter(Boolean), u.path.length > 1 ? st.rows[u.path[0]] : null].filter(Boolean).map((r) => P(r[2], r[3]));
    if (pts.some((p) => !p)) continue;
    octx.strokeStyle = octx.fillStyle = "#ff9f3c"; octx.lineWidth = 2; octx.setLineDash([8, 5]);
    octx.beginPath(); pts.forEach((p, k) => (k ? octx.lineTo(p[0], p[1]) : octx.moveTo(p[0], p[1]))); octx.stroke(); octx.setLineDash([]);
    octx.font = "600 11px system-ui, sans-serif";
    u.path.forEach((n, k) => { const r = st.rows[n], p = r && P(r[2], r[3]); if (p) { octx.beginPath(); octx.arc(p[0], p[1], 4, 0, 7); octx.fill(); octx.fillText(String(k + 1), p[0] + 7, p[1] - 6); } });
  }
  for (const [i, u] of st.extra.units) {                              // side: a coloured ring under the unit
    const r = st.rows[i]; if (!u.side || !r || r[6]) continue;
    const p = P(r[2], r[3]); if (!p) continue;
    octx.strokeStyle = u.side === "enemy" ? "#ff5a4d" : u.side === "friendly" ? "#5ad27a" : TEAM_COLOURS[u.side] ?? "#d0d0d0"; octx.lineWidth = 2;
    octx.beginPath(); octx.arc(p[0], p[1], 9, 0, 7); octx.stroke();
  }
  if (st.drag?.kind === "box") { const d2 = st.drag; octx.strokeStyle = "#c8ff3c"; octx.setLineDash([4, 3]); octx.strokeRect(Math.min(d2.x, d2.x2), Math.min(d2.y, d2.y2), Math.abs(d2.x2 - d2.x), Math.abs(d2.y2 - d2.y)); octx.setLineDash([]); }
  // compass: where +Z (the game's yaw 0) points on screen
  const c0 = P(view.cam.cx, view.cam.cz), c1 = P(view.cam.cx, view.cam.cz + 1000), c2 = P(view.cam.cx + 1000, view.cam.cz);
  if (c0 && c1 && c2) {
    const ox = W - 46, oy = H - 46, n = (p) => { const dx = p[0] - c0[0], dy = p[1] - c0[1], l = Math.hypot(dx, dy) || 1; return [dx / l, dy / l]; };
    const [zx, zy] = n(c1), [xx, xy] = n(c2);
    octx.lineWidth = 2; octx.font = "600 11px system-ui, sans-serif";
    octx.strokeStyle = octx.fillStyle = "#c8ff3c"; octx.beginPath(); octx.moveTo(ox, oy); octx.lineTo(ox + zx * 26, oy + zy * 26); octx.stroke(); octx.fillText("+Z", ox + zx * 32 - 7, oy + zy * 32 + 4);
    octx.strokeStyle = octx.fillStyle = "#9fe0ff"; octx.beginPath(); octx.moveTo(ox, oy); octx.lineTo(ox + xx * 26, oy + xy * 26); octx.stroke(); octx.fillText("+X", ox + xx * 32 - 7, oy + xy * 32 + 4);
  }
}
const sameRow = (a, b) => !!b && a[0] === b[0] && a[2] === b[2] && a[3] === b[3] && a[4] === b[4] && a[5] === b[5] && a[6] === b[6];
// Network maps: the vehicle rows near the top that the table marks "skip" are not scenery to leave out but
// where players begin: the mission does not place them, the network game puts the players' HAWCs there (a
// host on Hell on Ice starts at row 2's -3038, -6600; native/mapmod.c logs the player unit's position).
// They are drawn as start positions so a new map keeps somewhere for everyone to begin.
function spawnRows() {
  const out = new Map();
  if (!st.mission?.net) return out;
  let n = 0;
  for (let i = 2; i <= 16 && i < st.rows.length; i++) if (st.catalog[st.rows[i][0]]?.kind === 3 && st.orig[i]?.[6]) out.set(i, ++n);
  return out;
}

/* ---------------- picking and editing ---------------- */
function pick(px, py) {
  const { o, d } = view.ray(px, py);
  let best = -1, bt = Infinity;
  st.rows.forEach((r, i) => {
    if (i === 0) return;
    const b = boxOf(r);
    const a = -rad(r[5]), c = Math.cos(a), s = Math.sin(a);
    const lo = [(o[0] - r[2]) * c + (o[2] - r[3]) * s, o[1], -(o[0] - r[2]) * s + (o[2] - r[3]) * c], ld = [d[0] * c + d[2] * s, d[1], -d[0] * s + d[2] * c];
    const min = [b.min[0] - 40, Math.min(b.min[1], 0) - 40, b.min[2] - 40], max = [b.max[0] + 40, Math.max(b.max[1], 60) + 40, b.max[2] + 40];
    let t0 = -Infinity, t1 = Infinity;
    for (let k = 0; k < 3; k++) {
      if (Math.abs(ld[k]) < 1e-9) { if (lo[k] < min[k] || lo[k] > max[k]) return; continue; }
      let a1 = (min[k] - lo[k]) / ld[k], a2 = (max[k] - lo[k]) / ld[k]; if (a1 > a2) [a1, a2] = [a2, a1];
      t0 = Math.max(t0, a1); t1 = Math.min(t1, a2);
    }
    if (t1 < Math.max(t0, 0)) return;
    const area = (b.max[0] - b.min[0]) * (b.max[2] - b.min[2]);        // smaller footprints win in the top view
    const score = view.cam.mode === "top" ? area : t0;
    if (score < bt) { bt = score; best = i; }
  });
  return best;
}
function snapv(v) { return st.snap ? Math.round(v / st.snap) * st.snap : Math.round(v); }
function changed() {
  st.dirty = true; modBadge();
  if (st.mission.kind === "shipped" && !st.hinted) { st.hinted = true; banner(true); }
  coach.after("edit");
}
// Undo keeps the rows and the settings (look, units) together.
const snapshot = () => JSON.stringify({ rows: st.rows, look: st.extra.look, units: [...st.extra.units] });
async function restore(json) {
  const o = JSON.parse(json), look = st.extra.look;
  st.rows = o.rows; st.extra = { look: o.look, units: new Map(o.units) };
  st.dirty = true; modBadge();
  if (o.look !== look) { await applyLook(); mapinfo(); gallery(); }
  refresh();
}
function remember() { st.undo.push(snapshot()); if (st.undo.length > 200) st.undo.shift(); st.redo = []; changed(); }
function undo() { if (!st.undo.length) return; st.redo.push(snapshot()); restore(st.undo.pop()); }
function redo() { if (!st.redo.length) return; st.undo.push(snapshot()); restore(st.redo.pop()); }
function refresh() { list(); inspect(); draw(); if (st.mission && netShortfall() !== shortShown) banner(st.hinted); }
function selection() { const s = new Set(st.multi); if (st.sel > 0) s.add(st.sel); return [...s].filter((i) => i > 0 && st.rows[i]); }
function select(i, add = false) {
  if (add && i > 0) { if (st.multi.has(i) || i === st.sel) { st.multi.delete(i); if (st.sel === i) st.sel = [...st.multi][0] ?? -1; } else { if (st.sel > 0) st.multi.add(st.sel); st.multi.add(i); st.sel = i; } }
  else { st.multi.clear(); st.sel = i; }
  refresh();
  document.querySelector(`#rows [data-row="${st.sel}"]`)?.scrollIntoView({ block: "nearest" });
}
function rotate(by) {
  const s = selection(); if (!s.length) return;
  remember();
  for (const i of s) {
    const r = st.rows[i], q = TERRAIN.has(st.catalog[r[0]]?.cls);          // ridges, river pieces, mesas join on the 600 grid
    let y = q ? Math.round((r[5] + (Math.abs(by) < 9000 ? Math.sign(by) * 9000 : by)) / 9000) * 9000 : r[5] + by;
    while (y > 18000) y -= 36000; while (y <= -18000) y += 36000; r[5] = y;
  }
  refresh();
}
function toggleDelete() {
  const spawns = spawnRows(), s = selection().filter((i) => !(i === 1 && !st.mission.net) && !spawns.has(i));
  if (!s.length) { if (st.sel > 0) status("Players begin here: move it instead of removing it."); return; }
  remember();
  const on = s.some((i) => !st.rows[i][6]) ? 1 : 0;
  for (const i of s) st.rows[i][6] = on;
  refresh();
}
async function addAt(catRow, x, z) {
  remember();
  st.rows.push([catRow, 0, snapv(x), snapv(z), 0, 0, 0]);
  await meshFor(catRow);
  select(st.rows.length - 1);
  status(`Added ${st.catalog[catRow].name}. New objects appear when the mission starts.`, "good");
}
function copy() {
  const s = selection(); if (!s.length) return;
  const cx = s.reduce((a, i) => a + st.rows[i][2], 0) / s.length, cz = s.reduce((a, i) => a + st.rows[i][3], 0) / s.length;
  st.clip = s.map((i) => { const r = st.rows[i]; return [r[0], r[2] - cx, r[3] - cz, r[4], r[5]]; });
  status(`Copied ${s.length} object${s.length > 1 ? "s" : ""}. Ctrl+V pastes them at the cursor.`);
}
async function paste() {
  if (!st.clip || !st.cursorG) return;
  remember();
  const first = st.rows.length;
  for (const [c, dx, dz, h, yaw] of st.clip) { st.rows.push([c, 0, snapv(st.cursorG[0] + dx), snapv(st.cursorG[1] + dz), h, yaw, 0]); await meshFor(c); }
  st.multi = new Set(st.rows.map((_, i) => i).filter((i) => i >= first)); st.sel = st.rows.length - 1;
  refresh();
  status(`Pasted ${st.clip.length}. New objects appear when the mission starts.`, "good");
}

/* ---------------- panels ---------------- */
const nameOf = (r) => st.catalog[r[0]]?.name ?? `Object ${r[0]}`;
function list() {
  const ul = $("#rows"); ul.innerHTML = "";
  if (!st.mission) return;
  const spawns = spawnRows(), frag = document.createDocumentFragment();
  st.rows.forEach((r, i) => {
    if (i === 0) return;
    const li = document.createElement("li");
    li.dataset.row = String(i);
    const sp = spawns.get(i);
    li.className = (isSel(i) ? "sel " : "") + (r[6] && !sp ? "gone " : "") + (!sameRow(r, st.orig[i]) ? "changed" : "");
    li.title = `row ${i}, catalog row ${r[0]}${r[6] && !sp ? ", removed" : ""}`;
    const u = st.extra.units.get(i), tag = u ? [u.side, u.do].filter(Boolean).join(", ") : "";
    li.innerHTML = `<span>${i === 1 && !st.mission.net ? "You: " : sp ? `Start ${sp}: ` : ""}${esc(sp ? "player start" : nameOf(r))}${tag ? ` <b class="tag">${esc(tag)}</b>` : ""}</span><i>${r[2]}, ${r[3]}</i>`;
    li.onclick = (e) => select(i, e.shiftKey || e.ctrlKey || e.metaKey);
    frag.append(li);
  });
  ul.append(frag);
}
function inspect() {
  const box = $("#inspect"), s = selection(), i = st.sel, r = st.rows[i];
  if (!st.mission) { box.innerHTML = ""; return; }
  if (s.length > 1) {
    box.innerHTML = `<h3>${s.length} objects</h3><p class="hint">Drag one to move them all. <kbd>R</kbd> turns each, <kbd>Del</kbd> removes them, <kbd>Ctrl C</kbd> copies.</p>
      <div class="row"><button id="bl">&#8634; 90&deg;</button><button id="br">&#8635; 90&deg;</button><button id="bd" class="danger">Remove / bring back</button></div>`;
    $("#bl").onclick = () => rotate(-9000); $("#br").onclick = () => rotate(9000); $("#bd").onclick = toggleDelete;
    return;
  }
  if (!r || i < 1) { box.innerHTML = `<p class="hint">Click an object to select it, then drag to move it. <kbd>R</kbd> turns it, <kbd>Del</kbd> removes it. To add one, drag it in from the gallery on the left. <kbd>?</kbd> lists every control.</p>`; return; }
  const c = st.catalog[r[0]], o = st.orig[i];
  box.innerHTML = `
    <h3 title="row ${i}, catalog row ${r[0]}">${esc(spawnRows().has(i) ? `Player start ${spawnRows().get(i)}` : nameOf(r))}</h3>
    <dl><dt>What</dt><dd>${i === 1 && !st.mission.net ? "where you start" : spawnRows().has(i) ? "where a player begins (move it, don't remove it)" : esc(c?.cat ?? "")}${o ? "" : ", added by you"}</dd>
    <dt title="Row numbers matter: the mission's scripts use them">Row</dt><dd title="catalog row ${r[0]}, object ${c?.res ?? "?"}, model ${c?.model || "none"}">${i}</dd></dl>
    <label>X <input id="fx" type="number" step="25" value="${r[2]}"></label>
    <label>Z <input id="fz" type="number" step="25" value="${r[3]}"></label>
    <label>Facing (&deg;) <input id="fy" type="number" step="15" value="${r[5] / 100}"></label>
    <label class="check" title="Height flag (column 4): the object stands at the mission's raised height"><input id="fh" type="checkbox" ${r[4] ? "checked" : ""}> Raised</label>
    <div class="row"><button id="bl">&#8634; 90&deg;</button><button id="br">&#8635; 90&deg;</button><button id="bd" class="${r[6] ? "" : "danger"}">${r[6] ? "Bring back" : "Remove"}</button></div>
    ${o && !sameRow(r, o) ? `<p class="was">The game has it at ${o[2]}, ${o[3]}, ${o[5] / 100}&deg;${o[6] ? ", removed" : ""}. <button id="bo">Put back</button></p>` : ""}
    ${isUnit(i) ? unitPanel(i, c) : ""}`;
  const num = (id, f) => { $(id).onchange = (e) => { remember(); f(Number(e.target.value)); list(); draw(); }; };
  num("#fx", (v) => (r[2] = Math.round(v))); num("#fz", (v) => (r[3] = Math.round(v))); num("#fy", (v) => (r[5] = Math.round(v * 100)));
  $("#fh").onchange = (e) => { remember(); r[4] = e.target.checked ? 1 : 0; list(); draw(); };
  $("#bl").onclick = () => rotate(-9000); $("#br").onclick = () => rotate(9000); $("#bd").onclick = toggleDelete;
  if ($("#bo")) $("#bo").onclick = () => { remember(); st.rows[i] = [...o]; refresh(); };
  if (isUnit(i)) bindUnit(i);
}
/* What a unit does: its side and orders (native/mapmod.c part 4 applies them when the mission starts). */
function ordersFor(c) {
  if (c.cls < 200) return ORDERS;                                   // HAWCs, tanks, soldiers: everything
  if ([221, 224, 231, 234].includes(c.cls)) return ORDERS.filter(([k]) => ["", "guard", "hunt"].includes(k));   // guns that cannot move
  return ORDERS.slice(0, 1);                                         // buildings: a side only
}
function unitPanel(i, c) {
  const u = unitOf(i), orders = ordersFor(c), net = st.mission.net;
  const opt = (list, v) => list.map(([k, t]) => `<option value="${k}" ${k === v ? "selected" : ""}>${esc(t)}</option>`).join("");
  const route = u.path.map((n) => (st.rows[n] ? `row ${n}` : null)).filter(Boolean);
  return `<h4>What it does</h4>
    <p class="hint">${esc(unitDefault(c))}</p>
    <label>Side <select id="uSide">${opt(net ? SIDES : SIDES.filter(([k]) => !k.startsWith("team")), u.side)}</select></label>
    ${orders.length > 1 ? `<label>Orders <select id="uDo">${opt(orders, u.do)}</select></label>` : ""}
    ${u.do === "guard" || u.do === "patrol" ? `<label title="How far it looks for something to attack">Range <input id="uRad" type="number" step="250" min="500" max="20000" value="${u.radius || (c.cls === 234 ? 2000 : 3000)}"></label>` : ""}
    ${u.do === "patrol" ? `<p class="hint">Route: ${route.length ? route.map(esc).join(" &rarr; ") + (route.length > 1 ? ", then round again" : ", and it waits there") : "none yet: it guards where it stands"}. It stops to fight anything it sees on the way. Units drive straight from point to point: keep rivers and ridges out of the way, or use a bridge.</p>
      <div class="row"><button id="uWay" class="${st.route === i ? "on" : ""}">${st.route === i ? "Done adding" : "Add waypoints&hellip;"}</button>${route.length ? `<button id="uClear">Clear route</button>` : ""}</div>` : ""}
    ${net && u.side && !u.core ? `<label title="In a network game, it comes back where you put it this long after it is destroyed (5 to 600 seconds)">Back after (s) <input id="uBack" type="number" min="0" max="600" step="5" value="${u.respawn || 0}"></label>` : ""}
    ${net && u.side?.startsWith("team") ? `<label class="check" title="Team Play: when it is destroyed, its team loses the game and the other team wins"><input id="uCore" type="checkbox" ${u.core ? "checked" : ""}> Its team loses when it is destroyed</label>` : ""}
    ${net && (u.side || u.do) ? `<p class="hint">Network game: the host's computer runs it. Enemy fights every player; friendly counts as neutral there, because the players have no one side. Team 1 and Team 2 fight for those teams of a team game (Team Play on): they carry the team's IFF code, so they attack the other team's players, turrets and units. Hunt and follow go for the nearest player.${u.respawn ? " It comes back " + u.respawn + " s after it is destroyed, with its orders." : ""}</p>` : ""}`;
}
function bindUnit(i) {
  $("#uSide").onchange = (e) => setUnit(i, (u) => { u.side = e.target.value; });
  if ($("#uCore")) $("#uCore").onchange = (e) => setUnit(i, (u) => { u.core = e.target.checked; });
  if ($("#uBack")) $("#uBack").onchange = (e) => setUnit(i, (u) => { const v = Math.round(Number(e.target.value) || 0); u.respawn = v < 5 ? 0 : Math.min(600, v); });
  if ($("#uDo")) $("#uDo").onchange = (e) => setUnit(i, (u) => { u.do = e.target.value; if (u.do !== "patrol") { u.path = []; if (st.route === i) st.route = -1; } });
  if ($("#uRad")) $("#uRad").onchange = (e) => setUnit(i, (u) => { u.radius = Math.max(500, Math.min(20000, Math.round(Number(e.target.value) || 0))); });
  if ($("#uWay")) $("#uWay").onclick = () => { st.route = st.route === i ? -1 : i; inspect(); status(st.route === i ? "Click the map to add waypoints in order (each is an invisible trigger zone). Esc or Done stops." : ""); };
  if ($("#uClear")) $("#uClear").onclick = () => setUnit(i, (u) => { u.path = []; });
}
async function addWaypoint(x, z) {
  const i = st.route, wp = st.catalog.find((c) => c.cls === 500 && c.res);
  if (!(i > 0) || !wp) return;
  remember();
  st.rows.push([wp.row, 0, snapv(x), snapv(z), 0, 0, 0]);
  await meshFor(wp.row);
  const u = { ...unitOf(i), path: [...unitOf(i).path, st.rows.length - 1] }; st.extra.units.set(i, u);
  st.sel = i; st.multi.clear(); refresh();
  status(`Waypoint ${u.path.length} added (row ${st.rows.length - 1}). Click for the next, Esc when done.`, "good");
}
function lookPicker() {
  const cur = st.extra.look === null ? "" : String(st.extra.look), own = LOOKS.find(([n]) => n === st.extra.look) ? [] : st.extra.look === null ? [] : [[st.extra.look, `Look ${st.extra.look}`]];
  return `<label title="Sky picture, colours, fog and ground (table 2512)">Look <select id="mLook"><option value="" ${cur === "" ? "selected" : ""}>The game's (${esc(ENV[st.mission.baseEnv])})</option>${[...LOOKS, ...own].map(([n, t]) => `<option value="${n}" ${String(n) === cur ? "selected" : ""}>${esc(t)}</option>`).join("")}</select></label>
    <p class="hint">Changes the sky, colours, fog and ground for this map. The ground is one pattern per look: it cannot be painted, and the land is flat (the game has no heights).</p>`;
}
function mapinfo() {
  const box = $("#mapinfo"), on = !!st.mission;
  box.hidden = $("#mapinfoTitle").hidden = !on;
  if (!on) return;
  if (st.mission.kind !== "package") { box.innerHTML = lookPicker(); $("#mLook").onchange = (e) => setLook(e.target.value); return; }
  const m = st.mission.pkg.meta, b = st.mission.bounds;
  box.innerHTML = `${lookPicker()}
    <label>Name <input id="mName" maxlength="40" value="${esc(m.name)}"></label>
    <label>About <input id="mDesc" maxlength="200" value="${esc(m.description ?? "")}"></label>
    <label>Author <input id="mAuth" maxlength="40" value="${esc(m.author ?? "")}"></label>
    <p class="hint">${esc(st.mission.net)} map with ${esc(NET[m.base][0])}'s rules and look. Play area (the dashed line):</p>
    <label>West X <input id="cx0" type="number" step="600" value="${b.x0}"></label><label>East X <input id="cx1" type="number" step="600" value="${b.x1}"></label>
    <label>South Z <input id="cz0" type="number" step="600" value="${b.z0}"></label><label>North Z <input id="cz1" type="number" step="600" value="${b.z1}"></label>
    <div class="row"><button id="share">Share&hellip;</button></div>`;
  const meta = (id, k) => { $(id).onchange = (e) => { m[k] = e.target.value.trim(); if (k === "name") st.mission.name = m.name; changed(); }; };
  meta("#mName", "name"); meta("#mDesc", "description"); meta("#mAuth", "author");
  for (const [id, k] of [["#cx0", "x0"], ["#cx1", "x1"], ["#cz0", "z0"], ["#cz1", "z1"]]) $(id).onchange = async (e) => {
    const v = Math.round(Number(e.target.value) / 600) * 600, nb = { ...b, [k]: v };
    if (nb.x1 - nb.x0 < 2400 || nb.z1 - nb.z0 < 2400 || nb.x1 - nb.x0 > 60000 || nb.z1 - nb.z0 > 60000) { status("The play area must be 2,400 to 60,000 units each way.", "bad"); e.target.value = b[k]; return; }
    st.mission.bounds = nb; m.corners = [nb.x0, nb.x1, nb.z0, nb.z1]; await buildGround(); changed(); mapinfo(); draw();
  };
  $("#share").onclick = share;
  $("#mLook").onchange = (e) => setLook(e.target.value);
}
// A network game names objects by row in one byte (ids 1-255). Ground decals, rocks, trees, triggers and markers are
// never named (script 2283, which gives an object damage zones, is never run for them), so the game trades added rows
// that can be named at 256 and past with added never-named rows below 256 (native/mapmod.c net_ids). What can't trade
// shares an id with another object, and players see different things destroyed.
const NEVER_NAMED = new Set([250, 251, 252, 253, 255, 500, 551, 552, 553, 570]);
function netShortfall() {
  const m = st.mission;
  if (!m?.net || st.rows.length <= 256) return 0;
  const base = st.orig?.length ?? st.rows.length;
  const named = (i) => { const r = st.rows[i], c = r && !r[6] && st.catalog[r[0]]; return !!c && !NEVER_NAMED.has(c.cls); };   // col 6: not placed
  let over = 0, free = 0;
  for (let i = Math.max(256, base); i < st.rows.length; i++) if (named(i)) over++;
  for (let i = base; i < 256; i++) if (!named(i)) free++;
  return Math.max(0, over - free);
}
let shortShown = 0;
function banner(edited = false) {
  const el = $("#banner"), m = st.mission;
  el.className = ""; el.innerHTML = "";
  if (!m) return;
  const short = netShortfall(); shortShown = short;
  if (short) {
    el.className = "on";
    el.innerHTML = `<span><b>Too many units and buildings for network play.</b> A network game can tell about 255 of them apart, so ${short} of this map's would share an id with another and players would see different things destroyed. Remove ${short} units, turrets or buildings (decals, rocks and trees don't count).</span>`;
    return;
  }
  if (m.kind === "shipped" && (edited || st.override)) {
    el.className = "on";
    el.innerHTML = m.net
      ? `<span><b>${esc(m.name)}</b> ships with the game. Your changes apply only on this PC, and friends who join play the original. To keep it and make a map to share, use <button class="link" id="bnew">Save as new map</button>.</span>`
      : `<span>You are changing <b>${esc(m.name)}</b> as the game ships it. That is safe: the game's files are never touched, and <b>Restore original</b> brings it back any time.</span>`;
    $("#bnew")?.addEventListener("click", saveAsNew);
  }
}
function modBadge() {
  const b = $("#modstate"), m = st.mission;
  if (!m) return;
  b.textContent = st.dirty ? "not saved yet" : m.kind === "package" ? "your new map" : st.override ? "changed by you" : "as the game ships it";
  b.className = st.dirty ? "dirty" : m.kind === "package" ? "pkg" : st.override ? "mod" : "";
  $("#revert").disabled = m.kind !== "shipped" || !st.override;
  $("#saveNew").disabled = !m.net;
  $("#saveNew").title = m.net ? "Keep the game's map as it is and save yours as a new one" : "New maps are multiplayer maps: open one of the network maps first";
  $("#play").disabled = false;
  $("#save").textContent = m.kind === "package" && m.pkg.fresh ? "Save new map" : "Save";
}
function status(t, kind = "") { const s = $("#status"); s.textContent = t; s.className = kind; }

/* ---------------- gallery ---------------- */
let thumbView = null, ttView = null, thumbDB = null;
const THUMB_BG = [0.33, 0.38, 0.35];                                   // mid grey-green: dark and pale models both read
const thumbs = new Map();
function cats() {
  const box = $("#cats"); box.innerHTML = "";
  for (const [k, label] of CATEGORIES) {
    const b = document.createElement("button"); b.textContent = label; b.className = st.cat === k ? "on" : "";
    b.onclick = () => { st.cat = k; cats(); gallery(); }; box.append(b);
  }
}
function gallery() {
  const box = $("#gallery"), q = ($("#search").value || "").toLowerCase().trim();
  box.innerHTML = "";
  if (!st.catalog.length) return;
  const env = st.mission?.env ?? -1, foreign = (c) => envOfCat(c) >= 0 && envOfCat(c) !== env;
  const items = st.catalog.filter((c) => c.res && (st.cat === "all" || c.cat === st.cat) && (!q || `${c.name} ${c.cat} ${c.row}`.toLowerCase().includes(q)))
    .sort((a, b) => foreign(a) - foreign(b) || a.row - b.row);
  if (!items.length) { box.innerHTML = `<p class="empty">Nothing called "${esc(q)}"${st.cat !== "all" ? " here: try All" : ""}. Try tree, rock, bridge, turret, HAWC.</p>`; return; }
  for (const c of items) {
    const t = document.createElement("div");
    t.className = "tile" + (st.placing === c.row ? " sel" : "") + (foreign(c) ? " foreign" : ""); t.draggable = true; t.dataset.row = c.row;
    t.title = `${c.name} (catalog row ${c.row})${foreign(c) ? `: made for ${c.env}, its colours come out wrong on a ${ENV[env]} map` : ""}`;
    const src = thumbs.get(thumbKey(c.row));
    t.innerHTML = `${src ? `<img alt="" src="${src}">` : `<div class="ph"></div>`}<span>${esc(c.name)}</span>`;
    t.onclick = () => { st.placing = st.placing === c.row ? -1 : c.row; gallery(); status(st.placing >= 0 ? `Click the map to place ${c.name}. Hold Shift to place several. Esc stops.` : ""); };
    t.ondragstart = (e) => { e.dataTransfer.setData("text/x-gnome-object", String(c.row)); e.dataTransfer.effectAllowed = "copy"; hideTurntable(); };
    t.onmouseenter = (e) => showTurntable(c, e); t.onmousemove = (e) => placeTurntable(e); t.onmouseleave = hideTurntable;
    box.append(t);
  }
  renderThumbs(items.filter((c) => !thumbs.has(thumbKey(c.row))));
}
const thumbKey = (row) => `3|${st.data?.count ?? 0}|${st.meshKey}|${row}`;
async function db() {
  if (thumbDB !== null) return thumbDB;
  thumbDB = await new Promise((ok) => {
    try { const r = indexedDB.open("gnome-map-editor", 1); r.onupgradeneeded = () => r.result.createObjectStore("thumbs"); r.onsuccess = () => ok(r.result); r.onerror = () => ok(false); }
    catch { ok(false); }
  });
  return thumbDB;
}
const dbGet = async (k) => { const d = await db(); if (!d) return null; return new Promise((ok) => { const r = d.transaction("thumbs").objectStore("thumbs").get(k); r.onsuccess = () => ok(r.result ?? null); r.onerror = () => ok(null); }); };
const dbPut = async (k, v) => { const d = await db(); if (d) d.transaction("thumbs", "readwrite").objectStore("thumbs").put(v, k); };
let thumbJob = 0;
async function renderThumbs(list) {
  const job = ++thumbJob;
  if (!st.mission) return;
  thumbView ??= new View3D($("#thumbCanvas"));
  for (const c of list) {
    if (job !== thumbJob) return;                                    // a newer filter took over
    const k = thumbKey(c.row);
    let src = await dbGet(k);
    if (!src) {
      const info = await meshFor(c.row, thumbView, thumbView.cache ??= new Map());
      if (!info.mesh) { thumbs.set(k, ""); continue; }
      turntableCamera(thumbView, info.box, 0.7);
      thumbView.draw([{ meshes: info.mesh, x: 0, y: 0, z: 0, yaw: 0 }], THUMB_BG, 0);
      src = thumbView.canvas.toDataURL("image/png");
      dbPut(k, src);
      await new Promise((r) => setTimeout(r, 0));                    // keep the page responsive
    }
    thumbs.set(k, src);
    const tile = document.querySelector(`#gallery .tile[data-row="${c.row}"]`);
    if (tile && src) tile.firstElementChild.outerHTML = `<img alt="" src="${src}">`;
  }
}
function turntableCamera(v, box, yaw) {
  const size = Math.max(box.max[0] - box.min[0], box.max[1] - box.min[1], box.max[2] - box.min[2], 30);
  Object.assign(v.cam, { mode: "3d", cx: (box.max[0] + box.min[0]) / 2, cz: (box.max[2] + box.min[2]) / 2, ty: (box.max[1] + box.min[1]) / 2, yaw, pitch: 0.42, dist: size * 1.45 });
}
let tt = null;
async function showTurntable(c, e) {
  const el = $("#turntable"); el.style.display = "block"; placeTurntable(e);
  $("#ttName").innerHTML = `${esc(c.name)}<br><i>${esc(c.cat)} &middot; drag onto the map, or click then click the map</i>`;
  ttView ??= new View3D($("#ttCanvas"));
  const info = await meshFor(c.row, ttView, ttView.cache ??= new Map());
  const me = tt = { yaw: 0.7, last: performance.now() };
  const spin = (now) => {
    if (tt !== me) return;
    me.yaw += (now - me.last) / 1000 * 1.2; me.last = now;
    if (info.mesh) { turntableCamera(ttView, info.box, me.yaw); ttView.draw([{ meshes: info.mesh, x: 0, y: 0, z: 0, yaw: 0 }], THUMB_BG, 0); }
    requestAnimationFrame(spin);
  };
  requestAnimationFrame(spin);
}
function placeTurntable(e) { const el = $("#turntable"); el.style.left = `${Math.min(innerWidth - 215, e.clientX + 18)}px`; el.style.top = `${Math.min(innerHeight - 250, Math.max(8, e.clientY - 100))}px`; }
function hideTurntable() { tt = null; $("#turntable").style.display = "none"; }

/* ---------------- dialogs ---------------- */
function ask(title, html, yes = "OK", no = "Cancel") {
  return new Promise((ok) => {
    $("#dialogBody").innerHTML = `<h3>${esc(title)}</h3>${html}<div class="buttons">${no ? `<button id="dNo">${esc(no)}</button>` : ""}<button id="dYes" class="primary">${esc(yes)}</button></div>`;
    $("#dialog").hidden = false;
    const done = (v) => { $("#dialog").hidden = true; ok(v); };
    $("#dYes").onclick = () => done(true); if ($("#dNo")) $("#dNo").onclick = () => done(false);
    $("#dYes").focus();
  });
}
function changesSummary(rows) {
  let moved = 0, turned = 0, removed = 0, added = 0, other = 0;
  rows.forEach((r, i) => {
    if (i === 0) return;
    const o = st.orig[i];
    if (!o) { if (!r[6]) added++; return; }
    if (r[6] && !o[6]) removed++;
    else if (r[2] !== o[2] || r[3] !== o[3]) moved++;
    else if (r[5] !== o[5]) turned++;
    else if (!sameRow(r, o)) other++;
  });
  return [[moved, "moved"], [turned, "turned"], [removed, "removed"], [added, "added"], [other, "changed in another way"]].filter(([n]) => n).map(([n, w]) => `${n} object${n > 1 ? "s" : ""} ${w}`);
}

/* ---------------- save, restore, new maps, sharing ---------------- */
const defaultOverrideName = () => `${st.mission.table} ${st.mission.name.replace(/[^\w\- !]+/g, "").trim()}.table`;
const rowsOut = () => st.rows.map((r, i) => (i === 0 ? r : [r[0], 0, r[2], r[3], r[4], r[5], r[6]]));
async function save() {
  if (!st.mission) return;
  try {
    if (st.mission.kind === "package") return await savePackage();
    const name = st.override ?? defaultOverrideName(), fs = fsx();
    await keepVersion(st.override && `Replace/${st.override}`, "before save");
    await fs.write(`Replace/${name}`, writeTable(st.header, st.mission.table, rowsOut(), COLS));
    const settings = settingsOut(), json = settingsPath(`Replace/${name}`);
    if (Object.keys(settings).length) await fs.write(json, new TextEncoder().encode(JSON.stringify(settings, null, 2) + "\n"));
    else if (await fs.read(json)) await fs.remove(json);
    st.override = name; st.dirty = false; modBadge(); list(); banner(); history();
    if (fs.downloaded) status(`Downloaded ${name}. Put it in GNome Data\\Maps\\Replace; the game uses it when the mission starts. Restore original = delete that file.`, "good");
    else status(`Saved. ${st.mission.net ? "Host a network game on this map to play it" : "Start the mission to play it (a running mission moves the objects now)"}. Restore original any time.`, "good");
  } catch (e) { status(`Not saved: ${e.message}`, "bad"); }
}
async function savePackage() {
  const p = st.mission.pkg, m = p.meta, fs = fsx();
  m.version = p.fresh ? (m.version || "1.0.0") : bump(m.version);
  m.corners = [st.mission.bounds.x0, st.mission.bounds.x1, st.mission.bounds.z0, st.mission.bounds.z1];
  delete m.look; delete m.units; Object.assign(m, settingsOut());
  if (!p.fresh) await keepVersion(`${p.dir}/map.table`, `v${m.version}`);
  await fs.write(`${p.dir}/map.table`, writeTable(st.header, st.mission.table, rowsOut(), COLS));
  await fs.write(`${p.dir}/map.json`, new TextEncoder().encode(JSON.stringify(m, null, 2) + "\n"));
  const png = await thumbnail(); if (png) await fs.write(`${p.dir}/thumbnail.png`, png);
  p.fresh = false; st.dirty = false;
  await fillMaps(); $("#mission").value = st.mission.value;
  modBadge(); history();
  status(fs.downloaded ? `Downloaded the files: put them in a folder GNome Data\\Maps\\${p.dir}.` : `Saved "${m.name}". It is in the ${st.mission.net} map list when you host a network game. Friends need it too: Share it.`, "good");
}
const bump = (v) => { const p = String(v || "1.0.0").split("."); p[2] = String((Number(p[2]) || 0) + 1); return p.slice(0, 3).join("."); };
async function thumbnail() {
  const keep = { ...view.cam }, b = st.mission.bounds;
  Object.assign(view.cam, { mode: "top", cx: (b.x0 + b.x1) / 2, cz: (b.z0 + b.z1) / 2, scale: Math.min(view.canvas.clientWidth / (b.x1 - b.x0), view.canvas.clientHeight / (b.z1 - b.z0)) });
  const sel = st.sel, multi = st.multi; st.sel = -1; st.multi = new Set();
  draw();
  const c = document.createElement("canvas"); c.width = c.height = 256;
  const g = c.getContext("2d"), W = view.canvas.width, H = view.canvas.height, s = Math.min(W, H);
  g.drawImage(view.canvas, (W - s) / 2, (H - s) / 2, s, s, 0, 0, 256, 256);
  Object.assign(view.cam, keep); st.sel = sel; st.multi = multi; draw();
  const blob = await new Promise((ok) => c.toBlob(ok, "image/png"));
  return blob ? new Uint8Array(await blob.arrayBuffer()) : null;
}
async function revert() {
  if (st.mission.kind !== "shipped" || !st.override) return;
  const saved = parseTable(await fsx().read(`Replace/${st.override}`) ?? new Uint8Array(0));
  const lost = changesSummary(tableRows(saved));
  if (st.dirty) lost.push("and your changes that are not saved yet");
  const ok = await ask(`Restore ${st.mission.name}?`, `<p>The map goes back to exactly how the game ships it. These changes go:</p><ul class="loss">${(lost.length ? lost : ["nothing (your saved file matches the original)"]).map((t) => `<li>${esc(t)}</li>`).join("")}</ul><p class="hint">${fsx().writable ? "Your version is kept in History, so you can bring it back." : "This page cannot delete files it only read: you will be told which file to delete."}</p>`, "Restore original");
  if (!ok) return;
  await keepVersion(`Replace/${st.override}`, "before restore");
  const name = st.override;
  await fsx().remove(`Replace/${name}`);
  if (await fsx().read(settingsPath(`Replace/${name}`))) await fsx().remove(settingsPath(`Replace/${name}`));
  st.dirty = false;
  if (fsx().removedByHand) { await ask("One more step", `<p>Delete <b>GNome Data\\Maps\\Replace\\${esc(name)}</b> yourself (or use the launcher: Mods &gt; Map mods &gt; Restore original). Then the original is back.</p>`, "OK", null); }
  await loadShipped(st.mission.table);
  status(`${st.mission.name} is back to the original. Start it to play it.`, "good");
}
async function saveAsNew() { await newMapDialog(st.mission.net ? st.mission.mission : null, true); }
async function newMapDialog(base = null, fromCurrent = false) {
  if (!st.data) return;
  const nets = Object.entries(NET).filter(([n]) => st.missions.some((m) => m.mission === Number(n)));
  const b0 = base ?? Number(nets[0][0]);
  $("#dialogBody").innerHTML = `<h3>${fromCurrent ? "Save as a new map" : "New map"}</h3>
    <p class="hint">A new map is yours: it shows in the network game's map list next to the game's own, and the game's maps stay as they are. It plays by the rules of the map it starts from (goals, teams, time) with your layout.</p>
    <label>Name <input id="nName" maxlength="40" value="${fromCurrent ? `My ${esc(NET[b0][0])}` : "My map"}"></label>
    <label>About it <input id="nDesc" maxlength="200" placeholder="One line players see when they pick it"></label>
    <label>Start from <select id="nBase">${nets.map(([n, [name, mode]]) => `<option value="${n}" ${Number(n) === b0 ? "selected" : ""}>${esc(name)} (${mode})</option>`).join("")}</select></label>
    <label>Begin with <select id="nStart"><option value="copy">${fromCurrent ? "this map as it is now" : "that map's layout"}</option><option value="clear">its layout with the scenery cleared (keeps buildings, units, start points)</option></select></label>
    <label>Author <input id="nAuth" maxlength="40"></label>
    <div class="buttons"><button id="nNo">Cancel</button><button id="nYes" class="primary">Create</button></div>`;
  $("#dialog").hidden = false;
  $("#nName").select();
  $("#nNo").onclick = () => ($("#dialog").hidden = true);
  $("#nYes").onclick = async () => {
    const name = $("#nName").value.trim() || "My map", baseNo = Number($("#nBase").value), clear = $("#nStart").value === "clear";
    let dir = Pack.slug(name), n = 2; const taken = new Set((await fsx().list("")).map((f) => f.name.toLowerCase()));
    while (taken.has(dir)) dir = `${Pack.slug(name)}-${n++}`;
    const bm = st.missions.find((m) => m.mission === baseNo);
    let rows = tableRows(await st.data.table(bm.table)).map((r) => [...r]);
    if (fromCurrent && st.mission.mission === baseNo) rows = st.rows.map((r) => [...r]);
    if (clear) rows.forEach((r, i) => { const c = st.catalog[r[0]]; if (i > 1 && c && SCENERY.has(c.cls)) r[6] = 1; });
    const meta = { format: 1, name, description: $("#nDesc").value.trim(), author: $("#nAuth").value.trim(), base: baseNo, env: bm.env, corners: [bm.bounds.x0, bm.bounds.x1, bm.bounds.z0, bm.bounds.z1], version: "1.0.0" };
    if (fromCurrent && st.mission.mission === baseNo) Object.assign(meta, settingsOut());    // its look and units' orders too
    $("#dialog").hidden = true;
    st.dirty = false;
    await loadPackage(dir, { dir, meta, rows });
    banner();
    status(`"${name}" is ready to edit. Press Save new map to keep it.`, "good");
  };
}
async function share() {
  if (st.dirty || st.mission.pkg.fresh) { status("Save the map first, then share it.", "bad"); return; }
  const p = st.mission.pkg, fs = fsx();
  const files = [];
  for (const n of ["map.json", "map.table", "thumbnail.png"]) { const b = await fs.read(`${p.dir}/${n}`); if (b) files.push({ name: n, bytes: b }); }
  const z = Pack.zip(files), sha = await Pack.sha256(z), id = p.dir, ver = p.meta.version || "1.0.0";
  const entry = Pack.indexEntry(p.meta, id, sha, z.length);
  $("#dialogBody").innerHTML = `<h3>Share "${esc(p.meta.name)}"</h3>
    <p>Friends who play it with you need the same map (the game checks: a different version shows as a missing map). Two ways:</p>
    <p><b>Send the zip.</b> They unzip it into <b>GNome Data\\Maps\\${esc(id)}</b>.</p>
    <p><b>Through the Mod browser.</b> Attach the zip to a GitHub release and add this entry to the mod index (MODDING.md, Sharing through the Mod browser). Then anyone installs it from the launcher: Mods &gt; Mod browser.</p>
    <pre id="entry">${esc(JSON.stringify(entry, null, 2))}</pre>
    <p class="hint">SHA-256 ${sha} &middot; ${z.length.toLocaleString()} bytes</p>
    <div class="buttons"><button id="sCopy">Copy the entry</button><button id="sClose">Close</button><button id="sZip" class="primary">Download ${esc(id)}-${esc(ver)}.zip</button></div>`;
  $("#dialog").hidden = false;
  $("#sZip").onclick = () => download(`${id}-${ver}.zip`, z, "application/zip");
  $("#sCopy").onclick = () => navigator.clipboard?.writeText($("#entry").textContent).then(() => status("Copied the index entry.", "good"));
  $("#sClose").onclick = () => ($("#dialog").hidden = true);
}
async function play() {
  const m = st.mission;
  const where = m.kind === "package" ? `GNome Data\\Maps\\${esc(m.pkg.dir)}` : "GNome Data\\Maps\\Replace";
  const steps = m.net
    ? `<ol><li>Start G-Nome from the launcher (<b>Play</b>).</li><li>In the game: <b>NETWORK</b> &gt; <b>HOST</b>, pick the connection, enter your name.</li><li>Click <b>${m.net === "deathmatch" ? "DEATHMATCH" : "COOPERATIVE"}</b> and choose <b>${esc(m.name)}</b> in the map list, then <b>DONE</b>.</li><li>When everyone shows GO, click <b>LAUNCH</b>.</li></ol>
       <p>${m.kind === "package" ? "Everyone who joins needs this map (Share it). Someone without it, or with an older version, sees <b>Missing map</b> in their list and is told what to do." : "Players who join without your change play the original layout. For a map you can share, use Save as new map."}</p>`
    : `<ol><li>Start G-Nome from the launcher (<b>Play</b>).</li><li>In the game: <b>GAME</b> &gt; <b>NEW</b> &gt; <b>MISSION</b> and pick <b>${esc(m.name)}</b>.</li></ol><p>If the mission is already running, a save moves objects at once; added objects appear when it starts again.</p>`;
  await ask(`Play ${m.name}`, `${st.dirty ? "<p><b>Save first</b>: the game reads what is saved.</p>" : ""}${steps}<p class="hint">Saved in ${where}. The launcher's Mods &gt; Map mods lists every map you changed, turns one off or restores it.</p>`, "Got it", null);
}

/* ---------------- first run ---------------- */
const coach = {
  steps: [
    ["#openFolder", "1 of 3", "Open your game folder", "Click <b>Open game files</b> and choose the <b>GNome Data</b> folder next to GNome.exe. Nothing is uploaded: the page reads your files where they are.", "open"],
    ["#mission", "2 of 3", "Pick a map", "Every campaign mission and multiplayer map is here. Or click <b>New map</b> to make your own multiplayer map.", "pick"],
    ["#view", "3 of 3", "Try moving something", "Drag any object on the map. Nothing changes in the game until you <b>Save</b>, and <b>Restore original</b> always brings the map back.", "edit"],
  ],
  i: -1,
  start() { if (localStorage.getItem("gnome-map-coach") === "done") return; this.go(0); },
  go(i) {
    document.querySelectorAll(".glow").forEach((e) => e.classList.remove("glow"));
    this.i = i; const el = $("#coach");
    if (i < 0 || i >= this.steps.length) { el.hidden = true; if (i >= this.steps.length) localStorage.setItem("gnome-map-coach", "done"); return; }
    const [sel, n, title, text] = this.steps[i], t = $(sel), r = t.getBoundingClientRect();
    t.classList.add("glow");
    el.innerHTML = `<div class="step">${n}</div><b>${title}</b><p style="margin:6px 0 0">${text}</p><div class="buttons"><button class="link" id="cSkip">Skip the tour</button>${i ? `<button id="cNext">${i === this.steps.length - 1 ? "Done" : "Next"}</button>` : ""}</div>`;
    el.hidden = false;
    const top = sel === "#view" ? r.top + 60 : r.bottom + 10, left = Math.max(8, Math.min(innerWidth - 320, sel === "#view" ? r.left + 60 : r.left));
    el.style.top = `${top}px`; el.style.left = `${left}px`;
    $("#cSkip").onclick = () => this.go(this.steps.length);
    if ($("#cNext")) $("#cNext").onclick = () => this.go(i + 1);
  },
  after(what) { if (this.i >= 0 && this.i < this.steps.length && this.steps[this.i][4] === what) this.go(this.i + 1); else if (what === "open" && this.i === 0) this.go(1); },
};

/* ---------------- input ---------------- */
function bind() {
  const cv = $("#view");
  cv.tabIndex = 0;                                                   // keys move the camera while the map has focus
  cv.addEventListener("contextmenu", (e) => e.preventDefault());
  cv.addEventListener("mousedown", (e) => { if (e.button === 1) e.preventDefault(); });   // no autoscroll on middle-drag
  cv.addEventListener("pointerdown", async (e) => {
    if (!st.mission) return;
    cv.focus({ preventScroll: true });
    cv.setPointerCapture(e.pointerId);
    const px = e.offsetX, py = e.offsetY;
    if (e.button === 2) { cam.rmb = true; st.drag = { kind: view.cam.mode === "3d" ? "look" : "pan", x: px, y: py, cam: { ...view.cam } }; return; }
    if (e.button === 1 || (e.button === 0 && e.altKey)) { e.preventDefault(); st.drag = { kind: e.button === 0 && view.cam.mode === "3d" ? "orbit" : "pan", x: px, y: py, cam: { ...view.cam } }; return; }
    if (e.button === 0 && st.route > 0) { const g = view.ground(px, py); if (g) await addWaypoint(g[0], g[1]); return; }
    if (e.button === 0 && st.placing >= 0) { const g = view.ground(px, py); if (g) await addAt(st.placing, g[0], g[1]); if (!e.shiftKey) { st.placing = -1; gallery(); } return; }
    if (e.button === 0) {
      const i = pick(px, py), add = e.shiftKey || e.ctrlKey || e.metaKey;
      if (i < 0 && e.shiftKey) { st.drag = { kind: "box", x: px, y: py, x2: px, y2: py }; return; }
      if (!(add && i > 0) && !(i > 0 && isSel(i))) select(i); else if (add) select(i, true);
      if (i > 0 && isSel(i)) { const g = view.ground(px, py); st.drag = { kind: "move", g, start: selection().map((k) => [k, st.rows[k][2], st.rows[k][3]]), moved: false }; }
    }
  });
  cv.addEventListener("pointermove", (e) => {
    const px = e.offsetX, py = e.offsetY, g = st.mission && view.ground(px, py);
    if (g) { st.cursorG = g; $("#cursor").textContent = `x ${Math.round(g[0])}  z ${Math.round(g[1])}`; }
    const d = st.drag;
    if (!d) { if (st.mission) { const h = pick(px, py); if (h !== st.hover) { st.hover = h; drawOverlay(); cv.title = h > 0 ? nameOf(st.rows[h]) : ""; } } return; }
    if (d.kind === "move" && g && d.g) {
      if (!d.moved) { remember(); d.moved = true; }
      const dx = g[0] - d.g[0], dz = g[1] - d.g[1];
      if (d.start.length === 1) { const [k, x, z] = d.start[0]; st.rows[k][2] = snapv(x + dx); st.rows[k][3] = snapv(z + dz); }
      else { const sdx = snapv(dx), sdz = snapv(dz); for (const [k, x, z] of d.start) { st.rows[k][2] = x + sdx; st.rows[k][3] = z + sdz; } }
      draw(); inspectCoords(st.rows[st.sel]);
    } else if (d.kind === "box") { d.x2 = px; d.y2 = py; drawOverlay();
    } else if (d.kind === "pan") {
      if (view.cam.mode === "top") { view.cam.cx = d.cam.cx + (px - d.x) / view.cam.scale; view.cam.cz = d.cam.cz + (py - d.y) / view.cam.scale; }
      else { const a = d.cam.yaw, s = d.cam.dist / 900; view.cam.cx = d.cam.cx - ((px - d.x) * Math.cos(a) - (py - d.y) * Math.sin(a)) * s; view.cam.cz = d.cam.cz + ((px - d.x) * Math.sin(a) + (py - d.y) * Math.cos(a)) * s; }
      draw();
    } else if (d.kind === "look") { look(-e.movementX * 0.0035, e.movementY * 0.0035); draw();
    } else if (d.kind === "orbit") { view.cam.yaw = d.cam.yaw - (px - d.x) * 0.008; view.cam.pitch = Math.max(0.08, Math.min(1.5, d.cam.pitch + (py - d.y) * 0.006)); draw(); }
  });
  const end = (e) => {
    const d = st.drag;
    if (d?.kind === "move" && d.moved) { list(); inspect(); }
    if (d?.kind === "box") {
      const x0 = Math.min(d.x, d.x2), x1 = Math.max(d.x, d.x2), y0 = Math.min(d.y, d.y2), y1 = Math.max(d.y, d.y2);
      st.multi = new Set(); st.rows.forEach((r, i) => { if (i < 1 || r[6]) return; const p = view.project(r[2], 0, r[3]); if (p && p[0] >= x0 && p[0] <= x1 && p[1] >= y0 && p[1] <= y1) st.multi.add(i); });
      st.sel = [...st.multi].pop() ?? -1; refresh();
      if (st.multi.size) status(`${st.multi.size} objects selected.`);
    }
    if (e.button === 2 || e.type === "pointercancel") cam.rmb = false;
    st.drag = null;
  };
  cv.addEventListener("pointerup", end); cv.addEventListener("pointercancel", end);
  cv.addEventListener("dragover", (e) => { if ([...e.dataTransfer.types].includes("text/x-gnome-object")) { e.preventDefault(); e.dataTransfer.dropEffect = "copy"; } });
  cv.addEventListener("drop", async (e) => {
    const row = e.dataTransfer.getData("text/x-gnome-object"); if (row === "" || !st.mission) return;
    e.preventDefault(); e.stopPropagation();
    const r = cv.getBoundingClientRect(), g = view.ground(e.clientX - r.left, e.clientY - r.top);
    if (g) await addAt(Number(row), g[0], g[1]);
  });
  cv.addEventListener("wheel", (e) => {
    e.preventDefault();
    if (!st.mission) return;
    const f = Math.exp(-e.deltaY * 0.0015);
    if (view.cam.mode === "top") {
      const before = view.ground(e.offsetX, e.offsetY); view.cam.scale = Math.max(0.004, Math.min(2, view.cam.scale * f)); view.matrix();
      const after = view.ground(e.offsetX, e.offsetY); if (before && after) { view.cam.cx += before[0] - after[0]; view.cam.cz += before[1] - after[1]; }
    } else if (cam.rmb) { cam.speed = Math.max(200, Math.min(40000, cam.speed * f)); status(`Fly speed ${Math.round(cam.speed)} units/s`);
    } else {
      const { o, d } = view.ray(e.offsetX, e.offsetY), eye = eyeOf();
      const t = d[1] < -1e-3 ? Math.min((0 - o[1]) / d[1], 60000) : view.cam.dist;
      const step = (1 - 1 / f) * Math.max(t, 300) * 0.6;
      moveBy(d[0] * step, d[1] * step, d[2] * step, eye);
    }
    draw();
  }, { passive: false });
  const typing = (t) => t && (t.tagName === "INPUT" || t.tagName === "SELECT" || t.tagName === "TEXTAREA" || t.isContentEditable);
  window.addEventListener("keydown", (e) => {
    if (typing(e.target) || !$("#dialog").hidden) return;
    const k = e.code;
    if (MOVE_KEYS.has(k) && st.mission && (cam.rmb || e.target === cv || e.target === document.body) && !e.ctrlKey && !e.metaKey && !e.altKey) {
      if (!((k === "KeyQ" || k === "KeyE") && !cam.rmb)) { e.preventDefault(); cam.keys.add(k); kick(); return; }
    }
    if (cam.rmb && (k === "ControlLeft" || k === "ControlRight")) { e.preventDefault(); cam.keys.add(k); kick(); return; }
    if (e.key === "Shift") cam.keys.add("Shift");
    const ctrl = e.ctrlKey || e.metaKey, key = e.key.toLowerCase();
    if (ctrl && key === "s") { e.preventDefault(); save(); }
    else if (ctrl && key === "z") { e.preventDefault(); e.shiftKey ? redo() : undo(); }
    else if (ctrl && key === "y") { e.preventDefault(); redo(); }
    else if (ctrl && key === "c" && (e.target === cv || e.target === document.body)) { e.preventDefault(); copy(); }
    else if (ctrl && key === "v" && (e.target === cv || e.target === document.body)) { e.preventDefault(); paste(); }
    else if (ctrl || e.altKey) return;
    else if (e.key === "?") help();
    else if (key === "f") frame();
    else if (key === "r") rotate(e.shiftKey ? -9000 : 9000);
    else if (key === "q") rotate(-1500);
    else if (key === "e") rotate(1500);
    else if (e.key === "Delete" || e.key === "Backspace") toggleDelete();
    else if (e.key === "Escape") { if (!$("#help").hidden) help(false); else if (st.route > 0) { st.route = -1; inspect(); status(""); } else { st.placing = -1; gallery(); select(-1); } }
    else if (e.key === "Tab" && (e.target === cv || e.target === document.body)) { e.preventDefault(); setMode(view.cam.mode === "top" ? "3d" : "top"); }
  });
  window.addEventListener("keyup", (e) => { cam.keys.delete(e.code); if (e.key === "Shift") cam.keys.delete("Shift"); });
  window.addEventListener("blur", () => { cam.keys.clear(); cam.rmb = false; });
  $("#helpBtn").onclick = () => help();
  $("#help").onclick = () => help(false);
  $("#helpAdd").onclick = () => ask("Adding objects", "<p>Drag a picture from the gallery onto the map, or click it and then click the map (hold <b>Shift</b> to place several). Hover a picture to see it turn.</p><p>Use the buttons to show one kind (vehicles, buildings, terrain, trees, items) and the search box to find one by name. Pieces made for another environment are faded: their colours come out wrong on this map. Terrain pieces (ridges, rivers, mesas) turn in quarter turns so they join up.</p><p class=\"hint\">Added objects appear when the mission starts; moves show at once in a running single-player mission.</p>", "OK", null);
  $("#mission").onchange = (e) => { coach.after("pick"); choose(e.target.value); };
  $("#save").onclick = save; $("#revert").onclick = revert; $("#saveNew").onclick = saveAsNew; $("#newMap").onclick = () => newMapDialog(); $("#play").onclick = play;
  $("#mtop").onclick = () => setMode("top"); $("#m3d").onclick = () => setMode("3d");
  $("#snap").onchange = (e) => { st.snap = Number(e.target.value); };
  $("#search").oninput = gallery;
  const tryOpen = async (make) => { try { await open(await make()); } catch (e) { if (e.name !== "AbortError") { status(e.message, "bad"); console.error(e); } } };
  $("#openFolder").onclick = () => {
    if (window.showDirectoryPicker) tryOpen(async () => dirSource(await window.showDirectoryPicker({ id: "gnome-data", mode: "readwrite" })));
    else $("#pickDir").click();                                       // Firefox, Safari: read only, saves download
  };
  $("#pickDir").onchange = (e) => {
    const fs = [...e.target.files]; e.target.value = "";
    if (fs.length) tryOpen(async () => filesSource(fs.map((f) => ({ path: f.webkitRelativePath || f.name, file: f })), fs[0].webkitRelativePath.split("/")[0] || "files"));
  };
  document.addEventListener("dragover", (e) => { if ([...e.dataTransfer.types].includes("Files")) { e.preventDefault(); document.body.classList.add("drop"); } });
  document.addEventListener("dragleave", (e) => { if (!e.relatedTarget) document.body.classList.remove("drop"); });
  document.addEventListener("drop", async (e) => {
    if (![...e.dataTransfer.types].includes("Files")) return;
    e.preventDefault(); document.body.classList.remove("drop");
    const items = [...e.dataTransfer.items];                       // read synchronously: the list empties after the event
    const pending = dropSource(items);
    if (st.dirty && !(await ask("Open other files?", "<p>Your changes to this map are not saved yet.</p>", "Discard changes"))) return;
    st.dirty = false;
    tryOpen(() => pending);
  });
  window.addEventListener("resize", draw);
  window.addEventListener("beforeunload", (e) => { if (st.dirty) e.preventDefault(); });
}
/* ---------------- camera: fly (3D) and pan (top) ---------------- */
// view.cam is an orbit camera (a target point, yaw, pitch, distance); flying moves the target and the eye
// together and looking turns about the eye. Movement runs on requestAnimationFrame with the frame's real
// time, so speed is the same at any frame rate.
const MOVE_KEYS = new Set(["KeyW", "KeyA", "KeyS", "KeyD", "KeyQ", "KeyE", "Space", "ArrowUp", "ArrowDown", "ArrowLeft", "ArrowRight"]);
const cam = { keys: new Set(), rmb: false, speed: 3000, last: 0, running: false };
function eyeOf() {
  const c = view.cam, cp = Math.cos(c.pitch);
  return [c.cx + Math.sin(c.yaw) * cp * c.dist, c.ty + Math.sin(c.pitch) * c.dist, c.cz + Math.cos(c.yaw) * cp * c.dist];
}
function moveBy(dx, dy, dz, eye = eyeOf()) {
  const c = view.cam, ny = Math.max(25, eye[1] + dy);                 // never below the ground
  c.cx += dx; c.cz += dz; c.ty += ny - eye[1];
}
function look(dyaw, dpitch) {                                         // turn about the eye
  const c = view.cam, eye = eyeOf();
  c.yaw += dyaw; c.pitch = Math.max(-1.2, Math.min(1.5, c.pitch + dpitch));
  const cp = Math.cos(c.pitch);
  c.cx = eye[0] - Math.sin(c.yaw) * cp * c.dist; c.ty = eye[1] - Math.sin(c.pitch) * c.dist; c.cz = eye[2] - Math.cos(c.yaw) * cp * c.dist;
}
function kick() { if (!cam.running) { cam.running = true; cam.last = performance.now(); requestAnimationFrame(tick); } }
function tick(now) {
  const dt = Math.min(0.1, (now - cam.last) / 1000); cam.last = now;
  const k = cam.keys, on = (...c) => c.some((x) => k.has(x));
  const fwd = on("KeyW", "ArrowUp") - on("KeyS", "ArrowDown"), right = on("KeyD", "ArrowRight") - on("KeyA", "ArrowLeft");
  const up = cam.rmb ? on("KeyE", "Space") - on("KeyQ", "ControlLeft", "ControlRight") : 0;
  const fast = k.has("Shift") ? 3 : 1;
  if (!st.mission || (!fwd && !right && !up)) { cam.running = false; return; }
  const c = view.cam;
  if (c.mode === "top") {                                            // screen-relative: same pixels per second at any zoom
    const v = (700 / c.scale) * fast * dt;
    c.cz += fwd * v; c.cx -= right * v;                               // +Z is up the screen, +X to the left
  } else {
    const v = cam.speed * fast * dt, sy = Math.sin(c.yaw), cy = Math.cos(c.yaw), sp = Math.sin(c.pitch), cp = Math.cos(c.pitch);
    const f = cam.rmb ? [-sy * cp, -sp, -cy * cp] : [-sy, 0, -cy], r = [cy, 0, -sy];
    moveBy((f[0] * fwd + r[0] * right) * v, (f[1] * fwd + up) * v, (f[2] * fwd + r[2] * right) * v);
  }
  draw();
  requestAnimationFrame(tick);
}
function frame() {                                                    // F: the selection fills the view
  const s = selection(); if (!s.length) return;
  let x0 = Infinity, x1 = -Infinity, z0 = Infinity, z1 = -Infinity, y1 = 0;
  for (const i of s) { const r = st.rows[i], b = boxOf(r); x0 = Math.min(x0, r[2] + b.min[0]); x1 = Math.max(x1, r[2] + b.max[0]); z0 = Math.min(z0, r[3] + b.min[2]); z1 = Math.max(z1, r[3] + b.max[2]); y1 = Math.max(y1, b.max[1]); }
  const size = Math.max(300, x1 - x0, z1 - z0, y1), c = view.cam;
  c.cx = (x0 + x1) / 2; c.cz = (z0 + z1) / 2; c.ty = y1 / 2;
  if (c.mode === "top") c.scale = Math.min(2, Math.min(view.canvas.clientWidth, view.canvas.clientHeight) * 0.4 / size);
  else c.dist = size * 2.2;
  draw();
}
function help(showIt) { const h = $("#help"); h.hidden = showIt === undefined ? !h.hidden : !showIt; }
function inspectCoords(r) { const fx = $("#fx"), fz = $("#fz"); if (r && fx) fx.value = r[2]; if (r && fz) fz.value = r[3]; }
function setMode(m) {
  if (m === "3d" && view.cam.mode === "top") { const r = st.rows[st.sel]; if (r) { view.cam.cx = r[2]; view.cam.cz = r[3]; view.cam.dist = 3000; } }
  view.cam.mode = m; $("#mtop").classList.toggle("on", m === "top"); $("#m3d").classList.toggle("on", m === "3d"); draw();
}

/* ---------------- start ---------------- */
async function main() {
  view = new View3D($("#view")); overlay = $("#overlay"); octx = overlay.getContext("2d");
  bind();
  // tests and the launcher
  window.mapEditor = { st, view, open, setLook, setUnit, addWaypoint, settingsOut, filesSource, save, select, setMode, draw, choose, addAt, rotate, toggleDelete, undo, revert, newMapDialog, share, history, copy, paste, coach, gallery, frameMap };
  const q = new URLSearchParams(location.search);
  if (q.get("data")) {
    try { await open(urlSource(q.get("data"), q.get("save"))); }
    catch (e) { status(e.message, "bad"); console.error(e); }
  } else { status("Open your G-Nome files to start: the \"GNome Data\" folder next to GNome.exe."); if (!q.has("nocoach")) coach.start(); }
}
main();
})();
