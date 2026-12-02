# ID Service and Guild Authentication

**Project:** Binguschat
**Status:** Draft, version 1.0
**Stack:** C# · .NET 10 / ASP.NET Core · EF Core / Npgsql · FluentValidation · PostgreSQL
**Scope:** Accounts, profiles, recovery, ID sessions, issuer trust, and guild authentication.

This is the authoritative specification for these components. It replaces the
previous permanent-token and delta-sync design and the separate connection
draft. Messaging, guild permission models, media, and encryption are outside
this document's scope.

## 1. Ownership and identity

An ID server owns accounts, passwords, recovery, usernames, and public profiles.
A guild owns admission, membership, bans, and guild sessions. An ID assertion
proves identity; it does not grant guild membership or permissions.

An account is identified by `(issuer, subject)`, for example
`(https://id.example.org, 7fa0...)`. The issuer is the ID server's canonical
HTTPS origin. The subject is a random UUID that is never reassigned. The handle
`emily@id.example.org` is for people; database references and bans use the pair.
Usernames are unique within an issuer, not across all ID servers.

The ID server does not maintain guild membership records. Proof requests do
reveal the selected guild to the ID server. This design does not promise to
hide those interactions from the ID operator or its access logs.

The native client calls HTTP APIs directly. Login accepts username/password or
email/password. All non-loopback traffic uses HTTPS with normal certificate
and hostname verification. The protocol does not use redirects or external login
providers.

## 2. Accounts and profiles

Usernames contain 2–32 lowercase ASCII characters from `[a-z0-9_]`. Normalize
before uniqueness checks. A username change has a 30-day cooldown. Reserve
previous usernames for three calendar months after rename or account deletion
to reduce handle impersonation. Expiry is `reserved_at + 3 months` in UTC;
after expiry the name may be registered or claimed by a rename. Account subjects
are never reassigned, even when a username is reused. Reservations contain no
subject reference. Expired rows are removed by periodic retention cleanup or when that name
is reclaimed; availability does not depend on cleanup having run.

Public profile fields are `username`, `display_name` (up to 64 characters),
`bio` (up to 300 characters), `avatar`, and a monotonic `profile_version`.
Email, verification state, password hashes, recovery credentials, and ID
session information are private. Increment `profile_version` on every public
profile change.

An email address is optional. An account without one is active at once and
recovers with its recovery code; it can add an address later through an email
change. An address given at registration must be verified before email login,
password recovery, or guild admission. An account awaiting that verification can
still log in by username and manage its account. Track this as registration
activation state, separate from pending email changes on already active accounts.
Every new account receives a recovery code.

SMTP is optional too. Without it the server sends no email, and registering with
an address, verification resends, password reset requests, and email changes
return `422 email_unavailable`; the web registration form leaves the field out.

Keep email normalization consistent across registration and login. Do not apply
provider-specific dot removal or plus-address rewriting. V1 accepts ASCII
mailboxes and treats the whole address as case-insensitive, storing lowercase.
Address changes keep
the current verified address until the new address is verified.

Registration modes are `open`, `invite_only`, and `closed`. Invite consumption
and account creation are one transaction. An invite must have remaining uses,
be unexpired, and not be revoked.

Registration returns `201` with `account` (public `id`, `issuer`, `username`,
`display_name`, and `profile_version`), a one-time `recovery_code`, and
`email_verification_required`, and `verification_email_sent`. The last field
reports SMTP relay acceptance, not guaranteed inbox delivery. Issue a recovery code to every new account,
including accounts with an unverified email. Registration does not issue an ID
session. Conflicting usernames, reservations, and emails use the same generic
`409 registration_conflict` response.

Registration with an email stores it as unverified and marks activation pending;
without one there is nothing to verify, and `email_verification_required` is false.
Create the verification record in the account transaction, then submit the email
after commit. On submission failure, still return the created account and recovery
code with `verification_email_sent = false`; users can request a new code later.
Invalid email addresses return `422`. Relay connectivity is not a startup
requirement.

## 3. Password login and ID sessions

`POST /api/v1/auth/login` accepts:

```json
{"login":"emily", "password":"..."}
```

The presence of `@` selects email lookup; otherwise use normalized username
lookup. Verify the password and account state, then return:

```json
{"session_id":"public-session-id", "token":"opaque-secret", "expires_at":"UTC timestamp"}
```

Use a random secret with at least 256 bits of entropy. Store only its SHA-256
hash and a separate public session ID. Session listing must never reveal the
secret or its hash. The native app stores it using the operating system's
protected credential storage where available.

An ID session expires after 30 days of inactivity. Successful authenticated
requests to the ID server extend its expiry to 30 days after that activity.
An active session can remain valid indefinitely. Guild activity alone does not
extend the ID session; the native client calls `GET /api/v1/me` while actively
used, at least daily when the ID server is reachable, to keep it alive.
Once the inactivity deadline passes, require password login. V1 has one opaque
session credential rather than separate access and refresh credentials.
Session expiry values returned by the server are authoritative; the client can
query its session state with `GET /api/v1/me`.

Passwords use Argon2id with a unique salt and encoded parameters. Start with
64 MiB, three iterations, and parallelism one; benchmark and bound concurrent
hashing independently from async HTTP concurrency. Accept long passwords without
silent truncation, require at least 8 Unicode code points, and cap input at
1024 Unicode code points. Do not trim passwords or require arbitrary
character classes.

Return a generic `401 invalid_credentials` for unknown accounts and bad
passwords. Perform a dummy password verification for unknown accounts. Check
suspension only after verifying the password. Bound concurrent password hashing.
The implementation allows four concurrent Argon2id operations. Unauthenticated,
cheap-to-trigger work (registration and verification codes) is low priority and
limited to two, reserving capacity for login and password checks on existing
accounts. Requests wait up to four seconds for capacity, then return `503 service_busy`.
Do not use permanent account lockout that outsiders can trigger.

Login returns `200`. The service listens on plain HTTP behind a TLS-terminating
reverse proxy. Outside Development it treats every request as HTTPS based on the
HTTPS issuer, and ignores `X-Forwarded-*` headers rather than trusting the proxy.
HTTP request rate limiting is handled by the reverse proxy, except for the
public profile endpoint, which the ID service limits per client address
(`http.anonymous_requests_per_minute`, default 60; `429 rate_limited`).
`X-Forwarded-For` is honoured for that limit only from `http.trusted_proxies`.
Operators configure proxy limits for authentication and
registration endpoints and restrict direct access to the service in deployments.

Login validates password encoding and the supported maximum length, without
reapplying registration strength rules to an existing credential. Unknown
accounts, unverified email lookups, incorrect passwords, and inactive accounts
share `401 invalid_credentials`. Unverified accounts can still use username
login. Each successful login creates a fresh session and returns its secret once.

Perform Argon2id verification outside a database transaction. Before creating
the session, lock the user and recheck the verified snapshot's password hash,
security generation, active state, and identifier eligibility. Password changes,
logout-all, suspension, deletion, and other credential mutations must lock that
same user before changing state or deleting sessions. This orders concurrent
session creation with revocation and rejects stale password verification.

Revoking an ID session immediately prevents it from issuing new admission
proofs. It does not immediately revoke guild sessions already established with
that session.

## 4. Guild trust and safe discovery

Guilds default to accepting any issuer with valid HTTPS discovery and valid
proofs. Operators can choose:

| Mode | Rule |
| --- | --- |
| `open` (default) | Accept issuers except those explicitly blocked |
| `allowlist` | Accept only explicitly listed issuers |

A blocked issuer always wins. Check policy before discovery and on every guild
session use. Removing trust invalidates access by existing sessions too.
Operators can pin issuer signing keys in closed deployments.

Trust proves only that an issuer controls a namespace and signed the account
claim. In open mode, someone can create an issuer and unlimited identities.
Guild admission rules must deal with that separately. An issuer cannot grant
roles, bypass an invitation, or override a guild ban.

Origins use HTTPS, a normalized ASCII hostname, and an optional non-default
port. Omit port 443. Reject credentials, paths other than `/`, queries,
fragments, and ambiguous hostname spellings. Discovery metadata and proof
claims must contain the exact canonical origin. A service changing origin is a
new issuer; automatic identity migration is not part of v1.

Guilds fetch only `/.well-known/binguschat-id` on the issuer's origin. Reject
HTTP redirects. Bound DNS, connection, response time, body size, key count,
concurrency, and retry frequency. Validate resolved addresses at connection
time and prevent DNS rebinding. Public federation blocks loopback, private,
link-local, and metadata addresses. Private deployments may explicitly permit
specific internal issuer origins and network ranges; this is required to make
closed intranet networks possible safely.

Never fetch key URLs or use signing keys supplied by proof headers. Discovery
is an outgoing request controlled indirectly by a client, so these checks apply
even when the default trust mode is open.

## 5. Credentials for guild admission

The guild issues a random, single-use challenge with at least 256 bits of
entropy and a five-minute lifetime. Its record contains the guild origin,
creation time, expiry, and consumed state.

The client sends that challenge and the guild origin to
`POST /api/v1/auth/guild-admission`, authenticated with its ID session:

```json
{"guild":"https://guild.example", "challenge":"base64url-challenge"}
```

`guild` must be the canonical origin the client discovered and is connected to,
the same origin it got the challenge from and will present the proof to (guild
spec §3, canonical origin discovery). The ID server cannot check this; it signs
whatever valid origin it receives. A client that takes the origin from any other
value a guild supplies lets a malicious guild relay another guild's challenge and
log in there as the user.

The ID server checks the session, active account, pending activation,
canonical origin, and any configured restriction on guild destinations. It
performs no outbound request to a client-provided guild URL. It returns
`{"proof":"signed-assertion"}` with `Cache-Control: no-store`.

Use compact JWS with a JWT payload. The protected header is:

```json
{"alg":"Ed25519", "typ":"binguschat-guild-admission+jwt", "kid":"signing-key-id"}
```

`Ed25519` is the fully specified JOSE algorithm from RFC 9864. Select a
maintained library that supports it; do not implement JWS or add algorithm
fallbacks. Use Ed25519 JWKs with `kty: OKP`, `crv: Ed25519`, and public `x`.

Required payload fields are:

| Field | Meaning |
| --- | --- |
| `iss`, `sub` | Canonical issuer and permanent account ID |
| `aud` | Exactly one canonical guild origin |
| `challenge` | The guild's challenge |
| `jti` | Random unique assertion ID |
| `iat`, `exp` | Integer Unix seconds; lifetime no longer than five minutes |
| `security_generation` | Monotonic account-wide revocation generation |
| `profile_version`, `profile` | Current public profile snapshot |

Reject missing fields, duplicate JSON keys, oversized proofs, unsupported
headers or algorithms, and malformed claims. Allow at most 30 seconds of clock
skew; reject future issue times beyond that allowance. Pin the verification
algorithm and select `kid` only within the trusted issuer's known key set.

A proof is a short-lived bearer credential. A challenge prevents later replay,
but does not prevent an attacker holding the proof from racing its first use.
TLS, protected storage, and redacted logs remain necessary.

### Implemented issuance contract

Guild challenges are exactly 32 random bytes encoded as canonical unpadded
base64url (43 characters). Request validation rejects noncanonical encoding and
noncanonical HTTPS origins. Issuer configuration and admission inputs share the
same origin validation. No guild URL is fetched. `[guild-admission]` controls issuance with
`enabled` (default true), `mode` (`open`, default, or `allowlist`),
`allowed_guilds = []`, and `blocked_guilds = []`. Open mode accepts all valid
origins except blocked ones; allowlist mode requires explicit inclusion. An
empty allowlist denies all in allowlist mode, and blocked origins always win.
Set enabled false to stop all proof issuance. The sample declares this section
explicitly; omission preserves the open defaults for existing configurations.

Match origins exactly and ordinally, including non-default ports. No wildcards,
subdomain inheritance, DNS lookup or redirect handling is involved. Validate all
entries as canonical HTTPS origins at startup, with at most 1000 entries per
list. Unknown modes and settings reject startup. Denial returns
`403 guild_destination_denied` and does not renew session inactivity. Changes
require restart and affect new proof issuance only; existing proofs and guild
sessions are not immediately revoked. This policy is not published in discovery.

The ID endpoint returns `200` with `proof` and `Cache-Control: no-store`.
Accounts awaiting their first email verification receive `403 email_verification_required`.
Proofs use the active discovery key, random 256-bit `jti`, one string audience,
and integer Unix times with exactly 300 seconds between `iat` and `exp`. The
profile snapshot contains username, display name, bio and public avatar URL;
its version is carried separately. No private account or session data is included.

Issuance uses the existing user-row transaction to recheck the active account,
session expiry and email verification, then sign and renew session inactivity.
No proof is returned unless commit succeeds. Already-issued proofs cannot be
recalled by ID revocation. Challenge validation/consumption, proof verification,
and guild sessions remain guild-side responsibilities and are not implemented yet.

## 6. First connection and revalidation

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

Before accepting a proof, the guild verifies trust, issuer key, signature,
audience, proof times, challenge, and generation. It looks up the member by
`(issuer, subject)` and applies its local admission and ban rules. It consumes
the challenge and creates the session atomically. Concurrent requests cannot
redeem the same challenge twice. A failed or lost response can be recovered by
requesting a new challenge and proof; an unused session is cleaned up later.

A guild session uses a separate random 256-bit secret stored only as a hash.
The guild stores a public session ID, issuer, subject, generation, creation
and activity times, inactivity expiry, and `identity_verified_at`. The ID
master secret never reaches the guild.

The guild's default inactivity timeout is 30 days. Renewal extends that
deadline; it does not extend identity freshness. V1 renews the same opaque
secret, avoiding refresh-rotation races. A stolen secret remains usable until
local revocation or an applicable deadline. Session listing, manual revocation,
and protected client storage are required. Each device has its own session.

To revalidate an existing guild session, the client obtains another challenge
and admission proof and calls the guild's revalidation endpoint with its guild
session. The proof must identify that same issuer and subject. Set
`identity_verified_at` to the signed `iat`, not the later receipt time. Update
the profile only if its version is newer. A proof cannot clear a guild ban.

Each guild member has a highest observed `security_generation`. Reject proofs
with a lower generation. A higher generation revokes existing sessions for
that member; a valid fresh proof can establish a replacement session. If this
happens during revalidation, atomically issue and return a replacement session
secret instead of revoking the current secret without a replacement. Never
roll generations or profile versions backward.

## 7. Reconnects, freshness, and outages

Returning clients use their persisted guild session directly. Guilds validate
session expiry, issuer trust, membership status, ban, and identity freshness
locally. No ID server request is required for that check.

Default identity freshness is 30 days after `identity_verified_at`, followed
by a configurable seven-day grace period. The client should refresh early,
for example after 20 days, with jitter and retries. At day 30 the guild reports
`revalidation_due` while allowing the session through day 37. After the hard
deadline it rejects authenticated access with `identity_revalidation_required`.
A fresh valid proof can restore access without recreating membership.

Grace is unconditional. A guild cannot determine whether revalidation failed
because the issuer is down or because the client is deliberately avoiding it.
If the local inactivity deadline would end sooner, the client can renew its
guild session locally within the identity hard deadline. A live session must
also enforce these deadlines; being continuously connected is not an exemption.

This supports normal ID outages for established sessions, but never guarantees
a full seven-day outage if the outage starts near the hard deadline. Starting
revalidation early reduces that risk. An operator may override grace during a
long outage, accepting correspondingly delayed ID revocation.

There is no periodic guild-to-ID account polling, public account-status API,
delta sync, or revocation notification delivery in v1. The ID server stops
issuing proofs for inactive accounts. A deleted or suspended account can retain
existing guild access until the local hard deadline, up to 37 days after its
last accepted ID proof. A proof issued just before revocation can still be
accepted during its five-minute lifetime. Guild bans and local session
revocation take effect immediately.

New devices and new guild logins need the ID server unless the client already
has a usable admission proof. An ID master session alone is insufficient
while the ID server is unavailable. Loss of the guild session database requires
fresh admission; back up session state if reconnect availability matters.

## 8. Profile changes, recovery, and deletion

Profiles reach guilds through admission and revalidation proofs. The client
may request a fresh proof after editing its profile, so online guilds can update
promptly. Other guilds keep their snapshot until the next accepted proof.
Profile freshness is independent of membership and permissions. There is no
promise of immediate propagation to inactive guilds.

Recovery uses a verified email reset token or a recovery code. Both are random,
single use, hashed at rest, and consumed atomically with the password update.
Email reset tokens expire after one hour; email verification codes after ten minutes.
Deliver codes for submission through the HTTP API. Return
the same accepted response for eligible and ineligible reset requests.

Issue a 256-bit recovery code once, store its hash, and show the replacement
once after recovery. Regeneration and sensitive operations require the current
password in addition to the ID session. Recovery revokes all ID sessions,
invalidates pending reset/email-change tokens, and increments
`security_generation`. Password changes and "log out everywhere" do the same.
A new password login is required after a reset. Existing guild sessions learn
of the generation only when a new proof arrives or their deadline ends.

Account deletion requires the current password. In one transaction, mark the
account deleted, remove private and public profile fields, reserve its username,
revoke ID sessions and recovery credentials, invalidate pending account flows,
and stop proof issuance. Remove stored avatars and exports through retryable
cleanup. Cancel queued mail and pending export jobs for that account.

Keep only the minimal subject tombstone necessary to prevent reassignment.
This is not a promise of complete anonymization: old guild data, logs, backups,
and username reservations can remain identifying. Guilds cannot automatically
learn deletion under this protocol before freshness expires. Guild data erasure
and operator-specific retention obligations require their own processes; this
specification does not claim automatic GDPR or LGPD compliance.

## 9. Discovery and signing keys

`GET /.well-known/binguschat-id` publishes:

```json
{
  "issuer":"https://id.example.org",
  "protocol_version":1,
  "registration":"open",
  "keys":[{"kid":"2026-10", "kty":"OKP", "crv":"Ed25519", "alg":"Ed25519", "use":"sig", "x":"base64url-public-key"}]
}
```

The ID implementation loads an unencrypted Ed25519 PKCS#8 PEM from
`signing.private_key` at startup using NSec.Cryptography. Paths resolve against
the TOML file. Missing, encrypted, malformed, or wrong-algorithm keys prevent
startup before database initialization or HTTP serving. Provision keys externally;
the server never generates replacement keys automatically.

The active public key is derived from the private key. Optional
`signing.public_keys = []` lists up to seven Ed25519 SPKI public PEM paths for
staged or retired keys. Each file must contain exactly one key of at most 16 KiB.
Duplicate public keys are published once. IDs are SHA-256 JWK thumbprints per
RFC 7638/8037, base64url encoded without padding. Only public JWK fields are
published. Keys load once; restart to apply changes. Discovery uses the configured
issuer and registration policy, not request headers, and returns
`Cache-Control: public, max-age=3600`. Admission-proof issuance is implemented using jose-jwt with a registered
`Ed25519` algorithm adapter backed by NSec. jose-jwt handles compact JWS encoding;
NSec handles signing. No algorithm aliases or fallbacks are used.

Cache discovery for up to one hour. An unknown key ID may cause one bounded
refresh, coalesced per issuer and rate-limited; it must not trigger a fetch for
every malicious request. If refresh fails, reject proofs using an unknown key.
Established guild sessions continue without discovery.

Operators provision signing keys outside the database. Publish a new key at
least one cache interval before signing with it. Keep the old public key until
all its proofs have expired, including clock allowance. Pinned deployments
must authorize new fingerprints before rotation. A compromised old key cannot
safely authorize its own replacement; emergency changes require an independent
operator channel.

Removing a key does not revoke guild sessions it previously established. On
confirmed signing-key compromise, guild operators must be able to block the
issuer and revoke all its sessions. Open federation still depends on DNS, TLS,
and continued control of the issuer domain; a domain takeover can impersonate
that issuer. Domain loss and account migration need an explicit recovery policy
outside v1.

## 10. Endpoint contracts

All API paths below use JSON except avatar and export content. Authenticated
requests use `Authorization: Bearer <secret>` appropriate to that server.
Secret-bearing responses use `Cache-Control: no-store`. Error responses contain
`{"error":{"code":"stable_code","message":"human readable","details":[]}}`.
For field validation, `details` contains objects with `field`, stable `code`, and
safe `message` strings. Never include rejected values or parser exception text.
JSON request bodies are limited to 64 KiB and must be objects with a supported
JSON content type (`application/json` or `application/*+json`). Reject unknown
fields, duplicate keys, trailing JSON, and scalar type coercion. Avatar uploads
and export content use separate size limits when implemented. Use `400` for malformed JSON, `413` for oversized
bodies, and `415` for unsupported media types. Generate an `X-Request-Id` for
error correlation.
Use `401` for invalid credentials, `403` for trust/admission restrictions,
`409` for conflicts, `422` for validation, and `503` for temporary dependencies.
Native clients must not forward bearer headers across origins or follow HTTP
redirects for authenticated requests.

### ID API

| Endpoint | Authentication and behavior |
| --- | --- |
| `GET /.well-known/binguschat-id` | Public issuer metadata and keys |
| `POST /api/v1/auth/register` | Username, password, optional email, optional invite; returns account and recovery code |
| `POST /api/v1/auth/login` | Username or verified email plus password; returns ID session |
| `POST /api/v1/auth/logout` | ID session; revoke current session |
| `POST /api/v1/auth/logout-all` | ID session plus password; revoke ID sessions and increment generation |
| `POST /api/v1/auth/guild-admission` | ID session; guild origin and challenge; returns proof |
| `GET /api/v1/me` | ID session; own profile, verification and session expiry; counts as activity |
| `PATCH /api/v1/me` | ID session; display name and bio |
| `PATCH /api/v1/me/username` | ID session plus password; rename with cooldown and reservation |
| `PUT /api/v1/me/avatar` | ID session; raw square PNG/JPEG/WebP body; returns public avatar URL and profile version |
| `DELETE /api/v1/me/avatar` | ID session; remove avatar and increment profile version |
| `GET /api/v1/users/:id` | Public profile of an active account by ID: `id`, `issuer`, `username`, `display_name`, `bio`, `avatar`, `profile_version`; `404 user_not_found` for unknown, deleted and suspended accounts; per-address rate limit; short public cache with `profile_version` ETag |
| `GET /avatars/:hash.webp` | Public normalized WebP; immutable cache and ETag |
| `POST /api/v1/me/password` | ID session plus current/new password; revoke sessions and increment generation |
| `DELETE /api/v1/me` | ID session plus password; delete account |
| `GET /api/v1/me/sessions` | ID session; public session IDs and metadata, never secrets |
| `DELETE /api/v1/me/sessions/:id` | ID session; revoke an owned ID session |
| `POST /api/v1/auth/verify-email/resend` | Email; generic `202` accepted response |
| `POST /api/v1/auth/verify-email/confirm` | Email and eight-digit code; `204` on success |
| `POST /api/v1/auth/password-reset/request` | Login identifier; generic accepted response |
| `POST /api/v1/auth/password-reset/confirm` | Reset token and new password |
| `POST /api/v1/auth/recover` | Username, recovery code, new password; returns replacement recovery code |
| `POST /api/v1/me/recovery-code/regenerate` | ID session plus password; replace recovery code |
| `POST /api/v1/me/email-change` | ID session plus password; verify proposed address; notify current verified address |
| `POST /api/v1/auth/email-change/confirm` | Single-use token; enforce uniqueness again at commit |
| `POST /api/v1/me/data-exports` | ID session plus password; start private asynchronous export |
| `GET /api/v1/me/data-exports/:id` | ID session; owner-only status or attachment |

Email verification and change tokens are bound to the proposed address and
account. Changing that address invalidates superseded flows. Adding an email
without changing the current verified address must not lock an active account.
Reserve normalized addresses uniquely across pending and verified accounts;
enforce uniqueness again at confirmation. Release expired pending reservations
under the operator retention policy.
Never expose email or its
verification state in admission proofs or public metadata.

Email verification uses eight random decimal digits, sent as a code the user
enters in the native app. Confirmation receives `{"email":"...","code":"01234567"}`;
the code is a string to preserve leading zeros. Codes expire after ten minutes
and permit five incorrect guesses. Store short codes with salted Argon2id hashes;
they do not have the entropy of 256-bit recovery or session credentials. Hashing
and checking run outside database transactions, using the shared bounded hasher.
Unknown, expired, exhausted, used, and incorrect codes produce the same
`400 invalid_verification_code` error. Unknown codes perform dummy verification.

Code consumption and account activation are one transaction. Recheck the current
address, account state, code generation, expiry, and guessing limit at commit.
Incorrect-guess counters must commit even when the API reports failure. Success
sets `email_verified`, clears `activation_pending`, and removes the verification
record. It does not create a login session or change public profile versions.

Verification emails may include a link carrying the email address and the same
numeric code in its URL fragment. Consumption still requires a POST through the
existing confirmation flow, with the same expiry, attempt limit and single-use
checks. No additional verification credential is issued.

Resends rotate the code and reset its guessing counter. Allow one new submission
per minute and five per account per hour, counting registration and failed SMTP
submissions. Store these limits in PostgreSQL so they survive restarts and apply
across instances. The same per-account cooldown and hourly budget apply to
password-reset and email-change emails, tracked separately per kind of email in
`email_send_limits`. Keep one verification row per account; pending accounts created
before this feature can request their first code through resend. Future account
changes lock the user before updating or invalidating its verification record.
Deletion removes that record as part of private-data cleanup.

Resend accepts `{"email":"..."}` and returns the same `202` response for unknown
addresses, verified or suspended accounts, and accounts whose resend cooldown or
send budget prevents delivery. Perform account lookup and SMTP in bounded
background work after acceptance; code preparation is independent of account
existence. An exhausted worker/hash budget returns `503 service_busy`.
Confirmation of existing codes continues during SMTP outages.

Initial resend work uses a hosted background service with four workers, at most
100 queued and running requests combined, fresh DI scopes, and a five-second shutdown budget. It is best effort across process failure;
the generic accepted response does not guarantee delivery. Preserve pending
state and allow another resend after its cooldown. Each eligible submission makes
one SMTP delivery attempt. Do not retry delivery or automatically resubmit failed
messages; the user requests a new code.

SMTP uses a required `[smtp]` TOML table with no enable/disable flag. Always
validate its settings at startup; do not require a successful relay connection.
SMTP outages must not stop server startup, password login, or existing sessions.
Require STARTTLS or implicit TLS with certificate and hostname verification for
a real relay.
Unencrypted, unauthenticated loopback SMTP is available for local development.
Send plain-text verification messages containing the issuer, code, and expiry;
never log message bodies, codes, recipient addresses, or SMTP credentials. Bound
concurrent submissions and connection/read/write waits; a submission waits up to
five seconds for a free slot rather than failing immediately. Commit account changes
before submission, keep failed submissions resendable, and do not hold database
transactions open while contacting SMTP. Relay acceptance does not guarantee
inbox delivery.

### Guild authentication API

| Endpoint | Authentication and behavior |
| --- | --- |
| `GET /.well-known/binguschat-guild` | Public canonical origin, protocol version and auth policy defaults |
| `POST /api/v1/auth/challenges` | Public, bounded; returns challenge and expiry |
| `POST /api/v1/auth/sessions` | Admission proof; create local session after guild admission |
| `POST /api/v1/auth/sessions/renew` | Guild session; extend inactivity within identity deadline |
| `POST /api/v1/auth/sessions/revalidate` | Guild session and fresh proof for same identity; reset freshness |
| `GET /api/v1/auth/sessions` | Guild session; list own public session IDs |
| `DELETE /api/v1/auth/sessions/:id` | Guild session; revoke an owned guild session |

Guild session responses include `token` on creation, `session_id`,
`idle_expires_at`, `identity_revalidate_at`, and `identity_hard_expires_at`.
The revalidation endpoint accepts an owned session past its identity deadline
if its secret remains retained for recovery (up to seven days after that
deadline), but grants no ordinary access
before proof verification. After inactivity cleanup removes it, use new-session
admission instead. Trust and bans apply in either case.

## 11. Storage and implementation

Use PostgreSQL for development and production through EF Core and Npgsql.
Keep one ASP.NET Core project named `Binguschat.Id` under `id/`, targeting .NET 10.
Run with `dotnet run`; `dotnet watch run` supports iterative development. Use DI
for concrete services and the scoped `IdDbContext`, without repository wrappers,
extra projects, or interfaces introduced only for hypothetical future needs.
Explicit request/response records define the HTTP contracts. Expected failures
use result values or nullable returns; infrastructure failures may throw.

Configure EF queries globally with `QueryTrackingBehavior.NoTracking`. Apply
`UseSnakeCaseNamingConvention` to database tables, columns, indexes and keys.
Use LINQ, EF updates/deletes, and explicit transactions; do not write raw SQL
queries. Registration uses serializable isolation to protect reservations and
invitation consumption. Unique conflicts return generic registration conflicts;
serialization conflicts return a retryable service-busy result.

`User.Version` is an EF concurrency token. Conditional EF updates lock the user
row before session creation or verification changes. Future credential changes,
revocation, rename, suspension and deletion must follow that user-row protocol;
username reservation changes also use serializable transactions.
Cryptographic work and SMTP run outside transactions. Background requests create
fresh DI scopes and DbContexts. Entity reads are untracked; writes explicitly
add, update, or execute conditional updates/deletes.

Versioned EF migrations live in `src/Database/Migrations/`; entity classes live in
`src/Database/Models/`. Startup applies pending migrations before HTTP starts. Never
automatically erase an existing schema. Databases created by the earlier
`EnsureCreatedAsync` setup need an explicit reset or baseline because they lack
migration history. Connection or migration failures abort startup. The EF CLI
uses a design-time factory with the same TOML and database options as the service.
Pool size defaults to ten (range 1–100), minimum idle one. The configured
connection timeout is rounded up to seconds for Npgsql (default five seconds);
commands time out after fifteen seconds. Use UTC and accurate host clocks.

Store recovery, invitation and session secret hashes as 32-byte `BYTEA`; store
encoded Argon2id password and verification-code hashes as text. Session UUIDs
are public identifiers, separate from secrets. Sessions have inactivity expiry
only. Keep dependencies pinned to stable releases checked at update time.

Minimum ID tables are `users`, `id_sessions`, `email_verifications`,
`account_tokens`, `invites`, `reserved_usernames`, and `data_exports`.
`email_verifications` stores salted Argon2id code hashes and per-account limits.
`users` stores account state, private
credential hashes, profile fields, `profile_version`, and
`security_generation`. Session IDs and credential hashes are separate columns.
Use unique database constraints and transactions for usernames, emails,
one-time token consumption, invite limits, and account security changes.

Guild authentication needs local session records, membership identity links,
highest observed generations, and expiring challenges. Challenge consumption
and session changes must share a transaction or equivalent atomic operation.

TOML configuration is explicitly supplied with `--config <path>` (for example,
`--config config/id.toml`) and contains
canonical origin, listener, database, signing-key paths, registration policy,
SMTP, storage, and resource limits. Keep secrets out of checked-in examples.
Tomlyn binds TOML to configuration classes. FluentValidation checks configuration
and HTTP inputs. Unknown settings and invalid fields reject configuration before
startup. Validation errors must not expose rejected values or credentials.
The C# project implements configuration, persistence, registration, email
verification, login, bearer-session authentication, `GET /api/v1/me`, session
listing/revocation, logout, logout-all, and public avatar upload/delivery. Successful
profile reads, session listing/revocation, and uploads renew ID session inactivity.
Logout-all requires the current password, revokes every ID session, and increments
security generation. Display-name/bio editing and avatar removal are also implemented. Password changes, email resets, recovery-code recovery and regeneration are
implemented. Other account and guild protocol features remain planned.

Blob storage requires a `[blob-storage]` section with `provider = "filesystem"`
and `fs.root = "/var/lib/binguschat/blobs"` by default. Only the filesystem
provider is currently accepted. Relative roots resolve against the TOML file's
directory. The setting is shared by future blob-backed features; each feature
enforces its own upload and access rules. Configuration loading validates settings
without creating directories or performing storage operations. Blob storage and
SMTP are required and have no enable/disable flags. Future optional services must
use an explicit `enabled` flag rather than omission of their configuration section.
`IBlobStorage` exposes stream-based put and read operations. Filesystem blobs map
to `{fs.root}/{pool}/{id}`; IDs may contain safe relative subdirectories. Writes
publish completed temporary files from the same directory, and reads return null
for missing blobs. Reject unsafe path components and existing symbolic links
inside the storage tree. The storage root must be writable only by trusted
processes. Feature services enforce content validation and access control.

Persist internal avatar references as `fs:<pool>:<id>` in `users.avatar_blob`,
for example `fs:avatars:ab/cd/image.webp`. The prefix identifies the provider for
future migrations; it is not a public URL. The filesystem implementation is
registered through DI. Avatar upload, delivery, removal, and display-name/bio editing are implemented;
username changes are implemented; reference removal schedules retryable blob cleanup.

Avatar uploads use raw PNG, JPEG or WebP bodies with matching content types, a
5 MiB encoded limit and a 16-megapixel decoded limit. Reject malformed, animated
or non-square input; clients perform cropping. Use NetVips/libvips with explicit
format loaders, bounded processing concurrency, and no retained operation cache.
Receive the upload before taking a processing slot so slow clients cannot hold
one; bound concurrent uploads separately, and wait up to four seconds for each
before returning `503 service_busy`.
Apply EXIF orientation, convert to sRGB, resize to 500×500 with nearest-neighbour
sampling, and encode lossless WebP without metadata. Publish files addressed by
the SHA-256 hash of the normalized bytes under the issuer's origin. Serve only
these normalized avatars publicly, with immutable caching and conditional ETags.

Upload returns `200` with `avatar` and `profile_version`. Store the blob before
updating the database reference. Lock the active user and recheck session validity
before committing; renew session inactivity in that transaction. Increment the
public profile version only if the avatar reference changes. Failed uploads must
not change the profile; storage/database failures can leave unreferenced blobs
for later cleanup. Never preserve arbitrary active content or remotely fetch
avatar URLs supplied by users. Removing a reference schedules old-file cleanup. Cached
copies can outlive deletion; immutable caching is not an erasure guarantee.

Exports contain account data held by the ID server, not guild data. Restrict
downloads to their owner, expire files after 24 hours, limit concurrent jobs,
and clean up private artifacts. Mail and export workers must check account state
before processing and avoid reviving deleted data.

### Implemented password and recovery contracts

Password changes, email reset confirmation, and recovery-code recovery return
`200` with a replacement `recovery_code`, revoke all ID sessions, invalidate
pending reset tokens, and increment security generation. The client must log in
again. Password changes also rotate the recovery code. Regeneration requires the
current password and ID session, returns a new code, and preserves sessions.
Invalid recovery credentials return `400 invalid_recovery_credential`.

`account_tokens` currently stores one outstanding password-reset token per user,
with its hash, security generation, and one-hour expiry. Requests replace the
previous token, except when the account's reset-email cooldown or hourly budget
is exhausted: then the request does nothing and the outstanding token stays valid.
Reset requests use the same generic `202` for all eligibility
outcomes and bounded background work (four workers, 100 queued/running requests total), with
one SMTP attempt and no automatic retries. HTTP abuse limits remain the reverse
proxy's responsibility. Email changes use separate single-use credentials in `email_changes`. Password
changes, recovery and logout-all invalidate these credentials.

### Implemented username changes

`PATCH /api/v1/me/username` accepts `username` and the current `password`, with
an ID bearer session. Normalize usernames to lowercase and apply registration's
2–32 ASCII letter/digit/underscore rules. Verify the password outside the
transaction, then lock the active user and recheck credentials and session.
Enforce a 30-day cooldown between actual renames; the first rename has no wait.
Submitting the current normalized username is a successful no-op after password
confirmation, even during cooldown.

Use a serializable transaction for availability checks, expired-reservation
reclamation, old-name reservation, and the rename. Increment `profile_version`
once for an actual rename; preserve display name, subject, and existing sessions.
Return `200` with the public profile. Unavailable names return
`409 username_conflict`; cooldown returns `409 username_cooldown`. Successful
requests renew session inactivity. Renamed and deleted names share the same
three-calendar-month reservation policy, including existing reservation rows.

### Implemented profile mutation contracts

`PATCH /api/v1/me` accepts optional `display_name` and `bio`. Omitted or null
fields are unchanged. Display names require non-whitespace text and at most 64
Unicode code points; bios allow 300. Preserve submitted text without trimming;
an empty bio clears it. Empty patches are allowed as no-ops.

Profile patches and `DELETE /api/v1/me/avatar` return `200` with `username`,
`display_name`, `bio`, `avatar` (public URL or null), and `profile_version`.
Increment the version once per actual change; repeated removal is a no-op.
Both operations lock the active user, recheck and renew the session, and commit
atomically. Removal clears the database reference and schedules cleanup after 24 hours.
Shared blobs are preserved; cached images cannot be recalled.

### Implemented email changes and deletion

Email-change requests require the current password and ID session, reserve the
normalized proposed address for one hour, and send a hashed-at-rest 256-bit
single-use confirmation token. Return `200` with `verification_email_sent`;
notify the current verified address without exposing the token. Requests over
the shared email cooldown or hourly budget return `429 email_rate_limited` and keep
any existing pending change. Confirmation
returns `204`, rechecks uniqueness and expiry, activates the new verified address,
clears old verification and password-reset flows, and preserves ID sessions.
Pending changes do not disable the current address. Registration and email-change
reservation mutations use serializable transactions to protect uniqueness across
`users` and `email_changes`. Expired pending changes can be reclaimed.

Password-confirmed account deletion returns `204`, reserves the username, removes
profile and credential fields, revokes sessions and pending flows, and retains a
deleted subject tombstone. Mail eligibility is rechecked before submission;
messages already in flight or accepted by SMTP cannot be recalled. Exports use durable PostgreSQL jobs and artifacts as described below.

Avatar reference removal (replacement, explicit removal or deletion) schedules
cleanup after 24 hours in `blob_cleanup`. A worker checks every minute in batches
of 50, retries failed storage operations, and preserves files still referenced by
users. Upload publication and cleanup lock the same persistent reference row to
prevent deleting a concurrently published avatar. Lock records contain no account
references. A separate scanner discovers recognized orphaned avatar files; cached copies
cannot be erased by these workers.

### Implemented data export contracts

`POST /api/v1/me/data-exports` requires an ID session and `password`. Verify the
password outside the transaction, then lock and recheck credentials and session.
Return `202` with `Location`, `id`, `status`, `created_at`, `completed_at` and
`expires_at`. Reuse an existing unexpired queued, processing or ready export.

`GET /api/v1/me/data-exports/:id` returns owner-only status. Add `?download=true`
for an `application/json` attachment when ready. Missing/foreign IDs return the
same `404`; unavailable content returns `409 export_not_ready`. Requests renew
session inactivity and use no-store caching. Never return expired content, even
before cleanup. JSON format version 1 contains account/profile/private email
state, pending email, session IDs/timestamps, and the normalized avatar encoded
as base64 `avatar_webp`. Exclude all credential material and hashes, guild data,
internal job records and operator logs.

`data_exports` stores durable jobs and completed JSON bytes in PostgreSQL,
without filesystem artifacts. Serializable conditional claims enforce at most
two live leases across instances and a queue cap of 100 pending jobs. Each
server runs one worker. Lease IDs fence stale workers; leases expire after two
minutes. Generation has a one-minute deadline and locks the active user then
the job, matching deletion's lock order. Publish bytes and ready status in one
transaction. A process failure before commit leaves the job reclaimable after
lease expiry. Retry up to three attempts, delaying explicit failures by one
minute; exhausted abandoned jobs become failed.

Workers poll and clean expired rows every five seconds while idle. Pending work
has a 24-hour deadline; completed content expires 24 hours after completion.
Deletion removes jobs and artifacts atomically, preventing later publication.
Already-started downloads cannot be recalled. Limit exports to 10,000 sessions
and 8 MiB of JSON; fail oversized jobs instead of silently omitting data.
Instances must share the configured avatar storage. PostgreSQL retention and
backups remain subject to operator policies; row deletion cannot erase backups.

### Implemented retention workers

`[retention]` declares `enabled = true`, `interval_seconds = 300`,
`batch_size = 100`, and `abandoned_unverified_days = 30`. Existing configurations
inherit these defaults; samples declare them explicitly. Validate interval
10–86400 seconds, batch size 1–1000, and abandoned age 1–3650 days.

The general worker runs at startup and after each configured delay. In bounded
batches it removes expired ID sessions, reset tokens and pending email changes;
expired/revoked/exhausted invitations; expired verification records; email send
limits only after their cooldown and hourly window have both passed; and username
reservations after three calendar months. This preserves email abuse limits during
cleanup.

An abandoned account must be active, unverified and activation-pending, with both
creation and last update older than the configured age, and no unexpired ID
session or verification code. Delete through the same user-row locking and serializable transaction
as normal deletion, rechecking eligibility before mutation. Remove credentials,
profile fields, pending flows and exports, reserve the username, schedule avatar
cleanup, and retain the subject tombstone. Concurrent verification, login and
profile updates participate in that protocol; never delete from a stale scan.

Each resource runs in a fresh scope and retries failures on a later pass. Each
abandoned account gets a separate scope/transaction. Preserve expiry predicates
on final deletes so renewed sessions and rotated codes are not removed. Username
reservation cleanup uses serializable isolation. Multiple instances may perform
idempotent work and defer contention to subsequent passes; no in-memory cursor
is needed after restart. Logs include resource/exception types, not private data.

Disabling general retention does not disable avatar or export workers. They keep
their existing cleanup schedules; export cleanup now uses bounded batches too.
Expiry checks remain authoritative even when physical deletion is delayed.
Do not remove permanent subject tombstones or blob publication lock records.
The separate blob scanner handles recognized orphaned avatars. Unknown files,
backups and operator logs require operator retention procedures.

### Implemented filesystem orphan scanner

`[blob-scan]` declares `enabled = true`, `interval_seconds = 30`,
`batch_size = 200`, and `grace_hours = 24`. Validate interval 10–86400 seconds,
batch size 1–1000, grace 1–8760 hours. This worker is independent of general
retention and the existing deletion worker.

Scan only the known filesystem avatar layout (`aa/bb/<sha256>.webp`) and new
publication temporary files (`.<sha256>.webp.<random-id>.tmp`). Skip symbolic
links, unknown files, unrecognized layouts and other pools. Keep the root
writable only by trusted processes; concurrent malicious local filesystem
changes are outside this protection. The generic blob storage API still accepts
other safe paths, which are not automatically garbage-collected.

Stream enumeration in bounded passes. Persist the current hash shard and a
scanner lease in `blob_scan_progress`. Lease lifetime is the configured interval
plus 120 seconds; only its holder can checkpoint progress. Restart takeover
waits for expiry and replays the current shard. Enumeration resumes in memory
between normal passes; completed shards remain checkpointed. Revisit shards
cyclically to find files added during a prior pass. All replicas share the same
storage/database. No sorting or loading of the complete filesystem inventory is
required. Very large shards may need multiple passes or replay after a crash.

Require file modification age at least the configured grace, then acquire the
destination publication lock and recheck age. Remove recognized temporary files
under that lock. Queue unreferenced final files for the existing deletion worker,
preserving any later scheduled deadline. That worker rechecks references before
deletion. Failed inspections and interrupted scans are retried; unknown files,
legacy anonymous temporary files, backups and empty directories are not erased.
Missing storage is empty and scanning does not create directories. A grace period
plus a full scan cycle can delay orphan discovery.

### Local operator administration

Administration uses the server binary's `ctl` subcommand, with no separate project
or executable. `[administration]` defaults to `enabled = true` and
`fallback_port = 9841`; an optional `directory` overrides the well-known local
control directory. Prefer `$XDG_RUNTIME_DIR/binguschat-id/control` when available,
otherwise the current user's local application-data directory. Custom relative
paths resolve against the TOML file. `ctl --config <path>` locates a custom server;
ordinary ctl commands need no server config, database access or signing keys.

A separate ASP.NET Core host in the same process serves only the admin controller.
The public server excludes that controller entirely. Use a private Unix socket
`control.sock`; automatically fall back to `127.0.0.1:<fallback_port>` if sockets
are unsupported or unavailable. Never accept network listener overrides for the
admin host. Protect the directory with Unix mode 0700 and socket/credential files
with 0600; use current-user private application-data ACLs on Windows. Reject
symlinked control directories. A process-held file lock prevents concurrent
servers from sharing a directory and makes stale-socket replacement safe.

Both transports require an independently random 256-bit control credential read
automatically from a private file and sent in `X-Id-Control`; rotate on startup.
Publish the selected transport after listener startup and clean files on shutdown.
Require localhost Host/port, and reject any supplied Origin other than the exact
localhost origin. On TCP, verify the actual peer is loopback and ignore proxy
headers. These checks supplement credentials; local TCP alone is not operator
authentication. The CLI never uses cookies, proxies or redirects and connects
directly to the socket or IPv4 loopback. Deployments must not publish/proxy the
control listener or share its private credential directory with untrusted users.

Initial commands cover status, paginated public account metadata, account
suspension/unsuspension, account-wide session revocation, and invite
listing/creation/revocation. Mutations identify accounts by permanent subject,
lock the user, and commit credential/session revocation atomically. Suspension
increments security generation and clears sessions, pending flows and exports;
unsuspension never resurrects them. Deleted accounts cannot be reactivated.
Invite secrets appear only in creation responses. Log local mutations with action
and target ID, never credential material. Each local operator is currently the
service OS user/root; per-operator identities and remote administration are outside
this implementation. No remote admin endpoint is provided.

### Business integration tests

Keep integration tests in `src/Tests/` in the existing project, compiled only
when the MSBuild property `IntegrationTests=true` selects their entry point.
`TestProgram.Main` starts the actual application composition and HTTP pipeline,
replacing external dependencies through DI. Use ASP.NET TestServer, in-memory
SQLite with the EF entity model, in-memory blob/mail implementations, generated
Ed25519 keys. No TOML testing settings, SMTP server or production database
access is required. Production builds/publishing
exclude test sources and SQLite/TestHost/xUnit packages; use separate test
restore/output paths.

The test-only SQLite adapter converts UTC offsets to integer ticks, evaluates
UtcNow as a query parameter and promotes ReadCommitted to Serializable. Do not
mock business queries or use EF's non-relational InMemory provider. These tests
exercise business behavior and HTTP contracts; they do not assert PostgreSQL
migration/locking equivalence or infrastructure transport correctness.

Preserve the in-memory database, external fakes and keys across full application
restarts to test export recovery and stale leases.
Run real hashing, signature/image processing and mail-queue consumers. Invoke
scheduled maintenance explicitly and seed expiry timestamps rather than waiting
for production intervals. The suite includes account/session/recovery/profile,
invite policies, proofs, uploads, exports, and retention. Real SMTP/TLS, filesystem
scans, Unix sockets, PostgreSQL concurrency, and Kestrel limits remain separate
test scopes.

## 12. Review findings and accepted limits

| Finding | Decision or consequence |
| --- | --- |
| Daily polling adds cross-server work and public status exposure | Use client-supplied revalidation proofs; no status endpoint |
| ID deletion and logout can appear instant in the UI but remain delayed at guilds | State the 30-day freshness plus seven-day grace limit explicitly |
| Grace cannot be reliably conditioned on a real outage | Apply it unconditionally; operators may configure or extend it |
| Default open trust permits throwaway issuers and arbitrary accounts | Keep the requested default; offer blocklists and allowlists; guild admission remains authoritative |
| A short proof and a single-use challenge do not stop first-use theft | Protect transport and client storage; document bearer credential risk |
| Password recovery is an account takeover boundary | Require verified email or recovery code; hash, expire and atomically consume credentials |
| Plaintext session UUIDs in the old draft exposed usable secrets through database/session listing | Use separate public IDs and hashed 256-bit secrets |
| Private-network discovery was prohibited despite closed-network goals | Permit only explicitly configured internal origins/ranges |
| Signing-key removal does not invalidate previously admitted sessions | Provide operator issuer blocking and session revocation |
| Rename/deletion reservations and subject tombstones are not automatic anonymization | Document remaining data and operator retention responsibilities |
| Profiles could be expected to update instantly everywhere | Carry versioned snapshots; refresh through client proofs |
| EdDSA JOSE identifier was deprecated | Use fully specified Ed25519; choose a compatible .NET implementation |

The selected JOSE library uses a registered NSec adapter for `alg: Ed25519`.
Before deployment, benchmark password hashing limits and define concrete
operator controls for emergency issuer blocking and cleanup retention. These
are implementation gates, not additional authentication protocols.

Protocol acceptance scenarios must cover: cross-issuer subject collisions;
wrong issuer/audience/key; concurrent challenge redemption; expired proofs;
generation rollback; password recovery; open and closed trust; issuer DNS
rebinding; ID downtime during reconnect; session renewal that cannot reset
freshness; grace expiry; and suspension/deletion preventing new proofs while
old sessions remain bounded by their deadline.

## 13. References

- [RFC 8725](https://www.rfc-editor.org/rfc/rfc8725.html): signed-assertion validation, typing, issuer and audience checks.
- [RFC 9864](https://www.rfc-editor.org/rfc/rfc9864.html): fully specified Ed25519 JOSE algorithm.
- [OWASP Password Storage](https://cheatsheetseries.owasp.org/cheatsheets/Password_Storage_Cheat_Sheet.html): password hashing guidance.
- [OWASP Forgot Password](https://cheatsheetseries.owasp.org/cheatsheets/Forgot_Password_Cheat_Sheet.html): recovery credential handling.
