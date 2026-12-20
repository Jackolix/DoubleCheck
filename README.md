# DoubleCheck

[![CI](https://github.com/Jackolix/DoubleCheck/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/Jackolix/DoubleCheck/actions/workflows/ci.yml)
[![Latest release](https://img.shields.io/github/v/release/Jackolix/DoubleCheck)](https://github.com/Jackolix/DoubleCheck/releases/latest)
[![License: GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-blue)](LICENSE)

**A second factor for every Windows PC in your company.** After the password,
Windows asks for a code from an app or for a YubiKey: at the PC, over Remote
Desktop and offline. You manage all PCs and users centrally, on your own server.

[Website](https://doublecheck.page/) · [Get started](#quick-start-docker) · [Wiki](https://doublecheck.page/wiki/)

<img src="docs/images/signin-code.png" width="720" alt="Windows sign-in screen of Alex Miller with six boxes for the code from the authenticator app">

## Manage all PCs and users in one place

Roll the client out with Intune or Group Policy. Every PC connects to your
server, and the web console shows who is enrolled, locked out or still without
a second factor.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/console-overview-dark.png">
  <img src="docs/images/console-overview-light.png" alt="Overview page of the web console: 9 of 11 users can pass the second factor, a chart of second-factor checks over 14 days, and recent activity">
</picture>

## Features

- **Authenticator apps and YubiKeys.** Any TOTP app, or a YubiKey whose code
  the client reads by itself.
- **Enrollment at the first sign-in.** Users set up their own second factor
  before the desktop starts, or with a code from an administrator.
- **Offline sign-in.** Laptops check codes against a secret sealed by their TPM
  when the server cannot be reached.
- **Closes the side doors.** The client hides the sign-in options that would
  skip the second factor and covers Remote Desktop sign-ins.
- **Policies per directory group.** Decide who is asked, how often and with
  what, for groups from Active Directory or Entra ID.
- **Your own server.** One binary with the web console built in, as a Windows
  service or a Docker container. Multi-tenant hosting is experimental.

| Every user's status at a glance | Second factors and offline machines per user |
|---|---|
| <picture>  <source media="(prefers-color-scheme: dark)" srcset="docs/images/console-users-dark.png">  <img src="docs/images/console-users-light.png" alt="List of users with their status: enrolled, locked or not enrolled"></picture> | <picture>  <source media="(prefers-color-scheme: dark)" srcset="docs/images/console-user-dark.png">  <img src="docs/images/console-user-light.png" alt="Page of one user with an authenticator app and a laptop that is allowed to sign in offline"></picture> |

| Users choose an app or a YubiKey | They scan the QR code and type the first code |
|---|---|
| <picture>  <source media="(prefers-color-scheme: dark)" srcset="docs/images/enroll-choose-dark.png">  <img src="docs/images/enroll-choose-light.png" alt="Enrollment screen that offers an authenticator app or a YubiKey"></picture> | <picture>  <source media="(prefers-color-scheme: dark)" srcset="docs/images/enroll-authenticator-dark.png">  <img src="docs/images/enroll-authenticator-light.png" alt="Setting up an authenticator app: a QR code to scan and six boxes for the code"></picture> |

<sub>Screenshots show made-up names and data.</sub>

## Ways to run the server

| | Windows Server | Docker | Cloud (multi-tenant, experimental) |
|---|---|---|---|
| Install | `doublecheck.exe service install` | `docker compose up -d` | N replicas behind a load balancer |
| Database | SQLite (built in) or PostgreSQL | SQLite volume or PostgreSQL | PostgreSQL |
| Tenants | one | one | many, at `<tenant>.your-domain` |

## Quick start (Docker)

```bash
docker run -d --name doublecheck -p 8080:8080 -v doublecheck-data:/data ghcr.io/jackolix/doublecheck
docker logs doublecheck   # prints the one-time setup token
```

Open `http://localhost:8080`, enter the setup token and create the first
administrator. The client only talks to the server over HTTPS, so
[give it a certificate](docs/deployment/https.md) next. Then:

1. Under **Enrollment tokens**, create a token.
2. Install the [client](https://github.com/Jackolix/DoubleCheck/releases/latest) (`DoubleCheck-<version>.msi`, saved as `DoubleCheck.msi`) on the first Windows 11 PC with that token:
   ```powershell
   msiexec /i DoubleCheck.msi /qn SERVER_ENDPOINT="https://2fa.example.com/api/v1" ENROLLMENT_TOKEN="dce_..."
   ```
3. Sign in on that PC. DoubleCheck asks you to enroll an authenticator
   app or YubiKey, and asks for a code at every later sign-in.

For all PCs of a company, see [Roll out in a company](docs/guides/rollout.md).
For the server on Windows Server, see [Getting started](docs/getting-started.md). The
[multi-tenant cloud setup](docs/deployment/cloud.md) is not tested enough yet for
production.

> [!IMPORTANT]
> DoubleCheck changes how people get into their PCs. Try it on a test machine
> first, keep a [break-glass account](docs/guides/users.md#break-glass-accounts),
> plan for [when nobody can sign in](docs/guides/recovery.md), and read the
> [known limits](docs/architecture/security.md#known-limits). The MSI is not
> code-signed yet, so Windows may warn about it.

## How a sign-in works

```mermaid
sequenceDiagram
    participant U as User
    participant CP as Credential provider
    participant S as DoubleCheck server
    U->>CP: Password
    CP->>CP: Windows checks the password
    CP->>S: What does this user need? (machine credential)
    S-->>CP: Authenticator app / YubiKey / enroll first
    U->>CP: 6-digit code (or YubiKey touch)
    CP->>S: Verify code
    S-->>CP: Accepted (+ offline secret if allowed)
    CP->>U: Windows desktop
```

When the server cannot be reached, laptops that are allowed offline sign-in
check the code against a secret sealed by their TPM. See
[Offline sign-in](docs/guides/offline-sign-in.md).

## Repository

| Path | Contents |
|---|---|
| [`server/`](server) | Go server: API, background jobs, embedded web console |
| [`web/`](web) | Web console (React, Tailwind, shadcn/ui) |
| [`api/openapi.yaml`](api/openapi.yaml) | The API contract; server and web client are generated from it |
| [`windows-credential-provider/`](windows-credential-provider) | Credential provider DLL (C++) |
| [`RegisterUI/`](RegisterUI) | Enrollment app that runs at sign-in (C++, Dear ImGui) |
| [`installer/`](installer) | WiX MSI for the Windows client |
| [`deploy/`](deploy) | Docker Compose files for single-tenant and cloud (experimental) setups |
| [`docs/`](docs) | Documentation, also the source of the website's wiki |
| [`site/`](site) | Homepage and styles of the website |

## Documentation

- [Getting started](docs/getting-started.md), [Roll out in a company](docs/guides/rollout.md), [Troubleshooting](docs/guides/troubleshooting.md)
- Deployment: [HTTPS and certificates](docs/deployment/https.md), [Windows Server](docs/deployment/windows-server.md),
  [Docker](docs/deployment/docker.md), [Cloud (multi-tenant, experimental)](docs/deployment/cloud.md),
  [Windows client](docs/deployment/windows-client.md), [Backup and restore](docs/deployment/backup.md)
- Guides: [Users](docs/guides/users.md), [PCs](docs/guides/machines.md), [The console](docs/guides/administration.md),
  [Policies](docs/guides/policies.md), [Second factors](docs/guides/second-factors.md), [Offline sign-in](docs/guides/offline-sign-in.md),
  [Directory sync](docs/guides/directory-sync.md), [When nobody can sign in](docs/guides/recovery.md), [For employees](docs/guides/for-employees.md)
- Reference: [Security model](docs/architecture/security.md), [Configuration](docs/reference/configuration.md), [Command line](docs/reference/cli.md)
- For developers: [Architecture](docs/architecture/overview.md), [API](docs/reference/api.md), [Development](docs/development.md)

## Security

Please report vulnerabilities privately, as described in [SECURITY.md](SECURITY.md).
The [security model](docs/architecture/security.md) says what DoubleCheck
protects against and what it does not.

## License

GPL-3.0. See [LICENSE](LICENSE). Licenses of the components it includes are in
[THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).
