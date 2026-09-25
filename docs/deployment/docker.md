# Docker (single tenant)

The image `ghcr.io/jackolix/doublecheck` contains one static binary with the
web console built in. It runs as a non-root user, listens on port 8080 and
keeps its data in `/data`.

## SQLite (simplest)

[`deploy/docker-compose.yml`](../../deploy/docker-compose.yml):

```bash
docker compose -f deploy/docker-compose.yml up -d
docker compose -f deploy/docker-compose.yml logs doublecheck   # setup token
```

The volume holds the database and `master.key`. Back up the volume.

## PostgreSQL

[`deploy/docker-compose.postgres.yml`](../../deploy/docker-compose.postgres.yml):

```bash
export DB_PASSWORD=$(openssl rand -base64 24)
docker compose -f deploy/docker-compose.postgres.yml up -d
```

With PostgreSQL the `/data` volume only holds `master.key` and the setup
token. You can pass the key through the environment instead and drop the
volume:

```bash
docker run --rm ghcr.io/jackolix/doublecheck keygen   # prints a new key
# then set DOUBLECHECK_MASTER_KEY=<key> (or DOUBLECHECK_MASTER_KEY_FILE for a Docker secret)
```

## TLS

Terminate TLS in a reverse proxy (Traefik, Caddy, nginx) and set:

```yaml
environment:
  DOUBLECHECK_PUBLIC_URL: "https://2fa.example.com"   # enables secure cookies
  DOUBLECHECK_TRUSTED_PROXIES: "172.16.0.0/12"         # so audit logs show client IPs
```

Or give the container a certificate: `DOUBLECHECK_TLS_CERT` and `DOUBLECHECK_TLS_KEY`.

## Health checks

| Endpoint | Meaning |
|---|---|
| `/healthz` | The process is up |
| `/readyz` | The database answers |

The image has a `HEALTHCHECK` that calls `doublecheck healthcheck`.

## Administration commands

```bash
docker exec doublecheck doublecheck admin create --email ops@example.com --password "..." --role owner
docker exec doublecheck doublecheck admin reset --email ops@example.com --disable-mfa --password "..."
```

## Update

```bash
docker compose -f deploy/docker-compose.yml pull
docker compose -f deploy/docker-compose.yml up -d
```

Migrations run on start.
