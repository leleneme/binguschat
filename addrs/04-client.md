# Desktop Client and Shared Core

**Project:** Binguschat
**Status:** Draft, version 0.3 — foundation implemented (build, actor primitives, core facade, Qt bridge)
**Stack:** C++26 · Qt 6 Quick (desktop UI only) · libcurl · Glaze · SQLite · CMake with FetchContent
**Scope:** The desktop client, and the native core it shares with future mobile apps.

This draft proposes how clients are built. Protocol rules stay in
[ID Service and Guild Authentication](01-id-service.md) and
[Guild Service](03-guild-service.md); the client implements them, it does not
redefine them. Mobile apps are out of scope except where they constrain the core.

Version 0.2 replaces the Rust core of 0.1 with a C++ core. One language removes
the foreign-function boundary, and its encoding layer, from the desktop client.

## 1. Goals and non-goals

Goals:

- A native desktop client with low memory use, fast startup and full control over
  rendering and behavior.
- One compiled core with all protocol, security and state logic, reused unchanged
  by later mobile apps. Platform UIs only render and collect input.
- Security rules implemented and tested once: canonical origins, proof audience,
  session freshness, secret storage.
- Simple, explicit concurrency: threads that own their data and exchange messages.

Non-goals for now:

- Mobile apps (the core must allow them; section 9).
- Web technology in the client: no embedded browser, Electron, Tauri or CEF.
- A plugin system or themes beyond light/dark.

## 2. Technology decisions

| Area | Decision | Rejected and why |
| --- | --- | --- |
| Desktop UI | Qt 6: Qt Quick (QML) views, with no Qt Widgets | GTK: GNOME-centric elsewhere. FLTK: dated. wxWidgets: inconsistent across platforms. Widgets alone: style sheets cannot animate or draw shadows, so every look of our own is painted by hand. QML costs a JavaScript engine and about 23 MB more. Web stacks: excluded by goal. |
| Language | C++26 for core and UI, built with GCC or Clang | Rust core: safer by construction, but adds a second language and an encoded FFI boundary on desktop. D: thin ecosystem, no maintained Qt binding, experimental iOS. |
| Core dependencies | Standard library, our own types, and focused libraries for I/O and JSON | Qt in the core: would tie the core's types and threading to Qt and pull Qt into every future platform. |
| Concurrency | `std::jthread` threads exchanging moved messages; no shared mutable state | Async runtimes and callback frameworks: harder to follow and to cancel, unnecessary for a few sockets and occasional requests. |

Both parts have precedent: Telegram Desktop is a Qt Widgets client with custom
rendering, and Telegram's TDLib is a shared C++ core used by clients on many
platforms.

## 3. Architecture

```mermaid
flowchart LR
    UI[Qt UI\nmain thread] -- submit command --> IN[(coordinator inbox)]
    HW[Network thread\ncurl multi] -- results --> IN
    GS[Guild socket threads\none per active guild] -- frames --> IN
    ST[Storage thread\nSQLite] -- results --> IN
    IN --> CO[Coordinator thread\nowns all state]
    CO -- jobs --> HW
    CO -- control --> GS
    CO -- requests --> ST
    CO -- events --> OUT[(outbox)]
    OUT -- wake + drain --> UI
```

The core is a C++ library without UI or Qt dependencies. One coordinator thread
owns all client state. Every other thread owns at most one resource and talks to
the coordinator only through messages. The UI submits commands and drains events;
it never touches core state.

## 4. Threading and messages

### Rules

1. **Ownership, not sharing.** Every piece of mutable state has exactly one owning
   thread. The coordinator owns client state; a socket thread owns its connection;
   the storage thread owns the database. No thread reads or writes another
   thread's data.
2. **Messages are values.** Messages are plain structs (or `std::unique_ptr` for
   large payloads) moved into queues. After a send, the sender no longer holds the
   data. Nothing mutable is reachable from two threads.
3. **Immutable snapshots may be shared.** Large read-only views (a channel list,
   a message window) can be published as `std::shared_ptr<const T>`; the
   coordinator builds a new snapshot instead of changing a published one.
4. **Resources follow RAII.** Threads, sockets, curl handles, statements and
   connections are owned by RAII types and moved, never copied. No raw owning
   pointers; no manual `delete`.
5. **Every blocking call has a deadline.** HTTP timeouts, socket polling with a
   timeout, bounded queue pushes and timed pops. Nothing waits forever.
6. **Queues are bounded.** A full queue means coalesce or drop (for example,
   repeated "channel list changed" notifications), never block the coordinator.

### Primitives we write

- **`Queue<T>`**: bounded multi-producer queue built on `std::mutex` and
  `std::condition_variable`, with `push`, `try_push`, `pop_until(deadline)` and
  `close()`. Closing wakes all waiters and makes further pushes fail.
- **`Actor<Message, Behavior>`**: owns a `std::jthread`, its inbox and a behavior
  (any type with `handle(Message&&)`; no base class). Stopping closes the inbox,
  requests the stop and joins within a deadline. Optional behavior hooks:
  timers (`next_deadline`/`on_deadline`), `on_stop`, `on_unhandled` for messages
  still queued at stop, and a custom wait (`wait_until`/`wake`) for actors that
  sleep on something other than their inbox, such as curl's poll. With a custom
  wait, the inbox calls `wake()` on every push.
- **Message types**: each thread's inbox carries one `std::variant` of message
  structs, handled with `std::visit`. Adding a message is a compile error until
  every handler covers it.
- **Results**: fallible operations return `std::expected<T, Error>`; exceptions do
  not cross thread or library boundaries.

### Threads

| Thread | Owns | Behavior |
| --- | --- | --- |
| Coordinator | All client state | Waits on its inbox with `pop_until(next timer deadline)`. Every source (UI, workers, sockets, storage) posts to this one inbox, so no multi-queue `select` is needed. Never performs I/O. |
| Network | The curl multi handle and every transfer | One thread runs all HTTP exchanges concurrently: it sleeps in `curl_multi_poll` (bounded by the nearest deadline) and is woken by `curl_multi_wakeup` when a request or cancel arrives. Each request's completion runs exactly once, on this thread, and only forwards the result: response, transport error, cancelled or shut down. |
| Guild socket (one per active guild, default at most 3) | One WebSocket in its own curl multi handle | Sleeps in `curl_multi_poll`; assembles frames and forwards them as messages, never interpreting them; reconnects are decided by the coordinator. Background guilds have no socket: their polls run on the network thread. |
| Storage | The SQLite connection | Applies writes in arrival order and applies any still queued at shutdown. Startup state is read before the threads start; cache reads come later. |

Timers (revalidation, reconnect backoff, rate-limit waits) are deadlines kept by
the coordinator; the earliest one bounds its next `pop_until`. No timer threads.

**Cancellation and shutdown.** Commands carry a request ID; cancelling means the
coordinator discards that ID's result. Sockets stop through their stop token and
are closed by their own thread. Shutdown stops every worker, joins each with a
deadline, then destroys the core.

## 5. Core interface

Desktop and core share one language, so the interface is ordinary C++ with no
encoding:

```cpp
class Core {
public:
    // wake is called from a core thread when events become available.
    // It must be thread-safe, must not block and must not call into Core.
    Core(Config config, std::function<void()> wake);

    void submit(Command command);          // never blocks
    std::vector<Event> drain();            // called on the UI thread
};
```

- `Command` and `Event` are `std::variant`s of plain core structs (`SignIn`,
  `JoinGuild`, `SendMessage`, `LoadHistory`, `JoinVoice`, ...; results by request ID, state
  changes, connection status, and prompts that need the user).
- Core types use `std::string` (UTF-8), `std::chrono` and our own ID types. The
  desktop converts to `QString` and Qt models at its edge; Qt types never enter
  the core.
- In Qt, the wake callback posts a queued call to a bridge object on the main
  thread, which drains the outbox and updates models. No UI code ever runs on a
  core thread.
- Large payloads (images, avatars, attachments) are passed as file paths in the
  core's cache directory, not bytes.

## 6. Core responsibilities

The core implements protocol behavior; the UI never talks to servers directly.

**ID accounts.** Sign-in, ID sessions and recovery flows against the user's ID
server. ID and guild secrets are stored only in the platform keychain, never in
the cache database or logs.

**Guild discovery and admission** follow guild spec §3 exactly:

- Fetch `/.well-known/binguschat-guild` from the entered or saved origin over
  HTTPS without following redirects.
- Follow at most one hop to a different canonical origin; the second document
  must name itself.
- Before following a hop, or when a saved guild's canonical origin changes, emit
  a prompt event with both origins and wait for the user's decision. Declining
  stops the connection.
- Request the challenge from, send the proof's `guild` (its `aud`) as, and present
  the proof to the canonical origin only. Never take the audience from any other
  guild-supplied value. This rule lives only in the core.

**Guild sessions.** Create and store sessions, renew inactivity while in use, and
revalidate from about day 20 with jitter and retries, before the day-30 freshness
deadline. Handle `revalidation_due`, the hard deadline, recovery revalidation and
replacement tokens after a security-generation change.

**Live events.** Active guilds receive events over their own WebSocket; the
rest are polled in the background (see "Guild connections" below). Deduplicate
by cursor and ignore revisions older than the cached one. On permission-related
events, refresh the channel list and permissions. On close codes, act as the
guild spec defines: sign in again, revalidate, back off, or stop (removed or
banned). Resume from the last cursor; on `resync_required`, load a snapshot.

### Guild connections: active and background

Most of the time a user is actively in one or two guilds, but wants to hear about
mentions in all of them. Keeping a live socket open to every joined guild costs a
thread, a connection and server capacity per guild for events nobody is looking
at. So every joined guild is in one of two modes.

**Active.** The guild has a live event WebSocket on its own thread.

- A guild becomes active when the UI opens it (it is the guild on screen), and
  stays active until it has been out of view for `active_timeout` (default 10
  minutes). At most `max_active` guilds (default 3) are active; activating one
  more deactivates the least recently viewed.
- Each active connection is an actor with its own thread. It owns a curl multi
  handle that holds only its WebSocket (libcurl's write-callback model) and
  sleeps in `curl_multi_poll`, so the coordinator can wake and stop it like any
  other actor. It assembles messages (up to 1 MiB, the guild's per-socket queue
  limit; the guild's 64 KiB limit is for what clients send) and forwards them;
  it never interprets them. libcurl answers the guild's 20-second pings without
  passing them on, so the socket sends its own ping every 20 seconds: some frame,
  if only a pong, then always arrives, and none for 60 seconds means the
  connection is dead: close it and reconnect.
- On activation, the guild resumes from its state cursor (the last event applied
  to local state). If that is refused with `resync_required`, or the guild was
  polled past events whose content was never fetched (below), the client loads a
  snapshot and connects after its cursor.
- On deactivation the socket is closed normally (1000) and the guild moves to
  background polling, from its current cursor.

**Connection.** `GuildConnectionChanged` reports each guild as `CONNECTED`
(active: the socket's ready frame arrived; background: a poll was answered),
`DISCONNECTED` (the last socket or poll attempt failed and is being retried)
or `PENDING` (connecting, with nothing heard yet). It is sent when a guild is
first known and on every change. A failure stays `DISCONNECTED` through its
retries until one succeeds, so the state does not flicker with each attempt.

**Background.** No socket. The coordinator schedules a poll per guild (guild spec
§6, background polling). Polls are ordinary HTTP requests on the network thread,
which already multiplexes all HTTP, so every background guild shares that one
thread however many there are.

- A poll asks for a summary of what happened after the guild's poll cursor: the
  events that concern the user, in full, and only counts for everything else
  (events, and new messages per channel). It advances the poll cursor without
  fetching other content, which keeps background polling cheap in busy guilds.
- The poll cursor and the state cursor are separate: polling never pretends to
  have applied events it did not receive. A guild without a poll cursor starts
  from its state cursor, or polls once without `after` to get the current head.
- An answer with `more: true` stopped early (at most 10,000 events covered and
  200 concerning events returned per answer); the client polls again at once,
  without waiting out the tier's pause.
- **Events that concern the user:** `message.created` and `message.updated` whose
  `mentions` include the user's member ID; `member.updated` and
  `member.removed` for the user's own member. Later additions (replies, keyword
  alerts, role mentions) extend this list on both sides.
- Concerning events are reported to the UI (for notifications and badges), and
  per-channel message counts feed unread indicators.
- Failures back off like session upkeep (one minute, doubling to an hour, never
  sooner than `Retry-After`); `resync_required` resets the poll cursor from a
  snapshot.

**Poll ranking.** Background guilds are not polled equally: guilds where things
concern the user, or that the user visits, are polled often; quiet guilds where
nothing concerns the user, rarely. Each guild keeps three statistics:

- *activity*: a decayed count of all visible events, half-life 24 hours;
- *relevance*: a decayed count of events that concern the user, half-life 3 days;
- *last viewed*: when the guild was last active.

A decayed count `c` last updated at `t` becomes `c · 2^(−Δt / half-life) + n`
when `n` new events are observed `Δt` later; its rate is about
`c · ln 2 / half-life` events per unit of time. Both are updated from every poll
(the summary's counts) and from every event received while active.

After every poll, and whenever activity or viewing changes, the guild's tier is
re-evaluated from the first matching row:

| Tier | Condition | Pause between polls | Long-poll wait |
| --- | --- | --- | --- |
| Warm | something concerned the user in the last 24 hours, or the guild was viewed in the last 24 hours | 5 s | 25 s |
| Normal | relevance of at least 1 per day, or viewed in the last 7 days, or activity of at least 20 per hour | 2 min | none |
| Quiet | activity of at least 1 per hour | 10 min | none |
| Cold | otherwise | 60 min | none |

- *Pause* is the time from one poll's answer to the next poll; *wait* is how long
  the guild may hold a poll open when nothing has happened (long polling). A warm
  guild is therefore close to live at about one request per 30 idle seconds.
- A poll that finds an event concerning the user moves the guild to warm at once.
  Otherwise a guild moves down at most one tier per evaluation, so one quiet hour
  does not drop a busy guild to cold.
- Pauses get ±10% jitter so guilds spread out. They are capped at half the
  guild's event retention (reported by every poll), so a background cursor never
  outlives the guild's history.
- A newly joined guild starts warm.

**Persisted per guild** (with the guild's row, so ranking survives restarts):
state cursor, poll cursor, activity and relevance counts with the time each was
last updated, last viewed time, time something last concerned the user, and the
current tier. Mode (active or background) is not persisted: at startup every
guild is in the background until the UI opens one.

**Settings, later.** `active_timeout`, `max_active` and a time scale for the
tier pauses are meant to become user settings; the values above are defaults.

**Messages.** Send with a client-generated `client_message_id` and retry with the
same ID after network failures; edit with `expected_revision`; delete; page
history by cursor. Honor `Retry-After` for slowmode and rate limits instead of
retrying immediately. Unsent messages persist across restarts and are retried on
their own a few times; after that, or when the guild refuses one, it stays as a
failed message the user can retry or discard (shown in red, like other chat
apps do). Drafts are saved per channel.

### Implemented: sign-in and guild admission

- **Commands and events.** `SignIn` → `SignedIn` or `SignInFailed`; `JoinGuild`
  → optional `ConfirmOriginChange` (answered with `AnswerOriginChange`) →
  `GuildJoined` or `GuildJoinFailed`. Failures carry a kind (invalid input, not
  signed in, network, TLS, timeout, server, protocol, declined), the server's
  stable error code when there is one, and a message.
- **Origins.** Typed origins are normalized to the servers' canonical spelling
  (`https://` + lowercase ASCII host + non-default port; a missing scheme means
  https). Documents and claims must already be canonical. Plain `http://` to
  loopback is accepted only with `Config::allow_loopback_http`, for tests.
- **Sign-in** posts the login, then calls `GET /api/v1/me`. If the server's
  configured issuer differs from the origin the user signed in at, sign-in fails
  (`issuer_mismatch`), so proofs never name an issuer the user did not choose.
- **Joining** follows guild spec §3: discovery from the typed origin, at most one
  confirmed hop whose document must name itself, then the challenge, the ID
  admission proof (with `guild` set to the canonical origin the client talks to)
  and the session, all at that canonical origin. Protocol version 1 only.
- **Flows** live in the coordinator, keyed by request ID; each step starts one
  HTTP request on the network thread, whose completion returns to the
  coordinator's inbox. A flow waiting for the user has no request in flight.
- **Secrets** (ID and guild session tokens) are kept in the database for now
  (section 8); keychain storage comes later.

### Implemented: session upkeep

The coordinator keeps sessions alive on its timers. Schedules use wall-clock
time, because server deadlines are wall-clock times, and are re-planned at least
hourly so a changed system clock is noticed. They are not persisted: at startup
every restored guild session is renewed (or revalidated) and the ID session is
refreshed right away, since how long the client was off is unknown.

- **Renewal.** `POST /api/v1/auth/sessions/renew` about once a day while the
  client runs, and never later than halfway through the remaining inactivity
  window.
- **Revalidation.** From ten days before `identity_revalidate_at` (around day 20
  of 30), plus up to twelve hours of random delay so a guild's members spread
  out; immediately when the guild reports `revalidation_due` or refuses a renewal
  with `identity_revalidation_required`. It runs challenge, ID admission proof
  (audience: the canonical origin) and `POST /api/v1/auth/sessions/revalidate`. A
  returned `token` replaces the stored secret (a higher security generation
  replaced the session). Without an ID session it waits; signing in resumes it.
  After a success it waits at least a day before revalidating again unless the
  guild says it is due, so a short freshness window or a clock running far ahead
  cannot turn it into a loop.
- **Profile sync.** Guilds keep the profile from the last proof they verified.
  Whenever a guild's state names the signed-in account with an older
  `profile_version` than the account's, the client revalidates that guild at
  once, so its new proof carries the profile and the guild announces it with
  `member.updated`. This is checked after every account change and every state
  load, and asked at most once per guild for each profile version, so a guild
  that keeps an older profile does not cause a loop.
- **ID keep-alive.** `GET /api/v1/me` at startup and then daily (with up to an
  hour of jitter), emitting `AccountUpdated` with the new expiry. `RefreshAccount`
  asks for it sooner, as the UI does when its window is activated, unless the
  account was read in the last five minutes; this picks up profile changes made
  elsewhere, such as on the ID server's web pages.
- **Retries.** Failures back off from one minute, doubling up to an hour, each
  shortened by up to a fifth.
- **Lost sessions.** A guild answering `invalid_session`, `member_banned`,
  `identity_mismatch`, `stale_security_generation` or `issuer_not_trusted`
  removes that guild session (`GuildSessionLost`); so does reaching its idle
  deadline, or its hard deadline plus the seven-day recovery window, locally. The
  ID server answering `invalid_session`, or the ID session reaching its expiry,
  signs out (`SignedOut`) but keeps guild sessions, which stay valid until their
  own deadlines.
- Every change is saved; `GuildUpdated` carries the new deadlines.
- Not yet: re-joining a lost guild automatically.

### Implemented: the guild-call path

Every request made with a guild session goes through one coordinator path,
`send_guild`. It adds the session's bearer token and, when the answer arrives and
before the requesting flow sees it, applies what any guild response says about
the session:

- `Binguschat-Revalidation-Due: true` (any status) starts revalidation now.
- `401 identity_revalidation_required` starts revalidation now; the guild accepts
  it for seven more days (recovery).
- `401 invalid_session` and `403 member_banned` remove the guild session
  (`GuildSessionLost`).

Session renewal and revalidation already use it; snapshots, events and messages
will. Failures carry the server's `Retry-After` (`Failure::retry_after`), and
background retries never come sooner than it.

### Implemented: guild state

- **Loading.** A guild's state is its snapshot (`GET /api/v1/snapshot`: guild
  info, the caller as a member with guild-wide permissions and top role position,
  visible channels with the caller's effective permissions, roles, and the event
  cursor) followed by the member list (`GET /api/v1/members`, 200 per page, up
  to 25 pages; larger guilds are marked partial until members load on demand).
  Both go through the guild-call path.
- **When.** After joining, for every restored guild at startup, and on
  `RefreshGuild`. One load per guild runs at a time; asking again meanwhile loads
  once more afterwards. A failed load is reported (`GuildLoadFailed`) and not
  retried on its own.
- **Checks.** The snapshot must name the same canonical origin and guild ID as
  the session; IDs that end up in URLs or keys must be UUIDs. Anything else fails
  the load as a protocol error.
- **Publishing.** `GuildStateChanged` carries a `std::shared_ptr<const
  GuildState>`: immutable, safe to keep on the UI thread; a change publishes a new
  one. Channels are ordered by position, roles from highest to lowest.
- **Permissions** come from the guild, already resolved per channel (roles and
  per-channel overrides). The client does not recompute them; it reloads when
  permission-related events arrive (with live events). Overrides are only present
  for members who may manage channels.
- **Channels and voice.** A channel has a `type`, `text` or `voice`; its
  permissions and overrides also carry `connect`, `speak`, `video` and `stream`.
  Roles carry the same four as guild-wide defaults, and `moderate_voice`, so a
  role edited by the UI round-trips them. States saved by an older client lack
  these fields and are dropped like any unreadable cache.
- **Cache.** Every published state is also saved (section 8). At startup the
  saved states come in `Restored.states`, marked `cached`, so the UI has
  channels, roles and members before any guild answers; each guild's own state
  still loads at once and replaces it. If that load fails, the cached state stays
  shown. A cached state is never resumed from: viewing the guild loads it first.

### Implemented: background polling

Every guild that is not active is polled in the background as described in
"Guild connections" above.

- **Ranking.** `poll_ranking.{hpp,cpp}` holds the decayed counts, the tier
  table, the one-tier-at-a-time cooling and the pauses as pure functions; the
  coordinator only decides when to evaluate them. Joining a guild counts as
  viewing it, which is what makes a new guild start warm; joining the same guild
  again keeps its ranking.
- **Scheduling.** Polls run on the coordinator's timers, on the guild-call path.
  Restored guilds poll at once at startup. After each answer the next poll is
  `pause ± 10%` later, capped at half the reported retention, or at once when
  the answer said `more`. Warm polls ask for a 25-second wait, so their request
  timeout is the wait plus 20 seconds. Failures back off like upkeep; a lost
  session is handled by the guild-call path.
- **Cursors.** A poll continues from the poll cursor, else from the state cursor
  (the loaded snapshot's), else from the guild's head. `resync_required` or
  `invalid_cursor` clears both cursors, polls again from the head and reloads the
  guild's state. Cursors must be decimal digits before they are stored or used.
- **Statistics** update only when something happened: activity from
  `activity.events`, relevance from the number of concerning events. They and
  the tier are saved (`SavePollStats`) when the cursor or tier changes, and the
  state cursor whenever a snapshot loads.
- **Commands and events.** `ViewGuild` marks the guild viewed (the UI sends it on
  opening a guild and every few minutes while it stays on screen) and activates
  it (below). `GuildActivity` reports what a poll found, only when something happened:
  the concerning events as `GuildNotice`s (type, cursor, IDs and the resource as
  raw JSON), the visible event count and new messages per channel. Polled events
  are not applied to the loaded state.

### Implemented: active guilds

- **Socket.** `net::GuildSocket` is the actor described in "Guild connections":
  one thread, one curl multi handle, one WebSocket (`ws://` only to loopback),
  TLS verified, no redirects. It reports whole messages and, once, how the
  connection ended: the guild's close code, the guild's HTTP answer when it
  refused the upgrade, or a transport failure (TIMEOUT after 60 silent seconds).
  It answers a close frame with the same code, as RFC 6455 asks, and closes
  with 1000 when the coordinator drops it. Reports go to the coordinator's inbox
  tagged with a generation, so a replaced socket's leftovers are ignored. If the
  inbox stays full for a second, the socket ends the connection rather than drop
  a frame; resuming from the last applied event loses nothing.
- **Activation.** `ViewGuild` activates the guild; at most 3 are active and the
  least recently viewed makes room. Polling stops for active guilds. If the
  guild has no loaded state, its state is loading, or polling saw past the state
  cursor, the state loads first and the socket opens after its cursor; otherwise
  it opens after the state cursor at once. Ten minutes after the last
  `ViewGuild` the socket closes, the poll cursor is set to the last applied
  event and background polling resumes.
- **Applying events.** Events are deduplicated by cursor against the last
  applied one, which is the persisted state cursor (saved at most every 30
  seconds while events stream in, and when the socket ends). `member.joined`,
  `member.updated` and `member.removed` change the member list in a new
  published state. `guild.updated`, `channel.*` and `role.*` load the state again
  (effective permissions are per member and come from the snapshot). Message
  events go to the UI as `GuildLiveEvent`s until the message cache exists
  (step 5). Events arriving while a load runs are held and applied on top of
  its result. Every event counts toward activity, and the ones that concern the
  user toward relevance, as background polls do.
- **Closing.** 4001 ends the guild session (`invalid_session`), 4003 too
  (`membership_ended`). 4004 means another connection took the session over:
  the guild goes back to polling. 4009 starts revalidation, then reconnects.
  A refused upgrade with 409 or 400 clears the state cursor, loads the state and
  connects after it; libcurl may drop the refusal's body, so the status decides.
  A 401 or 403 without a readable body starts a poll, whose answer the
  guild-call path understands (lost session, revalidation). Everything else
  reconnects after 1, 2, 4 ... seconds up to a minute, never sooner than
  `Retry-After`.
- **Tests** run against a fake guild with cpp-httplib's WebSocket server:
  resuming after the state cursor, member events, deduplication, a refused
  resume, reconnecting after a close, removal, and the ten-minute timeout.

### Implemented: messages

- **Open channels.** `OpenChannel` opens a view of a channel, numbered by the
  UI, and loads the latest 50 messages (`ChannelMessagesChanged`, a
  `std::shared_ptr<const ChannelMessages>`: the view, messages oldest first
  (shared, immutable `shared_ptr<const Message>`s that snapshots of one view
  reuse), whether older or newer history exists, and the channel's unsent
  messages); `LoadOlderMessages` adds the page before the first one; opening
  an open view again reloads it; `CloseChannel` forgets it. Every view has its
  own window, and every command names its view. A window keeps at most 1,000
  messages: new ones drop the oldest, older pages drop the newest. A window
  without its newest messages ignores new ones until `LoadNewerMessages` pages
  back down to them, dropping the oldest again, or opening again jumps to the
  latest. `LoadMessagesAround` (a message's cursor) replaces the window with the
  page that ends at that message, with newer history after it; pages still on
  their way for the window it replaced are dropped. Views of one channel do
  not move each other. Message events from an active guild's socket update the open views of their channel,
  a newer revision always replacing an older one; message events still go out
  as `GuildLiveEvent`s too, for notifications. When a socket opens after the
  guild's state had to load again (events were missed), its open channels
  reload. Channels of inactive guilds are not kept current.
- **Sending.** `SendMessage` makes a random UUID v4 `client_message_id`, saves
  the message (`MessageQueued`) and sends it. Messages in one channel go out one
  at a time, in order; a failed one does not hold back the next. The outcome is
  `MessageSent` (the answer, or the socket's `message.created` for our ID when
  the answer was lost) or `MessageSendFailed`:
  - slowmode and rate limits wait as long as asked (5 seconds if not said) and
    do not count as attempts;
  - transient failures (network, timeouts, `service_busy`, errors without the
    guild's envelope, identity revalidation) are retried after 2, 4, 8 and 16
    seconds, with jitter and never sooner than `Retry-After`; the fifth failure
    makes the message failed;
  - any other refusal (permissions, validation, no session) makes it failed at
    once.

  A `SendMessage` may name `reply_to_id`, a message in the same channel; it is
  saved with the unsent message and sent on every attempt, so retries and
  restarts keep it. Messages carry the guild's `reply_to` preview as
  `Message::reply_to` (ID, cursor, author, excerpt, deleted), kept in the
  message cache with the rest of the message.

  `RetryMessage` gives a failed message five fresh attempts; `DiscardMessage`
  forgets it. Unsent messages come back in `Restored`: those still sending go
  out again, failed ones wait. A `SendMessage` still queued at shutdown is saved
  for the next start.
- **Edits and deletes.** `EditMessage` (with `expected_revision`) and
  `DeleteMessage` answer `MessageActionDone` or `MessageActionFailed`, and
  update the open channel at once (a delete leaves a tombstone), whether or not
  the guild is active.
- **Reactions.** Messages carry the guild's `reactions` as
  `Message::reactions` (emoji, count, and `me` for the user), in the guild's
  order, kept in the message cache with the rest of the message; messages from a
  guild without reactions have none. `ReactToMessage` (a message, one emoji, and
  whether to add or remove the user's reaction) answers `MessageActionDone` or
  `MessageActionFailed`. The open channel shows the change at once (a new emoji
  last, the count raised or lowered, an emoji gone at zero) and takes it back if
  the guild refuses. `message.reactions_updated` events replace a loaded
  message's reactions, the user's own `me` taken from the event only when it is
  about the user and kept otherwise; message events, whose `me` is always false,
  keep the user's own the same way. Reactions change no revision, so they are
  not `GuildLiveEvent`s and do not notify.
- **System entries.** `Message::kind` is the guild's `kind` (`default` when a
  guild has none); `is_system` tells entries the guild wrote (`MESSAGE_KIND_PIN`,
  and kinds this client does not know) from members' messages. They are kept,
  paged and cached like messages, but nothing treats them as the user's or
  anyone's writing: Up does not edit them, and the UI offers no reply, reaction,
  edit or pin for them. The guild's `data` is not read yet.
- **Pins.** Nothing about pins is fetched until the UI asks. `ListPins` (a
  channel and `before`, the cursor of the last pin already shown) calls `GET
  /api/v1/channels/{id}/pins`, 25 to a page; `PinsListed` carries the page
  newest pin first as `Pin`s (the pin's cursor, who pinned, when, and the
  message converted like history), with `more` when the page was full, and
  `PinsFailed` the failure. Pages are never kept. `PinMessage` pins or unpins
  (`PUT` or `DELETE /api/v1/channels/{id}/pins/{messageId}`) and answers
  `MessageActionDone` or `MessageActionFailed`; on success the open channel marks
  the message at once, whether or not the guild is active. Messages carry the
  guild's `pinned` as `Message::pinned`, in the message cache too; the
  `message.pinned` and `message.unpinned` events of an active guild set it on a
  loaded message and become `PinsChanged` (with the `Pin` when pinned), as do
  `message.deleted` (unpinned) and `message.updated` (with the edited message,
  for a list that shows it). Those events are not `GuildLiveEvent`s; the pin
  entry's own `message.created` is.
- **Drafts.** `SaveDraft` stores (origin, channel, content); empty content
  removes it; drafts come back in `Restored`. The UI owns the text while editing.
- **Attachments.** `SendMessage` takes up to 10 files. They are uploaded one at a
  time before the message (`POST /api/v1/attachments`, streamed from disk on the
  network thread), and each upload's ID is saved with the unsent message, so a
  restart does not upload a file twice. If the guild refuses the send with
  `invalid_attachments` (uploads expire after an hour unsent), the IDs are
  dropped and the files uploaded again, as one failed attempt. Upload failures
  count like send failures; `upload_rate_limited` waits, `too_many_pending_attachments`
  is retried, `attachment_too_large` and a file that cannot be read fail the
  message. The files must stay where they are until the message is sent.
- **Downloads.** `FetchAttachment` downloads into
  `Config::cache_directory/attachments/<origin>/<attachment ID>` with the guild
  session (`AttachmentReady` with the path, or `AttachmentFailed`). The URL is
  built from the origin and ID, never taken from the guild's answer, so the
  session token only goes to the guild. The file is written owner-only under a
  `.part` name and renamed once complete; error answers never become files.
  Requests for a download in progress wait for it; one already fetched, in this
  run or an earlier one, answers at once (attachments never change, and only
  complete files carry the final name). A file goes when its message is deleted
  or loses the attachment, and when the guild is forgotten on the device (leaving
  it or losing its session); signing out removes them all.
- **Cache limits.** Downloaded attachments and avatars together stay under 150 MB
  and are kept at most 30 days unused. A file counts as used when the core
  serves it from disk (`AttachmentReady` for a file already there, a cached
  avatar found by `Core::cached_avatar` or shown again) or downloads it; the
  file's modification time records it, refreshed on each use. The core sweeps at
  startup and every 6 hours, on the storage thread: files unused for 30 days go,
  and when the rest is still over 150 MB the least recently used go until the
  cache is under 80% of the limit. Files still downloading and the account's
  current avatar are never removed. Failures are ignored, and the debug log
  records what a sweep removed (`Cache`). A removed file is downloaded again
  when needed.
  At startup the core also removes downloads an earlier run left unfinished
  (`.part` files untouched for an hour) and pasted pictures older than 7 days.
- **History cache.** Every message an open channel receives (pages, live events,
  sends, edits, deletes, reactions, pins) is saved to `message_cache`, at most 500
  per channel, a message replaced only by the same or a newer revision (the same
  one when only its reactions or pinned state changed). Opening a channel shows the cached
  newest 50 at once, marked `cached`, while the guild is asked; the guild's
  page then replaces them entirely, since edits and deletes made meanwhile are
  not known. If the guild cannot be reached, the cached messages stay, with
  `ChannelMessagesFailed`. Older pages always come from the guild. Losing a
  guild session or signing in as another account deletes that cache.
- **Search.** `SearchMessages` (the origin, the text, `author_ids`, `channel_ids`
  and `mentions` of up to 10 member or channel IDs each, `has` as `ATTACHMENT` or
  `IMAGE`, `from` and `until`, and `before`, the cursor of the last result already
  shown) calls `GET /api/v1/search/messages` with the guild session, 25 results
  to a page. The text (at most 200 characters) and the timestamps are escaped for
  the URL; IDs and the cursor are checked before anything is sent. `MessagesFound`
  carries the page newest first, converted like channel history, with `more` set
  when the page was full; `MessagesFailed` carries the failure (a refused filter
  is `invalid_search`). Results are not cached and never touch open channels. A
  request is answered on its own: the UI tells pages apart by request ID.
- **Tests** run against the fake guild: history paging, delivery, retries with
  the same ID, slowmode, refusal and manual retry, the five-attempt limit, order
  within a channel, restart with unsent messages and drafts, edits with
  revisions, tombstones, live events and a lost send answer settled by the
  socket.

### Implemented: the account

- **The account** (`Account`) is what `GET /api/v1/me` says: username, display
  name, bio, avatar URL and profile version, and the private email with its
  verification state. Sign-in, the daily refresh and every change publish it
  as `AccountUpdated`, and it is saved with the ID session.
- **Avatar.** The account's avatar is downloaded into the cache directory
  (`avatars/<issuer>/<hash>.webp`), only from the ID server's own
  `/avatars/` path and with a file name of plain characters; the file is named
  by its content, so it never needs to be fetched again. `avatar_file` is set
  once it is there: at startup at once when an earlier run downloaded it, else
  in a second `AccountUpdated`. A failed download leaves initials until the next
  account change.
- **Members' avatars.** `FetchAvatar` (an issuer and the member's avatar URL)
  downloads one into the same folder, only from that issuer's own `/avatars/`
  path (guilds require avatars on the issuer, and the client checks it again),
  answered by `AvatarReady` or `AvatarFailed`. Requests for the same picture
  share one download; at most four download at once and the rest wait their
  turn. `Core::cached_avatar` finds pictures earlier runs downloaded, on the UI
  thread, without a command. A member's avatar is what the guild last heard
  from their ID server (at joining or revalidation). Profile sync keeps the
  user's own record current within moments of a change the client sees; other
  members' records lag until their clients do the same. The user's own messages
  and row show the account's.
- **Public profiles.** `FetchProfile` (an issuer and the account ID guilds call
  the member's `subject`) asks that user's own ID server for their current
  profile with `GET {issuer}/api/v1/users/{id}`, answered by `ProfileFetched`
  (username, display name, bio, avatar URL, profile version) or
  `ProfileFetchFailed`. The request carries no token or cookie: the user's ID
  session belongs to their own issuer only, and the endpoint is public. The
  issuer must be a canonical origin the client accepts (HTTPS; HTTP on loopback
  only in tests) and the subject a UUID, or the command fails with
  `invalid_input` before anything is sent. The answer must name the requested
  issuer and ID, else it fails as a protocol error; an avatar URL outside that
  issuer's `/avatars/` path is dropped. A 404 `user_not_found` (unknown,
  suspended or deleted) and a 429 `rate_limited` come as server failures with
  those codes. Answers are kept for 60 seconds per issuer and subject, and
  requests for a profile already on its way share its exchange.
- **Settings commands**, each answered by `AccountActionDone` or
  `AccountActionFailed`: `UpdateProfile` (display name, bio), `SetAvatar` (the
  image bytes and type) and `RemoveAvatar`, `ChangeUsername`, `ChangeEmail`
  (a confirmation link; the current address stays), `ChangePassword` and
  `RegenerateRecoveryCode` (the new recovery code comes in the answer, once),
  `ListIdSessions` (answered by `IdSessionsListed`, most recently active
  first), `RevokeIdSession`, `SignOutEverywhere` and `DeleteAccount`. Those
  that need the password send it only to the ID server; the debug log redacts
  passwords, recovery codes and avatar bytes. An `invalid_session` answer
  signs out as the refresh would.
- **Signing out.** `SignOut` answers at once with `SignedOut` (`requested`),
  whether or not any server can be reached: in the background it ends the ID
  session (`POST /api/v1/auth/logout`) and each guild session
  (`DELETE /api/v1/auth/sessions/{id}`, with that guild's token), and then
  forgets the account on the device: guild sessions and states, cached
  history, unsent messages, drafts, downloaded attachments and avatars.
  Settings stay. Ending this device's own session from the list,
  `SignOutEverywhere` and `DeleteAccount` end the same way. A password change
  ends every ID session on the server, so the client signs out without
  `requested`: guild sessions stay, and signing in with the new password
  picks them up. Drafts saved after signing out are ignored.
- **Tests** run against the fake ID server: profile changes, avatar upload,
  download, reuse after a restart and removal, unsafe avatar URLs, members'
  avatars (one download for many requests, refused hosts, missing files), public
  profiles (no credentials, the 60-second reuse, shared requests, malformed
  issuers and IDs, an answer about another account, foreign avatars, unknown
  users), password
  change keeping guilds, session listing and revocation, signing out
  everywhere, deletion, and signing out with and without servers, checking a
  restarted core keeps only the settings.

### Implemented: guild management

- **One command for everything a moderator changes**, `ManageGuild`, with the
  guild's origin and a `GuildAction`: `UpdateGuild` (name, membership mode),
  `CreateChannel`, `UpdateChannel` (name, topic, position, slowmode; only what
  is set), `DeleteChannel`, `SetChannelOverride` (no values removes it),
  `CreateRole`, `UpdateRole` (name, color, position, permissions),
  `DeleteRole`, `SetMemberRoles`, `KickMember`, `BanMember` (optional reason),
  `UnbanMember`, `ListBans`, `ListInvites`, `CreateInvite` (uses, lifetime),
  `RevokeInvite`, `ListAudit` (newest first, `before` an entry ID),
  `ServerMuteVoice` and `DisconnectVoice` (a member in a voice channel; these
  two do not load the guild again, the member's voice state follows on the
  socket). `CreateChannel` takes the channel's `type`.
- Each answers `GuildActionDone` or `GuildActionFailed`. The answer carries
  what the guild returned: a created channel's or role's ID, bans (with the
  member's names), usable invites, a created invite's code (shown only then)
  or a page of audit entries with `more` when older ones remain. IDs are
  checked to be UUIDs before anything is sent.
- Changes to the guild, its channels, roles and members load the guild again,
  so a new `GuildStateChanged` follows even when the guild is not active.
  The server enforces every permission and rank rule; the UI only uses
  `GuildState::permissions` and `top_role_position` to decide what to offer.
- **Leaving**: `LeaveGuild` (the origin) calls `DELETE /api/v1/members/me`.
  `GuildLeft` follows, and the guild is forgotten as for a lost session (state,
  cache, polls, socket, unsent messages and drafts), without `GuildSessionLost`.
  `GuildLeaveFailed` forgets nothing: the guild could not be reached, or the
  owner (`owner_cannot_leave`) has to transfer ownership first.

### Implemented: voice

The call and the audio live in the voice engine ([Voice Client](06-voice-client.md));
the coordinator owns it and the one call. The engine is created by the first
voice command, with the saved settings applied, and its events reach the inbox
without ever being dropped (`Address::reply`); the callback only translates and
posts. A build without `BINGUSCHAT_BUILD_VOICE` has a stub instead: every voice
command is answered with `VoiceFailed` `voice_unsupported`.

- **Commands**: `JoinVoice` (origin, channel), `LeaveVoice`, `SetVoiceMuted`,
  `SetVoiceDeafened`, `ListAudioDevices` (input or output) and
  `SelectAudioDevice` (by name). Mute and deafen have no reply. Echo
  cancellation and gain control are always on. `SetVoiceProcessing` sets noise
  suppression (RNNoise: high, low or off) and the input sensitivity (automatic,
  speech only, or a threshold from -100 to 0 dBFS); it has no reply, and the
  core keeps it in memory only: the UI stores its choice and sends it again at
  startup. `CheckMicrophone` (off, meter, listen) opens the microphone, in a
  call or not, until it is turned off; listen also plays it back as a call
  would send it, with echo cancellation off, and is refused during a call
  (`in_call`).
- **Events**: `VoiceConnectionChanged` (origin, channel, `connecting`,
  `connected`, `reconnecting` or `disconnected` with a reason), `VoiceStatesChanged`,
  `VoiceSpeakers` (member IDs), `VoiceLevel` (0 to 1 in steps of 0.02, only
  when it changes), `MicrophoneLevel` (every 50 ms while the microphone is
  checked: the loudest level in dBFS after noise suppression, and whether the
  input sensitivity let it through), `AudioDevicesListed` and `VoiceFailed`
  (request, code, message).
- **Joining.** A call waits (`connecting`) until the engine has answered for
  both the input and the output devices, with a list or an error; the engine
  starts with the core and lists both at once, so this is normally done long
  before. Joining earlier left some machines without sound for the whole call.
  Then `POST /api/v1/channels/{id}/voice` through the guild-call path,
  and the engine connects with the URL (`wss://`) and token; the token is
  never logged. One call at a time across all guilds: joining another channel,
  of any guild, ends the current call first (reason `client`). Refusals
  (`voice_unavailable`, `missing_permission`, `channel_not_found`,
  `voice_channel_full`, network) arrive as `VoiceFailed` for the request, then
  `disconnected` with the code as the reason. `LeaveVoice` or a newer join
  while the devices or the token are awaited answers the join with `VoiceFailed`
  `cancelled`.
- **Ending.** The call also ends, with `disconnected`, when the guild session is
  lost, the guild is left, or the user signs out. Reasons the engine reports
  (`participant_removed`, `duplicate_identity`, `room_deleted`, ...) pass through
  and are never retried. When the engine gives up reconnecting
  (`connection_lost`; it restores dropped connections itself, shown as
  `reconnecting`), the guild is asked for a new token and the engine connects
  once more, once per connected call; if that fails the call ends.
- **Mute and deafen** apply to the engine at once; deafening also mutes, and
  undeafening restores the user's own mute. While connected they are reported
  with `PUT /api/v1/voice/self`, one report at a time, again after every
  (re)connect, and again after a second when the guild has not yet seen the
  join (`not_in_voice`, up to five times).
- **Voice states** are not part of `GuildState`, which is saved and published
  whole: they change with every join, mute and camera toggle. Each active guild
  has a list from `GET /api/v1/voice`, loaded when its socket is ready (so on
  activation and after every reconnect) and again after a structural reload,
  since permission changes send no frame. `voice` frames update it in place (a
  frame that arrives while the list loads waits for it) and each change
  publishes `VoiceStatesChanged` with the guild's whole list. A guild that
  stops being active publishes an empty list: states are not tracked for
  polled guilds.
- **Video** (camera and screen). Commands, all needing a call (otherwise
  `VoiceFailed` `not_in_call`): `SetCamera` (on or off, with the largest
  layer's size and fps), `SetScreen` (on or off, with the largest height or 0
  for the screen's own size, fps, kbps, whether motion beats sharpness, and the
  application audio that goes with it), `WatchShareableApps` (on or off),
  `WatchVideo` and `UnwatchVideo` (a view ID, a member and a source). Events:
  `LocalVideoChanged` (a source, and `off`, `starting` or `live`),
  `VideoTracksChanged` and `ShareableAppsChanged`. `automatic_screen_kbps` is
  the usual screen bitrate.
  - The camera choice lasts for the call: it is sent to the engine after every
    connect, the fresh-token reconnect included, and dropped when the call ends
    (`LocalVideoChanged` `off`). It is refused with `missing_permission` when the
    member's `video` permission for the channel is off (when the guild state
    has the channel; the engine reports a refusal by the server the same way),
    and a publish that fails (`publish_failed`) turns it off. Either failure is
    reported with the request that turned the camera on. The screen works the
    same way with the `stream` permission.
  - The screen's application audio is every application but this one, or those
    named by key from `ShareableAppsChanged` (applications playing sound, while
    watched, at once and on every change; empty when they cannot be known, and
    unwatched when the call ends). It follows the screen on and off. When it
    cannot be sent the screen goes on without it, and `VoiceFailed`
    `screen_audio_failed` carries the screen's request.
  - Watching is per view and per (member, source). The engine subscribes once
    per track, at the highest quality any view asks for, and unsubscribes when no
    view is left. A screen's sound is received only while its screen is watched,
    at the volume `SetScreenVolume` gives the member (kept for later calls). At most `MAX_WATCHED_VIDEOS` (10) tracks, then `VoiceFailed`
    `too_many_videos`. Watches are sent again after a new connect and dropped
    when the call ends.
  - `VideoTracksChanged` holds every track of the others (the participant
    identity is the member ID; the user's own are left out), in publish order,
    each with size, `muted` and `watched`, and is empty once the call ends.
  - Frames never pass through the coordinator. `Core::camera_input()` and
    `Core::screen_input()` are each one thread-safe `VideoInput` for the core's
    lifetime; the UI pushes captured
    frames into it and they go straight to the engine, converted to I420 there.
    A push returns false when the track is not published or the engine is
    gone; the engine is detached from the input before it is destroyed, so a
    push racing teardown is safe. `Core::video_feed(member, source)` returns
    the feed of a track (the same one while it is held). The engine's video
    callback finds the feed in a registry of weak references, replaces its
    newest frame (the older one is released at once) and calls the feed's
    notify only when none is pending; the UI takes the frame on its own thread.
    Frames with no feed are released at once. The callback never waits on the
    coordinator.
- **Settings** (the settings store): `voice.input` and `voice.output` (device
  names; a choice is saved once the engine reports using it). They are applied
  when the engine starts.
- **Debug log**: commands and events are recorded like the others, `VoiceLevel`
  excepted (ten a second); tokens are redacted in the recorded HTTP traffic.
- **Linking.** libwebrtc's static BoringSSL defines names OpenSSL also uses,
  and in one executable those definitions replaced libcurl's: the first HTTPS
  request crashed. The build reduces the crate's library to the C API's symbols
  (`voice/cmake/IsolateSymbols.cmake`) and `binguschat::voice` is that library.

### Implemented: presence

- **Reporting.** `SetPresence` (online, idle, do not disturb, invisible or
  offline) sets what every guild is told, with `PUT /api/v1/presence` through
  the guild-call path: one report per guild at a time, so the guild ends up with
  the last. Nothing is reported before the first `SetPresence`, so a user who
  chose invisible never shows online at startup. Each report is renewed
  halfway through the lease the guild returns (30 seconds to 10 minutes); a
  failed one is retried after 30 seconds, doubling to 30 minutes. A guild that
  was never told the user is around is not told `offline` either. Joining a
  guild reports to it at once.
- **Quitting** tells every guild that was told a status other than offline
  that the user went offline, and waits up to 1.5 seconds for the answers,
  before the sockets close. Signing out needs no report: revoking the guild
  sessions ends their leases. A crash leaves the user shown until the lease
  runs out (5 minutes).
- **Presences** are kept like voice states: outside `GuildState`, for active
  guilds only. Each has a list from `GET /api/v1/presence`, loaded when its
  socket is ready; `presence` frames update it in place (waiting for a list
  that is loading), and each change publishes `PresencesChanged` with every
  member who is not offline (possibly nobody). A guild that stops being active
  publishes an empty list marked not active. Statuses this client does not know are ignored.

### Implemented: typing

- **Reporting.** `SendTyping` (origin, channel) is sent by the UI on every edit
  of a non-empty draft; the core posts `/typing` at most every 8 seconds per
  channel, and at once again after the user sends a message there. Failures
  are ignored.
- **Who else is typing** is kept per channel of active guilds: a `typing` frame
  adds the member for 10 seconds (renewed by the next frame), and a new message
  of theirs in that channel, or the time running out, removes them. Each change
  publishes `TypingChanged` with the channel's typists in the order they
  started. The user's own other sessions are left out. A guild that stops being
  active publishes an empty list for each channel that had typists.

## 7. Libraries

| Need | Candidate | Notes |
| --- | --- | --- |
| HTTP | libcurl (multi interface) on the network thread | Many concurrent requests on one thread, with per-request timeouts and size limits; proxies and TLS are handled. Built from source, static, with only HTTP(S) and WebSockets enabled. HTTP/2 (nghttp2) and compression are not enabled yet. |
| WebSockets | libcurl WebSocket API | Same library and TLS stack; `curl_ws_recv` with socket polling gives blocking reads with deadlines. Boost.Beast is the alternative. |
| TLS | libcurl's backend: the system OpenSSL on Linux, Schannel on Windows | Certificate and hostname verification always on, TLS 1.2 minimum, the platform's certificate store. Redirects are never followed, so tokens only go to the host named. Plain `http://` is refused except to loopback hosts, for local development. |
| JSON | Glaze | Maps plain structs to JSON with no per-type code (member names match the servers' snake_case); errors are values, which fit `std::expected`. Unknown keys are ignored; missing keys are errors unless the member is optional. Header-only. |
| SQLite | SQLite 3.54 amalgamation, built from source, behind our own RAII wrapper | Small wrapper for connections, statements and transactions; one connection, owned by the storage thread. |
| Keychain | `hrantzsch/keychain`, or thin wrappers over libsecret, macOS Keychain and Windows Credential Manager | Secrets only. |
| Tests | doctest or Catch2 | Plus sanitizers (section 11). |
| Widget style | Fusion (Qt's own) | The same on every desktop, light and dark included, with nothing to vendor or fetch. Our own look comes later as style sheets (QSS) on top of it; Phantom and qlementine were tried and set aside. |
| Fonts | Adwaita Sans and Adwaita Mono 51.0 (SIL OFL 1.1), FetchContent, pinned by hash | Compiled into the binary as Qt resources and registered at startup, so the app looks the same whatever fonts the system has. About 7.6 MB. |
| Emoji | Twemoji 17.0.3 (jdecked fork; graphics CC-BY 4.0), FetchContent, pinned by hash | The drawings, as SVG, compressed into the binary as Qt resources (about 4.5 MB), so emoji look the same everywhere. The platform's emoji font is never used. Notices in `client-qt/ui/emoji/NOTICE`. |
| Emoji data | Unicode emoji-test.txt 17.0 and Emojibase 17.0.0 shortcodes (GitHub preset, MIT) | Names, groups, order and shortcodes are generated into `ui/src/emoji_data.*` by `tools/generate_emoji.py`; nothing is parsed at run time. Updating means a new Twemoji release and new inputs for the same Emoji version. |

Dependencies other than Qt come through CMake's FetchContent, pinned by archive
URL and SHA-256, so every platform builds the same versions. Qt comes from the
system or the Qt installer.

## 8. Local storage

- **Directories.** Linux and other Unix systems follow the XDG Base Directory
  specification: `$XDG_CONFIG_HOME`, `$XDG_DATA_HOME` and `$XDG_CACHE_HOME` when
  set to absolute paths (relative values are ignored), otherwise `~/.config`,
  `~/.local/share` and `~/.cache`, each with a `binguschat` folder. Windows uses
  the known folders: `%APPDATA%\Binguschat` for configuration (it roams) and
  `%LOCALAPPDATA%\Binguschat` for data and cache, because device sessions must
  not roam to other machines. macOS uses `~/Library/Application Support` and
  `~/Library/Caches`.
- **`--data-dir <directory>`** replaces all of them with one folder: the
  database directly inside it, configuration and cache in `config` and `cache`
  subfolders. A relative path is taken from the working directory. Each folder
  is a separate profile with its own account, guilds and settings, so two
  accounts can run at once for the same OS user. Two clients must not share one
  folder.
- **One SQLite database** for now, `binguschat.sqlite3` in the data directory,
  holding settings, the signed-in ID account and its session, and guild sessions
  with their polling statistics (schema version 2: cursors, decayed counts with
  their update times, last viewed and last concerning times, and the tier, as
  columns of `guilds`). Saving a guild's session again keeps its statistics; a
  different guild ID at the same origin starts over.
  Splitting per account waits on open question 5 (multiple ID accounts).
- **Owner only.** The app's data folder is created `0700` and the database
  `0600` before SQLite opens it; SQLite gives its WAL files the same mode.
- **Secrets in plain text, for now.** ID and guild session tokens sit in the
  database until keychain storage arrives (section 6). Startup events never carry
  them.
- **Startup.** The core opens, migrates and reads the database before its threads
  start, so the first command already sees restored state, and emits `Restored`
  (account, guilds, settings) as its first event. A database that cannot be opened
  or read is replaced by an empty in-memory one and reported with `StorageFailed`.
- **Writes** go to the storage thread, which owns the connection and applies them
  in order. Writes still queued at shutdown are applied, not dropped. Signing in
  as a different account removes the previous account's guild sessions in the
  same transaction.
- **Schema.** Append-only migrations tracked in `PRAGMA user_version`, one
  transaction each; a database from a newer client is refused. STRICT tables,
  times as Unix milliseconds. SQLite itself is the official amalgamation, built
  with the recommended application options (no extension loading, no
  double-quoted string literals).
- **Unsent messages and drafts** (schema version 3): `outbox` holds every message
  not delivered yet, with its state, attempts and last failure; `drafts` holds
  one draft per (origin, channel). Neither is tied to the guild rows, so a lost
  session does not lose what the user wrote, but signing in as another account
  removes both, like that account's guild sessions.
- **Attachments and history** (schema version 4): unsent messages keep their
  files as JSON (`path`, `filename`, and the upload's ID once made);
  `message_cache` holds recent history per channel, keyed by origin and message
  ID with its cursor and revision, the message itself as JSON.
- **Guild state** (schema version 5): `guild_state` holds each guild's last
  published state as JSON, keyed by origin with its guild ID. It is rewritten on
  every change (a load, a member event); it is read only with a guild stored
  under the same origin and ID, and goes with the guild or the account.
- **The account's profile** (schema version 6): `id_session` also holds the
  bio, avatar URL, profile version, email and whether activation is pending,
  filled in by the next `GET /api/v1/me` after an upgrade.
- **Replies** (schema version 8): `outbox` also holds the message an unsent
  message replies to.
- **Reactions** need no new schema version: they are part of the message JSON in
  `message_cache`, and copies cached before them read as having none. So do
  `pinned` and `kind`: older copies read as not pinned and `default`.
- Deleting the cache tables loses nothing the servers have. Unsent messages and drafts are not cache: they live
  only here.

## 9. Desktop UI

- Qt 6 (6.8 LTS or newer), Qt Quick, C++26. The UI holds view state only: what is
  selected, scrolled, being typed.
- **Message view** (implemented). A virtualized view: only the messages near
  the screen exist as items, and history loads as the user scrolls.
  - A QML `ListView` (`MessageStage`, one `MessageItem` per row) over a model of
    the open channel's snapshot, in the tab's QML. Each snapshot replaces the
    rows, but only the range that changed (matched by message or client message
    ID) is removed and inserted, so selection and scrolling survive updates. The
    rows are laid out in QML on the design system's tokens; the formatted text
    is a C++ item that draws the row's `MessageText`. A `MessageList` controller
    keeps the text layouts (cached per row version and width), the selection
    across messages and the revealed spoilers, and reports clicks to the tab.
    While the width keeps changing (the window being resized), only the rows
    near the view lay their text out again; the others keep their heights
    until the width holds still for 150 ms. Pictures are scaled meanwhile
    and decoded at their new size once it holds still, never going back to
    the placeholder. The message area is clipped, so
    rows never draw over the tabs or under the composer.
  - Each tab has one view (its own number) for as long as it lives. Selecting a channel opens it (`OpenChannel`) and closes the previous one;
    "Loading messages…" shows until its first snapshot. Saved messages show at
    once with a note above them (a banner) until the guild's own arrive. A
    failure with nothing shown offers Try Again (QML, `ChannelNotice.qml`, which
    also says "Choose a channel." and the like); with messages shown, it is an
    alert banner above them.
    Lost events (`EventsDropped`) reopen the channel.
  - Rows: the channel's start ("Welcome to #channel") when nothing older exists,
    else "Loading older messages…", which loads the previous page as it comes
    near the view. "Loading newer messages…" at the bottom does the same for
    the next page, in place of unsent messages, while the newest messages are
    dropped; the height they had stays below it, so the scroll bar keeps its
    size and place. Reaching the very bottom, or sending, jumps to the latest
    messages instead. A window loaded around a message (from search) keeps no
    such space, so its bottom loads the next page. The wheel scrolls by 24-pixel
    lines, gliding briefly. The scroll bar has its own column beside the
    messages and always shows, faded at rest. Its size and place follow the
    whole window's real height: every loaded row has its height, worked out in
    C++ from the text's layout and the design's measures (or as last drawn),
    and only the rows within a screen of the view are drawn, so it moves only
    when history loads or rows change. A new snapshot keeps the rows that stay
    and removes and inserts only the others, so new messages and pages do not
    remake the rest.
  - Keyboard: the list is one stop for Tab, which lands on the last message in
    view, or the one focused before while it is still in view. Up and Down move
    to the previous or next message, scrolling it into view, and on past the
    loaded ones to load more; Page Up and Page Down scroll by a screen and Home
    and End to either end, gliding, then focus the message in the middle, the
    first or the last. Tab steps through the focused message's controls in
    reading order (the author's name, the replied or pinned message, the link
    to all pins, links and hidden spoilers in the text, attachments, reactions
    and the add button), and past the last one leaves the list; Shift+Tab goes
    back the same way. Enter or Space activates the control as a click does
    (revealing a spoiler returns to the message), Escape returns to the message,
    and Shift+F10 or the Menu key opens the message's menu, with the focused
    link's items. An accent ring marks the focused message, inside its bounds
    with the hover tint, or the focused control; a click moves the focus there
    and hides the ring. Screen readers read the list as a list of items: a
    message as its author, time, text (hidden spoilers counted, not read),
    attachments, reactions, "Edited" and why sending failed, a pin entry as its
    sentence, and a control by what it does ("Profile of Emily", "Link …").
    A line with the date starts each day. Messages from one author
    less than 7 minutes apart form a group: the first shows a rounded-rectangle
    avatar with initials (colored from the member ID), the name in its highest
    colored role's color, and the time; the others show their time in the margin
    on hover.
  - A reply always starts a group, under one line in small type: a Feather
    corner-up-left arrow, "@Author" of the answered message in their role color,
    and its text as plain text (mentions as names, on one line, cut with an
    ellipsis to fit), or "Click to see attachment" for files alone. The answered
    message as loaded wins over the guild's preview, so edits and deletes show at
    once; a deleted one reads "Original message was deleted", and an unsent
    reply whose original is not loaded "Original message could not be loaded".
    Clicking the line shows the original like a search result (scrolled to and
    highlighted, its history loaded around it when needed).
  - A pin entry stands alone, like Discord's: the pin icon in the avatar's
    column, then "Lena pinned a message in this channel. See all pinned
    messages." in muted text, with the name bold in their role color, "a
    message" and "pinned messages" bold in the text color, and the time small and
    muted after it. Words wrap; the name and the links do not break. The name
    opens the profile card like an author's, "a message" shows the pinned message
    like a reply's original, and "pinned messages" opens the pins popup. Its
    menu has Jump to Pinned Message, See All Pinned Messages, Copy Message ID and
    Delete Message… (the pinner's own, or with `manage_messages`). It is not
    tinted for a mention, and the message after it starts a group. Entries of
    kinds the client does not know, and deleted entries, are not shown.
  - Reactions sit in a row of chips under the message (its text and
    attachments), which takes space only when there are some and wraps like
    words. Each chip shows the emoji (Twemoji) and its count in a rounded
    rectangle with a line, tinted on hover; a chip the user reacted with has an
    accent border over the chosen tint and its count in the accent color. A last chip with the Feather smile opens the emoji
    picker, and the chosen emoji reacts (or takes the user's reaction back, if
    they had it). Clicking a chip adds or removes the user's reaction. Tooltips
    say how many reacted with which shortcode ("You and 2 others reacted with
    :+1:"); the guild does not say who.
    The message menu's Add Reaction… opens the picker for a message with none,
    where the user can send and read history.
  - Mentions (`<@member-id>`) read as @Name in the link color; a message that
    mentions the user is tinted, with a bar at the left. Edited messages end in a
    muted "(edited)"; deleted ones say so. Unsent messages are muted, and failed
    ones say why in red.
  - Message text is formatted like Discord's markdown, parsed by the client
    (`ui/src/markdown.*`) and laid out by one `MessageText` that measures, paints
    and hit-tests from the same geometry. Blocks: `#`, `##`, `###` headings, `-#`
    subtext, `>` and `>>>` quotes (a bar at the left), `-`/`*` and `1.` lists
    (one nesting level, two-space indent) and fenced code blocks in a tinted box.
    Inline: `**bold**`, `*italic*`/`_italic_`, `__underline__`, `~~strike~~`,
    `` `code` ``, `||spoiler||` (hidden until clicked; revealed state is kept in
    the view per message and forgotten with it), `[text](url)` and bare URLs,
    and `\` escapes. Markers do not cross code, and code is never formatted.
    Plain text looks as it always did. Only http and https links are links: shown
    in the link color with a pointing hand and the URL as tooltip; a click opens
    it with the desktop, after "Open <url>?" when the text is not the URL. The
    message menu adds Copy Link over a link. Copying and notifications use the
    text without markup.
  - Emoji are drawn as Twemoji, never with the platform's emoji font, in
    message text, the composer, author names, channel names, the member list,
    tab titles, guild and member icons (an emoji at the start of a name stands
    for the name's initial), the profile card and search results. Tooltips and
    menus show plain text, with the platform's emoji. The
    data (`ui/src/emoji.*`, generated `emoji_data.*`) lists every emoji in Unicode order with its group, name,
    skin tone variants and shortcodes, and finds the longest emoji at a position
    of a text: ZWJ sequences, flags, keycaps and skin tones; a variation
    selector may be left out, except after symbols that are also text (©). In
    message text an emoji is a no-break space as wide as its picture, drawn
    over it, so wrapping, spoilers and hit-testing work on the same text as
    before; a spoiler hides its emoji. A message of one to three emoji and
    nothing else shows them large. The composer keeps the emoji as text and
    draws the pictures over its glyphs, which are made transparent
    (`TwemojiOverlay`, over the QML text box's document). Pictures are
    rendered from the SVG at the display's pixel ratio and cached.
  - The composer's emoji button (a Feather smile at the right end of the box)
    opens the emoji panel, a fixed-size popup in the window (`EmojiPanel.qml`
    over `EmojiChooser`, one `EmojiPicker` per window) that the reaction picker
    shares, kept inside the client page. A row of tabs at its
    top names what it offers; only Emoji for now, with room for GIFs and
    stickers. Under them, a search field (names and shortcodes, best match
    first) and beside it one button showing the current skin tone's hand that
    opens a row of the six tones; a column of Feather icons down the left for
    Frequently Used and the nine groups, the current one highlighted; the emoji
    drawn with Twemoji in ten columns under section headings, as lines of a
    list so only what is on screen is made; and a footer of fixed height with
    the emoji in focus, its `:shortcode:` and its name, so nothing in the
    panel changes its size. Clicking an emoji inserts it at the cursor and
    closes the panel, or keeps it open with Shift held. Arrows move (Left and
    Right only while the search is empty), Page Up and Page Down move a page,
    Enter inserts, Escape closes, and typing goes to the search field. The skin
    tone applies to the emoji that have one, and changing it keeps the list
    where it was. Frequently Used holds the 24 most used emoji; it and the skin
    tone are kept as the settings `emoji.frequent` and `emoji.skin_tone`.
  - Shortcodes in the composer: `:` and two characters (after the start of
    the text, a space or punctuation) open the suggestion panel (below) with
    the matching shortcodes, shortest first, each with its emoji and name;
    accepting replaces `:pen` with the emoji. Typing the closing colon of a
    known name (`:pensive:`) converts it at once; pasting or deleting back to
    one does not. Nothing is offered inside inline code or an open code block,
    in a word that holds `://`, or where the colon follows a letter or digit
    (`12:30`). The text and the message hold the emoji, never the shortcode.
  - The suggestion panel serves mentions and shortcodes. It is drawn inside the
    window, directly above the composer box and as wide as it, over the
    messages, and never takes focus, so the box keeps the keyboard. It has a
    muted caption ("Members", "Emoji matching :pen") and up to ten rows.
    A member row shows the avatar, the display name and, muted at the right, the
    username; an emoji row shows the emoji, `:shortcode:` and the emoji's name
    at the right. Up and Down move the highlight (wrapping), Tab or Enter
    accepts it, Escape closes it, and everything else, Space included, types on;
    hovering highlights a row and clicking accepts it. It closes when the
    cursor leaves the token, the box loses focus or hides, the channel changes
    or the message is sent, and follows the box when the window is resized.
  - Attachments are boxes with name and size; clicking one downloads it through
    the core (`FetchAttachment`) and opens a save dialog suggesting its original
    name, made safe (no path separators or control characters) and, when taken,
    numbered before the extension ("name (1).ext"), in the last folder used this
    session, else Downloads; the user can change both. A notice says where. The
    cached file is named by its ID, so it is never opened directly.
    Pictures (PNG, JPEG, GIF, WebP up to 16 MiB, with the size the guild
    measured) show instead as previews, at most 400×300 and never enlarged.
    They download as their message comes into view, with a placeholder of the
    same size until then, so nothing jumps; an unsent picture shows from its
    file. Animated GIFs and WebPs play while they are on screen and start over
    when they come back. Clicking a preview opens the picture in a viewer over
    the whole window (QML, `ImageViewer.qml`): a dark backdrop (the scrim, in
    both themes) with the picture fitted and centered, never enlarged, the
    sender and time at the top left, and Download and Close buttons at the top
    right. It fades and grows in when it opens and fades out when it closes. A
    click on the picture toggles actual size (twice that for one already shown
    whole), around the clicked point; Ctrl with the wheel, or a pinch, zooms in
    steps up to 8×, around the pointer. Zooming glides; panning follows the
    pointer. Zoomed, dragging or the wheel pans; resizing the window keeps the
    zoom. Escape, Close or a click on the backdrop closes it, and the keyboard
    focus returns to where it was. Animated pictures play. A picture not yet downloaded shows
    "Loading…" in its place until the core delivers it, or the error; an unsent
    one opens from its file. Download saves like any attachment.
  - Clicking a member in the member list, or the avatar or name that starts a
    group of messages, opens a profile card: a small popup, closed by a click
    outside, another click on the same member or Escape, with the avatar, name, `@username`, "owner", the ID
    server's host, About Me, the roles as chips (highest first, not
    @everyone), the date they joined, View Profile and Copy User ID (the
    account ID at their ID server; it closes the card). Card and window are one
    QML view (`Profile.qml` over `ProfileView`), the card smaller and a popup in
    the window, kept inside the client page.
    A click waits out the system's double-click
    interval before the card opens, so a double click can open the profile
    window instead. The list's right-click menu has View Profile (the window)
    and Copy User ID.
  - **Profile window.** A non-modal window per member (opening it again raises
    it), opened by a double click on a member in the list, on the avatar or
    name that starts a group of messages, by View Profile in the member list's
    menu, in a message's context menu (for its author), and on the profile card.
    It shows a large avatar, the display name, `@username` ("owner"), "Account
    on" and the host of the member's ID server, About Me (wrapped, emoji drawn
    as Twemoji), then the guild context: roles as chips, Member since. Copy
    User ID copies the account ID; Close or Escape closes the window. The window opens with the
    guild's copy of the member (the account's own picture for the user) and at
    once sends `FetchProfile` to the member's ID server; when `ProfileFetched`
    arrives, the name, `@username`, bio and avatar are replaced by the ID
    server's (the avatar through `FetchAvatar` like members'; the previous
    picture stays until the new one is downloaded). When the fetch fails the
    guild's copy stays, with a small muted note: "Showing what this guild last
    heard; the ID server could not be reached.", or for `user_not_found` "This
    account no longer exists on its ID server." The guild context is not
    refreshed while the window is open.
  - The view stays at the bottom while the user is there, including through
    resizes, and keeps the first visible message in place when history loads
    above it.
  - Text is selected as in a desktop app: press and drag by character, across
    messages and with auto-scroll at the edges; double click selects a word and
    triple click a block (double clicking an author still opens the profile);
    Shift+click extends and Escape or a click elsewhere clears. The selection is
    drawn with the palette's highlight, over emoji too, survives new messages and
    scrolling, and is dropped when its messages are removed. Hidden spoilers and
    the edited note are neither highlighted nor copied. A click without a drag
    still opens links, reveals spoilers and opens attachments; a drag from them
    selects. Ctrl+C copies the selection as the plain text shown (emoji as
    characters, mentions as "@Name"): one message's part alone, or several as
    "[time] Author: text" lines. The context menu has Copy (with a selection),
    Copy Text (the whole message), Save “file”… for each
    attachment, Retry Sending and Discard (or Cancel Sending) for unsent
    messages, View Profile (the author's), Copy Message ID, Reply (off while editing), Add Reaction…, Edit Message for the
    user's own, Pin Message or Unpin Message (with the pin icons, where the user
    has `manage_messages` and can read history), and Delete
    Message… (after a confirmation) for the user's own messages or with
    `manage_messages`.
- **Composer** (implemented). Below the messages of the selected channel, shown
  as soon as a channel is, so the user can write while it loads. Drawn in QML
  (`ComposeArea.qml`, with the suggestions in `CompletionList.qml`) over
  `ComposeBox`, which holds what it does; `Composer` ties it to the tab.
  - A plain text box that grows to ten lines, then scrolls. Enter sends,
    Shift+Enter starts a new line; trailing blanks are dropped and blank text
    sends nothing. Near the 4000 code point limit a counter shows what is left;
    over it, nothing is sent and the status line says why.
  - Mentions are written as @Name and sent as `<@member-id>`. "@" at the start of
    a word offers the guild's members, the user included: those whose display
    name or username starts with what follows come first (display names before
    usernames), then those that contain it, each group by name, ten at most;
    "@" alone lists members by name. A name typed out in full is a
    mention too, but not inside a word ("lena@Emily"). Unknown IDs stay as typed.
  - Reply shows a bar on top of the box, "Replying to @Author" with the author in
    their role color and an × to cancel; Escape cancels too, and so does
    switching channels. The next message sent replies to that one, and the bar
    goes. While editing, the bar is hidden and the reply waits for the edit to
    end. The draft is left as it is.
  - Files come from the attach button, from pasting on the box, or from dropping
    them anywhere on the channel (a path is never inserted as text). A pasted
    picture with no text alongside it (a screenshot, a browser's "Copy Image") is
    saved as `image-<time>.png`, owner-only, under the cache directory's
    `pasted/` and attached; signing out removes that folder, and pictures older
    than a week go when the next one is pasted and when the core starts. While files
    are dragged over the channel, the box shows a dashed accent border and "Drop
    to attach to #channel"; nothing is accepted while editing a message, or for
    drags that mix local files with anything else. Up to 10; unreadable and
    empty files are refused. A file alone is a message.
  - Attached files show as cards in a row above the box, which scrolls sideways
    (the wheel too) when they do not fit. A picture Qt can read, up to 16 MB
    (pasted ones too), shows fitted in a square with rounded corners, decoded at
    that size like the previews in the message list, and an animated GIF or WebP
    plays; its name is below. Other files, videos included, and pictures that
    fail to decode show a file icon instead. Buttons in each card's top right
    corner remove the file and, for pictures, open it in the image viewer.
  - Without `send_messages` in the channel, the composer says so instead. With
    slowmode (and no `manage_messages`), the placeholder says how often.
  - Up in an empty box, or Edit Message, edits the user's latest message that
    still exists (not a system entry): the draft is put aside, a bar says Enter saves and Escape
    cancels, and the message stays selected. Saving sends `EditMessage` with the
    revision that was edited; unchanged text sends nothing, and empty text is
    refused (delete instead). Leaving the channel cancels the edit.
  - Drafts are per channel: saved (`SaveDraft`) a second after typing stops and
    when the selection changes, and restored from `Restored`. Attached files are
    kept per channel in memory only. A draft typed in the last second before
    quitting may be lost, as the core drops queued commands when it stops.
  - Sends, edits and deletes the core refuses outright are reported in the
    status line; a send's own failures show on the unsent message.
- Member and channel lists use item models over core snapshots, drawn in QML
  (`ChannelList.qml`, `MemberList.qml`).
- **Login** (implemented). Shown when no account is signed in, or after one is
  signed out (with the reason). The form is a card in the middle of the window
  (QML, `LoginPage.qml`): "Sign in to Binguschat", "With your account on" and the
  ID server's host, the reason or error in an alert banner, then the fields, a
  full-width Sign In button (Signing in… with a spinner while the ID server
  answers) and the Advanced disclosure. Enter in any field signs in, and a
  refusal selects the password. Email or username and password; the ID server is
  the build's default, `BINGUSCHAT_DEFAULT_ID_SERVER` (a CMake cache variable,
  the local development server unless set), and can be changed under a collapsed
  Advanced section. The password is cleared once signed in and never stored.
  Errors are our own wording where we know the code; otherwise the server's
  message, shown as plain text. A restored account skips the login page; the
  window shows nothing until the core says which it is.
- **Main window** (implemented: layout, guilds, channels, members). Laid out like
  Discord, kept compact and traditional: a menu bar (File: Join Guild…,
  Settings… (Ctrl+,), Log Out…, Quit; View: Member List, Menu Bar, Theme, Debug Console;
  Guild: Refresh; Help) and a status line
  for notices, with a grip at its right end that resizes the window. The
  window is never narrower than every column at its narrowest (the tab header
  with room for one tab) nor shorter than the header, the composer and a few
  lines of messages. As in Firefox, the menu bar is hidden: tapping Alt shows it
  until Alt is tapped again, Escape, a click elsewhere, a menu closing or the
  window losing focus; Alt and a menu's letter opens that menu. View → Menu
  Bar keeps it shown (`ui.menu_bar`). Menu shortcuts work either way. The
  window is one QML scene (`MainView.qml` over `MainWindow`, a `QQuickView`):
  the menu bar, the page, and the status line. Left to right: the guild rail, the selected guild's channels with
  the account at the bottom, the message area, and the member list (hideable).
  The whole page is one QML view (`ClientView.qml` over `ClientPage`); lines
  between the columns resize them, and each tab is a `ChannelPane.qml` over its
  `ChannelTab`, kept while the tab is open so it keeps its place.
  - The guild rail (QML, `GuildRail.qml`): each guild as its initials (or
    emoji) on a color from its ID, in a rounded square, faded until it loads.
    A pill on the edge marks the guild shown (tall) or one with unread
    messages (short), and grows a little under the pointer; a red badge counts
    mentions. The tip names the guild, its address, and whether it is loading
    or why it failed. Right-click opens the guild's menu. After a divider, a
    "+" tile (Join a Guild) opens Join a Guild.
  - Tabs, like a browser's, in place of a channel header across the messages
    and the member list, in one row (QML, `TabHeader.qml`): back and forward;
    the tabs (one fills the width, several share it) and a + for a new tab;
    pinned messages; the members button, shown on while the list is, which
    collapses and expands the list (as do View → Member List and Ctrl+U); and
    search. The pinned messages button (a
    pin) works in text channels the user can read.
  - Pinned messages open in a popup under the pin button, which closes it
    again (also from a pin entry's "pinned messages"), 440 wide and at most 560 tall, less in a short
    window: a "Pinned
    Messages" heading with the pin icon, then the channel's pins newest first,
    drawn like the results of a search (below). Nothing is asked for until it
    opens, and each opening starts from the first page; the next page loads as
    the list scrolls within 300 pixels of its end (or at once when a page does
    not fill it), with "Loading more…" at the end meanwhile. "Loading…", "This
    channel has no pinned messages yet." or the failure show in place of the
    list. While it is open, pins and unpins in the channel show at once, and
    edits replace the pinned message's text. Clicking a pin closes the popup and
    shows the message like a search result; its menu has Jump to Message and,
    with `manage_messages`, Unpin Message. Escape or a click elsewhere closes it.
  - Back and forward (or Alt+Left and Alt+Right) move through the channels the
    current tab has shown, each tab with its own history, kept in memory only.
    A guild picked from the rail counts once, as its first channel; places in
    guilds since left are skipped.
  - Each tab shows a guild and a channel with its own message view (scroll
    position, loaded history) and composer (text, files, an edit). Choosing a
    guild or a channel changes the current tab; switching tabs brings back its
    guild and channel in the rail and the lists. A new tab (+, Ctrl+T) starts
    in the current guild with no channel ("Choose a channel."). Ctrl+click or
    middle-click on a channel, or Open in New Tab in its menu, opens it in a
    new tab. A channel may be open in several tabs, at different places in its
    history; each tab has its own view in the core, closed with the tab.
  - Tabs close with their cross (at the left, on the current tab and the one
    under the pointer), a middle-click or Ctrl+W (the last one stays);
    Ctrl+Tab and Ctrl+Shift+Tab cycle them, Ctrl+1…8 pick one and Ctrl+9 the
    last; they can be dragged to reorder. Tabs that no longer fit shrink to a
    minimum (titles elided), then scroll: a thin bar over the strip's bottom
    edge, the wheel over them, or dragging a tab to either edge (faster nearer
    it). The current tab is kept in view and drawn on the messages' ground.
    Each tab shows its guild's icon (20 pixels) beside the label. Labels are
    `#channel` (or "New Tab"), with "#channel — Guild" as the tooltip and
    window title.
  - The tabs and the current one are saved (`ui.tabs`) and restored at
    startup; a tab waits for its guild's state before opening its channel.
    Signing out on purpose leaves one empty tab.
  - Drafts are per channel and shared by the tabs showing it.
  - The window cannot be made narrower than its columns need: the header row
    and the messages with the member list beside them (less while the list is
    hidden). Search results take 340 pixels at the right, at least 240.
  - Text is 14 pixels throughout, chat included. Bold is Adwaita Sans's
    semibold, set on the font's weight axis: Qt draws the font's named weights
    with the regular outlines, and thickens them itself from 700 up. The
    current tab's label is semibold too.
  - The keyboard goes to the current tab's composer after signing in and on
    switching or opening a tab; a tab with no channel yet hands it over once
    it has one.
  - Icons are Feather's (MIT, `client-qt/ui/icons/feather`), bundled as SVG and
    drawn in the theme's colors: muted, the text color on hover. Feather has no
    pin, so the pin and pin-off are Lucide's (ISC, `client-qt/ui/icons/lucide`),
    which are drawn the same way. Dialog buttons have no icons.
  - The composer's attach button (a plus) and emoji button (a smile, at the
    right end) are one line of text tall and share the text's top, so they line
    up with the first line; the box has even room around them.
  - The guild's name heads the channel list (QML, `GuildTitleBar.qml`; a
    right click opens the guild's menu), with a dot after it for its
    connection: green when connected, gray while connecting, red while
    disconnected and retrying. Its tooltip says the same in words, followed by
    why the guild is not up to date: an offline copy being updated, or the last
    failure.
  - Channels are listed under a Text Channels heading (the guild service has
    no categories yet), each with a muted #. Unread channels are semibold with
    their count in a quiet gray badge, like folders in a mail client; the open
    channel is always read. Counts come from background polls and live
    events and are kept in memory only. The Up and Down arrows move between
    text channels; a channel's topic is its tip. When the list is filled again
    (a call starts or ends, the guild changes) it keeps its place.
  - Voice channels (implemented, audio only) follow under a Voice Channels
    heading, with a speaker instead of #; the Text Channels heading stays above
    the list. Under each, the members in it (from `VoiceStatesChanged`) with a
    small avatar and, at the right, icons for muted (red when a moderator did
    it), deafened, camera and screen. A member speaking shows a green outline,
    only while the user is in the call. Clicking a voice channel joins it (and
    does nothing if already in it); it is never the open channel. Right-clicking
    a member there offers View Profile and, with Moderate Voice and a higher
    rank, Server Mute or Unmute and Disconnect.
  - A call bar above the account box (both QML, `AccountBar.qml`) shows while
    a call exists: Connecting…, Voice Connected (green) or Reconnecting…, the
    channel and guild, and camera, screen (faded, with the reason as the tip,
    where the channel does not allow them) and Disconnect.
    The account box has mute and deafen toggles (red while on) that also work
    outside calls and last until the app closes; deafening shows muted too.
    While in a call, the view timer repeats ViewGuild for the call's guild as
    well, or the core would drop its voice states after ten minutes.
    `VoiceFailed` and the disconnect reasons that need words (removed,
    joined from another device, connection lost) show in the status line.
  - Members are listed by name, in the color of their highest role, with
    their avatar. A guild that has not sent every member ends the list with
    "Only some members are shown."
  - Join Guild opens a small window-modal window (QML, `JoinWindow.qml`) with
    an address and an optional invite code, and explains refusals in plain
    words in an alert banner. When the guild says its address changed, the
    form gives way to "Guild Moved" with Cancel (the default, also Escape or
    closing the window) and Continue. Once joined the window closes and the
    guild is selected.
  - The theme, the member list and the tabs are saved as settings.
  - The account at the bottom of the channels shows the avatar (28 pixels, a
    rounded rectangle, initials until it is downloaded), the name and
    @username in small type, and a gear that opens the settings. A right click
    offers Copy User ID. The composer's
    room below its field is set so the field's top lines up with the top of the
    account. The user's own messages show the avatar too.
  - Avatars are made the size they are shown at, in device pixels, before they
    are drawn: Qt's smooth scaling averages every pixel a small one covers,
    where drawing the 500×500 picture small would sample a few and turn fine
    patterns into noise. Each size is made once and kept in memory (the pixmap
    cache); the files on disk are only the ID server's.
  - Members' avatars show beside their messages and in the member list (24
    pixels), initials until they arrive. Views ask for them as rows are shown,
    so a long member list fetches only what is scrolled into view; each
    picture is asked for once per run.
  - Not yet: the tray icon (and closing to it).
- **Typing** (implemented). Above the composer's field (in its QML), a line says who else is typing
  in the channel: "Lena is typing…", "Lena and João are typing…", "Lena, João
  and Emily are typing…", or "Several people are typing…" for more. The line
  keeps its height while empty, so the messages do not move. Editing a draft
  (not a message being edited) tells the guild the user is typing.
- **Presence** (implemented). Clicking the account's avatar opens a menu of
  statuses: Online, Idle, Do Not Disturb (no notifications pop up; badges and
  counts still change) and Invisible (shown as offline to others). The choice
  is saved (`presence.status`). While it is Online, ten minutes without a key,
  click, wheel or mouse movement in the app reports Idle until the next one.
  - The account's avatar has a dot in the status's color (green, yellow, red,
    gray for invisible); its tooltip says the status, and "(away)" when idle on
    its own.
  - In guilds that report presence, the member list has "Online — N", with a
    dot on each avatar, then "Offline — N", dimmed and without role colors.
    Guilds without presence (older servers) list everyone under "Members — N".
- **Search** (implemented). The box in the header searches the current guild:
  Enter searches, Escape clears the box and closes the results, and switching
  guilds closes them too. The box says "Search <guild>", and its tooltip (while
  the box is not being typed in) lists the syntax. At its right end a
  magnifier, or a cross while there is text, which closes the search. Results show in a panel in the member list's place (the list
  returns when the panel closes), headed "Searching…", "N results" ("25+" while
  more exist), "No results" or the failure, with a close button.
  - Filters are written in the box and resolved in the UI against the guild's
    state: `from:name` and `mentions:name` match a member by username, else by
    name as shown (case-insensitive, a leading @ ignored); `in:channel` or
    `in:#channel` a channel by name; `has:image` and `has:file` (or `attachment`)
    messages with pictures or files. Values with spaces go in quotes. Everything
    else, quoted phrases included, is the text, which the guild reads (OR and
    -word work). An unknown or ambiguous name shows a short error in the panel
    and nothing is sent. Repeated `from:`, `in:` and `mentions:` add up.
  - The results panel (and the pins popup) is the message list in a browsing
    mode (`FoundView.qml` around a `MessageStage`): each result is drawn as a
    message that starts a group, with the author's avatar and name in their role
    color, the time, the formatted text with the matched words in bold, and the
    names of any files; a line naming "#channel" and the day goes above a result
    whenever either changes. The heading says "Search Results" and how many
    (with a + while more pages exist), with an × that closes the panel, as Escape
    does; "Searching…", "No results" or a failure show in place of the list. Text
    can be selected by dragging and links and spoilers work; any other click on
    a result, or Enter on the one the keyboard is on, chooses it. Clicking one opens its channel in
    the current tab, as picking it in the channel list does, and scrolls to the
    message, highlighted for two seconds; when the message is not loaded, the
    history around it is (`LoadMessagesAround`), and a failure is a note above
    the messages. The page before the last result loads as the list scrolls
    near its end.
    Results are not kept: a new search replaces them.
- **Notifications** (implemented). Desktop notifications for new messages,
  through `org.freedesktop.Notifications` on D-Bus where there is one (Linux
  and the BSDs; built with Qt D-Bus when it is found). Elsewhere there are
  none yet, and the settings say so; the window still asks for attention.
  - What arrives: every message of an active guild (its live events), and the
    mentions background polling finds in the others, both with the message
    read by the core (`GuildNotice::message`). For other messages, polling
    has only counts, so a background guild at All Messages says "N new
    messages" without content.
  - Levels: All Messages, Only Mentions (the default) or Nothing, for every
    guild in the settings (Notifications page), for one guild (right-click it
    in the rail), and for one channel (right-click it), each following the
    one above unless set. A switch turns them all off.
  - Never for the user's own messages, nor for the channel the user is looking
    at in the active window.
  - System entries notify only the member they mention, short of Nothing: a pin
    entry that mentions the user says "Henrique pinned your message", with how
    the pinned message starts. Other entries never notify, and count toward
    unread channels and the mention badge only when they mention the user.
  - One notification per channel: a new one replaces it, with "and N more".
    It says who (and "mentioned you"), where ("#channel, Guild"), the text
    with mentions as names (or the files sent), and shows the author's avatar
    when it is downloaded. Clicking it raises the window on that channel;
    opening the channel, or coming back to the window on it, takes it away.
  - Settings: `notify.enabled`, `notify.level`, `notify.guild:<origin>` and
    `notify.channel:<origin> <channel>`, in the core's settings store.
- **Settings** (implemented). A window like Discord's settings: on the left the
  account (avatar, name, Edit Profile), then User Settings (My Account,
  Profile, Devices), App Settings (Appearance, Notifications, Voice & Audio), and Log Out in red; on the right
  the page, scrolling on its own. The window's title bar and Escape close it;
  there is no close button of its own.
  - My Account: a card with the avatar, name and @username, and the display
    name, username and email (masked as `l••••@example.com` until Show), each
    with Edit. An account without an email shows None, with Add instead. Then Change Password…, Generate New Recovery Code…, and Delete
    Account… (typing the username to confirm).
  - Changes that need the password open a small form that stays open while the
    ID server answers and shows why it refused (wrong password, a taken
    username, the 30-day cooldown, server validation, in the client's words).
    A new recovery code is shown once, with Copy, above whatever comes next (a
    password change returns to the login page, which says why).
  - Profile: the avatar with Change Avatar… and Remove Avatar, display name and
    About Me (with a count to 300). A picked picture opens Edit Image, a dialog
    inside the settings window (QML, `AvatarCropper.qml`): the picture under a
    fixed frame in the avatar's shape, with what is cut away dimmed. Dragging or
    the arrow keys (Shift for larger steps) move it; the wheel, a pinch, the
    slider with its zoom buttons, + and − zoom it (up to 5×), gliding around
    the frame's middle; it always covers the frame. Apply (or Enter) uploads
    the square inside the frame, made at most 1024 pixels (PNG, or JPEG above
    5 MiB); Cancel, Escape or closing changes nothing. Animated pictures are refused. Save Changes sends only what changed;
    an account update while typing leaves the form alone.
  - Devices: the account's ID sessions (this device first, in bold) with when
    each signed in, was last active and expires; Log Out Device for one, Log
    Out Everywhere… (password) for all.
  - Appearance: the theme and the member list, the same settings as the View
    menu.
  - Voice & Audio: input and output device (by name; `ListAudioDevices`,
    `SelectAudioDevice`); input sensitivity, with "Automatically determine
    input sensitivity" (on by default) over a bar from -100 to 0 dB that shows
    the live level (`MicrophoneLevel`, from a meter check while the page is
    open), in the caution color below the threshold and green above it, with a
    thumb to drag the threshold when automatic is off; noise suppression as
    High, Low or Off; and Microphone Test ("Let's Check", "Stop Checking"),
    which listens until stopped or the page is left, and is disabled during a
    call. The choices are saved as the settings `voice.noise_suppression`,
    `voice.automatic_sensitivity` and `voice.sensitivity_db`, half a second
    after the last change.
  - Log Out (and File → Log Out…) asks first, explaining that the device leaves
    every guild and forgets unsent messages and drafts; then the window shows
    the login page at once, with no message, even offline.
  - Avatars are WebP: the Qt image formats plugin (`qt6-imageformats`) is
    required to show them.
- **Guild settings** (implemented). Guild → Guild Settings… or the guild
  list's context menu opens one window per guild (QML,
  `GuildSettingsWindow.qml`), laid out like Settings: the guild's name and
  address on the left, then Guild (Overview, Channels, Roles), People
  (Members, Invites, Bans) and Moderation (Audit Log). A section the user lacks
  the permission for stays listed but faded, with a tooltip naming the
  permission. The window follows the guild's state as it changes; edits not
  yet saved stay, and switching to another channel or role with some asks
  first. Reset and Save Changes sit under each editor, with what the last save
  said. Escape closes the window, and so do leaving the guild and signing out.
  - Overview: the name and who can join (open, invite only, closed), the
    owner and the address. Read-only without Manage Guild.
  - Channels: the channels in order, with New Channel, Move Up, Move Down and
    Delete Channel as icon buttons over the list. Delete asks first, explaining
    that messages stay until the operator purges them. New Channel asks for
    Text or Voice and the name. Properties: name, topic (counted to 1000) and
    slowmode. Permissions: the roles as chips (those with settings of their own
    in the channel in bold), then for the chosen role each channel permission
    (the text ones for text channels; Connect, Speak, Video and Stream for
    voice ones) as Deny, Default (follow the role) or Allow, with what the role
    allows guild-wide. Allowing needs the permission in that channel yourself.
  - Roles: highest first, @everyone last, with New Role, Move Up, Move Down
    and Delete Role over the list. Name, color (a row of swatches, No Color, or
    a hex value) and the permissions (guild, text channel and voice channel,
    including Moderate Voice) as switches with what each allows. Roles at or
    above your highest are faded and can't be changed, and a role can only
    gain permissions you have.
  - Members: a searchable list with avatars, colored by highest role; for the
    selected member their roles as checkboxes that apply at once, and Kick…
    and Ban… (an optional reason) when you outrank them, with a tip saying
    why not otherwise.
  - Invites, Bans and Audit Log: tables loaded each time the page opens, with
    Refresh. Create Invite… asks for the uses (1 to 1000) and how long it
    lasts, then shows the address and code once, each with Copy. Revoke and
    Lift Ban ask first; Load Older pages back through the log.
- **Leave Guild** (implemented). Guild → Leave Guild… and the guild list's
  context menu ask first ("You will need to join again, and an invite if the
  guild requires one"). Then the guild disappears like a removed one, with no
  notice; a failure shows in the status line, for the owner as "Transfer
  ownership before leaving."
- **Debug window** (implemented). F12 shows and hides a separate window, a
  developer console with two tabs: **Network** (HTTP requests and responses,
  WebSocket connects, frames and closes) and **Core** (the UI's commands and the
  core's events), drawn in QML (`DebugConsole.qml`). Each row has → for sent (in
  the accent color) and ← for received; choosing one opens a panel on the right
  with metadata (time, kind, status, duration, what it answers) and then the raw
  data, pretty-printed when it is JSON. The list follows new records while
  scrolled to the bottom. A filter matches the kind and summary; Clear empties
  the view only. Like a browser's
  console, it records only while it is open (minimized counts as open):
  closing it stops the core's log and lets go of everything recorded, there
  and in the window.
- **Debug capture.** With `Config::debug_capture`, the core keeps the last 5000
  entries (`Core::debug_entries`), each cut at 256 KiB, while it records
  (`Core::set_debug_recording`; from the start until switched off). Recording
  costs: a channel's whole message list is written out again with every
  change, so 5000 entries can reach hundreds of megabytes. Stopping forgets
  every entry, and nothing is built while it is off; IDs keep counting up. Events are recorded as
  the core produces them, so they sit in order with what caused them, and a
  response or event names the request or command it answers. Secrets are
  redacted before anything is kept: `password`, `current_password`,
  `new_password`, `recovery_code`, `token` and `proof` values in JSON (and
  `image`, an avatar's bytes), and `Authorization` headers. Message contents are kept in memory. The
  desktop app turns capture on (it is off by default) and records only while
  the debug window is open.
- **Look.** `style.cpp` holds the light and dark colors; the application
  palette and the QML `Theme` (through `ThemeColors`) both come from them.
  Light or dark is the color scheme Qt is asked for
  (`QStyleHints::setColorScheme`): the system's until the user picks one. Text
  is Adwaita Sans at 14 pixels and Adwaita Mono, both bundled.
- **Qt Quick views.** Every view is QML; the application is a
  `QGuiApplication` and links no Qt Widgets. The QML files are the `Binguschat`
  module (`ui/qml`). A window is a `QQuickView`, all over one QML engine the
  whole application shares. Context menus and questions are built by the C++
  controllers and shown by the main window (`ContextMenu`, `Question`), the
  menus drawn with the design `Menu`; a file to open or a place to save is
  asked with the system's own dialog (QtQuick.Dialogs `FileDialog`, from
  `FileRequest`). Video is a `QQuickRhiItem` that rounds the picture's corners
  in the shader.
- **Design system.** QML views take their look from `Binguschat.Design`
  (`ui/design`, its own library), not from a style sheet. `Theme` holds the
  tokens: colors with one job each, taken from the same light and dark tokens
  as the application palette (handed over through `ThemeColors`),
  plus spacing, corners, four text sizes, control sizes and motion. The
  components are built on Qt Quick Templates with no Qt Quick Controls style:
  labels and icons; buttons and icon buttons in variants; fields, check boxes,
  radio buttons, switches, sliders and combo boxes; list rows, avatars with
  presence, badges and scroll bars; banners, spinners and tooltips; cards,
  dialogs and menus. Rules they keep: one primary button per view; an action
  that can't be taken stays visible and says why in its tip; controls take
  focus by Tab, never by click, so typing keeps its focus; hover, press and
  state changes (tints, colors, switches, scroll bars, menus and dialogs
  opening) show at once, with no transition, and motion is kept for what the
  eye must follow (call tiles moving, zooming a picture, scrolling to a
  message); a row is hovered wherever the pointer is on it, its text included;
  surfaces and fields are opaque. An idle window draws nothing but a blinking
  text cursor: lists draw no highlight and nothing glides after their current
  row. Icons are Feather
  drawings colored as they are drawn (`image://icon`), avatars are drawn by
  the client (`image://avatar`). Both modules are compiled ahead of time and
  linked in as static plugins. `binguschat_design_gallery` shows every token
  and component in each state, light or dark, and can save a screenshot.
- Platform integration: native notifications, tray icon, single instance.
- Targets: Linux (Wayland and X11), Windows and macOS.
- On Wayland the scene is drawn on the GUI thread (Qt's basic render loop)
  with a swap that does not wait for the display, so each step of a resize
  is drawn at once; animations still follow the display, paced by the
  compositor's frame callbacks, and the compositor never tears.
  `QSG_RENDER_LOOP` still picks another loop.
- Qt is used under the LGPL with dynamic linking.

## 10. Mobile, later

The core has no UI or Qt dependency, so mobile apps can reuse it unchanged. The
open choice is the UI:

- **Native UIs** (Kotlin on Android, Swift on iOS) call the core through a thin
  binding: JNI on Android, and Swift's C++ interoperability or Objective-C++ on
  iOS. This is the only place an interface layer would be needed, and it can be
  generated or written against the same `Command` and `Event` types.
- **A Qt UI on mobile** would use the core exactly like the desktop does.

## 11. Repository, build and quality

```text
client-qt/
  CMakeLists.txt     top level: options, warnings, sanitizers
  CMakePresets.json  gcc/clang debug and release, asan (with UBSan), tsan
  cmake/             shared compiler settings
  core/              project binguschat_core: protocol, state, threads, storage; no Qt
    tests/           doctest suites and fake servers
  voice/             Rust crate binguschat_voice: voice engine behind a C API (see 06)
  ui/                project binguschat_ui: Qt 6 Quick application
    tests/           QtTest suites, run headless
```

- One CMake build with two projects. The core also builds and tests on its own
  (`cmake -S core`), without Qt installed.
- GCC and Clang only. Warnings are errors (`BINGUSCHAT_WARNINGS_AS_ERRORS`);
  standard library assertions and stack protection are on by default
  (`BINGUSCHAT_HARDENING`). `clang-format` uses the repository's `.clang-format`.
- Sanitizers are opt-in: `BINGUSCHAT_ASAN` (with LeakSanitizer),
  `BINGUSCHAT_UBSAN` and `BINGUSCHAT_TSAN`. CI runs the core tests under all of
  them. With ownership-only threading these should never fire; they verify that
  the rules hold. The Qt suites run under ASan and UBSan but not TSan: an
  uninstrumented Qt hides its own locking from ThreadSanitizer.
- Naming: `PascalCase` types, `snake_case` functions and members (private data
  members end in `_`), `SCREAMING_SNAKE_CASE` constants, enumerators and macros.
  Overrides of Qt virtual functions keep Qt's names. Expected failures return
  `std::expected`; exceptions are for fatal errors only.
- Parsers of server data (JSON responses, event frames) are fuzzed.

## 12. Testing

- **Core unit tests** for protocol rules: canonical-origin hops and prompts,
  audience selection, freshness scheduling, retry and deduplication logic, and
  the queue and worker primitives.
- **Core integration tests** against the real ID and guild servers. This needs a
  local TLS setup, because guilds refuse plain HTTP and loopback issuers; the same
  setup unblocks end-to-end testing of the servers.
- **Fault tests** with fake servers: dropped responses, slow sockets, close codes,
  rate limits.
- **Desktop tests** stay thin: the bridge, and smoke tests of the main windows.
  Logic belongs in the core.
- **Running.** Every doctest case is its own CTest test, and `just client test`
  runs them in parallel (`ctest --parallel`, one per core; about 4 seconds instead
  of 25). Tests must therefore be independent: random ports, their own temporary
  directories (named with a random part), in-memory databases unless a test is
  about files. Tests that move the fake clock step it forward
  (`advance_until`) rather than jump it, so they cannot outrun a client that has
  not acted on an answer yet; and the core publishes an event only after the
  schedules it implies are settled.

## 13. Open questions

1. **Mobile UI**: native (Kotlin/Swift, with a binding layer) or Qt.
2. ~~**WebSocket threading**~~: decided. One thread per active guild; background
   guilds are polled from the network thread (section 6, guild connections).
3. ~~**Offline sending**~~: decided. Unsent messages persist and are retried; failed
   ones wait for the user (section 6, messages).
4. **Cache encryption at rest**, and how its key would be protected.
5. **Multiple ID accounts** in one client, or one per profile.
6. **Invite links**: a `binguschat:` URL scheme handled by the desktop app.
7. **Minimum platforms and compilers** for C++26, Qt 6 and the
   TLS backend on each operating system.

## 14. References

- [ID Service and Guild Authentication](01-id-service.md): identity protocol, freshness and outage policy.
- [Guild Service](03-guild-service.md): canonical origins, admission, messages and live events.
- [Qt Quick](https://doc.qt.io/qt-6/qtquick-index.html).
- [Telegram Desktop](https://github.com/telegramdesktop/tdesktop) and [TDLib](https://github.com/tdlib/td): a Qt Widgets client and a shared C++ core.
- [libcurl WebSocket API](https://curl.se/libcurl/c/libcurl-ws.html).
- [Glaze](https://github.com/stephenberry/glaze).
- [SQLite C interface](https://www.sqlite.org/cintro.html).
- [keychain](https://github.com/hrantzsch/keychain): cross-platform secret storage.
