# Cloud (multi-tenant)

> [!WARNING]
> Multi-tenant hosting is experimental. It is not tested enough yet to run it
> for customers in production. For one organization, use
> [Windows Server](windows-server.md) or [Docker](docker.md).

In multi mode one deployment serves many organizations ("tenants"). Each
tenant has its own users, machines, settings, directory sync, audit log and
administrators, and its own data encryption key.

```mermaid
flowchart LR
    subgraph Customers
      A[acme laptops] --> LB
      B[globex laptops] --> LB
      AA[acme admins<br/>acme.2fa.example.com] --> LB
    end
    LB[Load balancer / TLS] --> R1[doublecheck]
    LB --> R2[doublecheck]
    LB --> R3[doublecheck]
    R1 & R2 & R3 --> PG[(PostgreSQL)]
```

## How it scales

- The replicas are **stateless**: sessions, rate-limit-relevant state (lockouts)
  and job state live in PostgreSQL. Add replicas to handle more sign-ins.
- Background jobs (directory sync, cleanup) take a PostgreSQL advisory lock,
  so each runs once per interval no matter how many replicas run.
- Migrations take a lock too; replicas can start at the same time.
- Per-IP rate limits are kept in each replica's memory. They protect against
  brute force per replica; account lockouts are enforced in the database and
  hold across replicas.

## Requirements

- PostgreSQL 14 or later
- A DNS zone where `*.2fa.example.com` and `2fa.example.com` point at the load balancer
- TLS for those names (a wildcard certificate, or on-demand certificates)
- A secret store for `DOUBLECHECK_MASTER_KEY`

## Run it

[`deploy/docker-compose.cloud.yml`](../../deploy/docker-compose.cloud.yml)
with Caddy as the TLS proxy:

```bash
export DOMAIN=2fa.example.com
export DB_PASSWORD=$(openssl rand -base64 24)
export DOUBLECHECK_MASTER_KEY=$(docker run --rm ghcr.io/jackolix/doublecheck keygen)
docker compose -f deploy/docker-compose.cloud.yml up -d --scale doublecheck=3
docker compose -f deploy/docker-compose.cloud.yml logs doublecheck | grep "setup token"
```

On Kubernetes or another orchestrator, run the same image with the same
environment as a Deployment with 2+ replicas, readiness probe `/readyz` and
liveness probe `/healthz`.

Required settings:

| Setting | Value |
|---|---|
| `DOUBLECHECK_MODE` | `multi` |
| `DOUBLECHECK_DATABASE_URL` | `postgres://...` |
| `DOUBLECHECK_MASTER_KEY` or `_FILE` | from your secret store; never generated automatically in multi mode |
| `DOUBLECHECK_BASE_DOMAIN` | `2fa.example.com` (tenants are `<slug>.2fa.example.com`) |
| `DOUBLECHECK_PUBLIC_URL` | `https://2fa.example.com` |
| `DOUBLECHECK_TRUSTED_PROXIES` | the load balancer's addresses |

## Platform administration

The first administrator created with the setup token is a **platform
administrator**. Platform administrators work at `https://2fa.example.com`:

- create tenants (a short name that becomes the subdomain, plus the first owner)
- suspend and reactivate tenants (their admins and machines are locked out)
- delete tenants with all their data
- manage other platform administrators
- see when a [new server version](../guides/administration.md#new-server-versions)
  is available, and turn that check off

Platform administrators cannot see tenant users or machines. Tenant owners
sign in at `https://<slug>.2fa.example.com` and manage everything inside their
tenant, including their own administrators.

Tenants can also be created from the command line:

```bash
docker exec <container> doublecheck tenant create --slug acme --name "Acme Inc" \
  --owner-email it@acme.example --owner-password "..."
```

## Onboarding a customer

1. Create the tenant; send the owner the console address and initial password.
2. The owner creates an enrollment token and deploys the client with
   `SERVER_ENDPOINT=https://2fa.example.com/api/v1` and that token. All
   tenants use the same endpoint; the token decides the tenant.
3. The owner configures [Entra ID sync](../guides/directory-sync.md#entra-id) if wanted.
   On-premises LDAP sync is not available in the cloud service, because the
   service usually cannot reach a customer's domain controllers.

## TLS certificates

The example Caddyfile issues a certificate per tenant host on first use and
asks `GET /tls-allowed?domain=...` first, so certificates are only requested
for the base domain and existing tenants. With a DNS-provider Caddy build (or
any other proxy) a single wildcard certificate is simpler.

## Master key

The master key encrypts each tenant's data key; tenant data keys encrypt TOTP
seeds, YubiKey keys and directory credentials. Losing the key means every user
of every tenant has to enroll again. Rotating it is not supported yet.
