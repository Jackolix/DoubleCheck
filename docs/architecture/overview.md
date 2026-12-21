# Architecture overview

```mermaid
flowchart TB
  subgraph Windows machine
    CP[Credential provider<br/>LogonUI, SYSTEM]
    RUI[RegisterUI<br/>user session, before the desktop]
    REG[(HKLM\SOFTWARE\DoubleCheck\2FA)]
    OFF[(Offline secrets<br/>TPM / DPAPI)]
    CP --- REG
    RUI --- REG
    CP --- OFF
  end
  subgraph DoubleCheck server
    API[REST API /api/v1]
    WEB[Web console<br/>embedded SPA]
    JOBS[Jobs: directory sync, cleanup,<br/>check for new versions]
    DB[(SQLite or PostgreSQL)]
    API --- DB
    JOBS --- DB
  end
  CP -- "client API, machine credential" --> API
  RUI -- "client API, machine credential" --> API
  Admin((Administrator)) --> WEB --> API
  JOBS -- LDAPS / Graph --> DIR[(AD / Entra ID)]
  JOBS -- "latest release, once a day" --> GH[(GitHub)]
```

## Server

One Go binary (`server/`) with these parts:

| Package | Role |
|---|---|
| `cmd/doublecheck` | Command line, HTTP server, Windows service wrapper |
| `internal/api` | Types and server interfaces generated from `api/openapi.yaml` |
| `internal/httpapi` | HTTP handlers, request validation against the OpenAPI schema, authentication, rate limits |
| `internal/app` | Business logic; every operation takes a tenant |
| `internal/store` | SQL for SQLite and PostgreSQL, embedded migrations |
| `internal/secrets` | Envelope encryption (master key → tenant key → secret columns) |
| `internal/otp` | TOTP, HOTP, Yubico OTP, QR codes |
| `internal/directory` | LDAP and Microsoft Graph clients |
| `internal/web` | The built web console, embedded with `go:embed` |

The server keeps no state in memory that matters across requests: sessions,
lockouts, tokens and job progress are in the database. Several replicas can
serve one database; background jobs and migrations coordinate through
PostgreSQL advisory locks. See [ADR 0001](../adr/0001-server-architecture.md)
for the reasoning.

### Tenancy

Every row belongs to a tenant, and every store function takes a tenant ID. A
request gets its tenant from:

- **Console:** the tenant the administrator's session has open. In multi mode
  accounts belong to the platform and may open the tenants they were given
  (platform administrators: all of them); the session remembers which one is
  open, and the server checks the access again on every request.
- **Windows client:** the machine credential `dcm_<machine id>_<secret>`,
  issued at registration. The enrollment token used for registration decides
  the tenant.

In single mode there is exactly one tenant and the console never mentions it.

### Authentication

Each operation in `api/openapi.yaml` declares who may call it
(`adminSession`, `platformSession`, `machineToken`, or public). One middleware
reads that declaration and enforces it. There is no path-based allow list.

- Console sessions: random 256-bit tokens in an `HttpOnly`, `SameSite=Strict`
  cookie, stored hashed; 12 hours idle, 7 days maximum. State-changing requests
  must also send `X-Requested-With: doublecheck`.
- Machine credentials: 256-bit random secrets, stored as SHA-256 hashes.

## Web console

React, TypeScript, Tailwind CSS and shadcn/ui in `web/`. The API client is
generated from the OpenAPI file (`openapi-typescript` + `openapi-fetch`), so a
changed API breaks the build instead of the running console. The build output
goes to `server/internal/web/dist` and is compiled into the server binary.

## Windows client

See [Windows client internals](windows-client.md).

## Sign-in flow

```mermaid
sequenceDiagram
  participant U as User
  participant CP as Credential provider
  participant S as Server
  participant R as RegisterUI
  U->>CP: Username + password
  CP->>CP: LogonUser (Windows checks the password)
  CP->>S: POST /client/users/status
  alt has a second factor
    S-->>CP: primary factor, seamless YubiKey?, offline allowed?
    U->>CP: code (or YubiKey read automatically)
    CP->>S: POST /client/auth/verify (request_offline_secret?)
    S-->>CP: success (+ offline secret)
    CP->>CP: seal secret with TPM
  else needs enrollment
    S-->>CP: require_setup, can_enroll
    CP-->>U: sign-in continues
    U->>R: RegisterUI starts before the desktop
    R->>S: POST /client/enroll/otp or /yubikey-otp
    R->>S: POST /client/enroll/verify
  end
  CP-->>U: Windows desktop
```

## Data model

| Table | Contents |
|---|---|
| `tenants` | Tenant, its encrypted data key, its settings (JSON) |
| `admins`, `sessions` | Console accounts and sessions |
| `users` | Windows accounts, lockout state, one-time enrollment codes (hashed) |
| `mfa_methods` | Second factors: encrypted secret, counters and last time step for replay protection |
| `machines`, `enrollment_tokens` | Registered clients and the tokens that register them |
| `enrollment_prompts` | When an account without a second factor was first asked to enroll, for the limit on putting it off |
| `offline_grants` | Which machine holds which user's offline secret |
| `recovery_codes` | One-time recovery code of each machine (encrypted) |
| `audit_events` | Activity log |
| `directory_configs`, `directory_runs` | Directory sync settings (encrypted secret) and history |
