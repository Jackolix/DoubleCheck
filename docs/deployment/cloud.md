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
| `DOUBLECHECK_BASE_DOMAIN` | optional: `2fa.example.com` opens tenants also at `<short name>.2fa.example.com` |
| `DOUBLECHECK_PUBLIC_URL` | `https://2fa.example.com` |
| `DOUBLECHECK_TRUSTED_PROXIES` | the load balancer's addresses |

## Administrators and tenants

Every administrator signs in at the same address, `https://2fa.example.com`,
with one account. What they see depends on that account:

- **Platform administrators** create, suspend and delete tenants, manage all
  administrator accounts and decide which tenants each may open, and see
  when a [new server version](../guides/administration.md#new-server-versions)
  is available. They may also open every tenant, as its owner. The first
  administrator, created with the setup token, is the **main platform
  administrator**: it cannot be demoted, disabled or removed, and only it
  changes its own name and password. If its password is lost, reset it on
  the server with [`doublecheck admin reset`](../reference/cli.md#admin-reset).
- **Other administrators** open the tenants they were given, with a role in
  each (owner, administrator or viewer). With one tenant, it opens at sign-in;
  with several, they choose one and switch with its name at the top of the
  sidebar, which can search them.

Platform administrators manage accounts under **Administrators**. The list
can be searched by name, email or tenant, and narrowed to one tenant to see
everyone who can open it (platform administrators always can). **Change
access** sets each account's tenants and role.

Tenant owners can add administrators to their tenant too, with a new account.
DoubleCheck does not verify emails, so an owner cannot add an email that has
an account already: that would let the owner of one tenant claim an account
that someone made for another. A platform administrator gives such an
account access instead, and it keeps its password. An owner can change the
role of anyone in their tenant, but the password and status only of accounts
that manage no other tenant; for the others, a platform administrator does
it.

### Subdomains

A tenant has a short name, made from its name if none is given. With
`DOUBLECHECK_BASE_DOMAIN` set, `https://<short name>.2fa.example.com` is the
same console with that tenant opened at sign-in. That subdomain is optional:
without a base domain, everyone uses the one address.

To give a tenant another subdomain, a platform administrator chooses **Change
subdomain** in its menu on the **Tenants** page (without a base domain it
says **Change short name**), or calls `PATCH /platform/tenants/{id}` with a
new `slug`. The old subdomain stops working at once, so tell the tenant's
administrators. Installed clients are not affected: they use the one
endpoint and find their tenant by their own credential.

Tenants can also be created from the command line, with or without a first
owner:

```bash
docker exec <container> doublecheck tenant create --name "Acme Inc" \
  --owner-email it@acme.example --owner-password "..."
```

Accounts from earlier versions, which belonged to one tenant, become accounts
of the platform with access to that tenant when the server starts, and keep
their password and authenticator. Because emails were never verified, accounts
with the same email in several tenants are not merged: the first one moves,
the others are removed and logged ("removed an administrator whose email has
an account already"). A platform administrator then gives the remaining
account access to those tenants if it is the same person.

## Onboarding a customer

1. Create the tenant. Give the customer's administrator access to it, as an
   owner, and send them the console address and initial password.
2. The owner creates an enrollment token and deploys the client with
   `SERVER_ENDPOINT=https://2fa.example.com/api/v1` and that token. All
   tenants use the same endpoint; the token decides the tenant. The tenant's
   overview lists these steps until the first user has a second factor.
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
