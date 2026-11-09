# Integration tests

Run from the repository root:

```sh
just id-test
```

Or directly:

```sh
dotnet run --project id -p:IntegrationTests=true --no-launch-profile
```

The same project has a separate test entry point in `TestProgram.cs`. It starts
the real application through `Program.CreateApplication`, then runs xUnit.
No PostgreSQL, Docker, SMTP server, local config, signing-key files, or listening
HTTP ports are needed.

## Infrastructure

- ASP.NET Core TestServer executes real routing, JSON binding, FluentValidation,
  authentication, authorization, Razor handlers, and antiforgery protection.
- A named in-memory SQLite database is kept alive by the test entry point. Each
  DbContext gets its own connection. EF `EnsureCreated` uses the real entity model;
  PostgreSQL migrations are intentionally not run.
- SQLite-only context conventions map UTC `DateTimeOffset` values to ticks. The
  test query evaluator parameterizes `UtcNow`, and the transaction interceptor
  maps ReadCommitted requests to SQLite's stronger Serializable isolation.
  Business queries are not mocked or evaluated on the client.
- `MemoryBlobStorage` stores independent byte arrays and supports injected read
  failures. `MemoryEmailService` captures verification/reset/change messages and
  can reject delivery. No SMTP connection is opened.
- Ed25519 keys and ASP.NET Data Protection keys live in memory. Password hashing,
  token generation, signature generation, and image processing are real.
- The actual mail-queue consumers run. Timer-driven maintenance/export workers
  are invoked explicitly through fresh scopes so tests do not wait minutes or
  hours. Expiry cases seed timestamps rather than sleeping through deadlines.

The host can be disposed and restarted while SQLite, mock storage/mail, and key
material remain alive. This exercises recovery from durable job state and browser
session continuity across complete service-provider rebuilds. Tests are serial
because policy settings and restart operations deliberately affect the shared host.

## Coverage

Tests cover account activation/login, password-length boundaries, generic errors,
verification attempt limits and resend rotation, profiles, username reservations,
owned sessions/logout-all, password recovery and email changes, deletion,
registration policies/invite consumption, discovery and independently verified
proof signatures, destination policy, suspension, image normalization/ETags/shared
cleanup, export ownership/expiry/retry/stale leases/restarts/deletion, retention,
and HTML forms/cookies/CSRF in Development and Production.

These are business-logic/HTTP integration tests. They do **not** establish
PostgreSQL migration or locking correctness, actual SMTP/TLS behavior, Unix socket
permissions, filesystem orphan traversal, Kestrel transport limits, or JavaScript
browser interaction. Those require separate infrastructure/browser tests.

## Build isolation

`IntegrationTests=true` opts in to the test sources and package references.
Normal builds and publishing exclude this directory and all SQLite, TestHost,
and xUnit dependencies. Test builds use `obj/integration/` and `bin/integration/`
so restoring or running tests does not contaminate production output. The TOML
configuration has no test mode or database-provider switch.
