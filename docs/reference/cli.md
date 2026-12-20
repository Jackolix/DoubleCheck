# Command line

```text
doublecheck <command> [flags]
```

All commands read the same [configuration](configuration.md) as the server
and work directly on its database, so run them on the server (or with
`docker exec`).

| Command | Does |
|---|---|
| `serve` | Runs the server (default when no command is given) |
| `migrate` | Applies database migrations and exits |
| `admin create` | Creates an administrator |
| `admin reset` | Sets a new password and/or turns off an administrator's two-factor sign-in |
| `tenant create` | Creates a tenant with its first owner (multi mode) |
| `keygen` | Prints a new random master key |
| `healthcheck` | Exits 0 when the local server answers `/healthz` (used by the container) |
| `service install\|uninstall\|start\|stop` | Manages the Windows service |
| `version` | Prints the version |

## admin create

```bash
doublecheck admin create --email it@example.com --password "at least 12 chars" [--name "IT Admin"] [--role owner|admin|viewer]
doublecheck admin create --tenant acme --email it@acme.example --password "..."     # multi mode
doublecheck admin create --platform --email ops@example.com --password "..."        # multi mode, platform admin
```

## admin reset

```bash
doublecheck admin reset --email it@example.com --password "new password"
doublecheck admin reset --email it@example.com --disable-mfa
```

Also re-enables a disabled account and signs the administrator out everywhere.
Use it when nobody can sign in to the console anymore.

## tenant create

```bash
doublecheck tenant create --slug acme --name "Acme Inc" --owner-email it@acme.example --owner-password "..." [--owner-name "..."]
```

The slug becomes the subdomain (`acme.<base domain>`): lowercase letters,
digits and dashes, up to 40 characters.

## service (Windows)

Run from an elevated prompt.

| Subcommand | Does |
|---|---|
| `install` | Registers the service *DoubleCheck Server* (automatic, delayed start, restart on failure) and restricts the data directory to SYSTEM and Administrators. Honors `DOUBLECHECK_DATA_DIR` at install time. |
| `uninstall` | Stops and removes the service; keeps the data directory. Also removes the Start menu link. |
| `start`, `stop` | Starts or stops the service |

Each time the service starts, it writes the Start menu link *DoubleCheck - Web
console* for all users. It opens `DOUBLECHECK_PUBLIC_URL`, or the listen address
on `localhost` when that is not set.

When running as a service, logs go to `<data dir>\logs\doublecheck.log`.
