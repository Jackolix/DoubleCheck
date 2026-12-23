# Configuration

The server reads `DOUBLECHECK_*` environment variables. It also reads a file
with the same `KEY=value` lines: `<data dir>/doublecheck.env`, or the file
named by `DOUBLECHECK_CONFIG`. Environment variables win over the file.
Invalid settings stop the server with a list of all problems.

## Settings

| Variable | Default | Meaning |
|---|---|---|
| `DOUBLECHECK_MODE` | `single` | `single` (one tenant) or `multi` (tenants, requires PostgreSQL; [experimental](../deployment/cloud.md)) |
| `DOUBLECHECK_DATA_DIR` | `%ProgramData%\DoubleCheck` on Windows, `./data` elsewhere, `/data` in the container | Database (SQLite), master key, setup token, service logs |
| `DOUBLECHECK_DATABASE_URL` | `sqlite://<data dir>/doublecheck.db` | `sqlite:///path/file.db`, `sqlite://C:/path/file.db` or `postgres://user:pass@host:5432/db?sslmode=require` |
| `DOUBLECHECK_LISTEN` | `:8080` | Listen address |
| `DOUBLECHECK_TLS_CERT` | | PEM certificate (chain) file; enables HTTPS together with `_KEY` |
| `DOUBLECHECK_TLS_KEY` | | PEM private key file |
| `DOUBLECHECK_PUBLIC_URL` | | How browsers reach the server, e.g. `https://2fa.example.com`. `https://` turns on secure cookies. Needed for [Microsoft MFA on the phone](../guides/microsoft-mfa.md#sign-in-on-the-phone). |
| `DOUBLECHECK_BASE_DOMAIN` | | Multi mode, optional: tenants can also be opened at `<short name>.<base domain>` |
| `DOUBLECHECK_TRUSTED_PROXIES` | | Comma-separated IPs/CIDRs whose `X-Forwarded-For` and `X-Forwarded-Host` are trusted |
| `DOUBLECHECK_MASTER_KEY` | | Base64 32-byte master key (`doublecheck keygen`) |
| `DOUBLECHECK_MASTER_KEY_FILE` | | File containing the master key (e.g. a Docker/Kubernetes secret) |
| `DOUBLECHECK_ISSUER` | `DoubleCheck` | Name shown in authenticator apps |
| `DOUBLECHECK_AUDIT_RETENTION_DAYS` | `365` | Activity is deleted after this many days (0 = keep forever) |
| `DOUBLECHECK_LOG_LEVEL` | `info` | `debug`, `info`, `warn`, `error` |
| `DOUBLECHECK_LOG_FORMAT` | `text` | `text` or `json` |
| `DOUBLECHECK_BOOTSTRAP_ADMIN_EMAIL` | | Create the first administrator on start instead of using the setup page |
| `DOUBLECHECK_BOOTSTRAP_ADMIN_PASSWORD` | | Its password (at least 12 characters) |
| `DOUBLECHECK_CONFIG` | `<data dir>/doublecheck.env` | Settings file |

## Master key

- **Single mode:** if neither `DOUBLECHECK_MASTER_KEY` nor `_FILE` is set, the
  server creates `<data dir>/master.key` on first start and logs a warning to
  back it up.
- **Multi mode:** the key must be given; the server refuses to generate one,
  because a key created inside a container would be lost with it.

## TLS

Either terminate TLS in front of the server (reverse proxy, load balancer,
ingress) and set `DOUBLECHECK_PUBLIC_URL` to the `https://` address and
`DOUBLECHECK_TRUSTED_PROXIES` to the proxy's address, or give the server a
certificate with `DOUBLECHECK_TLS_CERT` and `DOUBLECHECK_TLS_KEY`. The Windows
client must trust the certificate. [HTTPS and certificates](../deployment/https.md)
shows the ways step by step.

## Tenant settings

Who needs a second factor, allowed factor types, unlocking and offline sign-in
are set per tenant in the console under **Policies**; local accounts, lockouts,
and enrollment under **Settings**. None of it is in the
server configuration.
