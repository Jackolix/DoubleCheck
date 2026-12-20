# Windows Server

The server runs as a Windows service with SQLite: one executable, no database
server, no IIS. This suits organizations with one DoubleCheck tenant.

## Requirements

- Windows Server 2019 or later (or Windows 10/11), x64
- A port reachable from the protected PCs (8443 is used below)
- A TLS certificate for the server name the clients use, as PEM files: see
  [HTTPS and certificates](https.md)

## Install

Download `doublecheck-<version>-windows-amd64.exe` from the
[releases page](https://github.com/Jackolix/DoubleCheck/releases/latest). Then, from an
elevated PowerShell in the folder with the download:

```powershell
$dir = "C:\Program Files\DoubleCheck"
New-Item -ItemType Directory $dir -Force | Out-Null
Copy-Item .\doublecheck-*-windows-amd64.exe "$dir\doublecheck.exe"
& "$dir\doublecheck.exe" service install
```

`service install`:

- registers the service **DoubleCheck Server** (automatic, delayed start,
  restarts after crashes)
- creates `C:\ProgramData\DoubleCheck` and restricts it to SYSTEM and
  Administrators, because it will hold the database and the master key

## Configure

Settings go into `C:\ProgramData\DoubleCheck\doublecheck.env`, one
`KEY=value` per line. All settings are listed in
[Configuration](../reference/configuration.md).

```ini
DOUBLECHECK_LISTEN=:8443
DOUBLECHECK_PUBLIC_URL=https://2fa.corp.example.com:8443
DOUBLECHECK_TLS_CERT=C:\ProgramData\DoubleCheck\tls\server.crt
DOUBLECHECK_TLS_KEY=C:\ProgramData\DoubleCheck\tls\server.key
```

Open the port in the firewall and start the service:

```powershell
New-NetFirewallRule -DisplayName "DoubleCheck" -Direction Inbound -Protocol TCP -LocalPort 8443 -Action Allow
& "$dir\doublecheck.exe" service start
Get-Content C:\ProgramData\DoubleCheck\setup-token.txt
```

On every start, the service also writes the link **DoubleCheck - Web console** to
the Start menu of all users. It opens `DOUBLECHECK_PUBLIC_URL`; after changing
that setting, restart the service.

Continue with [Getting started, step 2](../getting-started.md#2-create-the-first-administrator).

### Using PostgreSQL instead of SQLite

Set a PostgreSQL URL; the schema is created on start:

```ini
DOUBLECHECK_DATABASE_URL=postgres://doublecheck:secret@db01:5432/doublecheck?sslmode=require
```

## Files

| Path | Contents |
|---|---|
| `C:\ProgramData\DoubleCheck\doublecheck.db` | SQLite database (plus `-wal` and `-shm` files) |
| `C:\ProgramData\DoubleCheck\master.key` | Master key that encrypts all tenant keys |
| `C:\ProgramData\DoubleCheck\doublecheck.env` | Settings |
| `C:\ProgramData\DoubleCheck\logs\doublecheck.log` | Service log (rotated at 20 MB, 5 files kept) |
| `C:\ProgramData\DoubleCheck\setup-token.txt` | Only until the first administrator exists |

## Backup

The data directory is all you need. See [Backup and restore](backup.md#windows-server).

## Update

[Back up](#backup) first. Then, in the folder with only the new version in it:

```powershell
& "$dir\doublecheck.exe" service stop
Copy-Item .\doublecheck-*-windows-amd64.exe "$dir\doublecheck.exe"
& "$dir\doublecheck.exe" service start
```

Database migrations run automatically on start.

## Uninstall

```powershell
& "$dir\doublecheck.exe" service uninstall
```

This also removes the Start menu link. The data directory is kept. Delete it yourself when you no longer need the data.

## Troubleshooting

- **Service does not start:** read `C:\ProgramData\DoubleCheck\logs\doublecheck.log`.
  Configuration errors are listed there together.
- **Lost administrator access:** run
  `doublecheck.exe admin reset --email you@example.com --password "new password" --disable-mfa`
  on the server (elevated). See [Command line](../reference/cli.md).
