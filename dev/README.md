# Local development over HTTPS

The ID and guild servers only accept HTTPS origins, and the client verifies certificates, so local
development runs both servers behind [Caddy](https://caddyserver.com) with certificates from
Caddy's own local CA.

| Origin | Proxied to | What |
| --- | --- | --- |
| `https://id.bingus.internal` | `127.0.0.1:8080` | ID server |
| `https://guild.bingus.internal` | `127.0.0.1:8081` | Guild server (HTTP and WebSockets) |
| `https://old-guild.bingus.internal` | (Caddy itself) | A "moved" guild whose discovery names the one above, to try the origin-change prompt |
| `wss://livekit.bingus.internal` | `127.0.0.1:7880` | LiveKit signaling for voice (media goes straight to ports 7881/TCP and 7882/UDP) |

## One-time setup

1. Install Caddy (`sudo pacman -S caddy`) and start the infrastructure: `just infra-up`.
2. Resolve `*.bingus.internal` to this machine's LAN address. With Unbound, a redirect zone answers
   every name under it:

   ```
   local-zone: "bingus.internal." redirect
   local-data: "bingus.internal. IN A 192.168.0.224"
   ```

3. Let Caddy bind ports 80 and 443 without root:
   `sudo setcap cap_net_bind_service=+ep /usr/bin/caddy`. Package upgrades drop the capability, so
   run it again after updating Caddy.
4. Point the servers at the dev origins in their (gitignored) `config/local.toml`. Origins are
   exact: no trailing slash and no `:443`.

   ```toml
   # id/config/local.toml
   issuer = "https://id.bingus.internal"
   ```

   ```toml
   # guild/config/local.toml
   origin = "https://guild.bingus.internal"

   [issuers]
   mode = "allowlist"
   allowed = ["https://id.bingus.internal"]
   # The dev ID server resolves to a private address, which public federation refuses.
   private_origins = ["https://id.bingus.internal"]
   private_networks = ["192.168.0.224/32"]
   ```

   `private_networks` must contain the address the names resolve to.

5. Start Caddy once (`just dev-proxy`), then, in another terminal, trust its root CA:
   `just dev-trust`. This asks for sudo and adds the CA to the system store, which both the guild
   (.NET, through OpenSSL) and the client (libcurl, through OpenSSL) use. Undo it with
   `caddy untrust`.

## Voice

`just infra-up` also starts LiveKit (`livekit/livekit-server`, pinned in
`docker-compose.infra.yaml`) on the host's network with `dev/livekit.yaml`: API key `devkey`, its
development secret in that file, and webhooks sent to the guild on `127.0.0.1:8081`. Signaling
(7880) is reached through Caddy, media on 7881/TCP and 7882/UDP. Media is announced on `127.0.0.1`,
so calls work between clients on this machine; to call from other devices, start it with this
machine's LAN address: `LIVEKIT_NODE_IP=192.168.0.224 just infra-up`.

## Every day

```bash
just dev-proxy   # terminal 1
just id run      # terminal 2
just guild run   # terminal 3
```

Register an account in the ID server's browser UI at `https://id.bingus.internal`; the
verification email lands in Mailpit at `http://127.0.0.1:8025`. Then sign in and join from the
client core:

```bash
just client cli --issuer id.bingus.internal --login NAME --guild guild.bingus.internal
```

The password is read from the terminal (or `BINGUSCHAT_PASSWORD`). Add `--database PATH` to keep
the sessions; without it, everything stays in memory. Use `old-guild.bingus.internal` as
the guild to see the origin-change prompt.

Without `--login`, the CLI resumes what `--database` holds. `--watch SECONDS` keeps printing
background events, and `--clock-offset-days DAYS` runs the core's session clock ahead, so the
day-20 revalidation can be tried now:

```bash
just client cli --database /tmp/bingus.sqlite3 --clock-offset-days 21 --watch 10
```

To sign in with a second account at the same time, give the desktop client its own data
directory; each directory keeps a separate account, guilds and settings:

```bash
just client run gcc-debug --data-dir /tmp/other-client
```

Changing the ID issuer is a new identity namespace: guild members and sessions created under an
older issuer do not carry over. The guild stores its origin on first startup and refuses to start
when `origin` no longer matches it; after moving the dev guild, update `guild_settings.origin` in
its database or reset the database.
