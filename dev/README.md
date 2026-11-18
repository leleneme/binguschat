# Local development over HTTPS

The ID and guild servers only accept HTTPS origins, and the client verifies certificates, so local
development runs both servers behind [Caddy](https://caddyserver.com) with certificates from
Caddy's own local CA.

| Origin | Proxied to | What |
| --- | --- | --- |
| `https://id.binguschat.localhost:8443` | `127.0.0.1:8080` | ID server |
| `https://guild.binguschat.localhost:8443` | `127.0.0.1:8081` | Guild server (HTTP and WebSockets) |
| `https://old-guild.binguschat.localhost:8443` | (Caddy itself) | A "moved" guild whose discovery names the one above, to try the origin-change prompt |

`*.localhost` names resolve to loopback without editing `/etc/hosts` (systemd-resolved, and curl
itself). Caddy listens on 8443 so it needs no privileges; port 443 would need root or
`net.ipv4.ip_unprivileged_port_start`.

## One-time setup

1. Install Caddy (`sudo pacman -S caddy`) and start the infrastructure: `just infra-up`.
2. Point the servers at the dev origins in their (gitignored) `config/local.toml`:

   ```toml
   # id/config/local.toml
   issuer = "https://id.binguschat.localhost:8443"
   ```

   ```toml
   # guild/config/local.toml
   origin = "https://guild.binguschat.localhost:8443"

   [issuers]
   # The dev ID server resolves to loopback, which public federation refuses.
   private_origins = ["https://id.binguschat.localhost:8443"]
   private_networks = ["127.0.0.0/8", "::1/128"]
   ```

3. Start Caddy once (`just dev-proxy`), then, in another terminal, trust its root CA:
   `just dev-trust`. This asks for sudo and adds the CA to the system store, which both the guild
   (.NET, through OpenSSL) and the client (libcurl, through OpenSSL) use. Undo it with
   `caddy untrust`.

## Every day

```bash
just dev-proxy   # terminal 1
just id-run      # terminal 2
just guild-run   # terminal 3
```

Register an account in the ID server's browser UI at `https://id.binguschat.localhost:8443`; the
verification email lands in Mailpit at `http://127.0.0.1:8025`. Then sign in and join from the
client core:

```bash
just dev-cli --issuer id.binguschat.localhost:8443 --login NAME --guild guild.binguschat.localhost:8443
```

The password is read from the terminal (or `BINGUSCHAT_PASSWORD`). Add `--database PATH` to keep
the sessions; without it, everything stays in memory. Use `old-guild.binguschat.localhost:8443` as
the guild to see the origin-change prompt.

Without `--login`, the CLI resumes what `--database` holds. `--watch SECONDS` keeps printing
background events, and `--clock-offset-days DAYS` runs the core's session clock ahead, so the
day-20 revalidation can be tried now:

```bash
just dev-cli --database /tmp/bingus.sqlite3 --clock-offset-days 21 --watch 10
```

Changing the ID issuer is a new identity namespace: guild members and sessions created under an
older issuer do not carry over.
