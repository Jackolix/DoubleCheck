# DoubleCheck

Second-factor sign-in for Windows. After the Windows password, users confirm
their sign-in with a code from an authenticator app or a YubiKey, at the
console, over RDP and on laptops that are offline.

- **Windows client:** a credential provider on the sign-in screen, and
  RegisterUI, which enrolls users at their first sign-in. Installed with an MSI
  through Group Policy, Intune or SCCM.
- **Server:** one binary that serves the API and the web console. It runs as a
  Windows service, in one Docker container, or as a multi-tenant cloud service.

| | Windows Server | Docker | Cloud (multi-tenant) |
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
administrator. Then:

1. Under **Enrollment tokens**, create a token.
2. Install the client on a Windows machine with that token:
   ```powershell
   msiexec /i DoubleCheck.msi /qn SERVER_ENDPOINT="https://2fa.example.com/api/v1" ENROLLMENT_TOKEN="dce_..."
   ```
3. Sign in to that machine. DoubleCheck asks you to enroll an authenticator
   app or YubiKey, and asks for a code at every later sign-in.

For Windows Server and the cloud setup, see [Getting started](docs/getting-started.md).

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
| [`deploy/`](deploy) | Docker Compose files for single-tenant and cloud setups |
| [`docs/`](docs) | Documentation |

## Documentation

- [Getting started](docs/getting-started.md)
- Deployment: [Windows Server](docs/deployment/windows-server.md), [Docker](docs/deployment/docker.md),
  [Cloud (multi-tenant)](docs/deployment/cloud.md), [Windows client](docs/deployment/windows-client.md)
- Guides: [Administration](docs/guides/administration.md), [Second factors](docs/guides/second-factors.md),
  [Offline sign-in](docs/guides/offline-sign-in.md), [Directory sync](docs/guides/directory-sync.md)
- [Architecture](docs/architecture/overview.md), [Security model](docs/architecture/security.md)
- Reference: [Configuration](docs/reference/configuration.md), [Command line](docs/reference/cli.md), [API](docs/reference/api.md)
- [Development](docs/development.md)

## License

GPL-3.0. See [LICENSE](LICENSE).
