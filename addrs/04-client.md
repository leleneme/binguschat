# Desktop Client and Shared Core

**Project:** BingusChat
**Status:** Draft, version 0.2 — not implemented
**Stack:** C++23 · Qt 6 Widgets (desktop UI only) · libcurl · Boost.JSON · SQLite · CMake / vcpkg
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
- A plugin system, themes beyond light/dark, or voice.

## 2. Technology decisions

| Area | Decision | Rejected and why |
| --- | --- | --- |
| Desktop UI | Qt 6 Widgets | GTK: GNOME-centric elsewhere. FLTK: dated. wxWidgets: inconsistent across platforms. QML: more memory and a JavaScript engine for no gain. Web stacks: excluded by goal. |
| Language | C++23 for core and UI | Rust core: safer by construction, but adds a second language and an encoded FFI boundary on desktop. D: thin ecosystem, no maintained Qt binding, experimental iOS. |
| Core dependencies | Standard library, our own types, Boost where it helps, and focused libraries for I/O | Qt in the core: would tie the core's types and threading to Qt and pull Qt into every future platform. |
| Concurrency | `std::jthread` threads exchanging moved messages; no shared mutable state | Async runtimes and callback frameworks: harder to follow and to cancel, unnecessary for a few sockets and occasional requests. |

Both parts have precedent: Telegram Desktop is a Qt Widgets client with custom
rendering, and Telegram's TDLib is a shared C++ core used by clients on many
platforms.

## 3. Architecture

```mermaid
flowchart LR
    UI[Qt Widgets UI\nmain thread] -- submit command --> IN[(coordinator inbox)]
    HW[HTTP workers\nfixed pool] -- results --> IN
    GS[Guild socket threads\none per guild] -- frames --> IN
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
- **`Worker`**: owns a `std::jthread` and its inbox. Stopping requests
  cancellation through the thread's `std::stop_token`, closes the inbox and joins
  within a deadline.
- **Message types**: each thread's inbox carries one `std::variant` of message
  structs, handled with `std::visit`. Adding a message is a compile error until
  every handler covers it.
- **Results**: fallible operations return `std::expected<T, Error>`; exceptions do
  not cross thread or library boundaries.

### Threads

| Thread | Owns | Behavior |
| --- | --- | --- |
| Coordinator | All client state | Waits on its inbox with `pop_until(next timer deadline)`. Every source (UI, workers, sockets, storage) posts to this one inbox, so no multi-queue `select` is needed. Never performs I/O. |
| HTTP workers (pool of ~4) | One reusable curl handle each | Take jobs from a shared job queue, run one blocking request with timeouts, post status, headers (including `Retry-After`) and body back. |
| Guild socket (one per connected guild) | One WebSocket | Polls its socket with a short timeout, checks its stop token between polls, and forwards received frames as messages. Never interprets them. |
| Storage | SQLite connection | Serves cache reads and batches writes in transactions. |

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
  `JoinGuild`, `SendMessage`, `LoadHistory`, ...; results by request ID, state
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

**Live events.** One socket per connected guild. Deduplicate by cursor and ignore
revisions older than the cached one. On permission-related events, refresh the
channel list and permissions. On close codes, act as the guild spec defines: sign
in again, revalidate, back off, or stop (removed or banned). Resume from the last
cursor once the guild supports it; otherwise resynchronize over HTTP.

**Messages.** Send with a client-generated `client_message_id` and retry with the
same ID after network failures; edit with `expected_revision`; delete; page
history by cursor. Honor `Retry-After` for slowmode and rate limits instead of
retrying immediately.

## 7. Libraries

| Need | Candidate | Notes |
| --- | --- | --- |
| HTTP | libcurl (easy interface) | Blocking requests with timeouts fit worker threads; HTTP/2, proxies and TLS are handled. |
| WebSockets | libcurl WebSocket API | Same library and TLS stack; `curl_ws_recv` with socket polling gives blocking reads with deadlines. Boost.Beast is the alternative. |
| TLS | libcurl's backend | Certificate and hostname verification always on. |
| JSON | Boost.JSON | Fast, strict parsing into our own structs; one Boost component. |
| SQLite | SQLite C API behind our own RAII wrapper | Small wrapper for connections, statements and transactions. |
| Keychain | `hrantzsch/keychain`, or thin wrappers over libsecret, macOS Keychain and Windows Credential Manager | Secrets only. |
| Tests | doctest or Catch2 | Plus sanitizers (section 11). |

Dependencies are pinned through a vcpkg manifest so every platform builds the
same versions.

## 8. Local storage

- One SQLite database per ID account, in the platform's application data
  directory.
- It is a cache: deleting it loses nothing that the servers do not have, except
  unsent messages.
- Contents: guilds and their canonical origins, channels, members, recent message
  windows, event cursors and the outgoing message queue.
- No secrets. Tokens and invites stay in the keychain or in memory.
- Schema migrations run on startup in the storage thread.

## 9. Desktop UI

- Qt 6 (current LTS), Widgets, C++23. The UI holds view state only: what is
  selected, scrolled, being typed.
- **Message view.** A custom virtualized view: lay out and paint only the visible
  messages, cache measured heights, and load history as the user scrolls. One
  widget per message does not scale to large channels.
- Member and channel lists use item models over core snapshots.
- Platform integration: native notifications, tray icon, single instance, and
  light/dark following the system.
- Targets: Linux (Wayland and X11), Windows and macOS.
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
client/
  core/      C++ library: protocol, state, threads, storage; no Qt
  desktop/   Qt 6 Widgets application
  tests/     core tests and fake servers
```

- One CMake build with a vcpkg manifest. The core builds and tests on its own,
  without Qt installed.
- Warnings as errors on GCC, Clang and MSVC; `clang-tidy` and `clang-format`
  in CI.
- CI runs the core tests under AddressSanitizer, UndefinedBehaviorSanitizer and
  ThreadSanitizer. With ownership-only threading these should never fire; they
  verify that the rules hold.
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

## 13. Open questions

1. **Mobile UI**: native (Kotlin/Swift, with a binding layer) or Qt.
2. **WebSocket library**: libcurl's API (proposed) or Boost.Beast.
3. **Offline sending**: whether unsent messages persist across restarts and are
   retried, or are dropped with a visible error.
4. **Cache encryption at rest**, and how its key would be protected.
5. **Multiple ID accounts** in one client, or one per profile.
6. **Invite links**: a `binguschat:` URL scheme handled by the desktop app.
7. **Minimum platforms and compilers** for C++23 (`std::expected`), Qt 6 and the
   TLS backend on each operating system.

## 14. References

- [ID Service and Guild Authentication](01-id-service.md): identity protocol, freshness and outage policy.
- [Guild Service](03-guild-service.md): canonical origins, admission, messages and live events.
- [Qt Widgets](https://doc.qt.io/qt-6/qtwidgets-index.html).
- [Telegram Desktop](https://github.com/telegramdesktop/tdesktop) and [TDLib](https://github.com/tdlib/td): a Qt Widgets client and a shared C++ core.
- [libcurl WebSocket API](https://curl.se/libcurl/c/libcurl-ws.html).
- [Boost.JSON](https://www.boost.org/doc/libs/release/libs/json/).
- [SQLite C interface](https://www.sqlite.org/cintro.html).
- [keychain](https://github.com/hrantzsch/keychain): cross-platform secret storage.
- [vcpkg](https://vcpkg.io).
