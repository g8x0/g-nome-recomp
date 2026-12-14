# G-Nome online relay

A Cloudflare Worker that lets G-Nome players join each other by a 6-letter code, from any connection,
with no port forwarding or VPN. Each game connects out to it over a WebSocket. One Durable Object per
code passes the game's DirectPlay messages between the host and up to 15 joiners. It keeps nothing.

- `src/index.js`: the Worker and the `Room` Durable Object. Frame format is described at the top.
- The game side is `native/online.c`, and the launcher side is `desktop/Online.cs`.
- It runs on Cloudflare's free plan. If the day's free allowance runs out, games fail until the next day; nothing is charged.

Run it locally for tests: `npx wrangler dev --local --port 8787`, then start the game with
`GNOME_ONLINE_RELAY=ws://127.0.0.1:8787`.

Deploy it (needs `npx wrangler login` once): `npx wrangler deploy`. The address is
`https://<worker name>.<account subdomain>.workers.dev`. The launcher's default is in `desktop/Online.cs`.
