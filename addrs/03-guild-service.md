# Guild Service

**Project:** Binguschat
**Status:** Proposal, version 0.1 — not implemented
**Stack:** C# · .NET 10 / ASP.NET Core · EF Core / Npgsql · FluentValidation · PostgreSQL
**Scope:** Guild membership, authentication, permissions, channels, messages and live events. Voice is a later phase.

This draft builds on [ID Service and Guild Authentication](01-id-service.md).
That document remains authoritative for identity proofs, issuer discovery and
session freshness. This document proposes the guild implementation around it.

## 1. Deployment and ownership

Each application instance serves exactly one guild with one canonical HTTPS
origin. This is a permanent architectural constraint. A guild can represent a friend group, community or
temporary event. Multiple guilds can trust the same ID servers without sharing
their databases or memberships. Guilds are independent and do not replicate
messages, membership or other state between each other.

The guild owns its members, roles, invitations, bans, channels, messages and
sessions. The ID server owns account credentials and public profile identity.
The guild never receives an ID password, recovery code or ID session secret.
It does not require an ID connection for ordinary authenticated activity.

Use a stable guild UUID in addition to its origin. Changing origin requires
fresh admission because proofs are audience-bound. Moving domains or restoring
an old backup must not silently preserve credentials for a different deployment.

Target small and medium communities first. Do not introduce a broker, distributed
cache, microservices or multiple active replicas for the initial implementation.
Database durability must not depend on the application's memory.

## 2. Identity, membership and admission

Identify an account by `(issuer, subject)`, with a unique database constraint.
Give its guild member record a separate immutable UUID. Handles and display
names can change; message authors, permissions and bans reference immutable IDs.

Cache the signed public profile and its version. Accept updates only from verified
ID proofs with a newer version; never accept client-supplied identity fields as
authoritative. Do not fetch avatar URLs on the guild server in v1. Do not store
email addresses, ID credential material or full admission proofs in member rows.

Keep issuer trust separate from membership admission:

| Policy | Default and behavior |
| --- | --- |
| Issuer trust | `open`: any valid issuer except explicitly blocked origins; optional `allowlist` and key pinning |
| New membership | `invite_only`; operators can choose `open` or `closed` |
| Existing members | May reconnect without another invite unless banned or their issuer is no longer trusted |

A trusted issuer proves an identity, not a right to join. Blocked issuers and
local bans always win. An invite cannot override either or grant privileged roles.
Consume invite uses and create membership/session in one transaction. Store
only hashes of random 256-bit invite secrets; support expiry, use limits and revocation.

Leaving or kicking a member revokes their sessions and removes assigned roles.
Rejoining requires the current admission rules. Preserve minimal identity and
generation state so leaving cannot reset revocation protection. Bans persist
separately from active membership. The owner cannot leave or be kicked without
an ownership transfer.

Provision the owner explicitly through local administration using issuer and
subject. Never make the first public account to connect the owner.

## 3. Connection and session flow

### Canonical origin discovery

The origin a user enters or saves is only a starting point. On every initial
connection (adding a guild, starting the client, or connecting again after the
guild session was discarded), the client fetches `/.well-known/binguschat-guild`
from that origin. The document's `origin` field names the guild's canonical
origin. This is how a guild handles redirects and domain migration; HTTP
redirects are not used for it.

- Fetch the document over HTTPS from the exact origin and do not follow HTTP
  redirects; a `3xx` response is a discovery failure. Bound time and body size.
  Both the requested origin and the `origin` field must be canonical origins as
  defined in the ID spec §4.
- If `origin` equals the origin it was fetched from, that is the canonical origin.
- Otherwise the client follows at most one hop. It fetches the document from the
  named origin, and that document must name itself. If it names any other origin
  (a chain or a loop), the client refuses to connect. Only the second document
  is used; nothing from the first carries over.
- Before following a hop, the client shows both origins and asks the user to
  confirm. If the user declines, the connection stops. When a saved guild's
  canonical origin changes, the client asks again before replacing the saved origin.
- The client displays the canonical origin as the guild's identity, not the
  origin the user typed.

After discovery, the canonical origin is the only origin used for this guild.
The client requests the challenge from it, sends it as `guild` to the ID
admission endpoint (it becomes the proof's `aud`), presents the proof to it,
and uses it for all later HTTP and WebSocket traffic. The client never takes the
audience from any other value a guild supplies, and never presents a proof over
a connection to a different origin.

All of these steps must use the same origin. Otherwise a malicious guild can
relay an honest guild's challenge, have the user's client obtain a proof for the
honest guild, and present that proof there as the user. Following a canonical
origin is safe only because the client then talks to that origin directly: a
guild that lies about its origin only sends the user to the guild it named.

The guild accepts a proof only when `aud` exactly equals its configured canonical
origin, and its discovery document always names that same origin.

### Admission steps

1. The client discovers the canonical origin as above. Its discovery document
   provides the guild UUID, protocol version and public admission/freshness settings.
2. The guild creates a five-minute challenge: exactly 32 random bytes encoded
   as canonical unpadded base64url. Persist its hash and expiry; bound outstanding challenges.
   Challenge and session creation are limited per client address (`429 rate_limited`).
3. The client sends the canonical origin and challenge to its ID admission endpoint.
4. The client submits the signed proof and, if needed, an invite to the guild.
5. The guild checks issuer policy, safely discovers its keys, validates the
   proof, and applies membership and ban rules. Challenge consumption, generation
   changes, invite consumption and session creation commit atomically.
6. Return a guild session secret once, its public UUID and its deadlines.
   The client uses this credential for HTTP and WebSocket requests.

Follow the ID spec's exact Ed25519 header/claim validation, canonical origins,
clock allowance, SSRF protections, bounded discovery cache and key-refresh rules.
Perform discovery and cryptography before opening the transaction; recheck
challenge expiry, policy, membership and generation at commit.

Guild sessions use random 256-bit secrets, stored only as SHA-256 hashes. Each
device has its own session. Default inactivity expiry is 30 days. Identity
freshness lasts 30 days from signed `iat`, followed by seven days of unconditional
grace. Ordinary guild activity renews inactivity only. Return all three deadlines.
Transport heartbeats alone do not renew inactivity; clients renew while actively used.

Revalidation requires a new proof for the same issuer and subject. Never move
freshness backward or roll back the member's highest security generation. A
higher generation revokes all older sessions; during revalidation return a new
secret for a replacement session atomically, as specified by the ID protocol.

Permit the special revalidation endpoint to recover an identity-expired session
for up to seven further days if its secret is retained and inactivity has not
expired. It grants no ordinary access until proof verification succeeds.
Explicitly revoked, banned or idle-expired sessions cannot use this exception.

Enforce trust, membership, generation and deadlines on HTTP requests, live event
delivery and connection timers. Revoke or close affected connections after a
local ban, kick, issuer block or session revocation. An open socket cannot bypass
expiry. No guild-to-ID account polling or revocation notification system is added.

## 4. Channels and permissions

Start with text channels, a guild-wide `everyone` role, custom roles and one
owner. Defer categories, per-member channel overrides and explicit deny rules.

Permission names are explicit, for example `view_channel`, `read_history`,
`send_messages`, `manage_messages`, `connect`, `speak`, `video`, `stream`,
`manage_channels`, `manage_roles`, `manage_invites`, `manage_guild`,
`kick_members`, `ban_members` and `moderate_voice`. Unknown names
are rejected. Channel grants affect channel permissions only, never guild administration.

Guild role grants are combined by union. Channel permissions (`view_channel`,
`read_history`, `send_messages`, `manage_messages`, and the voice permissions
`connect`, `speak`, `video`, `stream`) on a role are its guild-wide
defaults; a channel can override any of them per role with true or false, and an
unset (null) override inherits the default. Each role is resolved on its own
(override, else default) and the results are combined by union, so a false on one
role never cancels a true from another: there are no allow/deny precedence rules.
Without `view_channel`, no other channel permission applies. Channels without
overrides need no configuration. The owner has all permissions. Normal roles do
not have an implicit administrator bypass.

Role assignment requires `manage_roles`. An operator cannot assign or modify a
role at or above their highest rank, grant permissions they do not possess, or
change ownership. Moderation cannot target the owner or equal/higher-ranked
members. Only the owner can transfer ownership. Channel managers likewise cannot
grant channel permissions they do not possess.

Check authorization in domain services for every operation, including history,
events and later attachment downloads. A channel UUID or existing socket is not
authorization. Serialize permission changes with protected mutations so stale
checks cannot authorize writes after revocation commits. Already transmitted
data cannot be recalled.

In v1, granting history access reveals all retained history of that channel.
Joining-time history boundaries and encrypted history are outside this draft.

## 5. Messages

Use HTTP for durable mutations and paginated history. Start with plain text,
up to 4,000 Unicode code points per message; no arbitrary HTML or remote embeds.
Messages have a UUID, channel, author member UUID, server timestamps, revision
and channel ordering derived from their creation event sequence.

Creation accepts a client-generated UUID for idempotency. Enforce uniqueness on
`(member_id, channel_id, client_message_id)`. After rechecking access, a retry with
the same content returns the existing message; conflicting content returns `409`.
This prevents duplicate messages after a committed request loses its response.

Authors can edit/delete their own messages while allowed to use the channel.
`manage_messages` permits deleting others' messages, not impersonating their
authors or editing their text. Edits use an expected revision to prevent lost
updates. Deletion removes message content and emits a tombstone; it does not
promise deletion from backups or clients that already received it.

Use bounded cursor pagination, never unbounded history reads. Sort by creation
sequence, not client clocks. Membership removal does not rewrite old authorship.

Besides members' messages, a channel's history holds system entries the guild
writes itself (pins today; later, for example, a greeting when a member joins).
They are messages with another `kind`, so they page, order, cache and arrive as
events like any other, and clients draw them from structured data rather than
content.

## 6. Live events and reconnects

Use a versioned JSON protocol over an authenticated WebSocket at `/api/v1/events`.
Native clients supply the guild bearer credential in the upgrade request header,
never the URL. Check authentication before upgrading. Start with one live socket
per session; a new connection replaces the previous one.

Durable events include message creation/edit/deletion, reactions and pins, channel changes, member
profile changes and permission/membership changes. Presence, typing and later
voice activity are ephemeral and are not written to the durable event log.
Presence describes what the member's devices report, not whether a person is
actually available.

### Presence

Each session reports a status with `PUT /api/v1/presence {"status"}`: `online`,
`idle`, `dnd`, `invisible` or `offline`. It holds for a lease (5 minutes, in the
answer as `{"lease_seconds"}`), and clients renew it halfway through; a lease
that runs out, `offline`, revoking the session and the member leaving or being
removed end it. Event sockets and polls do not count: a background guild is
polled rarely, and which guilds have a socket says nothing about the person.

A member shows the most present status of their live sessions (online, then
do not disturb, then idle); with none, or only invisible ones, they are offline.
`GET /api/v1/presence` lists every member who is not offline as
`[{"member_id","status"}]`. Changes go to every event socket as ephemeral
`{"v":1,"op":"presence","member_id","status"}` frames, with `status` one of
`online`, `idle`, `dnd` or `offline`, at most once a second per member. Presence
is kept in memory only: a restart starts with everyone offline until their next
report, and nothing of it reaches the event log, replays or background polls.
The operator still sees an invisible member's requests.

### Typing

`POST /api/v1/channels/:id/typing` says the member is typing in a text channel
where they may send (the same checks as sending; `204`). Connected members who
can view the channel, other than the typist, get an ephemeral
`{"v":1,"op":"typing","channel_id","member_id"}` frame. It holds for about 10
seconds or until the member's next message there; clients send it again while
the user keeps typing. A member's reports for one channel closer together than
3 seconds are dropped. Nothing is stored.

Persist each durable mutation and its event in the same PostgreSQL transaction.
Initially use a single guild event-head row, updated transactionally, to allocate
commit-ordered sequence numbers. Database sequence allocation alone is not a
safe committed-event cursor. This deliberately serializes durable writes for
the first version; partitioning streams is a later scaling change.

PostgreSQL is the source of truth. A bounded dispatcher reads committed events;
an in-memory wakeup can reduce latency but cannot be required for delivery.
After a crash, committed mutations remain available for replay. Delivery is at
least once: envelopes contain protocol version, event type, sequence cursor and
resource/revision identifiers. Encode cursors as strings. Clients deduplicate
events and ignore older revisions.

An authenticated snapshot returns guild settings, visible channels, the caller's
permissions and a consistent event cursor from one database snapshot. Member
directories and message history remain paginated. The client then subscribes
after that cursor; replay and live delivery follow the same ordered stream.

Retain replay events for 24 hours by default (configurable from 1 to 168), and
replay at most 200 events (512 KiB of frames) per resume: resuming is for short gaps such as a phone
changing networks; longer absences reload a snapshot. If a cursor is older than
the available history, or too far behind, return `resync_required` rather
than silently skip events. Permission changes also require clients to refresh
their visible state. Replay always uses current permissions; old event payloads
must not expose content that was deleted or is no longer accessible.

Bound replay batches, frame size, connection count and per-connection output
queues. Start with 64 KiB inbound frames and a queue cap of 256 events or 1 MiB,
whichever comes first. Disconnect slow consumers; they reconnect and replay.
Never block a database transaction on socket writes. Serialize sends per socket,
use ping/pong deadlines, and cancel pending work on disconnect.

### Background polling

Clients keep a live socket only to the guilds a user is actively in (client spec
§6, guild connections). For every other joined guild they poll, to learn about
mentions and activity without a socket or the full event content:

```
GET /api/v1/events/poll?after=<cursor>&wait=<seconds>
```

- **Authentication and checks** are those of any bearer request (session, trust,
  membership, ban, identity deadlines, `Binguschat-Revalidation-Due`).
- **Starting.** Without `after`, the answer comes at once with the current event
  head as its cursor and nothing else; a snapshot's cursor works as well.
- **Long polling.** If no event visible to the caller exists after `after`, the
  server holds the request up to `wait` seconds (clamped to 0–30, default 0),
  woken by the dispatcher, then answers with nothing new. At most one held poll
  per session; a new one releases the previous, which answers with what it has.
  Logging out, being removed, a control-plane revocation and shutdown release a
  held poll the same way. Held polls count toward the same capacity as event
  sockets (`503 service_busy`, `Retry-After: 5`).
- **Answer:**

  ```json
  {"v":1,"cursor":"…","more":false,"retention_seconds":86400,
   "relevant":[{"v":1,"op":"event","cursor":"…","type":"message.created", "…":"…"}],
   "activity":{"events":42,"channels":[{"channel_id":"…","messages":17}]}}
  ```

  `cursor` is the last event the answer covers; the client polls next after it.
  `relevant` holds, in full and in order, the events that concern the caller:
  `message.created` and `message.updated` in a channel the caller can see whose
  message currently mentions the caller's member ID (a pin entry mentions the
  pinned message's author), and `member.updated` /
  `member.removed` for the caller's own member. They are the same frames the
  socket would send, built from current state and current permissions, so deleted
  or no-longer-visible content is never returned, and a mention removed by an edit
  or a delete no longer counts. `activity.events` counts every event the caller
  may see in the covered range (by the socket's rules), and `activity.channels`
  the `message.created` events of members' messages per visible channel (system
  entries are not counted); no other content is included.
- **Bounds.** One answer covers at most 10,000 events and returns at most 200
  relevant ones; when either limit is hit, the answer ends early (at the last
  relevant event returned) with `more: true`, and the client polls again at once.
  `retention_seconds` is the configured event retention, so clients keep their
  polling pauses well inside it.
- **Errors.** `400 invalid_cursor` for a negative cursor or one beyond the event
  head; `409 resync_required` when events after `after` are no longer retained.
  Unlike the socket's resume, the 200-event replay cap does not apply, since only
  relevant events are returned in full.
- The list of events that concern the caller grows with features (replies,
  keyword alerts, role mentions); client and guild change it together, under the
  frame version `v`.
- Implemented by `EventPolls` (reads the durable log directly, so it works from
  any retained cursor) and `EventsController`; `EventHub` tracks held polls and
  the dispatcher wakes them after each delivered batch.

## 7. Proposed HTTP endpoints

Use `/api/v1`, explicit JSON models, bearer authentication, bounded bodies and
the same error envelope/status conventions as the ID service. Secret responses
are `no-store`; authenticated resources are not publicly cacheable.

| Endpoint | Purpose |
| --- | --- |
| `GET /.well-known/binguschat-guild` | Public discovery |
| `POST /api/v1/auth/challenges` | Create admission/revalidation challenge |
| `POST /api/v1/auth/sessions` | Redeem proof and optional invite |
| `POST /api/v1/auth/sessions/renew` | Renew inactivity |
| `POST /api/v1/auth/sessions/revalidate` | Apply fresh identity proof |
| `GET /api/v1/auth/sessions` | List own sessions without secrets |
| `DELETE /api/v1/auth/sessions/:id` | Revoke own session, including logout |
| `GET /api/v1/guild` / `PATCH /api/v1/guild` | Read/update guild settings |
| `GET /api/v1/snapshot` | Bootstrap or recover live state |
| `GET /api/v1/members` / `GET /api/v1/members/:id` | Authorized member directory |
| `DELETE /api/v1/members/me` | Leave guild |
| `DELETE /api/v1/members/:id` | Kick member |
| `PUT /api/v1/bans/:memberId` / `DELETE /api/v1/bans/:memberId` | Ban/unban identity |
| `GET /api/v1/roles` / `POST /api/v1/roles` | List/create roles |
| `PATCH /api/v1/roles/:id` / `DELETE /api/v1/roles/:id` | Modify/remove role |
| `PUT /api/v1/members/:id/roles` | Replace assigned roles |
| `GET /api/v1/channels` / `POST /api/v1/channels` | List/create channels |
| `PATCH /api/v1/channels/:id` / `DELETE /api/v1/channels/:id` | Modify/remove channel |
| `GET /api/v1/channels/:id/messages` / `POST /api/v1/channels/:id/messages` | History/send |
| `PATCH /api/v1/channels/:id/messages/:messageId` / `DELETE /api/v1/channels/:id/messages/:messageId` | Edit/delete |
| `PUT /api/v1/channels/:id/messages/:messageId/reactions/:emoji` / `DELETE …/reactions/:emoji` | Add/remove own reaction |
| `GET /api/v1/channels/:id/pins` | A page of the channel's pins, newest first |
| `PUT /api/v1/channels/:id/pins/:messageId` / `DELETE /api/v1/channels/:id/pins/:messageId` | Pin/unpin a message |
| `GET /api/v1/invites` / `POST /api/v1/invites` / `DELETE /api/v1/invites/:id` | Manage invites |
| `GET /api/v1/events` | WebSocket upgrade and resumable subscription |
| `GET /api/v1/events/poll` | Background polling: relevant events and activity counts (§6) |
| `POST /api/v1/channels/:id/typing` | Say you are typing (§6, typing) |
| `GET /api/v1/presence` / `PUT /api/v1/presence` | Who is online; report own status (§6, presence) |
| `GET /api/v1/voice` / `PUT /api/v1/voice/self` | Voice states of viewable voice channels; own mute and deafen (`addrs/05-voice.md`) |

Routes are a starting contract; exact request/response fields should be specified
alongside each implementation step. Ownership transfer is local administration
only initially. Guild deletion and channel-history purge require explicit local
confirmation and background cleanup, not an accidental ordinary settings update.

## 8. Storage and operation

Keep one project, `Binguschat.Guild`, under `guild/`, with C# in `src/` and TOML
configuration beside the project file. Reuse the ID project's direct style:
controllers, explicit models, colocated FluentValidation validators, concrete
DI services, EF Core with global no-tracking and snake_case names, and no repositories.
Do not extract a shared framework before a concrete need appears.

Initial tables cover guild settings, member identities/profile snapshots, roles,
member roles, channels, channel grants, bans, invites, challenges, sessions,
messages, event head, durable events and moderation audit entries. Use foreign
keys, uniqueness constraints, concurrency checks and explicit transactions.
Challenges, sessions, invites and events need bounded retention workers.

Log moderation actions with actor/target immutable IDs, action and time. Never
log session/invite secrets, admission proofs or message bodies. Bound audit
retention separately from messages. No general promise of anonymity or automatic
erasure follows from an ID account deletion.

Reuse the same-binary `ctl` approach with private local control transport for
owner provisioning, issuer policy, emergency session revocation, invites and diagnostics.
Keep public administrative permissions separate from OS-level operator access.
Provide liveness/readiness checks, explicit trusted-proxy configuration, bounded
resource use and reverse-proxy request limits. An ID outage is different from a
guild/database outage.

### Implemented foundation

`guild/Binguschat.Guild.csproj` implements project setup, TOML configuration,
PostgreSQL persistence and the initial EF migration. The initial schema includes
guild settings, member identities, text channels, sessions, challenges, invites,
bans, messages, the event head, events and audit entries. Roles, role assignments,
channel permission grants and attachments are deliberately absent for now.
Typing indicators and presence are implemented (§6).

Startup applies migrations and initializes a single guild UUID and event head.
The configured canonical origin must match the persisted origin after setup
(§8, moving to another origin, describes the deliberate change);
`guild.name` supplies the initial name. Database queries are untracked by default,
with snake_case naming and a bounded Npgsql pool. Configuration rejects unknown
settings. `/health/live` checks HTTP liveness; `/health/ready` checks the initialized
guild record with a two-second database deadline and returns `503` on failure.

`GET /.well-known/binguschat-guild` is public and returns:

```json
{"origin":"https://guild.example", "guild_id":"uuid", "protocol_version":1}
```

`origin` and `guild_id` come from the persisted guild record, loaded once at
startup, never from the `Host` or forwarded headers. A request reaching the
instance through another domain therefore still names the canonical origin,
which is what lets an old domain point clients at the new one. Responses use
`Cache-Control: public, max-age=300`. It also publishes `membership` (the current
membership mode), `identity_freshness_days` (30) and `identity_grace_days`.

### Implemented authentication

Step 2 is implemented: issuer trust, safe discovery, proof validation, challenges,
guild sessions and revalidation. Identities that are not current members join
through membership admission, described below.

`[issuers]` configures trust: `mode` (`open`, default, or `allowlist`), `allowed`,
`blocked`, `private_origins` with `private_networks` (CIDRs those origins may resolve
to), and `[[issuers.pinned]]` entries (`origin` plus up to eight `keys`, which are
discovery `kid` thumbprints). Blocked always wins. Policy is checked before any
fetch and again on every authenticated request. `[sessions] identity_grace_days`
(default 7, 0–30) sets the grace after the 30-day freshness deadline.

Discovery fetches `{issuer}/.well-known/binguschat-id` with no proxy, cookies or
redirects (`3xx` fails), a 5-second connect and 10-second total deadline, a 64 KiB
body limit and at most four concurrent fetches. The client resolves DNS itself and
connects only to the checked addresses, so rebinding cannot swap them: all
resolved addresses must be public, or inside `private_networks` for a listed
private origin. The document must name the same issuer and protocol version 1,
with 1–8 Ed25519 keys whose `kid` equals the key's RFC 7638 thumbprint. Pinned
issuers keep only pinned keys. Keys are cached for one hour per issuer (at most
1000 issuers). An unknown `kid` refreshes at most once per minute per issuer,
shared by concurrent requests; a failed fetch is not retried for 10 seconds.

Proofs are at most 8 KiB. The header must be exactly `alg`, `typ` and `kid`; any
other parameter rejects the proof. Duplicate JSON keys, numbers given as strings and
non-string audiences are rejected; unknown claims are ignored. Signatures are
verified with jose-jwt and NSec. Claims follow the ID spec: `aud` equals the guild
origin, `sub` is a canonical lowercase UUID, lifetime is at most 300 seconds, with
30 seconds of clock allowance. Profile fields fit the member columns, and an
avatar URL must be on the issuer's origin. Invalid proofs return
`400 invalid_proof`; untrusted issuers `403 issuer_not_trusted`; discovery
failures `503 issuer_unavailable`.

`POST /api/v1/auth/challenges` returns `challenge` and `expires_at`, capped at
10,000 outstanding; expired ones are deleted as new ones are created.
`POST /api/v1/auth/sessions` takes `{"proof":"...", "invite":"..."}` (invite optional) and returns `201` with
`token`, `session_id`, `member_id`, `idle_expires_at`, `identity_revalidate_at`,
`identity_hard_expires_at` and `revalidation_due`. Challenge consumption, the
member row lock, ban and generation checks, profile update and session creation
commit in one serializable transaction; a rejected request rolls back and leaves
the challenge usable. Concurrent conflicts return `503 service_busy`.

Bearer sessions are checked locally on every request: session, active member,
matching generation, ban (`403 member_banned`), issuer trust, and identity
deadlines. From day 30 responses carry `Binguschat-Revalidation-Due: true`; after
the hard deadline ordinary access returns `401 identity_revalidation_required`.
Ordinary use renews inactivity at most once an hour.
`POST /api/v1/auth/sessions/renew` extends inactivity only.
`POST /api/v1/auth/sessions/revalidate` accepts a session up to seven days past
its hard deadline, requires the same issuer and subject (`403 identity_mismatch`),
and sets freshness from the proof's `iat`. A higher security generation revokes
all of the member's sessions and returns a replacement with a new `token`;
otherwise `token` is null. A lower generation returns `403 stale_security_generation`.
`GET /api/v1/auth/sessions` lists the member's active sessions; `DELETE
/api/v1/auth/sessions/{id}` revokes one of them (`404 session_not_found` otherwise).

### Implemented membership, roles and moderation

Step 3 is implemented. `guild_settings.membership_mode` is `invite_only` (default),
`open` or `closed`, changed with `PATCH /api/v1/guild` (`manage_guild`) or locally
with `ctl membership set <mode>`. An identity
that is not a current member joins when it creates a session: `open` admits any
valid proof, `invite_only` requires an `invite` (`403 membership_required` without
one, `400 invalid_invite` if unusable), and `closed` admits nobody new. A banned
identity is refused (`403 member_banned`) before any invite is spent. Joining,
invite use and session creation commit together; a refused request spends nothing.
Former members rejoin the same member record, keeping generation and profile
versions, so leaving cannot reset revocation protection.

Roles are rows with one boolean column per permission, so adding a permission is
an ordinary migration. Implemented permissions are `manage_guild`, `manage_roles`,
`manage_invites`, `kick_members` and `ban_members`; channel and message
permissions arrive with messaging. A member's permissions are the union of the
everyone role and their assigned roles. There is no administrator bypass; only the
owner has every permission.

Positions are dense and unique: everyone is 0, custom roles 1..N, higher ranks
higher. A member's rank is their highest role's position, or the owner, who
outranks everyone and cannot be outranked. Moderation (kick, ban, deleting another
member's message, changing another member's roles) needs the permission and a
strictly higher rank, so equal ranks cannot act on each other. Roles can be created, edited, moved, assigned or removed
only when strictly below the actor's highest role (`403 insufficient_rank`), and a
role can only gain permissions the actor has (`403 cannot_grant_permission`).
Members may change their own lower roles. New roles start just above everyone. The
everyone role cannot be renamed, moved or deleted (`422 everyone_role_fixed`); its
permissions can be edited by anyone ranked above it with `manage_roles`.

Every administrative change runs in a serializable transaction that first locks
the guild row and then reads the actor's roles, so concurrent changes are
serialized and checks never use permissions a committed change has revoked.
Leaving, kicking and banning revoke the member's sessions and remove their roles;
the owner cannot leave or be kicked or banned. Moderation and role changes are
recorded in `audit_entries` with actor, target member or role, action and time.

| Endpoint | Permission | Behavior |
| --- | --- | --- |
| `GET /api/v1/guild` | member | Name, membership mode, owner |
| `PATCH /api/v1/guild` | `manage_guild` | `name`, `membership_mode` |
| `GET /api/v1/members?after=&limit=` | member | Active members by ID, up to 200 per page |
| `GET /api/v1/members/me` | member | Self, effective `permissions`, `top_role_position` |
| `GET /api/v1/members/{id}` | member | One active member |
| `DELETE /api/v1/members/me` | member | Leave (`409 owner_cannot_leave` for the owner) |
| `DELETE /api/v1/members/{id}` | `kick_members` + rank | Kick |
| `PUT /api/v1/members/{id}/roles` | `manage_roles` + rank | Replace roles (`role_ids`) |
| `GET /api/v1/roles` | member | Roles, highest first |
| `POST /api/v1/roles` | `manage_roles` | `name`, `color`, `permissions`; at most 250 roles |
| `PATCH /api/v1/roles/{id}` | `manage_roles` + rank | `name`, `color` (0 = none), `position`, `permissions` (partial) |
| `DELETE /api/v1/roles/{id}` | `manage_roles` + rank | Delete; assignments go with it |
| `GET /api/v1/bans` | `ban_members` | Bans with the member's username and display name, reason and author |
| `PUT /api/v1/bans/{memberId}` | `ban_members` + rank | Ban a member or former member (`reason` optional) |
| `DELETE /api/v1/bans/{memberId}` | `ban_members` | Unban; rejoining follows the membership mode |
| `GET /api/v1/invites` | `manage_invites` | Usable invites, without codes |
| `POST /api/v1/invites` | `manage_invites` | `max_uses` (1–1000, default 1), `expires_in_seconds` (5 min–30 days, default 7 days); code shown once |
| `DELETE /api/v1/invites/{id}` | `manage_invites` | Revoke |
| `GET /api/v1/audit?before=&limit=` | `manage_guild` | Audit entries newest first, up to 100 per page, with the current names of their actor and targets |

Invites can never grant roles. At most 1000 invites are usable at once. The
local operator can also create, list and revoke invites through `ctl invites`
(`create [--uses <n>] [--expires-in-days <n>]`, `list [--after <id>]`,
`revoke <id>`); those invites have no creating member, and the operator's list,
100 per page by ID, includes used-up and revoked invites.

Integration tests (`just guild test`) run the real application and migrations on
a throwaway PostgreSQL database (the `postgres-guild` Compose service by default,
or `GUILD_TEST_DATABASE`), with an in-memory issuer that serves discovery and
signs real Ed25519 proofs. They cover proof validation cases, replay and
concurrent challenge redemption, issuer blocking and allowlisting, key rotation
and rate-limited refresh, bad discovery documents, pinning, generations, bans,
identity deadlines and recovery, session management, membership modes and
invites, leaving and rejoining, rank and grant rules, role reordering, bans,
default channel access, private and read-only channels, override rank and grant
rules, channel ordering and deletion, idempotent sending, history cursors,
revision-checked edits, tombstones, slowmode and burst limits, event visibility,
deleted-message events, and socket closure on kick, logout, replacement and
expiry. Discovery's address checks are unit-tested; real DNS and TLS are not exercised.

### Implemented channels, messages and live events

Step 4 is implemented, including attachments and search, and so is step 5 (see
"Implemented resume, snapshots and retention" below).

**Write path.** Every durable change runs in a read-committed transaction that
first locks the single `event_heads` row, appends its events and commits them
with the change. Writes are therefore serialized and sequences are gap-free and
commit-ordered; checks made after the lock see every earlier commit. This applies
to sign-in, administration, `ctl owner set` and messages alike.

**Permissions.** Roles gain `manage_channels`, `view_channel`, `read_history`,
`send_messages` and `manage_messages`. New guilds (and existing ones, by
migration) give the everyone role `view_channel`, `read_history` and
`send_messages`, so every channel is usable without configuration. Voice adds
the channel permissions `connect`, `speak`, `video` and `stream` (resolved and
overridden like the others, see [Voice and Video](05-voice.md)) and the guild
permission `moderate_voice`; existing roles, the everyone role and new roles get
`connect` and `speak`.
`channel_role_overrides` holds nullable per-role values; a row with nothing set is
deleted. Editing overrides needs `manage_channels`, a role strictly below the
actor's highest, and the actor's own effective permission in that channel for any
value newly set to true. Hidden and missing channels both return
`404 channel_not_found`.

**Channels.** `GET /api/v1/channels` lists visible channels in order with the
caller's effective permissions (and overrides, for channel managers).
`POST` (`name`, `topic`, `slowmode_seconds` up to six hours, and `type`: `text`, the
default, or `voice`, never changed), `PATCH /{id}` (`name`, `topic`, `position`,
`slowmode_seconds`) and `DELETE /{id}` need `manage_channels`; positions are dense
from 0. Channels, snapshots and `channel.*` events carry `type`. Voice channels
have no messages: sending, editing, deleting, history and a search naming one
answer `422 not_a_text_channel`; creating one in a guild without voice answers
`501 voice_unavailable` ([Voice and Video](05-voice.md)).
Deleting hides the channel; its messages stay until an explicit purge.
`PUT`/`DELETE /api/v1/channels/{id}/overrides/{roleId}` set or clear an override.

**Messages** use HTTP; the socket only delivers events. `POST
/api/v1/channels/{id}/messages` takes `client_message_id` and `content` (1–4000
code points, not only whitespace) and needs `view_channel` and `send_messages`.
It returns `201`, or `200` with the original for a retry with the same ID and
content (`409 message_conflict` otherwise). The creation event's sequence is the
message's `cursor`. Slowmode (`429 slowmode`, with `Retry-After`) applies per
member and channel unless the member has `manage_messages` there; every member is
also limited to ten messages per five seconds across channels (`429 rate_limited`,
with `Retry-After` until the oldest of them leaves the window). `PATCH
/{messageId}` edits the author's own message with `expected_revision`
(`409 revision_conflict`, `403 not_message_author`). `DELETE /{messageId}` leaves a
tombstone (no content, `deleted: true`, revision incremented) and is allowed to
the author or with `manage_messages`. `GET` returns history: the latest or
`before` a cursor newest first, or `after` a cursor oldest first, up to 100.

**Events.** `GET /api/v1/events` upgrades to a WebSocket after bearer
authentication. The first frame is `{"v":1,"op":"ready","cursor":"…"}`; then
`{"v":1,"op":"event","cursor","type","channel_id","resource_id","revision","data"}`.
Types: `message.created|updated|deleted|reactions_updated|pinned|unpinned`, `channel.created|updated|deleted`,
`channel.permissions_updated`, `role.created|updated|deleted`,
`member.joined|updated|removed` and `guild.updated`. A dispatcher reads committed
events from PostgreSQL in order (woken after commits, polling every second) and
builds `data` from current state, so deleted content is never sent.
Voice state changes are separate ephemeral frames,
`{"v":1,"op":"voice","member_id","channel_id","self_mute","self_deaf","server_mute","camera","screen"}`,
with no cursor: they are not in the event log or replays, `channel_id` is null
once the member left voice, and only connected members who can view that voice
channel receive them (`addrs/05-voice.md` §4). Channel
events reach only members who can see the channel; permission-related events go
to everyone so clients refresh their lists. One socket per session (a new one
closes the old with 4004); queues are capped at 256 frames or 1 MiB (4008), inbound
frames at 64 KiB, and pings run every 20 seconds. Removal closes with 4003,
logout immediately and other session invalidity within 30 seconds with 4001, and
the identity hard deadline with 4009. Plain `System.Net.WebSockets`; no SignalR.

**Attachments.** Nothing is public. `POST /api/v1/attachments` takes the raw file
as the body and `filename` in the query, and returns `201` with `id`, `filename`,
`size`, `url`, `width`, `height` and `content_type`. `GET /attachments/{id}` (the
`url`) requires the bearer session of an active member; there are no signed or
anonymous links, and leaving or being removed ends access with the session.
Sent attachments are readable by every active member while their message and
channel exist (membership, not channel permissions, governs downloads; IDs are
random and unguessable). Pending uploads are visible only to their uploader.

The content type comes from the file's bytes, never from the upload: only PNG,
JPEG, GIF and WebP whose header dimensions parse (1–65535 px) are images, with
`width` and `height`; images are not decoded. Everything else, including SVG and
HTML, is `application/octet-stream`. Downloads carry `nosniff`,
`Content-Security-Policy: default-src 'none'; sandbox`,
`Cross-Origin-Resource-Policy: same-origin` and `Cache-Control: private`; images
are `inline`, everything else `attachment`. Filenames lose directories, control,
reserved and Unicode format characters (such as right-to-left overrides) and are
limited to 200 characters; files on disk are named only by attachment ID, under
an owner-only directory with symbolic links refused (adapted from the ID
service's storage; the projects keep separate copies).

Uploads stream to a temporary file and stop at `[attachments] max_upload_bytes`
(default 25 MiB, `413 attachment_too_large`); empty files are refused. Each member
may upload 10 files per minute (`429 upload_rate_limited`) and hold 10 pending
uploads (`409 too_many_pending_attachments`). Sending a message attaches up to 10
of the sender's own pending uploads by `attachment_ids`; each upload attaches
once (`400 invalid_attachments`), and content is optional when attachments are
present. Pending uploads expire after an hour. Deleting a message deletes its
attachments at once; a worker removes their files after commit, with expired
uploads and abandoned temporary files.

**Replies.** A send may name `reply_to_id`, an earlier message in the same
channel, deleted or not (`422 invalid_reply` otherwise); a retry must name the
same one. Every message response (sends, edits, history, search and message
events) carries `reply_to`: null, or a preview of the answered message with its
`id`, `cursor`, `author_member_id`, `excerpt` and `deleted`, so clients draw the
reply line without more requests. The excerpt is the start of the content, at
most 200 code points, cut before a mention it would split; it is null for a
deleted message or one with only attachments. Previews use current state, so an
edit or delete shows on the next read. Tombstones carry no preview. Purging a
channel clears references to its messages.

**Reactions.** `PUT /api/v1/channels/{id}/messages/{messageId}/reactions/{emoji}`
adds the caller's reaction and `DELETE` removes it; both answer `204`, and doing
what is already done changes nothing and emits no event. The emoji is one
URL-encoded grapheme of at most 32 UTF-16 code units that holds a symbol
(pictographs, flags' regional indicators) or is a keycap (`422 invalid_emoji`);
the guild does not know the client's emoji set. Reacting needs `view_channel`,
`read_history` and `send_messages` in the channel (`404 channel_not_found`,
`403 missing_permission`), and a live message there (`404 message_not_found`). A
message has at most 20 different emoji (`422 too_many_reactions`); each member
counts once per emoji. Every member may change reactions 20 times per five
seconds across channels (`429 rate_limited` with `Retry-After`), counted from
their `message.reactions_updated` events, which writes being serialized makes
exact.

Every message response (sends, edits, history, search and message events) carries
`reactions`: `{emoji, count, me}` in the order each emoji was first added. A new
reaction to an emoji already there does not move it; when its last reaction goes,
the emoji goes too, and added again it comes last. `me` is the requesting
member's; message events are shared by every viewer, so there it is always false
and clients keep their own. Tombstones have none: deleting a message deletes its
reactions.

Each change emits `message.reactions_updated` with the message as `resource_id`
and no revision: reactions change neither a message's revision nor an edit's
`expected_revision`. Its `data` is `{message_id, member_id, reactions}`, the
message's reactions after `member_id` changed one, with `me` describing that
member; it is null once the message is gone. Clients take the counts and their
own `me` from it when the member is them, and keep their own otherwise.

Storage is `message_reactions` (`message_id`, `member_id`, `emoji`,
`created_at`), keyed by all three so a toggle is one primary-key lookup, and
`message_reaction_counts` (`message_id`, `emoji`, `count`, `first_sequence`),
keyed by message and emoji, with a row only while its count is above zero. Both
change in the same transaction. The aggregate is what keeps the order: the
first reactor taking theirs back would move an order derived from the remaining
reactions' times. `first_sequence` is the sequence of the event that created the
row, so ties cannot happen. It also makes summaries cheap however many members
reacted: a page of messages reads at most 20 count rows per message by primary-key
prefix, and the requester's own reactions by `(message_id, member_id)` prefix of
the reactions key, two queries for a whole history page, search page or event
batch. Both cascade with their message, so purges and channel deletion need
nothing more.

**System entries.** Every message has a `kind`: `default` for members' messages,
anything else for an entry the guild wrote into the channel's history. Clients
must treat kinds they do not know as harmless: skip them, or show a generic
line. A system entry has no content, attachments or reactions. Its fields mean:

- `author_member_id`: the member it is about (who pinned; for a later greeting,
  who joined).
- `reply_to`: the message it refers to, previewed like a reply's, or null.
- `data`: a JSON object with anything else the kind needs, or null; stored as
  `jsonb` in `messages.data`, so new kinds need no schema change.
- `mentions`: members it concerns, who are notified as for a mention.

Kinds today: `pin` (the author pinned the message in `reply_to`; no data). A
greeting would be `member_joined`, authored by the new member, with no
reference. System entries cannot be edited (`422 system_message`), replied to
(`422 invalid_reply`), reacted to or pinned (`422 system_message`); they are
deleted like messages (by their author, or with `manage_messages`), which leaves
a tombstone of the same kind. Search skips them, and they count neither toward
send rate limits and slowmode nor as channel activity in polls.

**Pins.** `PUT /api/v1/channels/{id}/pins/{messageId}` pins a live member's
message and `DELETE` unpins it; both answer `204`, and doing what is already done
changes nothing and emits no event. Both need `view_channel`, `read_history` and
`manage_messages` in the channel (`404 channel_not_found`, `403
missing_permission`), and a live message there (`404 message_not_found`); system
entries cannot be pinned (`422 system_message`). There is no limit per channel.
Pinning emits `message.pinned` (the message as `resource_id`, the pinner as
`member_id`) and writes a `pin` entry, authored by the pinner, referring to the
message, with its own `message.created`; when the pinner is not the message's
author, the entry mentions the author (if still a member), which notifies them
through the usual mention paths (live events, `relevant` in polls). Unpinning
emits `message.unpinned` and writes no entry. Deleting a pinned message unpins
it silently (`message.deleted` says enough).

`GET /api/v1/channels/{id}/pins` lists pins newest first, up to `limit` (default
50, at most 100), paged with `before` = the last pin's `cursor`; it needs
`view_channel` and `read_history`. Each pin is `{cursor, pinned_by_member_id,
pinned_at, message}`, where `cursor` is the sequence of the `message.pinned` event
and `message` the full message response. `message.pinned` carries that pin
object as `data` (null once unpinned again), `message.unpinned` carries
`{message_id}`. Every message response carries `pinned`, so clients can offer Pin
or Unpin without listing pins.

Storage is `message_pins` (`message_id` primary key, `channel_id`,
`pinned_by_member_id`, `sequence`, `pinned_at`), with a unique index on
`(channel_id, sequence)`: a page is one index range scan in either direction,
however many pins a channel has, and `pinned` for a page of messages is one
primary-key lookup. Rows cascade with their message, so purges need nothing more.

**Mentions** are written `<@member-id>` in content. Up to 50 active members per
message are recorded in `message_mentions` on send and edit, cleared on delete,
and returned as `mentions`.

**Search.** `GET /api/v1/search/messages` filters by `q` (words in any language:
a generated `tsvector` with the `simple` configuration and a GIN index, queried
with `websearch_to_tsquery`, so "phrases", `OR` and `-word` work), `author_id`,
`channel_id`, `mentions` (each repeatable, up to 10), `has=attachment|image`,
and `from`/`until` send times. Results are newest first, up to 50, paged with
`before` = the last cursor. Only channels the searcher can view and read are
searched, whatever the filters request; deleted messages and system entries never match. Invalid
filters return `422 invalid_search`.

### Implemented resume, snapshots and retention

`GET /api/v1/snapshot` returns `cursor`, `guild`, `self` (member, effective
permissions and highest role position), visible `channels` (with the caller's
permissions, and overrides for channel managers) and `roles`, all read in one
repeatable-read transaction together with the event head. Writes commit in event
order, so that state reflects exactly the events up to `cursor`. Members and
history stay paged.

`GET /api/v1/events?after=<cursor>` resumes. Before upgrading, under the
dispatcher's delivery lock, the server checks the cursor: one beyond the event
head is `400 invalid_cursor`; one whose following events are no longer retained,
or more than 200 events or 512 KiB behind, is `409 resync_required` (load a snapshot and
reconnect after its cursor). Otherwise the socket opens with
`{"op":"ready","cursor":<after>,"resumed":true}`, the missed events follow in
order (built from current state and filtered by current permissions, so deleted
content is never replayed), then live events. Registering the connection before
releasing the lock means nothing falls between replay and live delivery, and live
delivery skips events at or before the connection's cursor, so a snapshot slightly
ahead of delivery causes no duplicates. Without `after`, `resumed` is false and
the stream starts at the current cursor.

`[events] retention_hours` (default 24, 1–168) bounds stored events. A worker
deletes older events every five minutes, in batches, and never deletes events the
dispatcher has not delivered.

Recommended client flow: on first start, load the snapshot and connect with its
cursor; keep the latest event cursor; on reconnect, resume with it; on
`resync_required`, load a new snapshot and connect with its cursor.

### Implemented retention and operator commands

Step 6 is implemented. A retention worker runs every five minutes in batches of
1000 and deletes sessions that are revoked, idle-expired or past the revalidation
recovery window; expired challenges; revoked, expired or used-up invites; and
audit entries older than `[retention] audit_days` (default 180). Attachment and
event retention run in their own workers (see above).

Deleted channels keep their content until an operator runs
`ctl channels purge <id> --confirm` (only accepted for deleted channels). The
worker then removes the channel's attachment files and rows, messages and
mentions in batches, and finally the channel and its overrides.

`ctl sessions revoke` revokes one member's sessions or everyone's and closes their
event sockets at once; the control host shares the public application's event hub,
dispatcher and signal. `ctl issuers` prints the configured issuer policy (it is
configuration, so changes need a restart) with active members per issuer and
whether each is trusted. `ctl diagnostics` prints member, session, connection,
event (head and delivered cursor), channel, message and attachment counts.
`ctl membership set` applies at once without a restart: it records
`ctl.membership.set`, emits `guild.updated` and updates the discovery document.
Setting the current mode changes nothing. `ctl channels create` adds a channel at the
end, with the same limits as `POST /api/v1/channels`, records `ctl.channel.create` and
emits `channel.created`. Operator actions are recorded in the audit log.

The same binary supports `ctl status`, `ctl owner set <issuer> <subject>`,
`ctl membership set open | invite_only | closed`, `ctl sessions revoke --member <id> | --all`,
`ctl channels create <name> [--topic <text>] [--slowmode <seconds>] [--voice]`, `ctl channels deleted`,
`ctl channels purge <id> --confirm`, `ctl issuers` and `ctl diagnostics`.
Owner setup creates a pending identity without a fabricated profile or session;
ID proof verification is still required once authentication is implemented.
Repeating the same owner is a no-op; changing owners requires `--replace`.
Ownership updates and audit entries commit atomically. The private local control
host follows the ID service's Unix-socket/loopback fallback and credential model,
using a separate `binguschat-guild/control` directory and TCP fallback port 9842.
The public host excludes the administrative controller entirely.

### Moving to another origin

An origin change is deliberate. The operator stops the guild, sets the new
`origin` in its configuration and runs `binguschat-guild origin set <origin>`
(`--config <path>` before `set` when needed), then starts the guild again. The
command works on the database directly, not through the control host. The
argument must be a canonical origin equal to the configured one, so a typo in
either changes nothing. In one transaction it replaces the persisted origin,
revokes every guild session, because proofs are audience-bound (§1), and records an
`origin.set` audit entry. Members, roles, bans, invites, channels, messages,
attachments and the guild UUID are kept. Setting the origin already persisted
is a no-op, and a database the guild has never started on is refused. A running
instance keeps the origin it loaded at startup until it restarts.

Clients that saved the old origin find the guild again only if the old domain
keeps serving this guild's discovery document, which names the new origin (§3).
They ask the user before following the move and then sign in again. The old
domain must not redirect, since discovery treats `3xx` as a failure.

Development uses a separate `postgres-guild` Compose service with database
`binguschat-guild`, a dedicated volume and host binding `127.0.0.1:5433`.
The guild HTTP listener defaults to `127.0.0.1:8081`. See
[the guild README](../guild/README.md) for configuration and command examples.

## 9. Voice, attachments and later work

Implement text and reliable reconnects before voice. Proposed voice direction:
WebRTC with Opus, a maintained SFU/media implementation and TURN for restrictive
networks. The guild authorizes room membership; the media component transports
audio. Do not implement ICE, DTLS-SRTP or an audio router from scratch.

Voice admission needs short-lived, room-scoped credentials and active enforcement
of bans, permissions and guild session deadlines at the media component. Media
credentials expiring only at connection time are insufficient. Server transport
encryption is not end-to-end encryption. [Voice and Video](05-voice.md) specifies
voice channels on LiveKit.

Defer attachments, rich embeds, reactions, search, direct messages, bots,
multi-instance operation and end-to-end encryption. Future attachments use a
separate blob pool with channel authorization, quotas and orphan cleanup;
private content must not inherit public immutable-avatar delivery semantics.
Temporary guilds can be shut down by the operator; automatic lifecycle and
destruction policies need a separate explicit retention design.

## 10. Implementation order and acceptance

1. Project, configuration, PostgreSQL migrations, health checks and local owner setup.
2. Issuer trust/discovery, challenge redemption, sessions and revalidation.
3. Membership, invites, bans and the minimal role/channel permission model.
4. Text message history, idempotent sending, editing and deletion; then message
   search (text, author, mentions, dates, attachments) and attachments uploaded
   over HTTP and referenced by ID when sending.
5. Transactional events, WebSocket delivery, snapshots and replay after restart.
6. Retention, audit, resource limits and operator commands.
7. Choose and specify the voice/media implementation, then integrate it.

Test each boundary as it lands. Authentication tests must cover replay races,
wrong issuer/audience/key, SSRF/DNS rebinding, generation rollback, issuer blocking,
ID outages and continuously connected sessions passing their hard deadline.
Use actual PostgreSQL for concurrency-sensitive tests. Messaging tests must cover
lost responses, duplicate sends, concurrent permission revocation, commit-order
replay, restart after commit, deleted content, missing history and slow consumers.

## 11. References

- [ID Service and Guild Authentication](01-id-service.md): identity protocol and outage policy.
- [ASP.NET Core WebSockets](https://learn.microsoft.com/en-us/aspnet/core/fundamentals/websockets?view=aspnetcore-10.0): transport and keepalive support.
- [RFC 8825](https://www.rfc-editor.org/rfc/rfc8825.html): WebRTC protocol overview, including native endpoints.
- [RFC 8827](https://www.rfc-editor.org/rfc/rfc8827.html): WebRTC security architecture.
