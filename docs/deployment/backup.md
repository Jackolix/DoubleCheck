# Backup and restore

Two things belong together, and neither is of use alone:

- **the database:** users, their second factors, PCs, policies and activity
- **the master key:** it decrypts the second factors in the database

Without the master key, every user has to enroll again. Together they contain
every user's second-factor secret, so store the backup as carefully as the server
itself.

Back up daily, and before every update. Practise the restore once, on another
machine without a connection to your PCs.

## Windows Server

Everything is in `C:\ProgramData\DoubleCheck`. Stop the service for a moment, so
that the copy is consistent. In an elevated PowerShell:

```powershell
$exe = "C:\Program Files\DoubleCheck\doublecheck.exe"
$to = "D:\Backup\DoubleCheck\$(Get-Date -Format yyyy-MM-dd)"
New-Item -ItemType Directory D:\Backup\DoubleCheck -Force | Out-Null
& $exe service stop
Copy-Item C:\ProgramData\DoubleCheck $to -Recurse
& $exe service start
```

While the service is stopped, sign-ins work as when
[the server is down](../guides/recovery.md#the-server-is-down). It takes a few
seconds.

To restore, also on a new server:

1. [Install](windows-server.md#install) the same version or a newer one, but do
   not start the service yet. If it runs, stop it.
2. Move what is in `C:\ProgramData\DoubleCheck` to another place, and copy the
   content of the backup there. Do not mix old and new files: the `-wal` and
   `-shm` files belong to their database.
3. Run `doublecheck.exe service install` again. It restricts the folder to SYSTEM
   and Administrators.
4. Start the service and sign in to the console.

## Docker with SQLite

The volume holds the database and the master key. Stop the container, and write
its data to a file:

```bash
docker compose -f deploy/docker-compose.yml stop doublecheck
docker cp "$(docker compose -f deploy/docker-compose.yml ps -aq doublecheck):/data" - > doublecheck-data.tar
docker compose -f deploy/docker-compose.yml start doublecheck
```

To restore, create the container with an **empty** volume, fill it, and start:

```bash
docker compose -f deploy/docker-compose.yml create doublecheck
docker cp - "$(docker compose -f deploy/docker-compose.yml ps -aq doublecheck):/" < doublecheck-data.tar
docker compose -f deploy/docker-compose.yml start doublecheck
```

Keep the `.tar` as it is. Files that you unpack and copy back lose their owner,
and the server cannot read them.

## PostgreSQL

Back up the database with `pg_dump`. The server can keep running:

```bash
docker compose -f deploy/docker-compose.postgres.yml exec -T postgres pg_dump -U doublecheck -Fc doublecheck > doublecheck.dump
```

The master key is **not** in the database. Back it up once, from the `/data`
volume (as above) or from where you keep `DOUBLECHECK_MASTER_KEY`.

To restore, start only PostgreSQL with an empty database, load the dump, and then
start the server with the same master key:

```bash
docker compose -f deploy/docker-compose.postgres.yml up -d postgres
docker compose -f deploy/docker-compose.postgres.yml exec -T postgres pg_restore -U doublecheck -d doublecheck < doublecheck.dump
docker compose -f deploy/docker-compose.postgres.yml up -d
```

## After a restore

The server is back at the time of the backup. What happened since is missing:

- **PCs registered since then** are unknown to the server. They need a new
  [enrollment token](windows-client.md#enrollment-tokens).
- **Second factors set up since then** are gone. These users enroll again.
- **Second factors removed since then** work again. Remove them once more,
  especially those of lost devices.
- **Policies and settings** are the old ones.

Keep the server's name and certificate. Then the other PCs notice nothing.
