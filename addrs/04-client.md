# Desktop Client and Shared Core

The desktop client and the native core it is built on. Protocol rules are in
[ID Service and Guild Authentication](01-id-service.md) and
[Guild Service](03-guild-service.md); the client implements them and does not
redefine them. Voice is in [Voice Client](06-voice-client.md).

## 1. Shape

```
client-qt/
  core/    binguschat_core: protocol, state, threads, storage; C++26, no Qt
  voice/   binguschat_voice: the voice engine behind a C API
  ui/      binguschat_ui: Qt 6 Quick application
```

The core holds every protocol, security and state rule, so other platforms can
reuse it unchanged; UIs only render and collect input and never talk to servers.
The core builds and tests without Qt.

Inside the core one coordinator thread owns all client state. Other threads each
own one resource (the HTTP network thread, one WebSocket thread per active guild,
the SQLite storage thread, the voice engine) and talk to the coordinator only
through messages posted to its inbox. Timers are deadlines kept by the
coordinator.

## 2. Core interface

```cpp
class Core {
public:
    // wake is called from a core thread when events are ready. It must be
    // thread-safe, must not block and must not call into Core.
    Core(Config config, std::function<void()> wake);

    void submit(Command command);   // never blocks
    std::vector<Event> drain();     // on the UI thread
};
```

- `Command` and `Event` are `std::variant`s of plain structs. Commands carry a
  request ID, and their outcome comes back as events naming it; other events
  report state changes, connection status and prompts that need the user.
- Core types use UTF-8 `std::string`, `std::chrono` and the core's ID types; Qt
  types never enter the core.
- Published state is immutable (`std::shared_ptr<const T>`); a change publishes
  a new value.
- Large payloads (attachments, avatars) are passed as file paths in the core's
  cache directory.
- Video frames bypass the coordinator: `Core::camera_input()`,
  `Core::screen_input()` and `Core::video_feed(member, source)` connect the UI
  directly to the voice engine.

The first event is always `Restored`: the account, guilds, cached guild states,
unsent messages, drafts and settings saved by an earlier run.

## 3. Accounts

- `SignIn` → `SignedIn` or `SignInFailed`. After login the core reads
  `GET /api/v1/me`; if the server's issuer differs from the origin the user
  signed in at, sign-in fails with `issuer_mismatch`.
- Failures carry a kind (invalid input, not signed in, network, TLS, timeout,
  server, protocol, declined), the server's error code when there is one, and a
  message.
- `AccountUpdated` publishes the account (`GET /api/v1/me`: profile and private
  email state) after sign-in, every change and every refresh. The core refreshes
  it at startup and daily with up to an hour of jitter, which also keeps the ID
  session alive; `RefreshAccount` asks sooner unless it was read in the last five
  minutes.
- Account commands (profile, avatar, username, email, password, recovery code,
  ID sessions, sign out everywhere, delete) answer `AccountActionDone` or
  `AccountActionFailed`. Passwords go only to the ID server.
- Avatars are downloaded only from the issuer's own `/avatars/` path.
  `FetchAvatar` downloads a member's; `FetchProfile` reads another user's public
  profile from their own issuer, without credentials, and the answer must name
  the requested issuer and subject.
- `SignOut` answers `SignedOut` at once. In the background it ends the ID
  session and every guild session, then forgets the account on the device
  (sessions, states, history cache, unsent messages, drafts, downloads), keeping
  settings. When the ID server ends the session (`invalid_session`, expiry, a
  password change elsewhere) the client signs out but keeps guild sessions, which
  stay valid until their own deadlines.

## 4. Joining guilds

`JoinGuild` → optional `ConfirmOriginChange` (answered with
`AnswerOriginChange`) → `GuildJoined` or `GuildJoinFailed`.

- Typed origins are normalized (`https://`, lowercase host, non-default port; no
  scheme means https). Server documents and claims must already be canonical.
  Plain `http://` is accepted only to loopback with
  `Config::allow_loopback_http`, for tests.
- Discovery, the one confirmed hop, the challenge, the proof's `guild` and the
  session all follow guild spec §3 and use the canonical origin only. This rule
  lives only in the core.
- Redirects are never followed and the bearer token goes only to the origin it
  belongs to.

## 5. Session upkeep

Schedules use wall-clock time, are re-planned at least hourly, and are not
persisted: at startup every guild session is renewed or revalidated and the
account is refreshed.

- **Renewal**: `POST /api/v1/auth/sessions/renew` about daily, and never later
  than halfway through the remaining inactivity window.
- **Revalidation**: from ten days before `identity_revalidate_at` plus up to
  twelve hours of jitter, and at once when a guild reports `revalidation_due` or
  answers `identity_revalidation_required`. A returned `token` replaces the
  stored secret. Without an ID session it waits for sign-in. After a success it
  waits at least a day unless the guild says it is due.
- **Profile sync**: when a guild holds the user with an older
  `profile_version`, the client revalidates that guild so the new proof carries
  the profile; at most once per guild and profile version.
- **Retries**: one minute, doubling to an hour, minus up to a fifth, never
  sooner than `Retry-After`.
- **Every guild request** applies what the answer says about the session:
  `Binguschat-Revalidation-Due: true` or `401 identity_revalidation_required`
  start revalidation; `invalid_session`, `member_banned`, `identity_mismatch`,
  `stale_security_generation` and `issuer_not_trusted` remove the session
  (`GuildSessionLost`). So does reaching its idle deadline, or the hard deadline
  plus the seven-day recovery window, locally.

## 6. Guild state

A guild's state is its snapshot plus the member list (200 per page, up to 25
pages; larger guilds are marked partial). It loads after joining, at startup and
on `RefreshGuild`, one load per guild at a time, and is published as
`GuildStateChanged`; failures are `GuildLoadFailed`. The snapshot must name the
session's origin and guild ID, and IDs used in URLs must be UUIDs.

Permissions come resolved from the guild; the client never recomputes them and
reloads the state on permission-related events. They only decide what the UI
offers; the guild enforces everything.

Saved states are restored at startup marked `cached`, shown until the guild
answers; a cached state is never resumed from.

`GuildConnectionChanged` reports each guild as `PENDING` (nothing heard yet),
`CONNECTED` (socket ready, or a poll answered) or `DISCONNECTED` (failing and
retrying, until an attempt succeeds).

## 7. Active and background guilds

Every joined guild is active or in the background. Mode is not persisted: at
startup every guild is in the background.

### Active

- `ViewGuild` (sent while a guild is on screen, every few minutes) activates
  it. At most 3 guilds are active; the least recently viewed makes room. Ten
  minutes after the last `ViewGuild` the socket closes (1000) and the guild
  returns to polling from its last applied event.
- The socket resumes after the state cursor (the last event applied to local
  state). If the state is missing, loading, or polling saw past it, the state
  loads first and the socket opens after its cursor.
- The client pings every 20 seconds and treats 60 silent seconds as a dead
  connection.
- Events are deduplicated by cursor. `member.*` updates the member list;
  `guild.updated`, `channel.*` and `role.*` reload the state. Message events
  update open channels and go to the UI as `GuildLiveEvent`s. Events that arrive
  during a load are applied on top of its result.
- Close codes: 4001 and 4003 end the guild session; 4004 (taken over) returns
  the guild to polling; 4009 revalidates and reconnects. A refused upgrade with
  400 or 409 reloads the state and connects after it; 401 or 403 polls once so
  the answer's error is handled. Anything else reconnects after 1, 2, 4 …
  seconds up to a minute, never sooner than `Retry-After`.
- Voice states and presences are kept only for active guilds (`GET
  /api/v1/voice` and `GET /api/v1/presence` when the socket is ready, then
  frames) and published as `VoiceStatesChanged` and `PresencesChanged`. A guild
  that stops being active publishes empty lists.

### Background

Background guilds have no socket; the coordinator polls each (guild spec §10)
on the network thread.

- The poll cursor is separate from the state cursor: polling never pretends to
  have applied events it did not receive. It starts from the state cursor, or
  from the head. `resync_required` or `invalid_cursor` clears both cursors and
  reloads the state.
- `GuildActivity` reports what a poll found, only when something happened: the
  concerning events as `GuildNotice`s, the visible event count and new messages
  per channel. Polled events are not applied to the loaded state.
- An answer with `more: true` is followed by another poll at once. Failures back
  off like session upkeep.

**Ranking.** Each guild keeps a decayed count of visible events (*activity*,
half-life 24 hours), one of events that concern the user (*relevance*,
half-life 3 days), and when it was last viewed. A count `c` updated `Δt` later
with `n` new events becomes `c · 2^(−Δt / half-life) + n`, with a rate of about
`c · ln 2 / half-life`. Counts update from polls and from events received while
active. After each poll the tier is the first matching row:

| Tier | Condition | Pause | Long-poll wait |
| --- | --- | --- | --- |
| Warm | something concerned the user, or the guild was viewed, in the last 24 hours | 5 s | 25 s |
| Normal | relevance ≥ 1 per day, or viewed in the last 7 days, or activity ≥ 20 per hour | 2 min | none |
| Quiet | activity ≥ 1 per hour | 10 min | none |
| Cold | otherwise | 60 min | none |

A concerning event moves a guild to warm at once; otherwise it moves down at
most one tier per evaluation. Pauses get ±10% jitter and are capped at half the
guild's event retention. A newly joined guild starts warm. Cursors, counts, last
viewed and the tier are persisted with the guild.

## 8. Messages

- **Channel views.** `OpenChannel` opens a numbered view and loads the latest
  50 messages (`ChannelMessagesChanged`); `LoadOlderMessages`,
  `LoadNewerMessages` and `LoadMessagesAround` page it; `CloseChannel` forgets
  it. A view keeps at most 1,000 messages. A newer revision always replaces an
  older one. Channels of background guilds are not kept current.
- **Sending.** `SendMessage` gets a random `client_message_id`, is saved
  (`MessageQueued`) and sent; messages in one channel go out in order. Outcome:
  `MessageSent` (the answer, or the socket's `message.created` for that ID when
  the answer was lost) or `MessageSendFailed`.
  - Slowmode and rate limits wait as asked (5 seconds if not said) without
    counting as attempts.
  - Transient failures (network, timeout, `service_busy`, answers without the
    guild's error envelope, revalidation) retry after 2, 4, 8 and 16 seconds
    with jitter, never sooner than `Retry-After`; the fifth makes the message
    failed.
  - Any other refusal fails it at once.
  - `RetryMessage` gives a failed message five new attempts; `DiscardMessage`
    drops it. Unsent messages survive restarts and are sent again.
- **Attachments**: up to 10 files per message, uploaded one at a time before
  it; upload IDs are saved with the unsent message. `invalid_attachments`
  uploads them again as one failed attempt. The files must stay in place until
  the message is sent.
- **Replies, edits, deletes, reactions, pins**: `reply_to_id` is saved with the
  unsent message. `EditMessage` (with `expected_revision`), `DeleteMessage`,
  `ReactToMessage` and `PinMessage` answer `MessageActionDone` or
  `MessageActionFailed` and update open views at once; a refused reaction is
  taken back. In reaction events the user's own `me` is taken only from events
  about the user. `ListPins` pages a channel's pins (`PinsListed`); pin events
  of active guilds become `PinsChanged`.
- **System entries**: kinds the client does not know are treated as system
  entries; none are editable, replyable, reactable or pinnable.
- **Search**: `SearchMessages` pages `GET /api/v1/search/messages`, 25 at a
  time (`MessagesFound`, `MessagesFailed`). Results are not cached.
- **Drafts**: `SaveDraft` per (origin, channel); empty content removes it.
- **Downloads**: `FetchAttachment` → `AttachmentReady` (a path) or
  `AttachmentFailed`. The URL is built from the origin and attachment ID, never
  taken from the guild, so the session token only goes to the guild.
- **Videos**: an attachment with a `video/` type plays inside its message, one
  at a time per channel view. It is downloaded whole when the user plays it,
  never before, and pauses once nothing shows it. Full screen is a window of its
  own over the same playback. The volume is kept until the app quits.
- **Video thumbnails**: the first picture of a video, made on this device when its
  message comes into view, one at a time. `FetchAttachmentPart` downloads only
  the first MiB and, when an MP4 or QuickTime file keeps its index after the
  pictures, the index (up to 4 MiB). Files that do not start like one of the
  known containers are never decoded, and neither are pictures over 4096 × 4096.
  A video without a thumbnail shows its name alone.
- **Typing**: `SendTyping` on edits of a non-empty draft; the core posts at most
  every 8 seconds per channel, and again right after the user sends there.
  `TypingChanged` lists who else is typing in a channel of an active guild, each
  for 10 seconds after their last frame or until their next message.
- **Presence**: `SetPresence` is reported to every guild and renewed halfway
  through its lease; nothing is reported before the first `SetPresence`, so an
  invisible user never shows online at startup. Quitting tells guilds the user
  went offline, waiting up to 1.5 seconds.

## 9. Guild management

`ManageGuild` (origin and a `GuildAction`) covers guild settings, channels,
overrides, roles, member roles, kicks, bans, invites, audit pages and voice
moderation, answering `GuildActionDone` (with what the guild returned) or
`GuildActionFailed`. Structural changes reload the guild state. `LeaveGuild` →
`GuildLeft` (the guild is forgotten on the device) or `GuildLeaveFailed`.

## 10. Voice

The coordinator owns the voice engine and at most one call across all guilds.
Builds without voice answer every voice command with `VoiceFailed`
`voice_unsupported`.

- `JoinVoice` waits for the engine's device lists, gets a token
  (`POST /api/v1/channels/{id}/voice`) and connects; joining another channel
  ends the current call first. Guild refusals arrive as `VoiceFailed`, then
  `VoiceConnectionChanged` `disconnected` with the code as reason.
- `VoiceConnectionChanged` is `connecting`, `connected`, `reconnecting` or
  `disconnected` with a reason. When the engine gives up reconnecting
  (`connection_lost`), the core gets a new token and connects once more.
- The call ends when the guild session is lost, the guild is left, or the user
  signs out.
- Mute and deafen apply at once (deafen also mutes) and are reported with
  `PUT /api/v1/voice/self` after every (re)connect, retried on `not_in_voice`.
- Camera and screen (`SetCamera`, `SetScreen`) need a call and the channel's
  `video` or `stream` permission (`missing_permission`); they are republished
  after a reconnect and dropped when the call ends. `WatchVideo` and
  `UnwatchVideo` are per view; at most 10 watched tracks (`too_many_videos`).
- Other voice commands and events: device lists and selection, noise
  suppression and input sensitivity, the microphone check (refused in a call:
  `in_call`), shareable applications, screen volume, speakers, levels and
  tracks.

## 11. Local storage

- **Directories**: XDG base directories on Linux and other Unix systems
  (`binguschat` folders); `%APPDATA%\Binguschat` for configuration and
  `%LOCALAPPDATA%\Binguschat` for data and cache on Windows, so device sessions
  never roam; `~/Library/Application Support` and `~/Library/Caches` on macOS.
- **`--data-dir <directory>`** puts everything in one folder (database inside,
  `config` and `cache` subfolders). Each folder is a separate profile; two
  clients must not share one.
- **One SQLite database**, `binguschat.sqlite3`, owner-only, holds settings, the
  account and its session, guild sessions with their polling statistics, guild
  states, the history cache, unsent messages and drafts. Migrations are
  append-only in `PRAGMA user_version`; a database from a newer client is
  refused. A database that cannot be opened is replaced by an empty in-memory one
  and reported with `StorageFailed`.
- **Secrets**: ID and guild session tokens are in the database, not yet in the
  system keychain. Events and logs never carry them.
- **History cache**: up to 500 messages per channel. Opening a channel shows the
  cached newest 50 marked `cached` until the guild's page replaces them. Losing
  a guild session or signing in as another account deletes the guild's cache.
- **Files**: downloaded attachments and avatars stay under 150 MB together and
  at most 30 days unused, least recently used first. They are removed with their
  message, guild or account. Video thumbnails are kept among them; the parts they
  were made from are not kept.
- Only unsent messages and drafts exist nowhere else; everything else can be
  fetched again.
