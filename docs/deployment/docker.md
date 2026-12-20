# Docker (single tenant)

The image `ghcr.io/jackolix/doublecheck` contains one static binary with the
web console built in. It runs as a non-root user, listens on port 8080 and
keeps its data in `/data`.

## SQLite (simplest)

The commands on this page run in a copy of the
[repository](https://github.com/Jackolix/DoubleCheck), with
[`deploy/docker-compose.yml`](../../deploy/docker-compose.yml):

```bash
docker compose -f deploy/docker-compose.yml up -d
docker compose -f deploy/docker-compose.yml logs doublecheck   # setup token
```

The volume holds the database and `master.key`. See [Backup
and restore](backup.md#docker-with-sqlite).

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

## HTTPS

The Windows client needs HTTPS. Put a reverse proxy in front, or give the container
a certificate: see [HTTPS and certificates](https.md), also for a ready compose file
with Caddy.

Set `DOUBLECHECK_PUBLIC_URL` in the compose file to your own address. While it
starts with `https://`, sign in to the console at that address: over plain HTTP,
browsers do not keep the sign-in.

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

[Back up](backup.md) first.

```bash
docker compose -f deploy/docker-compose.yml pull
docker compose -f deploy/docker-compose.yml up -d
```

Migrations run on start.
