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
// Text frames are ignored.
import { DurableObject } from "cloudflare:workers";

const CLOSE = 3, PING = 6;
const MAX_FRAME = 65536, MAX_PEERS = 15;

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname === "/health") return new Response("g-nome relay 1\n");
    const m = url.pathname.match(/^\/room\/([A-Z2-9]{6,12})\/(host|join)$/);
    if (!m) return new Response("not found\n", { status: 404 });
    if (request.headers.get("Upgrade") !== "websocket") return new Response("expected a WebSocket\n", { status: 426 });
    return env.ROOMS.get(env.ROOMS.idFromName(m[1])).fetch(request);
  },
};

export class Room extends DurableObject {
  async fetch(request) {
    const host = request.url.endsWith("/host");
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
    server.serializeAttachment({ host, peer });
    return new Response(null, { status: 101, webSocket: client });
  }

  async webSocketMessage(ws, message) {
    if (typeof message === "string") return;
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

  async webSocketClose(ws) { this.gone(ws); }
  async webSocketError(ws) { this.gone(ws); }

  gone(ws) {
    const me = ws.deserializeAttachment();
    if (!me) return;
    if (me.host) {
      for (const j of this.ctx.getWebSockets("join")) try { j.close(4004, "the host left"); } catch {}
    } else {
      const host = this.ctx.getWebSockets("host")[0];
      if (host) send(host, Uint8Array.of(CLOSE, me.peer));
    }
    try { ws.close(1000, "bye"); } catch {}
  }
}

function send(ws, bytes) { try { ws.send(bytes); } catch {} }
