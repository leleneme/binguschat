# Binguschat guild server

One application instance serves one guild. The foundation uses .NET 10, ASP.NET
Core controllers, PostgreSQL/EF Core, FluentValidation, TOML and Serilog, in a
single project. Roles and attachments are not included.

## Run

From the repository root:

```sh
podman compose -f docker-compose.infra.yaml up -d postgres-guild
cp guild/config/sample-guild.toml guild/config/local.toml
just guild run
```

An ignored `config/local.toml` has already been created for local development.
The copy command is for a fresh checkout; keep your own local settings if one
already exists. Configure the canonical public `origin` before first startup.

The guild database is `binguschat-guild` on `127.0.0.1:5433`, with development
credentials `postgres` / `postgres`. It has its own Compose service and volume,
independent of the ID database. Inside the Compose network its address is
`postgres-guild:5432`. The public HTTP listener defaults to `127.0.0.1:8081`.

```sh
just guild build
just guild watch
```

Or run from `guild/`:

```sh
dotnet run
dotnet watch run
dotnet run -- --config /path/to/guild.toml
```

The development launch profile sets `ASPNETCORE_ENVIRONMENT=Development`.
Published executables use the normal Production default. HTTP request limits
belong at the reverse proxy, except the per-address limit on anonymous sign-in
requests (`http.anonymous_requests_per_minute`). Behind a proxy, list it in
`http.trusted_proxies` so the limit sees client addresses, and make the proxy
pass them on (for Caddy behind a Cloudflare tunnel, the global option
`servers { trusted_proxies static private_ranges }`). Sign-in, sessions, membership, roles, invites and
bans, channels, messages, attachments, search and live events are implemented;
event replay is not yet.

## Configuration and database

The TOML file maps to configuration classes with colocated FluentValidation
validators. Unknown settings and invalid origins fail startup. Errors do not
print connection strings or passwords. Relative control-directory paths resolve
against the configuration file.

Voice is off unless `[voice]` sets `enabled = true`, which needs this guild's own
LiveKit server: `url` (the `ws`/`wss` address clients connect to), `api_url`
(the `http`/`https` address the guild calls), `api_key`, and `api_secret_file`,
a file holding the matching API secret of at least 32 characters. Startup fails
if any is missing or malformed. Without voice, voice channels cannot be created
or joined (`501 voice_unavailable`).

Voice state (who is in which channel, and server mutes) lives in memory and is
rebuilt from LiveKit's rooms at startup and every five minutes; LiveKit's
webhooks (`POST /api/v1/voice/webhook`) keep it current in between, so LiveKit
must be configured to post them to the guild. The guild re-checks members in
voice after permission, role, channel, membership and session changes, and every
30 seconds, disconnecting or restricting those who lost rights. See
`addrs/05-voice.md`.

Startup applies versioned migrations, then initializes a singleton guild row and
an event head in one transaction. The guild gets a stable UUID. Its origin is
persisted and must match configuration on subsequent startups; an accidental
origin change fails startup (see [Moving to another domain](#moving-to-another-domain)
for a deliberate one). `guild.name` supplies the initial name only.

EF queries use no-tracking by default; tables, columns and indexes use snake_case.
The connection pool defaults to ten connections and commands time out after
15 seconds. No repository layer or handwritten SQL queries are used.

From `guild/`:

```sh
dotnet tool restore
dotnet ef database update
dotnet ef migrations add ChangeName --output-dir src/Database/Migrations --namespace Binguschat.Guild.Database.Migrations
```

Use `-- --config /path/to/guild.toml` to select configuration for EF commands.
`database update` applies schema only; the first application startup initializes
the guild UUID and event head.

Initial tables:

- `guild_settings`, `members`, `roles`, `member_roles`, `channels`
- `guild_sessions`, `admission_challenges`, `invites`, `bans`
- `messages`, `event_heads`, `guild_events`, `audit_entries`

Constraints preserve issuer/subject uniqueness, secret-hash uniqueness, message
idempotency and channel ordering. Singleton checks prevent adding a second guild
or event head. Member references preserve authorship and cannot cascade-delete
messages or audit history. Event resource IDs can survive resource deletion.
Every durable change is written together with an event in `guild_events`;
sequence numbers come from the single `event_heads` row, which serializes writes.

## Health checks

```sh
curl http://localhost:8081/health/live
curl http://localhost:8081/health/ready
```

Liveness returns `200` while the HTTP service is responding. Readiness queries
the initialized guild row with a two-second deadline and returns `503` if the
database is unavailable or setup is incomplete. Responses expose only status,
not database details. Owner provisioning is not required for health readiness.

## Discovery

`GET /.well-known/binguschat-guild` returns the canonical `origin`, permanent
`guild_id` and `protocol_version` (currently `1`), with
`Cache-Control: public, max-age=300`:

```sh
curl http://localhost:8081/.well-known/binguschat-guild
```

The values come from the database, not from the request's host, so the document
always names the configured origin even when reached through another domain.
Clients follow the canonical-origin rules in `addrs/03-guild-service.md`.

## Authentication

Members sign in with an admission proof from their ID server:

1. `POST /api/v1/auth/challenges` returns a five-minute single-use `challenge`.
2. The client asks its ID server for a proof for this guild's canonical origin
   and that challenge.
3. `POST /api/v1/auth/sessions` with `{"proof":"..."}` returns `201` with a
   bearer `token` (shown only once) and the session's deadlines.

Identities that are not members join when they sign in, following the guild's
membership mode: `invite_only` (default) needs an `"invite"` in the same request,
`open` admits anyone with a valid proof, and `closed` admits nobody new. The owner
set with `ctl owner set` signs in without an invite. Members with `manage_guild`
change the mode with `PATCH /api/v1/guild`; the operator can change it with:

```sh
just guild ctl membership set open
```

It applies at once, without a restart, and is audited as `ctl.membership.set`.

With `Authorization: Bearer <token>`:

| Endpoint | Purpose |
| --- | --- |
| `POST /api/v1/auth/sessions/renew` | Extend the 30-day inactivity deadline |
| `POST /api/v1/auth/sessions/revalidate` | Apply a fresh proof to reset identity freshness |
| `GET /api/v1/auth/sessions` | List your active sessions |
| `DELETE /api/v1/auth/sessions/{id}` | Revoke one of your sessions (your own logs you out) |

Identity freshness lasts 30 days from the proof's issue time, then a grace period
(`[sessions] identity_grace_days`, default 7) during which responses carry
`Binguschat-Revalidation-Due: true`. After that, requests need revalidation, which
still works for seven more days. Bans and issuer trust apply to existing sessions
immediately. Full rules are in `addrs/03-guild-service.md`.

Issuer trust is configured in `[issuers]`:

```toml
[issuers]
mode = "open"            # or "allowlist"
allowed = []             # used in allowlist mode
blocked = []             # always wins
# Private deployments: these issuers may resolve to addresses in private_networks.
private_origins = []
private_networks = []    # CIDRs, e.g. "10.0.0.0/8"

# Optional key pinning: only these discovery kid thumbprints are accepted.
# [[issuers.pinned]]
# origin = "https://id.example"
# keys = ["kid-thumbprint"]
```

Discovery never follows redirects and refuses issuers that resolve to loopback,
private, link-local or other internal addresses unless explicitly allowed above.

## Members, roles and moderation

Each role has one boolean column per permission: `manage_guild`, `manage_roles`,
`manage_invites`, `kick_members` and `ban_members` for now. Members get the union
of their roles' permissions plus the `everyone` role's. The owner has everything
and is not affected by roles.

Roles are ordered by `position` (everyone is 0; higher is higher). You can only
act on members whose highest role is strictly below yours, only edit, move or
assign roles strictly below your own highest role, and only grant permissions you
have. Nobody can kick or ban the owner.

| Endpoint | Purpose |
| --- | --- |
| `GET`/`PATCH /api/v1/guild` | Guild name and `membership_mode` (`manage_guild` to change) |
| `GET /api/v1/members`, `/members/me`, `/members/{id}` | Member list (paged by `after`), yourself with effective permissions |
| `DELETE /api/v1/members/me` | Leave |
| `DELETE /api/v1/members/{id}` | Kick |
| `PUT /api/v1/members/{id}/roles` | Replace a member's roles |
| `GET`/`POST /api/v1/roles`, `PATCH`/`DELETE /api/v1/roles/{id}` | Manage roles, including `position` |
| `GET /api/v1/bans`, `PUT`/`DELETE /api/v1/bans/{memberId}` | Ban list, ban, unban |
| `GET`/`POST /api/v1/invites`, `DELETE /api/v1/invites/{id}` | Manage invites (codes are shown once) |

Moderation and role changes are written to `audit_entries`. Full rules are in
`addrs/03-guild-service.md`.

## Channels and messages

Roles also carry `manage_channels`, `moderate_voice` and eight channel permissions:
`view_channel`, `read_history`, `send_messages`, `manage_messages`, and for voice
channels `connect`, `speak`, `video` and `stream`. The everyone role can view,
read and send by default, and join voice channels and speak, so new channels work
for everyone without setup. New roles start with `connect` and `speak`, which
existing roles also received.

Per channel, any role can override the channel permissions with `true` or `false`; anything
left unset inherits the role's guild-wide value. Each role is resolved on its own
and the results are combined, so a `false` on one role never removes a `true`
granted by another. Examples:

- Private channel: everyone `view_channel = false`, Mods `view_channel = true`.
- Read-only channel: everyone `send_messages = false`, Mods `send_messages = true`.

| Endpoint | Purpose |
| --- | --- |
| `GET`/`POST /api/v1/channels`, `PATCH`/`DELETE /api/v1/channels/{id}` | Channels you can see; manage with `manage_channels` |
| `PUT`/`DELETE /api/v1/channels/{id}/overrides/{roleId}` | Set or clear a role's override |
| `POST /api/v1/channels/{id}/voice` | Join a voice channel: `{ url, token, expires_at }` (needs `connect`; `409 voice_channel_full`, `503 voice_unavailable` if LiveKit is down) |
| `GET /api/v1/voice` | Who is in the voice channels you can view, with `self_mute`, `self_deaf`, `server_mute`, `camera` and `screen` |
| `PUT /api/v1/voice/self` | Report your `self_mute` and `self_deaf` (`409 not_in_voice`); changes reach sockets as ephemeral `voice` frames |
| `PUT`/`DELETE /api/v1/channels/{id}/voice/members/{memberId}` | Server-mute (`{ "server_mute": bool }`) or disconnect a member in a voice channel (`moderate_voice`, higher rank; audited as `voice.mute`, `voice.unmute`, `voice.disconnect`) |
| `POST /api/v1/voice/webhook` | LiveKit's event webhook, authenticated by its signature rather than a session (`401 invalid_signature`; `404` when voice is off) |
| `GET /api/v1/channels/{id}/messages?before=&after=&limit=` | History by cursor |
| `POST /api/v1/channels/{id}/messages` | Send (`client_message_id` makes retries safe) |
| `PATCH`/`DELETE /api/v1/channels/{id}/messages/{messageId}` | Edit (with `expected_revision`) or delete |

Channels can set `slowmode_seconds`; members with `manage_messages` there are
exempt. Everyone is limited to ten messages per five seconds
(across channels); `Retry-After` says when the next one is allowed. Mention members
by writing `<@member-id>`; mentioned members are returned in `mentions`.

The operator can add a channel without being a member, for example while setting up
a guild or testing:

```sh
just guild ctl channels create random --topic "Anything goes" --slowmode 5
```

`--voice` adds a voice channel instead, which needs `[voice]` to be enabled.
Voice channels have no messages: sending, editing, deleting, history and
searching one answer `422 not_a_text_channel`. Channels report their `type`
(`text` or `voice`), chosen at creation.

It goes after the existing channels and is audited as `ctl.channel.create`.

## Attachments

Files are never public. Upload first, then send the message with its ID:

```sh
curl -X POST "http://localhost:8081/api/v1/attachments?filename=photo.png" \
    -H "Authorization: Bearer $TOKEN" --data-binary @photo.png
```

The response has `id`, `filename`, `size`, `url`, `width`/`height` (images only),
`content_type` and `hash` (SHA-256 of the content). Send it with `"attachment_ids": ["<id>"]` (up to 10; content
is optional then). Downloading `url` needs an active member's bearer session;
uploads you have not sent yet are visible only to you and expire after an hour.

The server decides the type from the file's bytes: only PNG, JPEG, GIF and WebP
are images and are shown inline. MP4, QuickTime, WebM and Matroska videos keep
their type and size, and clients stream them with `Range` requests. Everything
but images (SVG and HTML included) is served as a download, all with a
sandboxing Content-Security-Policy. Configure the
storage directory and size limit in `[attachments]`; back the directory up with
the database.

Each file is stored once, however often it is uploaded, and deleted with the last
attachment that uses it.

## Link previews

After a message with links is sent, the guild reads the linked pages and adds
their previews as `embeds`; clients get them with `message.embeds_updated`. It
asks as `binguschat`, only public HTTPS addresses, and keeps each answer for
`[embeds] cache_hours` (default 8) however often the link is shared. Posts on X
are read from [FxEmbed](https://docs.fxembed.com)'s public API: set
`fxembed_api` to your own instance, or to `""` for no previews of X. `enabled =
false` turns all previews off.

## Search

`GET /api/v1/search/messages` with any of: `q` (words; supports "phrases", `OR`
and `-exclusions`), `author_id`, `channel_id`, `mentions` (repeat to match any),
`has=attachment` or `has=image`, `from` and `until` (ISO 8601 times), `before`
(cursor) and `limit` (up to 50). Only channels you can read are searched.

## Live events

Start with `GET /api/v1/snapshot`: the guild, your permissions, visible channels
and roles, plus the `cursor` that state reflects. Then connect a WebSocket to
`/api/v1/events?after=<cursor>` with `Authorization: Bearer <token>`.

The first frame is `ready`; after that, `event` frames arrive in order, each with
its `cursor`, `type`, IDs, `revision` and current `data`. Keep the latest cursor.
After a disconnect, reconnect with `after=<latest cursor>` and the missed events
are replayed first. If too much was missed (events older than
`[events] retention_hours`, default 24, or more than 200 events), the upgrade is
refused with `409 resync_required`: load a new snapshot and connect from its
cursor.

Clients only receive channel events for channels they can see. One socket per
session; the server closes it when the session or membership ends (codes 4001,
4003, 4004, 4008, 4009 are described in `addrs/03-guild-service.md`).

## Tests

```sh
just guild test
```

Integration tests run the real application and migrations on a throwaway
database created on the `postgres-guild` Compose service (`127.0.0.1:5433`) and
dropped afterwards. Set `GUILD_TEST_DATABASE` to a connection string with rights
to create databases to use another server. An in-memory issuer replaces the
network for discovery and signs real Ed25519 proofs.

## Local owner setup

Keep the server running, then use its same-binary local control client:

```sh
just guild ctl status
just guild ctl owner set https://id.example.com 00000000-0000-4000-8000-000000000001
```

Replace the example with your ID issuer and immutable account UUID (`id` from
`GET /api/v1/me`), not your username or email. From `guild/`, the equivalent is:

```sh
dotnet run --no-launch-profile -- ctl status
dotnet run --no-launch-profile -- ctl owner set https://id.example.com <account-uuid>
```

Provisioning creates a pending member identity without inventing a username or
profile, issuing a session or contacting the ID server. The owner must still
prove that identity through signed ID admission once authentication is added.
The first public login will never become owner automatically.

Setting the same owner is idempotent. Replacing an existing owner requires an
explicit `--replace` flag; left or banned members are ineligible. Ownership and
an audit record commit atomically. The new owner does not inherit any secrets
from the former owner. Only this local control host provides owner provisioning.

## Invites from the command line

The operator can manage invites without being a member, with the same commands
as the ID server's `ctl`:

```sh
just guild ctl invites create --uses 5 --expires-in-days 7
just guild ctl invites list
just guild ctl invites list --after <last-invite-id>
just guild ctl invites revoke <invite-id>
```

`--uses` is 1–1000 (default 1) and `--expires-in-days` 1–30 (default 7). The
code is printed once, in the `invite` field of the creation response; the guild
keeps only its hash. Listing shows at most 100 invites per page, ordered by ID,
including used-up and revoked ones until retention removes them; it never shows
codes. Operator invites have no creating member (`created_by_member_id` is null)
and count toward the limit of 1000 usable invites. Creating and revoking are
audited as `ctl.invite.create` and `ctl.invite.revoke`.

Control uses a Unix socket, falling back to `127.0.0.1:9842` if unavailable.
The default directory is `$XDG_RUNTIME_DIR/binguschat-guild/control`, or
`~/.local/share/binguschat-guild/control` on Linux without that environment
variable. The directory is private (0700), with socket and credentials 0600.
Both transports require a random control credential, exact localhost Host and
Origin checks, and actual loopback peers for TCP. Public routing excludes the
admin controller entirely. The CLI does not follow redirects or use proxies.

Optional administration is declared with `enabled = true` or `false`, rather
than by omitting its configuration. When disabled, `ctl` is unavailable.
Instances running as the same OS user need distinct control directories and
fallback ports. The client finds custom settings with:

```sh
dotnet run --no-launch-profile -- ctl --config /path/to/guild.toml status
```

Keep the private control directory separate from untrusted users and never
publish the fallback port through Docker or a reverse proxy.

## Moving to another domain

Stop the guild, set the new `origin` in its configuration, then move the stored
origin and start the guild again:

```sh
just guild origin set https://guild.new.example
```

From `guild/`, the equivalent is `dotnet run --no-launch-profile -- origin set <origin>`;
put `--config <path>` before `set` for a custom configuration. The command edits
the database directly and needs no control host. It refuses an origin that differs
from the configured one.

The move revokes every guild session, since admission proofs name the old origin,
and records an `origin.set` audit entry. Members, roles, channels, messages and the
guild UUID stay. Keep the old domain proxied to this guild without redirects: its
discovery document then names the new origin, and clients ask before following
it and signing in again.

## Next steps

Issuer discovery/proof validation and guild sessions come next, followed by
membership admission and text-channel/message operations. There are no roles,
attachments, media endpoints or fabricated authentication shortcuts in this step.
