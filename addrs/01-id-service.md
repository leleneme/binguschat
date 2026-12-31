# ID Service and Guild Authentication

Accounts, profiles, recovery, ID sessions, issuer trust, and how a guild admits
an identity. Messaging, guild permissions and media are in the
[Guild Service](03-guild-service.md).

## 1. Ownership and identity

An ID server owns accounts, passwords, recovery, usernames, and public profiles.
A guild owns admission, membership, bans, and guild sessions. An ID assertion
proves identity; it does not grant guild membership or permissions.

An account is identified by `(issuer, subject)`, for example
`(https://id.example.org, 7fa0...)`. The issuer is the ID server's canonical
HTTPS origin. The subject is a random UUID that is never reassigned. The handle
`emily@id.example.org` is for people; references and bans use the pair.
Usernames are unique within an issuer only.

The ID server keeps no guild membership records, but proof requests reveal the
chosen guild to it.

The native client calls the HTTP APIs directly, with no redirects or external
login providers. All non-loopback traffic uses HTTPS with normal certificate and
hostname verification.

## 2. Accounts and profiles

Usernames are 2–32 characters from `[a-z0-9_]`, normalized to lowercase before
uniqueness checks. A previous username stays reserved for three calendar months
after a rename or account deletion, then may be registered or claimed again.

Public profile fields are `username`, `display_name` (1–64 code points, not only
whitespace), `bio` (up to 300), `avatar` (public URL or null), and a monotonic
`profile_version`, incremented on every public profile change. Email,
verification state, credentials and sessions are private.

Email is optional. An account without one is active at once and recovers with
its recovery code. An address given at registration must be verified before
email login, password reset, or guild admission; until then the account can log
in by username and manage itself. Addresses are ASCII, case-insensitive and
stored lowercase, with no provider-specific rewriting. They are unique across
verified and pending addresses.

SMTP is optional. Without it, registering with an address, verification
resends, password reset requests and email changes answer
`422 email_unavailable`.

Registration modes are `open`, `invite_only`, and `closed`. An invite must have
remaining uses, be unexpired and not revoked; using it and creating the account
are atomic.

## 3. Passwords and ID sessions

Passwords are 8–1024 Unicode code points, never trimmed or truncated, with no
character-class rules. They are hashed with Argon2id. Unknown accounts, wrong
passwords, unverified email lookups and inactive accounts all answer
`401 invalid_credentials`. There is no lockout outsiders can trigger. When
hashing capacity is exhausted the server answers `503 service_busy`.

Login (`POST /api/v1/auth/login`, `{"login": "...", "password": "..."}`) looks
up by email when `login` contains `@`, otherwise by username, and returns:

```json
{"session_id":"public-session-id", "token":"opaque-secret", "expires_at":"UTC timestamp"}
```

The token is a random 256-bit secret stored only as a hash; the public session
ID is separate, and listing never reveals the secret. Clients keep it in the
system's protected credential storage where available.

An ID session expires after 30 days of inactivity. Every successful
authenticated request to the ID server extends it to 30 days from then. Guild
activity does not, so the client calls `GET /api/v1/me` while in use, at least
daily. The expiry the server returns is authoritative.

Revoking an ID session stops it issuing admission proofs at once; guild sessions
already established with it are unaffected.

## 4. Guild trust and discovery

Guilds choose which issuers to trust:

| Mode | Rule |
| --- | --- |
| `open` (default) | Accept issuers except those explicitly blocked |
| `allowlist` | Accept only listed issuers |

A blocked issuer always wins. Policy is checked before discovery and on every
guild session use, so removing trust ends existing sessions too. Operators can
pin issuer signing keys.

Trust only proves that an issuer controls a namespace and signed the claim. In
open mode anyone can run an issuer with unlimited identities; guild admission
deals with that. An issuer cannot grant roles, bypass an invitation or override
a guild ban.

Origins are HTTPS, a normalized ASCII hostname and an optional non-default port
(443 omitted), with no credentials, path other than `/`, query or fragment.
Discovery metadata and proof claims carry the exact canonical origin; a changed
origin is a new issuer.

Guilds fetch only `/.well-known/binguschat-id` on the issuer's origin, reject
redirects, bound every part of the request, validate resolved addresses at
connection time and block loopback, private, link-local and metadata addresses
unless the operator explicitly allows specific internal origins and ranges. They
never fetch key URLs or use keys supplied in a proof.

## 5. Admission proofs

The guild issues a single-use challenge: 32 random bytes as canonical unpadded
base64url (43 characters), valid for five minutes. The client sends it with the
guild's origin to `POST /api/v1/auth/guild-admission` with its ID session:

```json
{"guild":"https://guild.example", "challenge":"base64url-challenge"}
```

`guild` must be the canonical origin the client discovered and is connected to,
the one it got the challenge from and will present the proof to (guild spec §3).
The ID server cannot check this. A client that takes the origin from anything
else a guild supplies lets a malicious guild relay another guild's challenge and
log in there as the user.

The ID server checks the session, the account, email verification
(`403 email_verification_required`), the origin, and its guild destination
policy (`403 guild_destination_denied`). It makes no request to the guild. It
answers `200` with `{"proof":"..."}` and `Cache-Control: no-store`.

The proof is a compact JWS with a JWT payload, protected header:

```json
{"alg":"Ed25519", "typ":"binguschat-guild-admission+jwt", "kid":"signing-key-id"}
```

`Ed25519` is the fully specified JOSE algorithm from RFC 9864, with OKP JWKs
(`crv: Ed25519`, public `x`). Payload:

| Field | Meaning |
| --- | --- |
| `iss`, `sub` | Canonical issuer and permanent account ID |
| `aud` | Exactly one canonical guild origin, as a string |
| `challenge` | The guild's challenge |
| `jti` | Random 256-bit assertion ID |
| `iat`, `exp` | Integer Unix seconds, exactly 300 apart |
| `security_generation` | Monotonic account-wide revocation generation |
| `profile_version`, `profile` | Public profile snapshot: username, display name, bio, avatar URL |

Verifiers reject missing fields, duplicate JSON keys, oversized proofs, other
headers or algorithms, and malformed claims; allow at most 30 seconds of clock
skew; pin the algorithm; and look `kid` up only in the trusted issuer's keys.

A proof is a short-lived bearer credential: the challenge stops later replay,
not a thief racing its first use.

## 6. Guild sessions

```mermaid
sequenceDiagram
    participant C as Native client
    participant I as ID server
    participant G as Guild server
    C->>I: Login with username/email and password
    I-->>C: ID session secret
    C->>G: Request admission challenge
    G-->>C: Challenge and expiry
    C->>I: ID session + guild origin + challenge
    I-->>C: Signed admission proof
    C->>G: Present admission proof
    G->>G: Verify issuer, signature, challenge and admission
    G-->>C: Guild session secret and deadlines
    C->>G: Authenticated guild requests
```

Before accepting a proof the guild verifies trust, key, signature, audience,
times, challenge and generation, then applies its admission and ban rules for
`(issuer, subject)`. Consuming the challenge and creating the session are
atomic, so a challenge is redeemed once.

A guild session has its own random 256-bit secret, stored as a hash. It expires
after 30 days of inactivity by default; renewal extends that, never identity
freshness, and keeps the same secret. Each device has its own session.

To revalidate, the client gets a new challenge and proof and calls the guild's
revalidation endpoint with its session. The proof must be for the same issuer
and subject. `identity_verified_at` becomes the proof's `iat`. The profile is
updated only if its version is newer. A proof never clears a ban.

The guild keeps each member's highest `security_generation`. A lower one is
rejected. A higher one revokes the member's existing sessions; during
revalidation the guild returns a replacement session secret in the same answer.
Generations and profile versions never go backwards.

## 7. Freshness and outages

Returning clients use their guild session directly; the guild checks expiry,
trust, membership, bans and freshness itself, without the ID server.

Identity is fresh for 30 days after `identity_verified_at`, then in a seven-day
grace period. Clients should revalidate early (around day 20, with jitter and
retries). From day 30 the guild reports `revalidation_due`; after day 37 it
answers `identity_revalidation_required`, and a fresh proof restores access.
Grace is unconditional, and live connections enforce these deadlines too. An
operator may extend grace during a long ID outage.

There is no guild-to-ID polling or revocation push. A deleted or suspended
account can keep guild access up to 37 days after its last accepted proof, and a
proof issued just before revocation is valid for its five minutes. Guild bans
and guild session revocation take effect at once.

New devices and new guild logins need the ID server.

## 8. Profile changes, recovery and deletion

Profiles reach guilds only through proofs; the client may fetch a fresh proof
after editing its profile so connected guilds update promptly.

Every account gets a 256-bit recovery code, shown once. Recovery uses a verified
email reset token (one hour) or the recovery code; both are single use and hashed
at rest. Password changes, resets, recovery and logout-all revoke every ID
session, invalidate pending reset and email-change tokens, increment
`security_generation`, and return a new `recovery_code`; the client logs in
again. Existing guild sessions learn of the new generation only from the next
proof or their deadline.

Deleting an account requires the password. It removes profile and private data,
reserves the username, revokes sessions and pending flows, and keeps only a
subject tombstone so the subject is never reused. Guilds learn of it only when
freshness runs out. This is not complete anonymization: guild data, logs,
backups and reservations may remain.

## 9. Discovery and signing keys

`GET /.well-known/binguschat-id` (`Cache-Control: public, max-age=3600`):

```json
{
  "issuer":"https://id.example.org",
  "protocol_version":1,
  "registration":"open",
  "keys":[{"kid":"…", "kty":"OKP", "crv":"Ed25519", "alg":"Ed25519", "use":"sig", "x":"base64url-public-key"}]
}
```

Key IDs are RFC 7638 JWK thumbprints. Besides the active key, up to seven
staged or retired public keys may be published.

Guilds cache discovery for up to an hour. An unknown `kid` may trigger one
rate-limited refresh per issuer; if it fails, the proof is rejected.

Rotation: publish a new key at least one cache interval before signing with it,
and keep the old one until all its proofs have expired. Removing a key does not
revoke sessions it admitted; on key compromise, guild operators block the issuer
and revoke its sessions.

## 10. HTTP conventions

- Authenticated requests use `Authorization: Bearer <secret>`. Clients never
  send it to another origin or follow redirects for authenticated requests.
- Secret-bearing responses have `Cache-Control: no-store`.
- Errors are `{"error":{"code":"stable_code","message":"…","details":[]}}`;
  validation `details` hold `field`, `code` and `message`, never the rejected
  value. Every response carries an `X-Request-Id`.
- JSON bodies are objects of at most 64 KiB with an `application/json` or
  `application/*+json` type. Unknown fields, duplicate keys, trailing data and
  type coercion are rejected. `400` malformed, `401` bad credentials, `403`
  trust or admission restrictions, `409` conflicts, `413` too large, `415`
  wrong media type, `426` protocol version, `422` validation, `429` rate
  limits, `503` temporary unavailability.

### Protocol version

Requests under `/api/v1` carry `Binguschat-Protocol`, the integer version the
client speaks. A missing header means `1`. The version must equal the server's,
published as `protocol_version` in its discovery document; otherwise the answer
is `426` with `Retry-After`, whatever the session, and the code
`client_outdated` or `server_outdated`.

The ID service and the guild service each have their own version. It goes up
when a field or endpoint is removed or changes meaning, or when clients send a
new field. New response fields do not change it: clients ignore fields they do
not know.

## 11. ID API

| Endpoint | Authentication and behavior |
| --- | --- |
| `GET /.well-known/binguschat-id` | Public issuer metadata and keys |
| `POST /api/v1/auth/register` | Username, password, optional email, optional invite |
| `POST /api/v1/auth/login` | Username or verified email plus password; returns an ID session |
| `POST /api/v1/auth/logout` | Revokes the current session |
| `POST /api/v1/auth/logout-all` | Password; revokes every session, increments generation |
| `POST /api/v1/auth/guild-admission` | Guild origin and challenge; returns a proof (§5) |
| `GET /api/v1/me` | Own profile, verification and session expiry |
| `PATCH /api/v1/me` | Display name and bio |
| `PATCH /api/v1/me/username` | Password; rename |
| `PUT /api/v1/me/avatar` | Raw square PNG, JPEG or WebP body |
| `DELETE /api/v1/me/avatar` | Removes the avatar |
| `GET /api/v1/users/:id` | Public profile of an active account |
| `GET /avatars/:hash.webp` | Public avatar image |
| `POST /api/v1/me/password` | Current and new password |
| `DELETE /api/v1/me` | Password; deletes the account |
| `GET /api/v1/me/sessions` | Own sessions: public IDs and metadata |
| `DELETE /api/v1/me/sessions/:id` | Revokes an own session |
| `POST /api/v1/auth/verify-email/resend` | Email; always `202` |
| `POST /api/v1/auth/verify-email/confirm` | Email and eight-digit code; `204` |
| `POST /api/v1/auth/password-reset/request` | Login identifier; always `202` |
| `POST /api/v1/auth/password-reset/confirm` | Reset token and new password |
| `POST /api/v1/auth/recover` | Username, recovery code and new password |
| `POST /api/v1/me/recovery-code/regenerate` | Password; returns a new recovery code |
| `POST /api/v1/me/email-change` | Password and new address |
| `POST /api/v1/auth/email-change/confirm` | Single-use token; `204` |
| `POST /api/v1/me/data-exports` | Password; starts an export |
| `GET /api/v1/me/data-exports/:id` | Export status, or the file with `?download=true` |

Every authenticated request renews the ID session, except denied proof requests.

**Registration** answers `201` with `account` (`id`, `issuer`, `username`,
`display_name`, `profile_version`), a one-time `recovery_code`,
`email_verification_required` and `verification_email_sent` (relay acceptance,
not delivery). It creates no session. Any username, reservation or email clash
answers `409 registration_conflict`.

**Email verification** codes are eight random digits, sent as a string
(`{"email":"...","code":"01234567"}`), valid for ten minutes and five wrong
guesses. Every failure answers `400 invalid_verification_code`. Success marks
the address verified; it creates no session and does not change the profile
version. Emails may carry a link with the address and code in its URL fragment;
confirming still takes this POST.

**Email limits**: each kind of email (verification, reset, change) allows one
send per minute and five per account per hour. Resend and reset requests answer
the same `202` whatever the outcome; email changes over the limit answer
`429 email_rate_limited`. There is one delivery attempt per request and no
automatic retry.

**Password reset** keeps one outstanding token per account; a new request
replaces it unless the account is over its email limit.

**Password change, reset confirmation and recovery** answer `200` with a new
`recovery_code` (§8). Invalid recovery credentials answer
`400 invalid_recovery_credential`. Regenerating the recovery code keeps sessions.

**Username change** takes `username` and `password`. Renames are 30 days apart
(the first has no wait); submitting the current name succeeds even then. It
increments `profile_version` and answers `200` with the public profile, or
`409 username_conflict` / `409 username_cooldown`.

**Profile edit** (`PATCH /api/v1/me`) takes optional `display_name` and `bio`;
omitted or null fields are unchanged, text is kept untrimmed, an empty bio
clears it. It and avatar removal answer `200` with `username`, `display_name`,
`bio`, `avatar` and `profile_version`, incremented only on an actual change.

**Avatars**: uploads up to 5 MiB and 16 megapixels, square, not animated, with a
matching content type; clients crop. The server applies EXIF orientation and
stores a 500×500 lossless WebP without metadata, addressed by the SHA-256 of
its bytes and served with immutable caching. Upload answers `200` with `avatar`
and `profile_version`. User-supplied avatar URLs are never fetched.

**Public profiles** (`GET /api/v1/users/:id`) answer `id`, `issuer`, `username`,
`display_name`, `bio`, `avatar` and `profile_version`, with a short public cache
and the profile version as ETag. Unknown, deleted and suspended accounts answer
`404 user_not_found`. It is rate-limited per client address
(`429 rate_limited`).

**Email change** takes `password` and the new address, reserves it for one hour
and emails a single-use token to it, notifying the current verified address. It
answers `200` with `verification_email_sent`. The current address stays in use
until confirmation, which re-checks uniqueness, keeps sessions and cancels
pending verification and reset flows.

**Deletion** answers `204` (§8).

**Data exports** answer `202` with `Location`, `id`, `status`, `created_at`,
`completed_at` and `expires_at`; an existing live export is reused. Status is
owner-only: other IDs answer `404`, and downloading before it is ready
`409 export_not_ready`. The download is a JSON document (format version 1) with
account, profile, email state, sessions and the avatar as base64 `avatar_webp`,
never credentials or guild data. Exports expire 24 hours after completion.

## 12. Guild authentication API

| Endpoint | Authentication and behavior |
| --- | --- |
| `GET /.well-known/binguschat-guild` | Public canonical origin, protocol version and auth policy |
| `POST /api/v1/auth/challenges` | Public; returns a challenge and its expiry |
| `POST /api/v1/auth/sessions` | Admission proof; creates a guild session |
| `POST /api/v1/auth/sessions/renew` | Guild session; extends inactivity within the identity deadline |
| `POST /api/v1/auth/sessions/revalidate` | Guild session and a fresh proof for the same identity |
| `GET /api/v1/auth/sessions` | Guild session; own sessions |
| `DELETE /api/v1/auth/sessions/:id` | Guild session; revokes an own session |

Session answers include `session_id`, `idle_expires_at`,
`identity_revalidate_at` and `identity_hard_expires_at`, plus `token` on
creation. Revalidation accepts a session up to seven days past its identity
deadline, granting nothing else until the proof verifies; after that, the client
creates a new session.

## 13. Operation

The service is configured by a TOML file (`--config <path>`): origin, listener,
database, signing keys, registration, guild destination policy, SMTP, blob
storage, retention and administration. Unknown settings or invalid values stop
startup.

- Signing: an Ed25519 PKCS#8 PEM private key, plus optional public keys. The
  server never generates keys.
- `[guild-admission]`: `enabled`, `mode` (`open` or `allowlist`),
  `allowed_guilds`, `blocked_guilds`. Exact origin matches; blocked wins. Changes
  apply to new proofs after a restart and are not published.
- Behind a TLS-terminating reverse proxy, which handles request rate limits
  except for public profiles. `X-Forwarded-For` is trusted only from
  `http.trusted_proxies`.
- Local administration is the binary's `ctl` subcommand, talking to the server
  over a private Unix socket (or loopback TCP) with a credential file. It lists
  and suspends accounts, revokes sessions and manages invites. Suspension
  increments the generation and clears sessions and pending flows.

## 14. References

- [RFC 8725](https://www.rfc-editor.org/rfc/rfc8725.html): JWT best practices.
- [RFC 9864](https://www.rfc-editor.org/rfc/rfc9864.html): fully specified Ed25519 JOSE algorithm.
