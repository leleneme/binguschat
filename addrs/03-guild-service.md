# Guild Service

Guild membership, authentication, permissions, channels, messages and live
events. Identity proofs, issuer discovery and session freshness are defined in
[ID Service and Guild Authentication](01-id-service.md); voice in
[Voice and Video](05-voice.md).

## 1. Deployment and ownership

Each instance serves exactly one guild with one canonical HTTPS origin and a
stable guild UUID. Guilds are independent and share nothing with each other.

The guild owns its members, roles, invitations, bans, channels, messages and
sessions. It never receives an ID password, recovery code or ID session, and
needs no ID connection for ordinary activity.

## 2. Identity and membership

An account is `(issuer, subject)`; its member record has a separate immutable
UUID that messages, permissions and bans reference. The guild keeps the signed
public profile and its version, updated only by verified proofs with a newer
version, and never fetches avatar URLs.

| Policy | Default and behavior |
| --- | --- |
| Issuer trust | `open`: any valid issuer except blocked origins; optional `allowlist` and key pinning |
| New membership | `invite_only`; also `open` or `closed` |
| Existing members | Reconnect without an invite unless banned or their issuer is no longer trusted |

Blocked issuers and bans always win; an invite cannot override them or grant
roles. Leaving, kicking and banning revoke the member's sessions and remove
their roles. Former members rejoin the same member record, keeping generation
and profile versions, so leaving cannot reset revocation protection. The owner
is set by local administration, cannot leave, be kicked or banned, and only
changes by explicit operator action.

## 3. Connection and sessions

### Canonical origin discovery

The origin a user enters or saves is only a starting point. On every initial
connection (adding a guild, starting the client, or after the guild session was
discarded) the client fetches `/.well-known/binguschat-guild` from it:

```json
{"origin":"https://guild.example", "guild_id":"uuid", "protocol_version":1,
 "membership":"invite_only", "identity_freshness_days":30, "identity_grace_days":7}
```

- The fetch is HTTPS, bounded, and follows no redirects (`3xx` is a failure).
  Both origins must be canonical (ID spec §4).
- If `origin` equals the origin fetched from, that is the canonical origin.
- Otherwise the client follows at most one hop: it fetches the document from the
  named origin, which must name itself; a chain or loop is refused. Nothing from
  the first document carries over.
- Before following a hop, or replacing a saved guild's origin, the client shows
  both origins and asks the user.
- The client shows the canonical origin as the guild's identity.

The canonical origin is then the only origin used: the challenge comes from it,
it is sent as `guild` to the ID server (becoming the proof's `aud`), the proof
goes to it, and all HTTP and WebSocket traffic uses it. Otherwise a malicious
guild could relay an honest guild's challenge and sign in there as the user.
The guild accepts a proof only when `aud` equals its own canonical origin, which
its discovery document always names regardless of the `Host` the request used.
The document is cached publicly for 300 seconds.

### Admission

1. `POST /api/v1/auth/challenges` answers `challenge` and `expires_at` (five
   minutes, 32 random bytes as unpadded base64url).
2. The client obtains a proof from its ID server (ID spec §5).
3. `POST /api/v1/auth/sessions` with `{"proof":"...", "invite":"..."}` (invite
   optional) answers `201` with `token`, `session_id`, `member_id`,
   `idle_expires_at`, `identity_revalidate_at`, `identity_hard_expires_at` and
   `revalidation_due`.

An identity that is not a member joins under the membership mode: `open` admits
any valid proof, `invite_only` needs an invite (`403 membership_required`
without one, `400 invalid_invite` if unusable), `closed` admits nobody new. A
banned identity is refused (`403 member_banned`) before an invite is spent. A
refused request spends nothing and leaves the challenge usable; a challenge is
redeemed at most once.

Proofs follow the ID spec, with these guild-side rules: at most 8 KiB; header
exactly `alg`, `typ` and `kid`; unknown claims ignored; `sub` a lowercase UUID;
the avatar URL on the issuer's origin. Errors: `400 invalid_proof`,
`403 issuer_not_trusted`, `503 issuer_unavailable` (discovery failed). Challenge
and session creation are rate-limited per client address (`429 rate_limited`).

### Sessions

Every request is checked locally: session, active member, generation, ban
(`403 member_banned`), issuer trust and identity deadlines. From day 30 answers
carry `Binguschat-Revalidation-Due: true`; after the hard deadline ordinary
access answers `401 identity_revalidation_required`. Ordinary use renews
inactivity (at most hourly); connections alone do not.

- `POST /api/v1/auth/sessions/renew` extends inactivity only.
- `POST /api/v1/auth/sessions/revalidate` with a proof accepts a session up to
  seven days past its hard deadline (unless revoked, banned or idle-expired). The
  proof must be for the same identity (`403 identity_mismatch`) and sets
  freshness from its `iat`. A higher generation revokes all the member's
  sessions and answers a replacement `token`; otherwise `token` is null. A lower
  one answers `403 stale_security_generation`.
- `GET /api/v1/auth/sessions` lists the member's sessions; `DELETE
  /api/v1/auth/sessions/{id}` revokes one (`404 session_not_found`), including
  logout.

## 4. Permissions and ranks

| Permission | Scope |
| --- | --- |
| `view_channel`, `read_history`, `send_messages`, `manage_messages` | Channel |
| `connect`, `speak`, `video`, `stream` | Channel (voice) |
| `manage_channels`, `manage_emojis`, `manage_roles`, `manage_invites`, `manage_guild`, `kick_members`, `ban_members`, `moderate_voice` | Guild |

A member's guild permissions are the union of the everyone role and their roles.
Channel permissions on a role are its defaults; a channel can override each per
role with true or false, and null inherits. Each role resolves on its own and the
results are united, so a false on one role never cancels a true from another.
Without `view_channel` no other channel permission applies. The owner has
everything; there is no administrator bypass. The everyone role starts with
`view_channel`, `read_history`, `send_messages`, `connect` and `speak`.

Role positions are dense: everyone is 0, custom roles 1..N, higher outranks. A
member's rank is their highest role's position; the owner outranks everyone.

- Acting on another member (kick, ban, deleting their message, changing their
  roles, voice moderation) needs the permission and a strictly higher rank.
- Roles and channel overrides can be created, edited, moved, assigned or removed
  only for roles strictly below the actor's highest (`403 insufficient_rank`),
  and can only gain permissions the actor has, in that channel for overrides
  (`403 cannot_grant_permission`).
- The everyone role cannot be renamed, moved or deleted
  (`422 everyone_role_fixed`).

Every operation checks authorization against committed state, including history,
events and downloads; a channel ID or an open socket is not authorization.
Granting history access reveals the channel's whole retained history.

## 5. HTTP conventions

Paths are under `/api/v1`, with the ID service's error envelope, body rules and
status conventions (ID spec §10). Secret-bearing answers are `no-store` and
authenticated resources are never publicly cacheable. Hidden and missing
channels both answer `404 channel_not_found`; a missing permission answers
`403 missing_permission`. Rate limits answer `429` with `Retry-After`. Capacity
limits answer `503 service_busy` with `Retry-After`.

Requests, the event socket's upgrade included, carry the protocol version in
`Binguschat-Protocol` (ID spec §10). LiveKit's webhook does not.

## 6. Guild administration

| Endpoint | Permission | Behavior |
| --- | --- | --- |
| `GET /api/v1/guild` | member | Name, membership mode, owner, icon |
| `PATCH /api/v1/guild` | `manage_guild` | `name`, `membership_mode` |
| `PUT /api/v1/guild/icon` | `manage_guild` | Raw square PNG, JPEG or WebP body |
| `DELETE /api/v1/guild/icon` | `manage_guild` | Removes the icon |
| `GET /icons/{hash}.webp` | member | The guild's current icon |
| `GET /api/v1/emojis` | member | The guild's custom emojis |
| `POST /api/v1/emojis?name=` | `manage_emojis` | Raw PNG, JPEG, WebP or GIF body |
| `PATCH /api/v1/emojis/{id}` | `manage_emojis` | `name` |
| `DELETE /api/v1/emojis/{id}` | `manage_emojis` | Delete |
| `GET /emojis/{hash}.webp` | member | The image of a current emoji |
| `GET /api/v1/members?after=&limit=` | member | Active members by ID, up to 200 per page |
| `GET /api/v1/members/me` | member | Self, effective `permissions`, `top_role_position` |
| `GET /api/v1/members/{id}` | member | One active member |
| `DELETE /api/v1/members/me` | member | Leave (`409 owner_cannot_leave`) |
| `DELETE /api/v1/members/{id}` | `kick_members` + rank | Kick |
| `PUT /api/v1/members/{id}/roles` | `manage_roles` + rank | Replace roles (`role_ids`) |
| `GET /api/v1/roles` | member | Roles, highest first |
| `POST /api/v1/roles` | `manage_roles` | `name`, `color`, `permissions`; at most 250 roles; new roles sit just above everyone |
| `PATCH /api/v1/roles/{id}` | `manage_roles` + rank | `name`, `color` (0 = none), `position`, `permissions` (partial) |
| `DELETE /api/v1/roles/{id}` | `manage_roles` + rank | Delete with its assignments |
| `GET /api/v1/bans` | `ban_members` | Bans with username, display name, reason and author |
| `PUT /api/v1/bans/{memberId}` | `ban_members` + rank | Ban a member or former member (`reason` optional) |
| `DELETE /api/v1/bans/{memberId}` | `ban_members` | Unban |
| `GET /api/v1/invites` | `manage_invites` | Usable invites, without codes |
| `POST /api/v1/invites` | `manage_invites` | `max_uses` (1–1000, default 1), `expires_in_seconds` (5 min–30 days, default 7 days); the code is shown once |
| `DELETE /api/v1/invites/{id}` | `manage_invites` | Revoke |
| `GET /api/v1/audit?before=&limit=` | `manage_guild` | Audit entries newest first, up to 100, with current names of actor and targets |

**Guild icon**: the guild object carries `icon`, the icon's URL or null, and
`icon_hash`, its SHA-256 as lowercase hex or null; clients cache the icon by
hash. Uploads are square, not animated PNG, JPEG or WebP images up to 5 MiB
(`400 invalid_image`, `415 unsupported_media_type`, `413 request_too_large`,
`422 image_not_square|image_too_large|animated_image`). Both icon endpoints
answer with the guild object, and a change emits `guild.updated`. A hash other
than the current one answers `404 icon_not_found`.

**Custom emojis**: a guild has any number of them. An emoji is `{id, name,
url, hash, animated, creator_id}`, where `creator_id` is the uploader or null;
`name` is 2–32 characters of `A-Z`, `a-z`, `0-9` and `_`, unique in the guild (`422 invalid_emoji_name`, `409 emoji_name_taken`,
`404 emoji_not_found`). Uploads are PNG, JPEG, WebP or GIF images up to
1 MiB (`400 invalid_image`, `415 unsupported_media_type`,
`413 request_too_large`, `422 image_too_large`); animated GIF and WebP stay
animated. Creating answers `201` with the emoji. Images are cached by `hash`
like the icon, and a hash no emoji uses answers `404 emoji_not_found`.

At most 1000 invites are usable at once. Moderation, role, channel and operator
changes are recorded in the audit log with actor, target, action and time.

## 7. Channels

A channel has a `type`, `text` (default) or `voice`, fixed at creation.

- `GET /api/v1/channels` lists visible channels in order, with the caller's
  effective permissions (and the overrides, for channel managers).
- `POST /api/v1/channels` (`name`, `topic`, `slowmode_seconds` up to six hours,
  `type`), `PATCH /api/v1/channels/{id}` (`name`, `topic`, `position`,
  `slowmode_seconds`) and `DELETE /api/v1/channels/{id}` need
  `manage_channels`. Positions are dense from 0. Creating a voice channel in a
  guild without voice answers `501 voice_unavailable`.
- `PUT`/`DELETE /api/v1/channels/{id}/overrides/{roleId}` set or clear a role's
  overrides (§4).
- Deleting hides a channel; its content stays until an operator purges it.
- Voice channels have no messages: sending, editing, deleting, history and
  searching one answer `422 not_a_text_channel`.

## 8. Messages

Messages are written over HTTP; the socket only delivers events.

### Message object

Every message answer (sends, edits, history, search, pins and events) has `id`,
`channel_id`, `author_member_id`, `client_message_id`, `kind`, `content`,
`data`, `attachments`, `embeds`, `mentions`, `reply_to`, `reactions`, `pinned`,
`deleted`, `revision`, `created_at`, `edited_at`, and `cursor` (the sequence of
its creation event, which orders a channel).

### Sending, editing and deleting

`POST /api/v1/channels/{id}/messages` needs `view_channel` and `send_messages`
and takes:

- `client_message_id`: a client UUID for idempotency. A retry with the same ID
  and content answers `200` with the original; different content answers
  `409 message_conflict`.
- `content`: 1–4000 code points, not only whitespace; optional when attachments
  are present. Plain text; mentions are written `<@member-id>` and custom
  emojis `<:name:emoji-id>`; clients show one with an unknown ID as `:name:`.
- `attachment_ids`: up to 10 of the sender's pending uploads, each used once
  (`400 invalid_attachments`).
- `reply_to_id`: an earlier message in the same channel, deleted or not
  (`422 invalid_reply`); a retry must name the same one.

It answers `201`. Slowmode applies per member and channel unless the member has
`manage_messages` there (`429 slowmode`); every member may also send ten
messages per five seconds across channels (`429 rate_limited`).

`PATCH .../messages/{messageId}` edits the author's own message with
`expected_revision` (`409 revision_conflict`, `403 not_message_author`).
`DELETE .../messages/{messageId}`, by the author or with `manage_messages`,
leaves a tombstone: no content, attachments, embeds, reactions or reply preview,
`deleted: true`, revision incremented. Deletion does not reach backups or
clients that already received the message.

`GET .../messages` returns history: the latest or `before` a cursor newest
first, or `after` a cursor oldest first, up to 100.

### Mentions and replies

Up to 50 mentioned active members are recorded on send and edit and returned as
`mentions`.

`reply_to` is null or a preview of the answered message: `id`, `cursor`,
`author_member_id`, `excerpt` and `deleted`. The excerpt is the start of the
content, at most 200 code points, never splitting a mention; null for a deleted
or attachment-only message. Previews reflect current state.

### Reactions

`PUT`/`DELETE /api/v1/channels/{id}/messages/{messageId}/reactions/{emoji}` add
or remove the caller's reaction (`204`; repeating changes nothing). The emoji is
one URL-encoded grapheme of at most 32 UTF-16 code units that holds a symbol or
is a keycap, or a custom emoji of this guild written `custom:{emoji-id}`
(`422 invalid_emoji`, also for an ID that is not one of the guild's emojis; a
reaction with a deleted emoji can still be removed). It needs `view_channel`,
`read_history` and `send_messages` and a live message (`404 message_not_found`).
A message has at most 20 different emoji (`422 too_many_reactions`); a member may change
reactions 20 times per five seconds (`429 rate_limited`).

`reactions` is `[{emoji, count, me}]` in the order each emoji was first added;
an emoji whose last reaction goes is dropped, and added again it comes last. In
events `me` is always false, since events are shared by every viewer. Reactions
do not change a message's revision.

### System entries

`kind` is `default` for members' messages; anything else is an entry the guild
wrote itself. Clients skip kinds they do not know or show a generic line. A
system entry has no content, attachments or reactions;
`author_member_id` is the member it is about, `reply_to` the message it refers
to, `data` a JSON object or null, and `mentions` the members to notify.

Kinds: `pin` (the author pinned the message in `reply_to`).

System entries cannot be edited, replied to, reacted to or pinned
(`422 system_message`, `422 invalid_reply`). They are deleted like messages,
leaving a tombstone of the same kind. Search skips them, and they count neither
toward rate limits nor as activity in polls.

### Pins

`PUT`/`DELETE /api/v1/channels/{id}/pins/{messageId}` pin or unpin a live
member's message (`204`; repeating changes nothing). They need `view_channel`,
`read_history` and `manage_messages`. There is no limit per channel. Pinning
emits `message.pinned` and writes a `pin` entry by the pinner, which mentions
the message's author when it is someone else. Unpinning emits
`message.unpinned` and writes no entry. Deleting a pinned message unpins it
silently.

`GET /api/v1/channels/{id}/pins?before=&limit=` (`view_channel`,
`read_history`) lists pins newest first, up to 100 (default 50). A pin is
`{cursor, pinned_by_member_id, pinned_at, message}`, where `cursor` is the
sequence of its `message.pinned` event.

### Attachments

- `POST /api/v1/attachments?filename=` with the raw file as body answers `201`
  with `id`, `filename`, `size`, `url`, `width`, `height`, `content_type`,
  `hash` and `thumbnail_hash`. `hash` is the SHA-256 of the content in lowercase
  hex, null for uploads older than this field. Equal hashes mean equal content.
  Uploads are limited to `[attachments] max_upload_bytes` (default 25 MiB,
  `413 attachment_too_large`), 10 per minute (`429 upload_rate_limited`) and
  10 pending (`409 too_many_pending_attachments`); empty files are refused.
  Unsent uploads expire after an hour and are visible only to their uploader.
- `GET /attachments/{id}` (the `url`) needs the bearer session of an active
  member. Sent attachments are readable by every active member while their
  message and channel exist.
- The content type comes from the bytes: PNG, JPEG, GIF and WebP with parseable
  dimensions are images with `width` and `height`. MP4, QuickTime, WebM and
  Matroska files with a video track are `video/…`, also with `width` and
  `height`, as shown upright. Everything else is `application/octet-stream`.
  Downloads answer `Range` requests and carry `nosniff`,
  `Content-Security-Policy: default-src 'none'; sandbox`,
  `Cross-Origin-Resource-Policy: same-origin` and `Cache-Control: private`;
  images are `inline`, everything else `attachment`.
- Filenames lose directories and control, reserved and Unicode format
  characters, and are cut to 200 characters.
- `PUT /api/v1/attachments/{id}/thumbnail` with a JPEG as body, up to 1 MiB and
  16 megapixels, gives the uploader's own unsent video a thumbnail and answers
  `204`; the first one stays. Other files answer `422 not_a_video`. The guild
  never decodes the video: the thumbnail is what the uploader sent, encoded again
  to fit 800 × 600 without metadata.
- `GET /attachments/{id}/thumbnail` answers it as `image/jpeg` to whoever may
  download the video. `thumbnail_hash` is its SHA-256, null when there is none.
- Deleting a message deletes its attachments.

### Embeds

`embeds` holds the previews of the links in a message, read by the guild:

```json
{"url":"https://x.com/…","site_name":"X","title":"…","description":"…",
 "image":{"url":"https://…","width":720,"height":1280},
 "video":{"url":"https://…","content_type":"video/mp4","width":720,"height":1280},
 "published_at":"…"}
```

- `url` is the link as written. Everything but `url` and `site_name` may be null.
  Text is plain text. `image` and `video` are HTTPS URLs on other servers;
  `video` is a file (`video/mp4` or `video/webm`), never a page.
- Sending and editing never wait for previews. They arrive later with
  `message.embeds_updated` and do not change `revision`; clients ignore the
  event for a revision they do not have. A link without a preview has no entry.
- The first four different links get one, except links to images and those in
  code, spoilers or `[text](url)`.
- Previews come from a page's Open Graph tags, and for posts on X from an FxEmbed
  API. The guild asks as `binguschat`, over HTTPS and to public addresses only.
- Answers, failures included, are cached by canonical URL: without fragment and
  tracking parameters, and one form for each post on X and video on YouTube. The
  guild honours `429` and `Retry-After` and limits requests per site and new
  links per member.

### Search

`GET /api/v1/search/messages` filters by `q` (full-text words in any language;
"phrases", `OR` and `-word` work), `author_id`, `channel_id`, `mentions` (each
repeatable, up to 10), `has=attachment|image`, and `from`/`until`. Results are
newest first, up to 50, paged with `before`. Only channels the caller can view
and read are searched; deleted messages and system entries never match. Invalid
filters answer `422 invalid_search`.

## 9. Live events

### Snapshot

`GET /api/v1/snapshot` returns `cursor`, `guild`, `self` (member, permissions,
top role position), visible `channels` (with permissions, and overrides for
channel managers), `roles` and `emojis`, consistent with the events up to
`cursor`.
Members and history stay paged.

### Socket

`GET /api/v1/events[?after=<cursor>]` upgrades to a WebSocket after bearer
authentication (header, never the URL). Frames:

```json
{"v":1,"op":"ready","cursor":"…","resumed":false}
{"v":1,"op":"event","cursor":"…","type":"message.created","channel_id":"…","resource_id":"…","revision":1,"data":{}}
```

Cursors are strings. Event types:
`message.created|updated|deleted|reactions_updated|embeds_updated|pinned|unpinned`,
`channel.created|updated|deleted|permissions_updated`,
`role.created|updated|deleted`, `emoji.created|updated|deleted`,
`member.joined|updated|removed`,
`guild.updated`.

`data` is built from current state when the event is delivered, so deleted or
no-longer-visible content is never sent: `data` is null when the resource no
longer exists. Message events carry the message object; `message.reactions_updated`
carries `{message_id, member_id, reactions}` with `me` for that member;
`message.embeds_updated` `{message_id, revision, embeds}`;
`message.pinned` the pin object; `emoji.created|updated` the emoji object; `message.unpinned` `{message_id}`. Channel
events reach only members who can see the channel; permission-related events go
to everyone so clients refresh their visible state.

Delivery is at least once and in order; clients deduplicate by cursor and
ignore older revisions.

**Resume.** With `after`, the socket opens with `resumed: true` and replays the
missed events (filtered by current permissions), then continues live. A cursor
beyond the head answers `400 invalid_cursor`; one whose events are no longer
retained, or more than 200 events or 512 KiB behind, answers
`409 resync_required`: load a snapshot and connect after its cursor. Without
`after`, the stream starts at the current head. Events are retained for
`[events] retention_hours` (default 24, 1–168).

**Limits and closing.** One socket per session; a new one closes the old with
4004. Inbound frames are at most 64 KiB, and a client too slow to read is closed
with 4008 and should resume. Pings run every 20 seconds. Close codes: 4001
session no longer valid (at once on logout, within 30 seconds otherwise), 4003
removed from the guild, 4009 identity hard deadline.

### Presence

Each session reports `PUT /api/v1/presence {"status"}`: `online`, `idle`,
`dnd`, `invisible` or `offline`. It holds for a lease (`{"lease_seconds"}` in
the answer, 5 minutes) that clients renew halfway through; the lease running
out, `offline`, revoking the session or the member leaving end it. Sockets and
polls do not count as presence.

A member shows the most present status of their live sessions (online, then
dnd, then idle), else offline; invisible counts as offline.
`GET /api/v1/presence` lists `[{"member_id","status"}]` for everyone not
offline. Changes reach every socket as ephemeral
`{"v":1,"op":"presence","member_id","status"}` frames, at most once a second
per member. Presence is not persisted: after a guild restart everyone is
offline until they report again.

### Typing

`POST /api/v1/channels/{id}/typing` (same checks as sending; `204`) sends
connected members who can view the channel, except the typist, an ephemeral
`{"v":1,"op":"typing","channel_id","member_id"}` frame. It holds for about 10
seconds or until the member's next message there; clients repeat it while the
user types. Reports closer than 3 seconds per member and channel are dropped.

### Voice

Voice state frames (`op: "voice"`) are ephemeral too; see
[Voice and Video](05-voice.md) §4.

Ephemeral frames have no cursor and are never replayed.

## 10. Background polling

Clients keep a socket only to guilds the user is actively in. For the others
they poll for mentions and activity:

```
GET /api/v1/events/poll?after=<cursor>&wait=<seconds>
```

- Usual bearer checks apply. Without `after`, it answers at once with the
  current head as `cursor`; a snapshot cursor works too.
- If nothing visible to the caller follows `after`, the guild holds the request
  up to `wait` seconds (0–30, default 0). One held poll per session; a new one,
  logout, removal, revocation or shutdown releases the previous one, which
  answers with what it has.
- Answer:

  ```json
  {"v":1,"cursor":"…","more":false,"retention_seconds":86400,
   "relevant":[{"v":1,"op":"event","cursor":"…","type":"message.created", "…":"…"}],
   "activity":{"events":42,"channels":[{"channel_id":"…","messages":17}]}}
  ```

  `cursor` is the last event covered; poll next after it. `relevant` holds, in
  full and in order, the events that concern the caller: `message.created` and
  `message.updated` in a visible channel whose message currently mentions the
  caller, and `member.updated` / `member.removed` for the caller. They are the
  socket's frames, built the same way. `activity.events` counts every event the
  caller may see in the range; `activity.channels` counts members' new messages
  per visible channel.
- One answer covers at most 10,000 events and 200 relevant ones; hitting either
  ends it early with `more: true`, and the client polls again at once.
  `retention_seconds` is the event retention, so clients poll well within it.
- Errors: `400 invalid_cursor`, `409 resync_required`.
- Which events concern the caller grows with features; client and guild change
  it together under the frame version `v`.

## 11. Operation

- Configuration is a TOML file: origin, listener, database, `[issuers]` (`mode`,
  `allowed`, `blocked`, `private_origins` with `private_networks`, and
  `[[issuers.pinned]]` with up to eight key IDs), `[sessions]
  identity_grace_days` (default 7, 0–30), `[events]`, `[attachments]`,
  `[embeds]` (`enabled`, `cache_hours`, default 8, and `fxembed_api`),
  `[retention] audit_days` (default 180) and `[voice]`. Unknown settings stop
  startup.
- `/health/live` and `/health/ready` report liveness and readiness.
- Local administration is the binary's `ctl` subcommand over a private control
  socket, like the ID service: `status`, `owner set <issuer> <subject>
  [--replace]`, `membership set <mode>`, `sessions revoke --member <id> | --all`,
  `invites create|list|revoke`, `channels create|deleted|purge <id> --confirm`,
  `issuers` and `diagnostics`. Operator actions are audited and take effect at
  once.

### Moving to another origin

The operator stops the guild, sets the new `origin` in its configuration, runs
`binguschat-guild origin set <origin>` (which must match it) and starts the
guild. This replaces the stored origin and revokes every guild session, since
proofs are audience-bound; everything else is kept. Clients that saved the old
origin find the guild again only if the old domain keeps serving this guild's
discovery document, which names the new origin (§3). The old domain must not
redirect.
