# Binguschat.Id

One ASP.NET Core / .NET 10 project. PostgreSQL persistence uses EF Core and
Npgsql, validation uses FluentValidation, SMTP uses MailKit, images use NetVips/libvips, and logging uses Serilog. Services use DI
and `IdDbContext` directly. Expected failures return results or nullable values. Services return operation errors;
controllers select HTTP status codes and response bodies.

## Run

Start PostgreSQL and Mailpit from the repository root:

```sh
just infra-up
```

Copy `config/sample-id.toml` to `config/local.toml` if you do not already have a
local config. The Compose database is `binguschat`, username `postgres`, password
`postgres`. The local config remains private and its database settings have been
converted from the previous format.

Provision the signing key described under Issuer discovery before the first run.
Startup applies EF migrations before serving HTTP. The initial migration requires
an empty database or one already managed by these migrations. Databases created
by the previous `EnsureCreatedAsync` setup have no migration history and need an
explicit reset or baseline before use. The service never wipes existing data;
connection and migration failures abort startup.

From `id/`:

```sh
dotnet run
dotnet watch run
dotnet build
```

From the repository root: `just id run`, `just id watch`, `just id build`, or
`dotnet run --project id`. No solution, extra project, global tool, or container
is required for the application itself. Ctrl+C stops HTTP and background work.

The default config is `config/local.toml`, relative to the project when using
`dotnet run`. To select another file, use `dotnet run -- --config /path/id.toml`.
When running the built DLL directly, paths are relative to your working directory.
Signing-key paths are relative to the TOML file. Startup requires a valid
Ed25519 private key; see Issuer discovery below.

The installed Arch SDK omits ASP.NET pruning metadata; the project enables
`AllowMissingPrunePackageData` so that SDK can restore/build normally. The runtime
and targeting packs still come from .NET. Dependencies are pinned in the project.

The same binary runs the server or a local control client through the `ctl`
subcommand. There is no separate CLI project or executable.

## Structure

- `src/Program.cs`: server startup and DI setup.
- `src/Configuration/`: TOML options and loading through Tomlyn.
- `src/Database/`: DbContext, shared database configuration, design-time factory and
  database error classification.
- `src/Database/Models/`: one file per persisted entity.
- `src/Database/Migrations/`: EF migrations and model snapshot.
- `src/Models/Requests/` and `src/Models/Responses/`: one file per API model.
  Shared service result types (`ServiceError` and `Outcome`) stay in `src/Models/`.
- Validators live alongside their request or configuration class in the same file.
- `src/Models/InputRules.cs`: shared input rules used by validators.
- `src/Controllers/`: one file per attribute-routed controller
  (for example, `AuthController.cs` for `/api/v1/auth`).
- `src/Http/`: HTTP error definitions and mapping, a FluentValidation action filter,
  and shared API error responses using ASP.NET Core middleware.
- `src/Services/Domain/`: registration, login, email verification and its resend worker.
- `src/Services/Core/`: SMTP delivery, password hashing, secret generation and shared helpers.
- `resources/`: embedded email templates.

## Database

`UseQueryTrackingBehavior(QueryTrackingBehavior.NoTracking)` is configured once.
Read queries need no `AsNoTracking`. New entities use `Add`; explicit updates use
`ExecuteUpdateAsync`, `ExecuteDeleteAsync` or `Update`. No repositories or raw SQL
queries are used. `UseSnakeCaseNamingConvention` applies to tables, columns,
indexes and keys.

Username/email/secret uniqueness is enforced by database indexes. Registration
uses a serializable transaction for reservations, invite consumption and account
creation. Serialization conflicts return `503 service_busy`; retry the request.
Unique conflicts return generic `409 registration_conflict` and roll back invite
consumption. Username reservation mutations also use serializable transactions.

`User.Version` is an EF concurrency token. Login and verification use conditional
EF updates to lock the user row and recheck state inside the transaction. Future
password changes, revocation, rename, suspension and deletion must participate
in that same user-row concurrency protocol. Credential hashing and SMTP run
outside transactions. Background work creates its own DI scope/DbContext.

Pool size defaults to ten, with minimum idle one. `connection_timeout_ms` is
rounded up to whole seconds for Npgsql's pool/connect timeout. Commands have a
15-second timeout. Store all timestamps in UTC; hosts must keep accurate clocks.
Never enable EF sensitive-data logging in deployments handling credentials.

### Migrations

The repository pins the EF CLI in `dotnet-tools.json`. From the repository root:

```sh
dotnet tool restore
dotnet ef migrations add DescribeChange --project id --output-dir src/Database/Migrations --namespace Binguschat.Id.Database.Migrations
dotnet ef database update --project id
```

Commands use the local TOML configuration by default. Pass a different file after
`--`, for example `-- --config config/sample-id.toml` (relative to `id/`),
or use an absolute path. The design-time factory
loads configuration without starting HTTP, background workers, or applying
migrations. Creating migrations does not require a running database. Review each
generated migration before applying it. Startup also applies pending migrations.

## HTTP

API fields use snake_case.
ASP.NET Core binds JSON bodies directly to request models. JSON requests accept
`application/json` and `application/*+json`; Kestrel limits bodies to 64 KiB,
including chunked input. JSON must be an object: unknown fields, duplicate keys,
trailing JSON, wrong scalar types and nesting beyond 32 levels are rejected.

Errors have this shape:

```json
{"error":{"code":"validation_failed","message":"Request validation failed","details":[{"field":"username","code":"NotNullValidator","message":"'Username' must not be empty."}]}}
```

Malformed JSON returns `400`, validation `422`, unsupported content type `415`,
large bodies `413`, and capacity exhaustion `503`. Expected service failures use
result values. Unexpected exceptions return a generic `500`; logs contain their
type and the framework request ID (`X-Request-Id`), without request bodies,
exception messages or stack traces. API responses use `no-store`; public avatar
images use immutable caching. All responses use `nosniff`. Password/token/code record string representations are redacted.

HTTP request rate limiting belongs to the reverse proxy. Configure limits there
and restrict direct access to the service in deployments. The one exception is
`GET /api/v1/users/<id>`, limited per client address to
`http.anonymous_requests_per_minute` requests (default 60) with `429
rate_limited`. `http.trusted_proxies` lists CIDR networks whose
`X-Forwarded-For` is used for that address; empty uses the connection address. The ID service keeps
verification-code guess limits, resend cooldowns and bounded hashing/email work.

## Blob storage

```toml
[blob-storage]
provider = "filesystem"
fs.root = "/var/lib/binguschat/blobs"
```

The `[blob-storage]` section is required. These are its default field values;
only `filesystem` is accepted.
Relative roots are resolved against the TOML file's directory; use
`fs.root = "../data/blobs"` for a local development path. Unknown settings,
unsupported providers, and empty or invalid paths reject configuration.

`IBlobStorage` is registered as a singleton backed by `FileSystemBlobStorage`.
Use streams to avoid buffering an entire blob in memory:

```csharp
var reference = await blobStorage.PutAsync("avatars", "ab/cd/image.webp", content, cancellationToken);
await using var blob = await blobStorage.ReadAsync("avatars", "ab/cd/image.webp", cancellationToken);
```

This maps to `{fs.root}/avatars/ab/cd/image.webp`. `PutAsync` returns
`fs:avatars:ab/cd/image.webp`; the user's internal `AvatarBlob` field stores this
provider-qualified reference. It is not a public avatar URL. The provider prefix
allows future storage migrations; only the filesystem provider exists today.

Pools accept 1–64 ASCII letters, digits, underscores or hyphens. IDs are relative
paths with `/` separators; each segment accepts ASCII letters, digits, dots,
underscores or hyphens. Empty segments, dot segments, trailing dots, absolute
paths, backslashes and colons are rejected. IDs are limited to 1024 characters,
with at most 255 per segment. Invalid arguments throw; missing blobs return null.
Other filesystem errors propagate to the caller.

Writes create directories as needed and replace an existing ID by moving a
completed temporary file in the same directory. Failed or cancelled writes clean
up their temporary file and leave existing content intact. Concurrent writes to
the same ID use the last successful replacement. Callers own the input stream
and must dispose returned read streams. Reads use the caller's cancellation token
when opening; pass a cancellation token to subsequent stream reads as well.

Existing symbolic links inside storage are rejected. Keep the configured root
and its directories writable only by trusted processes; these checks do not
protect against a local actor changing paths concurrently. Configuration loading
and constructing the storage service do not create directories. Upload limits, image processing, public serving and profile updates belong to
their feature services.

## Logging

Serilog handles application and framework logs through the existing DI
`ILogger<T>` instances. Console logs go to stderr. Logging starts before
configuration loading and flushes on exit.

Application logs start at Information; ASP.NET Core logs start at Warning.
EF Core events are excluded to avoid exposing SQL or database error details.
HTTP exception logs contain only the exception type and request ID. Request
bodies, authorization headers, SMTP credentials, and generated secrets are not
included in application logs. Logging is configured in `src/Program.cs`.

## API documentation

Start in Development to expose the generated OpenAPI document:

```sh
ASPNETCORE_ENVIRONMENT=Development dotnet run
```

`GET /openapi/v1.json` describes the current routes, request/response models,
and response status codes. Action summaries and selected model descriptions
come from XML comments. The document is not exposed outside Development.
FluentValidation remains the source of request validation rules; OpenAPI does not
automatically include every custom rule.

## Registration

```sh
curl http://127.0.0.1:8080/api/v1/auth/register \
    -H 'Content-Type: application/json' \
    -d '{"username":"joao","password":"choose a unique long passphrase","email":"joao@example.test"}'
```

`POST /api/v1/auth/register` returns `201` with `account` (id, issuer, username,
display_name, profile_version), `recovery_code`, `email_verification_required`
and `verification_email_sent`. Email is required; the invitation is optional
unless registration is invite-only. Usernames accept
2–32 ASCII letters/digits/underscores and are stored lowercase. Display name
initially equals the normalized username. Email is lowercase, including the local
part; dots and plus tags are preserved. Only single ASCII mailboxes are supported.

Passwords are preserved exactly and require valid Unicode and 8–1024 code points.
Argon2id uses 64 MiB, three iterations, parallelism one,
random salts and a shared maximum of four concurrent hash operations. Low-priority
work (registration, verification-code preparation and confirmation) may use at most
two of them, so login and authenticated password checks always keep two. Requests
wait up to four seconds for a slot before returning `503 service_busy`.

Every account receives a random 256-bit recovery code shown once; only its
SHA-256 hash is stored. Save it securely. Registration does not issue a session.
Account creation and the hashed verification code commit together;
SMTP submission follows. SMTP failure still returns `201` and the recovery code,
with `verification_email_sent = false`. Keep the account and request a resend.
Every new account starts with an unverified email and requires verification
before guild admission. Missing or invalid email addresses return `422`.

Registration defaults to `open`. Configure `[registration] mode` as `open`,
`invite_only`, or `closed`. Supplied invites are always validated/consumed, even
in open mode. Invites must have uses remaining, be unexpired and unrevoked.

## Login

```sh
curl http://127.0.0.1:8080/api/v1/auth/login \
    -H 'Content-Type: application/json' \
    -d '{"login":"joao","password":"choose a unique long passphrase"}'
```

`POST /api/v1/auth/login` returns `200` with `session_id`, `token`, and UTC
`expires_at`. Each login creates a fresh public UUID and random 256-bit opaque
secret; only its SHA-256 hash is stored. Store the token in the native app's
protected credential storage. The initial inactivity deadline is 30 days after
creation; there is no separate absolute lifetime. Avatar uploads authenticate
this session and renew its inactivity deadline after a successful update.
`GET /me`, logout and session management remain planned.

Use username or verified email. Pending accounts can log in by username. Passwords
are not trimmed or revalidated against new-account strength rules. Unknown
accounts, incorrect passwords, unverified email lookups and inactive accounts
share `401 invalid_credentials`; missing accounts perform dummy Argon2id work.
Account state, password hash, security generation and identifier eligibility are
rechecked under the user-row lock before session creation. Login works during
SMTP outages and when registration is closed.

## Profile pictures

Upload a raw image body using the token returned by login:

```sh
curl -X PUT http://127.0.0.1:8080/api/v1/me/avatar \
    -H 'Authorization: Bearer <token>' \
    -H 'Content-Type: image/png' \
    --data-binary @avatar.png
```

PNG, JPEG and WebP are accepted, and the declared content type must match the
file. Inputs must already be square, at most 5 MiB encoded and 16 megapixels.
Animations (including APNG) are rejected. The client performs any cropping.

NetVips/libvips applies EXIF orientation, converts to sRGB, and resizes to exactly
500×500 with nearest-neighbour sampling. Output is lossless WebP, preserving the
resized pixels without lossy compression artifacts. Metadata is stripped.
The native runtime is bundled through `NetVips.Native`; no image-processing CLI
is invoked. Up to eight uploads may be received at once and two image operations
may run at once. Uploads are fully received before waiting for an image slot, so
slow clients cannot hold one. Each stage waits up to four seconds for capacity,
then returns `503 service_busy`.

Success returns `200` with `avatar` (an absolute public URL) and `profile_version`.
The normalized bytes determine the SHA-256 storage ID. The internal reference
uses `fs:avatars:<prefix>/<prefix>/<hash>.webp`. Changing the avatar increments the
profile version; submitting the same normalized content does not. The user and
session are rechecked under the user-row lock before committing, and successful
uploads renew session inactivity. Unverified accounts may manage their avatar
through username login; guild admission still requires email verification.

`GET /avatars/<hash>.webp` serves the image without authentication, with an ETag
and `Cache-Control: public, max-age=31536000, immutable`. Conditional requests
can return `304`. Rejected uploads leave the profile unchanged. Old versions and
orphaned blobs remain until a future retention/cleanup job; they are not deleted
immediately on replacement. Display-name/bio editing and avatar removal are implemented; username changes are implemented.

## Verification

Registration sends an eight-digit code valid for ten minutes. Submit it as a
string to preserve leading zeros:

```sh
curl http://127.0.0.1:8080/api/v1/auth/verify-email/confirm \
    -H 'Content-Type: application/json' \
    -d '{"email":"joao@example.test","code":"01234567"}'
```

Success returns `204`, sets `email_verified`, clears `activation_pending`, and
consumes the code atomically. Codes are bound to the user and current address,
stored with salted Argon2id, and never returned through the HTTP API. Five wrong
guesses disable a code; rejected attempts commit their counters. Missing,
expired, exhausted, wrong, superseded and used codes share the same `400` error.
Suspended/deleted accounts cannot verify. No login session is issued here.

With `web.enabled = true`, emails also contain a one-click verification link built
from the configured canonical `issuer`. Its URL fragment carries the same email
address and numeric code. The page clears the fragment, fills the ordinary
verification form and submits its antiforgery-protected POST automatically. GET
requests never consume verification. Without JavaScript, enter the emailed code.

Both methods use the same expiry, five-attempt limit and atomic code consumption.
Resending invalidates previous codes and links. Successful verification redirects
to login without creating a session. No additional token or key dependency is used.

```sh
curl http://127.0.0.1:8080/api/v1/auth/verify-email/resend \
    -H 'Content-Type: application/json' -d '{"email":"joao@example.test"}'
```

Resend returns generic `202` for unknown, verified, ineligible or account-limited
addresses. A new code requires a 60-second cooldown and no more than five
submissions per account per hour, including registration and failed submissions.
Limits are stored in PostgreSQL (`email_send_limits`). Password-reset and
email-change emails use the same cooldown and hourly budget, counted separately
for each kind of email, so one kind never blocks another. A replacement invalidates the old code and resets
its guessing counter. Confirmation of existing codes works during SMTP outages.

Resend hashes a code before acceptance, then performs lookup/submission in bounded
background work with fresh DI scopes. Four workers process at most 100 queued and
running requests combined. Overload returns `503`; SMTP must be configured. Accepted work is best
effort across process shutdown/failure, with a five-second host shutdown budget.
There is no durable delivery queue or automatic retry; pending state allows a
later resend. Expired records are bounded to one per pending account.

## Email

`just infra-up` starts Mailpit on loopback: [inbox](http://localhost:8025), SMTP
`127.0.0.1:1025`. It captures messages locally and its inbox is ephemeral.
The `[smtp]` section is required and cannot be disabled. For Mailpit:

```toml
[smtp]
host = "127.0.0.1"
port = 1025
security = "none"
from = "no-reply@id.example.com"
```

For a real relay use `security = "starttls"` (required STARTTLS, default port 587)
or `"tls"` (implicit TLS, default port 465), with both username/password when
needed. Certificate/hostname validation uses system defaults. Plain SMTP is
restricted to unauthenticated loopback. Connection timeout defaults to five
seconds, read/write socket timeout to ten; a total submission budget also applies.
`max_concurrent_sends` defaults to four; a send waits up to five seconds for a
free slot before it is reported as failed. SMTP settings are always validated at
startup, but startup does not connect to the relay. An SMTP outage does not stop
the server, password login, or verification of an existing code.

Each eligible email submission makes one delivery attempt. There are no SMTP
retries or automatic resubmissions. If delivery fails, the account remains
pending and the user can request a new code after the resend cooldown.

Email subjects and bodies remain in `resources/email/`, embedded into the
application. Templates use `{{issuer}}`, `{{code}}`, and `{{expires_at}}` placeholders.
Edit them and restart/rebuild; there is no template engine or extra project.

## Current account and sessions

Authenticated requests use `Authorization: Bearer <token>`.

- `GET /api/v1/me` returns your profile, private email/verification state,
  current `session_id`, and renewed `expires_at`. Avatar is a public URL or null.
- `GET /api/v1/users/<id>` needs no authentication and returns `id`, `issuer`,
  `username`, `display_name`, `bio`, `avatar` and `profile_version`. Unknown,
  deleted and suspended accounts all return `404 user_not_found`. Responses are
  cacheable for 60 seconds and carry an ETag from `profile_version`.
- `GET /api/v1/me/sessions` returns an array of unexpired sessions with
  `session_id`, `created_at`, `last_activity_at`, `expires_at`, and `current`.
  Secrets and hashes are never returned.
- `DELETE /api/v1/me/sessions/<session_id>` revokes an owned session. Returns
  `204` for absent and foreign IDs too; revoking the current session logs you out.
- `POST /api/v1/auth/logout` revokes the current session and returns `204`.
- `POST /api/v1/auth/logout-all` accepts `{"password":"current password"}`,
  revokes every ID session (including the current one), increments security
  generation, and returns `204`. Incorrect passwords return `401`.

Successful profile reads, session listing/revocation, and avatar uploads extend
session inactivity by 30 days. Expired sessions cannot be renewed. Logout and
revocation share the user-row lock with login and uploads. These operations do
not immediately revoke guild sessions; guild authentication remains planned.

## Profile editing

`PATCH /api/v1/me` accepts `display_name` and `bio`:

```sh
curl -X PATCH http://127.0.0.1:8080/api/v1/me \
    -H 'Authorization: Bearer <token>' \
    -H 'Content-Type: application/json' \
    -d '{"display_name":"João", "bio":"Hello!"}'
```

Omitted or null fields remain unchanged. Display names must contain non-whitespace
text and at most 64 Unicode code points; bios allow up to 300. An empty bio clears
it. Values are preserved without trimming. An empty patch is a successful no-op.
Username changes are not part of this endpoint.

`DELETE /api/v1/me/avatar` clears the avatar reference. Both endpoints return
`200` with `username`, `display_name`, `bio`, `avatar` (URL or null), and
`profile_version`. The version increments once only when public data changes.
Successful requests renew session inactivity, including no-ops. Mutations share
the user-row lock and session recheck used by session management.

Avatar removal does not immediately erase the stored image or cached copies.
Content-addressed files may be shared by multiple accounts; unreferenced files are scheduled for cleanup after 24 hours.

## Passwords and recovery

| Endpoint | Body | Result |
| --- | --- | --- |
| `POST /api/v1/me/password` | `current_password`, `new_password` | `200` with replacement `recovery_code` |
| `POST /api/v1/me/recovery-code/regenerate` | `password` | `200` with replacement `recovery_code` |
| `POST /api/v1/auth/password-reset/request` | `login` (username or email) | Generic `202`; at most one email per minute and five per hour per account |
| `POST /api/v1/auth/password-reset/confirm` | `token`, `new_password` | `200` with replacement `recovery_code` |
| `POST /api/v1/auth/recover` | `username`, `recovery_code`, `new_password` | `200` with replacement `recovery_code` |

The `/me` endpoints require a bearer session. New passwords use the registration
rules (8–1024 Unicode code points). Password changes and recovery atomically
replace the password and recovery code, increment security generation, revoke
all ID sessions, and invalidate outstanding password-reset tokens. Log in again
after success. Recovery-code regeneration alone preserves sessions and password.
Save replacement recovery codes immediately; they are returned once.

Email resets require an active account with a verified email. Requests perform
lookup and a single SMTP submission in bounded background work, keeping account
eligibility out of the accepted response. Reset tokens contain 256 random bits,
are hashed in PostgreSQL, expire after one hour, and are consumed atomically.
A new request replaces the previous token. The email contains a token for native
app entry, with no redirect or browser flow. Templates live in `resources/email/`.
Worker capacity exhaustion returns `503`; acceptance does not guarantee delivery.
No automatic SMTP retries are performed. Configure reset-request abuse limits
at the reverse proxy alongside other authentication limits.

Recovery codes also work for accounts awaiting email verification; recovery does
not verify email. Invalid, expired, or consumed recovery credentials return
`400 invalid_recovery_credential`. Logout-all also invalidates pending reset tokens.
Guild sessions are not immediately revoked by these ID operations.

## Email changes and account deletion

- `POST /api/v1/me/email-change` requires a bearer session and
  `{"email":"new@example.test","password":"current password"}`. Returns `200`
  with `verification_email_sent`, indicating relay acceptance only. The new email
  is reserved for one hour and receives a single-use 256-bit token; the current
  verified address receives a notice. Both submissions are attempted once.
  Requests share the per-account email cooldown and hourly budget (one per minute,
  five per hour); over the limit returns `429 email_rate_limited` and keeps any
  existing pending change.
- `POST /api/v1/auth/email-change/confirm` accepts `{"token":"..."}` and returns
  `204`. The existing address stays active until confirmation. Confirmation
  activates the new address, clears pending registration verification, and
  invalidates old password-reset tokens. Public profile versions and ID sessions
  are unchanged. A new request replaces the previous pending change.
- `DELETE /api/v1/me` requires a bearer session and JSON body
  `{"password":"current password"}`. Returns `204`, clears profile/credentials,
  reserves the username, and revokes sessions, recovery code and pending flows.
  The subject is retained as a deleted tombstone and is never reassigned.

Pending email reservations block registration and other email changes. Expired
reservations may be reclaimed. Conflicts return `409 email_conflict`; expired,
used or invalid confirmation tokens return `400 invalid_email_change`.
Password changes, recovery and logout-all invalidate pending email changes.

Avatar removal, replacement and account deletion schedule blob cleanup after
24 hours. A hosted worker checks every minute in batches of 50, skips shared
files, and retries failures. Publication and cleanup use the same database lock.
Lock records retain only provider-qualified blob references, not account IDs.
Existing cached copies cannot be recalled; old unreferenced avatar files are discovered by the orphan scanner. Account exports are implemented; see Data exports below.

Mail eligibility is rechecked before submission. Mail already in flight or
accepted by SMTP cannot be recalled. Deletion does not remove guild data,
backups or operator logs, or immediately terminate existing guild sessions.

## Username changes

`PATCH /api/v1/me/username` requires a bearer session and JSON body:

```json
{"username":"new_name","password":"current password"}
```

Returns `200` with the public profile. The username uses the same validation and
lowercase normalization as registration. The first rename is available immediately;
subsequent renames require 30 days. Submitting the current normalized name is a
successful no-op, including during cooldown. Actual renames increment the profile
version once, preserve the display name and account ID, and keep sessions valid.
Successful requests renew session inactivity.

Unavailable names return `409 username_conflict`; cooldown returns
`409 username_cooldown`. Reservation and account changes commit together under
serializable isolation. Concurrent conflicts can return retryable `503 service_busy`.

Both rename and deletion reserve the previous username for three calendar months
from the UTC reservation timestamp. Expired names may be reused by registration
or rename, without reassigning the former account's subject. Expired reservation
rows are removed by retention cleanup or lazily when the name is reclaimed. Existing rows follow the same
policy; no schema migration is needed.

## Issuer discovery

`GET /.well-known/binguschat-id` returns the configured canonical `issuer`,
`protocol_version: 1`, registration mode, and public Ed25519 JWKs. The issuer
comes from configuration, never the request Host header. Responses are publicly
cacheable for one hour. Private key data is never included.

Provision an unencrypted Ed25519 PKCS#8 PEM before starting the server. From the
repository root, for a new installation (do not overwrite an existing key):

```sh
mkdir -p id/config/keys
(umask 077; openssl genpkey -algorithm ED25519 -out id/config/keys/id-private.pem)
```

Keep this key private and back it up separately from PostgreSQL. Configure:

```toml
[signing]
private_key = "keys/id-private.pem"
public_keys = []
```

NSec.Cryptography loads the key at startup. Missing, malformed, encrypted, or
non-Ed25519 keys abort startup before database initialization and HTTP serving.
Each file must contain exactly one PEM key, at most 16 KiB. Key files are not
automatically generated or reloaded; restart after configuration changes.

The active public key is derived from the private key. `public_keys` optionally
lists up to seven additional Ed25519 SPKI PEM files (`BEGIN PUBLIC KEY`). These
can publish staged or retired keys without loading their private material.
Duplicate public keys are published once. Each `kid` is the base64url SHA-256
JWK thumbprint, stable across restarts and PEM re-encoding. Published JWKs use
`kty: OKP`, `crv: Ed25519`, `alg: Ed25519`, and `use: sig`.

For rotation, publish the next public key first and restart. Wait at least one
hour before switching `private_key` to the next key; retain the previous public
key in `public_keys` until all its proofs expire, including clock allowance.
Export a public PEM using:

```sh
openssl pkey -in id/config/keys/id-private.pem -pubout -out id/config/keys/id-public.pem
```

Discovery and key loading are implemented. Admission-proof issuance uses jose-jwt with a registered Ed25519 algorithm
adapter backed by NSec. jose-jwt handles JWS encoding; NSec handles key import
and signing. No algorithm fallback is used.

## Guild admission proofs

`POST /api/v1/auth/guild-admission` requires an ID bearer session:

```sh
curl http://127.0.0.1:8080/api/v1/auth/guild-admission \
    -H 'Authorization: Bearer <ID-session-token>' \
    -H 'Content-Type: application/json' \
    -d '{"guild":"https://guild.example","challenge":"<guild-provided-challenge>"}'
```

The challenge must be a canonical unpadded base64url encoding of 32 random bytes
(43 characters), obtained from the guild. The origin must be canonical HTTPS:
lowercase ASCII hostname, no credentials/path/query/fragment/trailing slash,
and no explicit default port 443. No URL is fetched. Guild destination eligibility is controlled by `[guild-admission]`, described below.

Returns `200` with `{"proof":"<compact-JWS>"}` and `Cache-Control: no-store`.
Unverified/activation-pending accounts receive `403 email_verification_required`;
invalid sessions receive `401`, and invalid input receives `422`.

The protected header contains `alg: Ed25519`, the active discovery key's `kid`,
and `typ: binguschat-guild-admission+jwt`. Claims contain `iss`, permanent UUID
`sub`, a single string `aud`, the exact `challenge`, random `jti`, integer Unix
`iat`/`exp` (300 seconds apart), `security_generation`, `profile_version`, and
`profile` (`username`, `display_name`, `bio`, public `avatar` URL or null).
No email, password material, recovery code or session identifiers are included.

Issuance locks the user and rechecks account/session eligibility before signing
and committing session renewal. Revocation prevents later issuance; already
issued proofs remain usable through expiry. The guild must verify signature,
issuer, audience, times and challenge, then consume the challenge atomically.
The ID server cannot verify challenge provenance or consume it for the guild.
Guild-side verification, admission policy and session handling remain planned.

## Data exports

Create an export using your ID bearer session and current password:

```sh
curl http://127.0.0.1:8080/api/v1/me/data-exports \
    -H 'Authorization: Bearer <token>' \
    -H 'Content-Type: application/json' \
    -d '{"password":"current password"}'
```

Returns `202`, a `Location` header, and `id`, `status`, `created_at`,
`completed_at`, and `expires_at`. Repeated requests reuse your unexpired queued,
processing or ready export. Poll `GET /api/v1/me/data-exports/<id>` for status;
when ready, use `GET /api/v1/me/data-exports/<id>?download=true` for a JSON
attachment. Both require an active owned session, renew inactivity and use
`Cache-Control: no-store`. Foreign and missing IDs return the same `404`;
unavailable downloads return `409 export_not_ready`. Expired content cannot be
downloaded even if cleanup has not run yet.

The versioned JSON includes account/profile data, current private email and
verification state, pending email address (if any), session IDs/timestamps, and
`avatar_webp` (base64-encoded normalized image, or null). It excludes all password,
session, recovery, verification and reset credentials/hashes; guild data and
operator logs are not included. Session `current` flags are false because the
background snapshot has no current caller.

PostgreSQL's `data_exports` table stores both the queue and completed bytes.
There are no private export files to reconcile after a crash. Defaults:

- One worker per server; at most two leased jobs across instances.
- At most 100 queued/processing unexpired jobs, enforced in serializable transactions.
- Two-minute leases and a one-minute generation deadline.
- Three attempts total, with a one-minute delay after a processing failure.
- Queue polling and expiry cleanup every five seconds while the worker is idle.
- Pending work expires after 24 hours; finished content expires 24 hours after completion.
- At most 10,000 sessions and 8 MiB of JSON per export; excess fails rather than silently truncating data.

Lease claims are conditional, and only the owning lease can publish or retry.
Generation holds the user and job locks in the same order as deletion. The JSON
is committed atomically with ready status. A crash before commit leaves the job
recoverable after lease expiry; committed exports survive restarts. A final
abandoned attempt becomes failed. Expiry cleanup deletes rows and content;
account deletion deletes all owned jobs/content in its transaction. An already
started download cannot be recalled.

Multiple instances must share access to the configured avatar blob storage.
Generation failures expose only `failed` status, with exception types logged
server-side. No credential values or export contents are logged. The migration
is applied automatically at startup.

## Guild destination policy

```toml
[guild-admission]
enabled = true
mode = "allowlist"
allowed_guilds = ["https://guild.example", "https://events.example:8443"]
blocked_guilds = ["https://blocked.example"]
```

The default is `enabled = true`, `mode = "open"`, with empty lists. Existing
configs without this section keep that behavior. The sample includes the section
explicitly. Set `enabled = false` to stop all admission-proof issuance.

- `open` permits any canonical guild origin except those blocked.
- `allowlist` permits only listed origins; an empty allowlist denies all.
- Blocked origins always win, even if also allowed.
- Matching is exact and ordinal, including a non-default port. There are no
  wildcards, subdomain inheritance, redirects or DNS requests.

All configured origins use the same strict validation as the admission endpoint:
canonical HTTPS, lowercase ASCII host, no path/trailing slash, credentials, query,
fragment or explicit port 443. Each list permits at most 1000 entries. Unknown
settings, invalid modes and malformed origins fail configuration validation.

Denied requests return `403 guild_destination_denied`, without issuing a proof
or extending session inactivity. Valid authentication and verified email remain
required. Restart to apply policy changes. Existing proofs remain valid until
their five-minute expiry; this policy does not revoke established guild sessions.
The policy is local to this ID server and is not advertised in public discovery.

## Retention cleanup

```toml
[retention]
enabled = true
interval_seconds = 300
batch_size = 100
abandoned_unverified_days = 30
```

These defaults also apply to existing configurations. The general retention
worker runs on startup and then waits `interval_seconds` between passes. Each
resource gets at most `batch_size` candidates per pass:

| Resource | Eligible for cleanup |
| --- | --- |
| ID sessions | Inactivity expiry passed |
| Password reset tokens | Expiry passed |
| Pending email changes | Expiry passed; current email is preserved |
| Email verification records | Code expired |
| Email send limits | Cooldown passed and hourly budget window ended |
| Invitations | Expired, revoked, or no remaining uses |
| Username reservations | Three calendar months after reservation |
| Abandoned accounts | Active, activation pending, unverified, created and last updated at least the configured number of days ago, with no live ID session or unexpired verification code |

Abandoned accounts follow the same transactional deletion path as user-requested
deletion: private/public fields and credentials are removed, exports and pending
flows are deleted, the username is reserved for three months, and avatar cleanup
is scheduled. Permanent subject tombstones remain. A pending account with a live
session or unexpired verification code is not abandoned; updates to the account also restart the inactivity wait.

Cleanup rechecks eligibility when deleting rather than trusting an earlier scan.
Username cleanup and abandoned-account deletion use serializable transactions;
account deletion locks and rechecks the user. Multiple instances can run workers:
contention is retried on a later pass. Each account uses a fresh scope/transaction.
Failures log resource names and exception types, without account identifiers or
credentials. Each resource is isolated so a failure does not block the others.
No in-memory progress is required; restarts resume from remaining database rows.

`enabled = false` disables this general worker. Avatar cleanup and durable export
workers retain their existing independent lifecycles; export cleanup also uses
`batch_size`. Authentication and token checks enforce expiry even while retention
is disabled or delayed. Interval range is 10–86400 seconds, batch size 1–1000, and
abandoned-account age 1–3650 days. Restart after changing settings.

This does not erase backups/logs or remove permanent subject tombstones or blob
lock records. A separate orphan scanner handles recognized filesystem avatars. Existing
avatar reference cleanup and private export expiry continue to handle their own
artifacts. The new migration adds indexes for retention scans.

## Filesystem orphan scanning

```toml
[blob-scan]
enabled = true
interval_seconds = 30
batch_size = 200
grace_hours = 24
```

A separate worker scans the filesystem avatar pool. Existing configurations use
these defaults. It recognizes the exact `aa/bb/<sha256>.webp` layout and temporary
files named `.<sha256>.webp.<random-id>.tmp` written by this version. It skips
symbolic links, unknown files, extra directory layouts, and legacy anonymous
`.random-id.tmp` files. Other pools are not scanned until their ownership rules
are implemented. The configured root remains writable only by trusted processes.

A pass inspects at most `batch_size` filesystem entries/shard boundaries, with
streaming enumeration rather than loading all paths. Progress through the 65,536
hash shards is checkpointed in PostgreSQL's `blob_scan_progress` table. A lease
coordinates replicas; it lasts `interval_seconds + 120` seconds and is renewed
per pass. After a crash, a new worker resumes after lease expiry and replays the
current shard. Files added during enumeration are found on a subsequent full
cycle. Large shards take multiple passes; frequent restarts replay that shard.
All replicas must share the same blob root/database.

Files must be at least `grace_hours` old by last modification time. The worker
locks the destination's existing publication row and rechecks age. Recognized
abandoned temporary files can then be removed safely. Unreferenced final files
are added to the durable cleanup queue; existing later deletion deadlines are
preserved. The deletion worker rechecks references again before removing them.
Committed referenced files are preserved, even when shared by multiple accounts.
Failed inspections are retried on later scans. Missing storage is treated as
empty and is never created by scanning.

The scanner is independent of general retention and scheduled blob cleanup.
Disable with `enabled = false`; configuration changes require a restart.
Validation ranges: interval 10–86400 seconds, batch 1–1000, grace 1–8760 hours.
The grace period and a full scan cycle can delay deletion. Backups, unknown files,
legacy temporary files and empty directories are not deleted automatically.

## Local administration (`ctl`)

Use the same installed binary:

```sh
binguschat-id ctl status
binguschat-id ctl users list
binguschat-id ctl users list --after <last-subject-id>
binguschat-id ctl users show <subject-id>
binguschat-id ctl users suspend <subject-id>
binguschat-id ctl users unsuspend <subject-id>
binguschat-id ctl sessions revoke-all <subject-id>
binguschat-id ctl invites list
binguschat-id ctl invites create --uses 5 --expires-in-days 7
binguschat-id ctl invites revoke <invite-id>
```

During development: `dotnet run --project id -- ctl status`. The `ctl` path only
starts an HTTP client, without loading signing keys, running migrations or workers,
or accessing PostgreSQL directly. Output is JSON (or `OK` for empty responses).
Exit codes: 0 success/help, 1 request/connection failure, 2 invalid CLI usage.
User/invite lists contain at most 100 records; use `--after` to paginate.
Invite codes are returned once at creation; listing never exposes codes/hashes.

```toml
[administration]
enabled = true
fallback_port = 9841
# directory = "/run/binguschat-id/control"
```

By default, control files live under `$XDG_RUNTIME_DIR/binguschat-id/control`
when that environment variable is absolute, otherwise under the current user's
local application-data directory (`~/.local/share/binguschat-id/control` on
standard Linux setups). The socket is `control.sock`; `endpoint` records the
selected transport and `token` contains a random credential. The Unix directory
has mode 0700 and token/endpoint/socket have mode 0600. Existing directory
symlinks are rejected. Windows uses the current user's application-data directory
and its inherited access controls; protect any custom directory accordingly.

Run `ctl` as the server's OS user, or root with access to its configured control
directory. For custom server configuration, use
`binguschat-id ctl --config /path/id.toml status`; this loads that TOML to locate
the control directory/port, but does not start the server. Relative custom paths
resolve against the TOML file. The first operator needs no chat account or
bootstrap token: the client reads the private local credential automatically.

The admin listener is a separate ASP.NET Core host in the same process. It serves
only `AdminController`; that controller is excluded from the public server's
route table. Normal account controllers are absent from the admin listener.
The listener prefers a Unix socket, automatically falling back to IPv4 loopback
TCP (`127.0.0.1:<fallback_port>`) if sockets cannot be bound. It never binds the
admin TCP listener to an external address and does not accept listener overrides
from appsettings/environment. A second server cannot use the same control
directory concurrently. Do not expose/proxy this listener or its credential files.

Both transports require the private credential in `X-Id-Control`. TCP additionally
checks the actual peer is loopback; forwarded-address headers are ignored. Host
must be `localhost` with the selected port, and any Origin header must exactly
match that localhost origin. Native `ctl` requests omit Origin. Cookies, CORS,
redirect following, DNS resolution and HTTP proxies are not used by the client.
Loopback/Origin checks are additional barriers, not a replacement for credentials.
Credentials rotate on server startup and are removed on orderly shutdown;
endpoint discovery is published only after the listener starts. Socket files left
by a crash are replaced after acquiring the private server lock.

Suspension blocks ID authentication and proof issuance, revokes ID sessions and
pending flows/exports, and increments security generation. Unsuspension preserves
verification state and does not resurrect sessions or credentials. Explicit
session revocation also increments generation and clears pending credentials.
Deleted accounts cannot be reactivated. Mutations lock the user and commit
atomically with revocation. Local operator mutations log action and subject or
invite ID, never credentials. Existing guild sessions remain subject to their
own revalidation deadlines.

For Docker, execute `ctl` inside the running container as the service user, e.g.
`docker exec --user <service-user> <container> /app/binguschat-id ctl status`.
No admin port needs publishing. Processes using different runtime directories
must pass the same configured directory. Disable local administration explicitly
with `enabled = false`.

## Browser account UI

The server now serves an optional Razor Pages website at `/`, alongside the
unchanged native JSON API. Pages live in `src/Pages/`, shared page/authentication
helpers in `src/Web/`, and static CSS/JavaScript in `wwwroot/`. There is no frontend
build pipeline. Semantic HTML, ordinary POST forms,
labels, fieldsets and tables provide the UI. Profile and Security share a compact
sidebar layout with 4px gaps. Profile separates General and Avatar; Security has
password, email, recovery, session and account-deletion tabs. Exports use grouped
panels, and session actions stay beside their session information.

Sensitive actions use small, non-modal popovers anchored to the submit button,
with confirm/cancel controls and keyboard dismissal. They use native HTML Popover
support and shared vanilla JavaScript, without blocking the page. Without JS or
Popover support, ordinary forms submit directly. Password confirmation and
antiforgery checks remain enforced on the server; extra confirmation checkboxes
are not required. There are no toasts or inline application scripts.

```toml
[web]
enabled = true
key_directory = "../data/web-keys"
```

The public `/privacy` page combines the built-in data-handling explanation with
the `[privacy]` section in `config/sample-id.toml`. Before opening a public server,
fill in `operator_name`, `contact_email`, `legal_basis`, `service_providers`,
`log_retention`, `backup_retention`, and `international_transfers`. Describe the
actual purposes and legal grounds, provider roles, processing locations and
transfer safeguards, and log/backup retention periods or criteria. Use
`additional_information` for any applicable DPO/representative contacts, legal
obligations, automated decision-making, or other instance-specific processing.
Optional `operator_url` and `policy_url` add HTTPS links. The contact email also
appears in the footer. These are public values; do not put credentials here.

All operator text is rendered as escaped plain text, without Markdown or HTML,
and appears as written in both UI languages. The built-in explanation is
translated into English and Brazilian Portuguese and reflects whether retention
cleanup is enabled and its configured abandoned-account age. Missing operator
information is marked on the page; existing configurations still start. Populating
the fields only removes the missing-information notice, and does not verify legal
compliance. Operators must keep the notice consistent with their deployment.

Use HTTPS in deployment. The development launch profile sets
`ASPNETCORE_ENVIRONMENT=Development` for `dotnet run` and `dotnet watch`.
For local HTTP prototyping:

```sh
dotnet run --project id
```

Visit `http://127.0.0.1:8080/`. Routes cover registration, login, email verification,
password reset, recovery-code recovery, email-change confirmation, account overview,
profile/username editing, avatar editing at `/account/profile/avatar`, password/email changes, recovery-code regeneration,
session management, exports, logout and account deletion. Actions use existing
domain services and FluentValidation validators. Success uses ordinary navigation
and in-page messages. Recovery codes appear once in the current no-store response;
they are not put in URLs, TempData or browser storage.

Browser authentication uses a separate ASP.NET protected HttpOnly, SameSite=Lax
cookie bound to the existing PostgreSQL ID session. Cookie names and Data
Protection purposes are isolated by issuer; production cookies use the `__Host-`
prefix. Each authenticated page
request rechecks active state/expiry and renews inactivity. Cookies slide without
an absolute deadline. Revocation/suspension invalidates browser access. Native
API endpoints continue accepting only bearer credentials, not ambient browser
cookies. All state-changing page handlers require ASP.NET antiforgery tokens,
including login and registration. Password inputs are never repopulated.
Production cookies require HTTPS; only Development permits plain HTTP cookies.

Data Protection keys persist in `key_directory`, resolved relative to the TOML
file. Keep this directory private, persistent, backed up and shared by replicas.
The server creates it with Unix mode 0700. On non-Windows deployments the key
files rely on filesystem/deployment protection at rest; use encrypted storage
where required. Windows custom directories require appropriate private ACLs.
These keys protect browser/antiforgery/TempData cookies and are unrelated to the
Ed25519 issuer signing keys. Losing them invalidates browser cookies, while native
sessions and issuer signing identity remain separate.

Avatar editing uses locally vendored Cropper.js 2.3.1 (MIT), with its bundled
internal widget styling. The shared stylesheet handles the surrounding form.
The editor crops to a square and exports 500×500 PNG with canvas
smoothing disabled; the existing server validation and lossless WebP normalization
remain authoritative. Plain form upload still works without JS for already-square
images. The script never reads the session credential. The HTML content security
policy allows local scripts and permits inline styles for Cropper.js support;
no CDN, external script, frame, or object is needed.

The local admin host does not map browser pages or static assets. Disabling
`web.enabled` removes page/static routes, leaving native APIs and `ctl` intact.

The launch profile is a local tooling setting; running the published executable
or using `--no-launch-profile` retains the normal Production default. Kestrel
only listens on plain HTTP and the issuer must be HTTPS, so outside Development
the server treats every request as HTTPS, as if it came through a TLS-terminating
reverse proxy. `X-Forwarded-*` headers are ignored, so no trusted-proxy list is
needed. Cookies are always `Secure`, so browsers that reach the listener
directly over plain HTTP cannot sign in.

## Integration tests

Run `just id test`, or:

```sh
dotnet run --project id -p:IntegrationTests=true --no-launch-profile
```

Tests stay in this project under `src/Tests/` but are compiled only for the test
build. Its `TestProgram.Main` starts the actual application with TestServer,
in-memory SQLite, captured mail, and in-memory blobs/signing/browser keys.
There is no test TOML configuration, SMTP server, PostgreSQL dependency or
listening network port. Password hashing, signing, validation, routing and Razor
forms run normally. Tests include full host restarts with preserved external state.

Normal publishing excludes test code and test packages entirely. Test restore
and build outputs live in separate `obj/integration/` and `bin/integration/` paths.
See `src/Tests/README.md` for coverage and SQLite/provider limitations. SQLite
business tests do not replace PostgreSQL migration/locking or real filesystem,
SMTP, local-control transport and browser-JavaScript tests.

## UI translations

All application-authored website text lives in `resources/i18n/en.json`, including
page titles, labels, hints, validation errors, notifications, accessibility labels
and JavaScript messages. Account/profile content remains user data. Native browser
controls and dialogs use the browser's own language.

To add a language, copy the English map to a culture-named file such as
`resources/i18n/pt-BR.json` and translate its values. Keep keys and numbered
placeholders (`{0}`, `{1}`) intact. Rebuild/restart to load it. ASP.NET request
localization discovers the available maps and selects the request language, with
parent-culture and English fallbacks. The document's language and direction follow
the selected UI culture.

Razor uses `UiMessages.Get` for text and `UiMessages.Format` for parameterized
sentences. Values are HTML-encoded; translation values are plain text, not HTML.
Scripts receive their localized text through encoded `data-*` attributes. Flash
notifications store message keys and resolve them on the destination request.
