# ADR 0001: Server architecture for single- and multi-tenant deployments

- **Status:** Accepted
- **Date:** 2026-09-25
- **Replaces:** the `go-backend/` + `frontend/` + nginx/supervisor "all-in-one" image

## Context

DoubleCheck must run in three shapes:

| | Windows Server | Docker, single tenant | Cloud, multi-tenant |
|---|---|---|---|
| Runs as | Windows service | one container | N containers behind a load balancer |
| Database | SQLite (default) or PostgreSQL | SQLite on a volume, or PostgreSQL | PostgreSQL (required) |
| Tenants | one, implicit | one, implicit | many |
| TLS | built-in (cert files) or reverse proxy | built-in or reverse proxy | ingress / load balancer |

The previous server could not do this. It had no tenant isolation, stored TOTP
secrets in plaintext, decided authentication by substring-matching URL paths,
duplicated its schema in code, wrote 8,640 rows per user per login for the
offline cache, ran background jobs in every process, and had no tests. Its
frontend baked deployment mode into the build, so one image could not serve
both modes.

## Decision

### One binary, embedded UI

`doublecheck` is a single Go binary that serves the REST API and the admin SPA
(built into the binary with `go:embed`). No nginx, no supervisor, one port,
one process. The binary is stateless: all state lives in the database, so the
cloud deployment scales by adding replicas.

### Two database dialects

- **SQLite** (pure-Go `modernc.org/sqlite`, no cgo) is the default for
  single-tenant installs: no database server to run or back up separately.
- **PostgreSQL** (`pgx`) is required for multi-tenant mode and recommended for
  larger on-prem installs.
- Schema changes are versioned migrations (`goose`), one directory per dialect,
  embedded in the binary and applied at startup.
- Queries stay portable: `?` placeholders rebound per driver, no database-side
  time functions (the server passes UTC times), case-insensitive lookups via
  normalised columns instead of `ILIKE`.
- CI runs the store test suite against both dialects.

### Tenancy

- A `tenants` table; every tenant-owned row carries `tenant_id NOT NULL`, and
  every store method takes the tenant ID. There is no query path without one.
- **Single mode:** one tenant (`default`) is created at startup; the UI never
  shows tenant concepts.
- **Multi mode:** tenants are created by platform admins. Platform admins live
  in a reserved `platform` tenant and only see the platform API.
- **Resolving the tenant:**
  - Admin UI/API: from the session. At login, from the host subdomain
    (`{slug}.{DOUBLECHECK_BASE_DOMAIN}`) or an explicit tenant field.
  - Windows clients: from the enrollment token at registration; afterwards from
    the machine credential. Every client uses the same `SERVER_ENDPOINT`.

### API contract

`api/openapi.yaml` is the single source of truth. Go server interfaces and
types are generated with `oapi-codegen`; the web client is generated with
`openapi-typescript`. Each operation declares its security scheme
(`adminSession`, `platformSession`, `machineToken`, or none), and one
middleware enforces it — no path matching.

### Authentication

- **Admins:** email + password (bcrypt), optional TOTP for the admin account.
  Sessions are random tokens stored hashed in the database and sent as an
  `HttpOnly; SameSite=Strict` cookie. Mutating requests also require an
  `X-Requested-With` header as CSRF defence.
- **Machines:** registration returns a credential `dcm_<machineID>_<secret>`.
  The server stores `SHA-256(secret)` and identifies machine and tenant from the
  token alone. Registration needs an enrollment token, except in single mode
  when the admin explicitly enables automatic registration.

### Secrets at rest

Envelope encryption with AES-256-GCM. A 32-byte master key comes from
`DOUBLECHECK_MASTER_KEY` / `DOUBLECHECK_MASTER_KEY_FILE` (single mode generates
`master.key` in the data directory on first start). Each tenant has its own
data key, stored encrypted by the master key. Secret columns (TOTP/HOTP seeds,
YubiKey AES keys, directory bind passwords/client secrets) are encrypted with
the tenant data key; the row identity is bound in as additional data, so a
ciphertext cannot be copied to another row or tenant.

### OTP verification

- TOTP (RFC 6238) with ±1 step skew and **replay protection** (the last accepted
  time step is stored per method).
- HOTP (RFC 4226) with a look-ahead window of 10; counter advanced on success.
- YubiKey OTP (Yubico AES mode) with usage/session counter replay checks.
- Per-user lockout after N failures (tenant policy), plus in-process rate
  limits per IP and per machine.
- **Self-enrollment at the Windows login** is allowed only while the user has
  no active method (or with a one-time enrollment code issued by an admin).
  Adding a second method from a workstation requires an admin.

### Offline login

The pre-hashed code cache is dropped: 6-digit codes hash into a space of 10⁶
and cost 8,640 rows per login. Instead, when tenant policy allows offline login
for a user, a successful online verification returns that method's TOTP seed.
The client seals it with a TPM-backed key (DPAPI fallback when no TPM is
present) and verifies codes locally while the server is unreachable. The
server records an **offline grant** per user/machine so admins can see and
revoke them; revocation takes effect the next time the machine is online.

### Background jobs

Directory sync and cleanup run in-process on a ticker. In PostgreSQL
deployments each job run takes a `pg_try_advisory_lock` for (job, tenant), so
with N replicas each job runs exactly once. SQLite deployments are single
instance and skip the lock.

### No Redis

Nothing needs it: sessions live in the database, rate limits are per process,
jobs coordinate through PostgreSQL. Revisit only if a measured need appears.

### Directory sync

Per-tenant configuration for Entra ID (Microsoft Graph, client credentials)
or on-prem Active Directory (LDAP/LDAPS). A cloud instance usually cannot
reach an on-prem domain controller; in multi mode Entra ID is the supported
provider, and an outbound sync agent for on-prem AD is future work.

### Frontend

React + Vite + TypeScript, Tailwind CSS + shadcn/ui, TanStack Query,
generated API client. Deployment mode and feature switches come from
`GET /api/v1/meta` at runtime, so the same build serves every mode. The
marketing landing page is not part of the admin app.

## Consequences

- Single-tenant install is one file (`doublecheck.exe` as a Windows service)
  or one container with a volume.
- The Windows client, RegisterUI and the server change API together
  (clean break; nothing was deployed that needs a migration).
- Two SQL dialects cost a second migration set and a second CI job.
- Offline login trusts the endpoint's TPM. A machine without TPM falls back
  to DPAPI, which an administrator on that machine can decrypt; tenant policy
  can require TPM for offline login.
