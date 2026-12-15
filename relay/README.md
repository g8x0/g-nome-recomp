# G-Nome online relay

A Cloudflare Worker that lets G-Nome players join each other by a 6-letter code, from any connection,
with no port forwarding or VPN. Each game connects out to it over a WebSocket. One Durable Object per
code passes the game's DirectPlay messages between the host and up to 15 joiners. It keeps nothing.

- `src/index.js`: the Worker, the `Room` Durable Object (one per code) and the `Lobby` Durable Object (one, the public
  game list). Frame format and the list's protocol and limits are described at the top.
- The game side is `native/online.c`, and the launcher side is `desktop/Online.cs`.
- It runs on Cloudflare's free plan. If the day's free allowance runs out, games fail until the next day; nothing is charged.

Run it locally for tests: `npx wrangler dev --local --port 8787`, then start the game (or the launcher) with
`GNOME_ONLINE_RELAY=ws://127.0.0.1:8787`. `wrangler dev` keeps its local state in `relay/.wrangler/`, which is
git-ignored: never commit it.

## Public game list (Tools > Browse public games)

A host with *Multiplayer > List my game publicly* on sends its game's details as a text message on its own room
WebSocket; the `Lobby` object keeps them while the host is connected (90 s after its last update at most). The list
holds a name, map, mode, players, version and a password flag; never an address or the code. `GET /lobby` reads it,
`POST /lobby/<id>/join` (with the password, if any) returns the code, `GET /game/<id>` is a small page about one
game. Limits: 300 listed games, names cut to 32 characters, 60 list reads and 10 join tries a minute per address,
updates at most every 5 s and only from the host's own connection.

### Deploying this version (the owner does this, once)

The public game list needs this version of the relay. Until it is deployed, G-Nome 0.1.23's *Tools > Browse public
games* says the list isn't switched on yet; playing by code works either way.


1. In this folder: `npx wrangler login` (opens the browser for the Cloudflare account that owns
   `g-nome-relay`), if this PC isn't logged in yet.
2. `npx wrangler deploy`. The `v2` migration in `wrangler.toml` creates the new `Lobby` class (SQLite-backed, as the
   free plan requires); the existing `Room` objects and the address are unchanged, and games in progress reconnect
   on their own.
3. Check it: `curl https://g-nome-relay.gnome-play.workers.dev/health` answers `g-nome relay 2`, and
   `curl https://g-nome-relay.gnome-play.workers.dev/lobby` answers `{"games":[],"ttl":90}`.
4. Older copies keep working by code; they just never appear in the list.

Cost on the free plan: each listed host sends one extra message about every 30 s (a change sends sooner, at most
every 6 s), and the `Lobby` object writes its storage only when a game's details change or every 45 s. Each
launcher with the browser open reads the list every 5 s (one request each). Undo: deploy the previous
`src/index.js` with a `[[migrations]] tag = "v3" deleted_classes = ["Lobby"]` entry added.

The address is `https://<worker name>.<account subdomain>.workers.dev`; the launcher's default is in
`desktop/Online.cs`.
