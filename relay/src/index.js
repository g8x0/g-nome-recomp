// G-Nome's internet relay: lets players behind any router (Starlink, phone internet, carrier-grade
// NAT) play without port forwarding or VPN software. Every game connects OUT to this Worker over a
// WebSocket, and one Durable Object per game code passes frames between the host and its joiners.
// It sees only G-Nome's DirectPlay bytes; it keeps nothing and logs nothing about players.
//
// Frames are binary. Joiner <-> relay: [type][payload]. Host <-> relay: [type][peer][payload],
// where peer (1-15) names the joiner. Types (native/online.c):
//   1 OPEN   the joiner's game connected      4 QUERY   a "looking for games" question
//   2 DATA   game bytes                       5 ANSWER  the host game's answer to it
//   3 CLOSE  that connection ended            6 PING    keeps idle connections open (dropped here)
//
// Public game list (the launcher's Tools > Browse public games). Only a game that is hosting through
// this relay can be listed, and only by its host: the host's game sends a TEXT frame on its own room
// WebSocket, {"t":"list", name, map, mode, state, players, max, version, password}, at most every
// 5 s and at least every 30 s while it wants to be listed ({"t":"unlist"} takes it off). The relay
// answers {"t":"listed","id":...}. One Lobby Durable Object keeps the list in memory: an entry goes
// when the host's WebSocket closes or 90 s after its last update. The list never holds an address:
// players see a name, map, mode, player count, version and whether a password is needed. The game
// code itself is handed out only by POST /lobby/<id>/join (with the password, if there is one).
//   GET  /lobby               {"games":[{id,name,map,mode,state,players,max,version,password,age}]}
//   POST /lobby/<id>/join     body {"password":"..."} -> {"code":"K7Q2MX"} | 403 | 404 | 429
//   GET  /game/<id>           a small web page about one listed game (a link players can share)
// Abuse limits: names and maps are cut to 32 characters with control and direction characters
// removed, 300 listed games at most, 60 list reads and 10 join attempts a minute per address
// (counted in memory, never stored), and a listing update only from a live host connection.
import { DurableObject } from "cloudflare:workers";

const CLOSE = 3, PING = 6;
const MAX_FRAME = 65536, MAX_PEERS = 15;
const LIST_TTL = 90_000, LIST_GAP = 5_000, MAX_LISTED = 300, MAX_TEXT = 1024;
const READS_PER_MIN = 60, JOINS_PER_MIN = 10;
const MODES = new Set(["deathmatch", "team", "coop", "koth"]);
const JSON_HEADERS = { "content-type": "application/json; charset=utf-8", "cache-control": "no-store", "access-control-allow-origin": "*" };

const lobby = (env) => env.LOBBY.get(env.LOBBY.idFromName("public"));
const json = (body, status = 200) => new Response(JSON.stringify(body), { status, headers: JSON_HEADERS });

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname === "/health") return new Response("g-nome relay 2\n");
    const ip = request.headers.get("CF-Connecting-IP") || "local";
    if (url.pathname === "/lobby" && request.method === "GET") {
      const r = await lobby(env).list(ip);
      return r.error ? json({ error: r.error }, r.status) : json(r);
    }
    let m = url.pathname.match(/^\/lobby\/([a-z0-9]{12})\/join$/);
    if (m && request.method === "POST") {
      let body = {};
      try { body = JSON.parse((await request.text()).slice(0, 512) || "{}"); } catch { return json({ error: "bad request" }, 400); }
      const r = await lobby(env).join(m[1], typeof body.password === "string" ? body.password : "", ip);
      return r.error ? json({ error: r.error }, r.status) : json(r);
    }
    m = url.pathname.match(/^\/game\/([a-z0-9]{12})$/);
    if (m && request.method === "GET") return gamePage(await lobby(env).get(m[1], ip));
    m = url.pathname.match(/^\/room\/([A-Z2-9]{6,12})\/(host|join)$/);
    if (!m) return new Response("not found\n", { status: 404 });
    if (request.headers.get("Upgrade") !== "websocket") return new Response("expected a WebSocket\n", { status: 426 });
    return env.ROOMS.get(env.ROOMS.idFromName(m[1])).fetch(request);
  },
};

export class Room extends DurableObject {
  async fetch(request) {
    const host = request.url.endsWith("/host");
    const code = new URL(request.url).pathname.split("/")[2];
    const hosts = this.ctx.getWebSockets("host");
    let peer = 0;
    if (host) {
      if (hosts.length) return new Response("that code is already hosting a game\n", { status: 409 });
    } else {
      if (!hosts.length) return new Response("no game is hosted with that code\n", { status: 404 });
      const used = new Set(this.ctx.getWebSockets("join").map((w) => w.deserializeAttachment()?.peer));
      for (peer = 1; used.has(peer); peer++);
      if (peer > MAX_PEERS) return new Response("that game is full\n", { status: 403 });
    }
    const [client, server] = Object.values(new WebSocketPair());
    this.ctx.acceptWebSocket(server, host ? ["host"] : ["join", "p" + peer]);
    server.serializeAttachment({ host, peer, code, listedAt: 0 });
    return new Response(null, { status: 101, webSocket: client });
  }

  async webSocketMessage(ws, message) {
    if (typeof message === "string") return this.text(ws, message);
    const data = new Uint8Array(message);
    if (!data.length || data.length > MAX_FRAME || data[0] === PING) return;
    const me = ws.deserializeAttachment();
    if (me.host) {
      if (data.length < 2) return;
      const target = this.ctx.getWebSockets("p" + data[1])[0];
      if (!target) { if (data[0] !== CLOSE) send(ws, Uint8Array.of(CLOSE, data[1])); return; }
      const out = new Uint8Array(data.length - 1);
      out[0] = data[0]; out.set(data.subarray(2), 1);
      send(target, out);
    } else {
      const host = this.ctx.getWebSockets("host")[0];
      if (!host) { ws.close(4004, "the host left"); return; }
      const out = new Uint8Array(data.length + 1);
      out[0] = data[0]; out[1] = me.peer; out.set(data.subarray(1), 2);
      send(host, out);
    }
  }

  /* Text frames: the host's public listing. Anything else (joiners, bad JSON, too often) is dropped. */
  async text(ws, message) {
    const me = ws.deserializeAttachment();
    if (!me?.host || !me.code || message.length > MAX_TEXT) return;
    let msg; try { msg = JSON.parse(message); } catch { return; }
    if (msg?.t === "unlist") { me.listedAt = 0; ws.serializeAttachment(me); await lobby(this.env).remove(me.code); return; }
    if (msg?.t !== "list") return;
    const now = Date.now();
    if (now - me.listedAt < LIST_GAP) return;
    me.listedAt = now; ws.serializeAttachment(me);
    const r = await lobby(this.env).put(me.code, msg);
    try { ws.send(JSON.stringify(r.error ? { t: "list-error", why: r.error } : { t: "listed", id: r.id, ttl: LIST_TTL / 1000 })); } catch {}
  }

  async webSocketClose(ws) { await this.gone(ws); }
  async webSocketError(ws) { await this.gone(ws); }

  async gone(ws) {
    const me = ws.deserializeAttachment();
    if (!me) return;
    if (me.host) {
      for (const j of this.ctx.getWebSockets("join")) try { j.close(4004, "the host left"); } catch {}
      if (me.listedAt) try { await lobby(this.env).remove(me.code); } catch {}
    } else {
      const host = this.ctx.getWebSockets("host")[0];
      if (host) send(host, Uint8Array.of(CLOSE, me.peer));
    }
    try { ws.close(1000, "bye"); } catch {}
  }
}

/* The public list. Kept in memory and in this object's storage, because Cloudflare unloads an object
   that has had no request for a while (the local runtime did within a minute). Storage is written when
   a game's details change and at most every 45 s otherwise (a host updates every 30 s), so an idle
   unload costs nothing and the TTL still holds. Listing ids are an HMAC of the code with a secret kept
   here too, so a game keeps its id and the id says nothing about the code. */
export class Lobby extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.games = new Map();   // code -> entry
    this.ids = new Map();     // id -> code
    this.hits = new Map();    // "r:"/"j:" + address -> { n, start }
    this.key = null;
    ctx.blockConcurrencyWhile(async () => {
      for (const g of (await ctx.storage.list({ prefix: "g:" })).values()) { this.games.set(g.code, g); this.ids.set(g.id, g.code); }
    });
  }

  async idFor(code) {
    if (!this.key) {
      let secret = await this.ctx.storage.get("secret");
      if (!secret) { secret = [...crypto.getRandomValues(new Uint8Array(32))]; await this.ctx.storage.put("secret", secret); }
      this.key = await crypto.subtle.importKey("raw", new Uint8Array(secret), { name: "HMAC", hash: "SHA-256" }, false, ["sign"]);
    }
    const mac = new Uint8Array(await crypto.subtle.sign("HMAC", this.key, new TextEncoder().encode(code)));
    return [...mac.slice(0, 12)].map((b) => "abcdefghijklmnopqrstuvwxyz234567"[b & 31]).join("");
  }

  limited(kind, ip, max) {
    const now = Date.now(), k = kind + ip;
    if (this.hits.size > 20000) for (const [key, v] of this.hits) if (now - v.start > 60_000) this.hits.delete(key);
    let h = this.hits.get(k);
    if (!h || now - h.start > 60_000) { h = { n: 0, start: now }; this.hits.set(k, h); }
    return ++h.n > max;
  }

  sweep() {
    const now = Date.now();
    for (const [code, g] of this.games) if (now - g.at > LIST_TTL) { this.games.delete(code); this.ids.delete(g.id); this.ctx.storage.delete("g:" + code); }
  }

  async put(code, msg) {
    this.sweep();
    const old = this.games.get(code);
    if (!old && this.games.size >= MAX_LISTED) return { error: "the public list is full; play by code" };
    const version = String(msg.version ?? "");
    if (!/^[0-9A-Za-z.+-]{1,24}$/.test(version)) return { error: "bad version" };
    const password = typeof msg.password === "string" ? msg.password.slice(0, 64) : "";
    const id = old?.id ?? await this.idFor(code);
    let pw = null;
    if (password) {
      const salt = old?.pw?.salt ?? [...crypto.getRandomValues(new Uint8Array(16))].join(".");
      pw = { salt, hash: await sha256(salt + "\n" + password) };
    }
    const g = {
      id, code, version, pw,
      name: clean(msg.name, 32) || "G-Nome game",
      map: clean(msg.map, 32),
      mode: MODES.has(msg.mode) ? msg.mode : "",
      state: msg.state === "playing" ? "playing" : "lobby",
      max: clampInt(msg.max ?? 8, 1, 16),
      players: 0,
      since: old?.since ?? Date.now(),
      at: Date.now(),
    };
    g.players = Math.min(clampInt(msg.players, 0, 16), g.max);
    const same = old && ["name", "map", "mode", "state", "players", "max", "version"].every((k) => old[k] === g[k]) && old.pw?.hash === g.pw?.hash;
    g.savedAt = same && g.at - old.savedAt < 45_000 ? old.savedAt : g.at;
    if (g.savedAt === g.at) await this.ctx.storage.put("g:" + code, g);
    this.games.set(code, g); this.ids.set(id, code);
    return { id };
  }

  async remove(code) {
    const g = this.games.get(code);
    if (g) { this.games.delete(code); this.ids.delete(g.id); await this.ctx.storage.delete("g:" + code); }
    return {};
  }

  pub(g) {
    return { id: g.id, name: g.name, map: g.map, mode: g.mode, state: g.state, players: g.players, max: g.max,
             version: g.version, password: !!g.pw, age: Math.round((Date.now() - g.since) / 1000) };
  }

  async list(ip) {
    if (this.limited("r:", ip, READS_PER_MIN)) return { error: "too many requests; try again in a minute", status: 429 };
    this.sweep();
    const games = [...this.games.values()].map((g) => this.pub(g));
    games.sort((a, b) => (b.players - a.players) || a.name.localeCompare(b.name));
    return { games, ttl: LIST_TTL / 1000 };
  }

  async get(id, ip) {
    if (this.limited("r:", ip, READS_PER_MIN)) return null;
    this.sweep();
    const g = this.games.get(this.ids.get(id));
    return g ? this.pub(g) : null;
  }

  async join(id, password, ip) {
    if (this.limited("j:", ip, JOINS_PER_MIN)) return { error: "too many tries; wait a minute", status: 429 };
    this.sweep();
    const g = this.games.get(this.ids.get(id));
    if (!g) return { error: "that game is no longer listed", status: 404 };
    if (g.pw && (await sha256(g.pw.salt + "\n" + password.slice(0, 64))) !== g.pw.hash) return { error: "wrong password", status: 403 };
    return { code: g.code, version: g.version };
  }
}

function send(ws, bytes) { try { ws.send(bytes); } catch {} }

/* Printable text only: no control, zero-width or bidirectional-override characters; spaces collapsed. */
function clean(value, max) {
  if (typeof value !== "string") return "";
  const s = value.normalize("NFC").replace(/[\u0000-\u001f\u007f-\u009f\u00ad\u200b-\u200f\u2028-\u202e\u2060-\u206f\ufeff\ufff0-\uffff]/g, "")
    .replace(/\s+/g, " ").trim();
  return [...s].slice(0, max).join("").trim();
}

function clampInt(v, lo, hi) { const n = Math.trunc(Number(v)); return Number.isFinite(n) ? Math.min(hi, Math.max(lo, n)) : lo; }

async function sha256(text) {
  const d = new Uint8Array(await crypto.subtle.digest("SHA-256", new TextEncoder().encode(text)));
  return [...d].map((b) => b.toString(16).padStart(2, "0")).join("");
}

const MODE_NAMES = { deathmatch: "Deathmatch", team: "Team deathmatch", coop: "Co-op", koth: "King of the Hill" };
const esc = (s) => String(s).replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c]);

function gamePage(g) {
  const body = g
    ? `<h1>${esc(g.name)}</h1><p>${esc(MODE_NAMES[g.mode] || "Multiplayer")}${g.map ? " on " + esc(g.map) : ""} &middot; ${g.players}/${g.max} players &middot; ${g.state === "playing" ? "match in progress" : "in the lobby"} &middot; G-Nome v${esc(g.version)}${g.password ? " &middot; password" : ""}</p>
       <p>To join: open the G-Nome launcher, <b>Tools &gt; Browse public games</b>, pick this game and press <b>Join</b>.</p>`
    : `<h1>That game is no longer listed</h1><p>It ended, or the host stopped listing it. Open the G-Nome launcher, <b>Tools &gt; Browse public games</b>, to see the games open now.</p>`;
  return new Response(`<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><meta name="robots" content="noindex"><title>G-Nome game</title>
<style>body{font:16px/1.5 system-ui,sans-serif;background:#15191C;color:#F2F1EB;max-width:40rem;margin:3rem auto;padding:0 1rem}h1{color:#D9B96E;font-size:1.6rem}b{color:#fff}a{color:#D9B96E}</style></head>
<body>${body}<p><a href="https://github.com/rages4calm/g-nome-recomp">About G-Nome</a></p></body></html>`,
    { status: g ? 200 : 404, headers: { "content-type": "text/html; charset=utf-8", "cache-control": "no-store", "x-robots-tag": "noindex" } });
}
