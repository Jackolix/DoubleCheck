# 2FA Credential Provider

[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](https://www.gnu.org/licenses/gpl-3.0)
[![Windows](https://img.shields.io/badge/Platform-Windows%2011-blue.svg)](https://www.microsoft.com/windows)
[![Go](https://img.shields.io/badge/Go-1.21+-00ADD8.svg)](https://golang.org/)
[![React](https://img.shields.io/badge/React-18+-61DAFB.svg)](https://reactjs.org/)

Adds two-factor authentication to Windows login screens using TOTP authenticator apps (Google Authenticator, Authy, Microsoft Authenticator, etc.).

## Features

- Adds 2FA directly to Windows login screen
- Works with any TOTP authenticator app
- Web admin interface for user management
- User synchronization from Entra ID (Azure AD) or Active Directory
- Deploy via Group Policy, SCCM, or Intune
- Offline support with cached codes (72 hours)
- Works with RDP, console, and local logins
- Full audit logging of authentication events

## Quick Start

### Server Setup
```bash
git clone https://github.com/your-org/custom-credential-provider.git
cd custom-credential-provider
cp .env.example .env
# Edit .env with your settings
docker-compose -f docker-compose.self-host.yml up -d
```

### Windows Installation
```powershell
# Build MSI installer
cd installer
wix build Product-configurable.wxs -arch x64

# Install on Windows machines
msiexec /i Enterprise2FACredentialProvider.msi /quiet ^
  SERVER_ENDPOINT="https://your-server.com/api/v1"
```

### Setup Process
1. Visit the admin interface at `https://your-server.com`
2. Add users manually or sync from Entra ID/Active Directory
3. Users scan QR codes with their authenticator apps
4. Login with password + 6-digit TOTP code

## How It Works

1. User enters Windows username and password
2. After password validation, 2FA screen appears
3. User inputs 6-digit code from authenticator app
4. System validates code with server
5. Login completes normally

If the server is down, cached codes work for up to 72 hours.

## Architecture

### Components

| Component | Technology | Purpose |
|-----------|------------|---------|
| **Windows Client** | C++ | Credential provider DLL for Windows login |
| **RegisterUI** | C++ & ImGui | 2FA setup wizard |
| **Backend API** | Go | REST API for authentication, user management, and directory sync |
| **Admin Frontend** | React | Web administration interface |
| **Database** | PostgreSQL | User and audit data storage |
| **Cache** | Redis | Offline code caching |

### Flow
```
Windows Login → Credential Provider → 2FA Prompt → Backend API
                      ↓
               RegisterUI Setup → TOTP Setup → Desktop
```

## Deployment

### Server
```bash
docker-compose -f docker-compose.self-host.yml up -d
```

### Windows Client

| Method | Use Case |
|--------|----------|
| **Group Policy** | Domain environments |
| **SCCM** | Large-scale management |
| **Intune** | Cloud-managed devices |
| **Manual** | Testing/small deployments |

```powershell
msiexec /i 2FACredentialProvider.msi /quiet SERVER_ENDPOINT="https://your-server.com/api/v1"
```

### Registration

| Mode | Security | Description |
|------|----------|-------------|
| **Automatic** | Low | Machines self-register (testing only) |
| **Deploy Token** | Medium | Single token for bulk deployment |
| **Manual Token** | High | Individual tokens per machine |

## Security

- All communication uses HTTPS/TLS
- TOTP secrets encrypted in database
- Client secrets protected by Windows DPAPI
- Offline codes are hashed and time-limited
- Account lockout after failed attempts
- Complete audit logging of all authentication events

## Repository Structure

```
custom-credential-provider/
├── go-backend/                     # Go REST API server
├── frontend/                       # React admin interface
├── windows-credential-provider/    # Windows C++ credential provider DLL
├── RegisterUI/                     # 2FA setup wizard (C++ & ImGui)
├── installer/                      # WiX MSI installer package
├── docs/                          # Documentation
├── config/                        # Configuration files
├── docker-compose*.yml            # Docker deployment files
└── README.md                      # This file
```

## Documentation

- **[API Documentation](docs/API_DESIGN.md)** - REST API reference
- **[Implementation Details](docs/IMPLEMENTATION_SUMMARY.md)** - Technical overview
- **[Registration Flow](docs/CLIENT_REGISTRATION_FLOW.md)** - Machine registration process
- **[Flow Diagrams](docs/FLOW_DIAGRAMS.md)** - Authentication flow visuals
- **[Deployment Guide](DEPLOYMENT.md)** - Server deployment
- **[MSI Installer](installer/README.md)** - Windows client installation
- **[RegisterUI](RegisterUI/README.md)** - 2FA setup wizard

## Requirements

- **Server**: Docker & Docker Compose
- **Database**: PostgreSQL 15+
- **Client**: Windows 11 with admin rights
- **Network**: HTTPS connectivity between clients and server

## Getting Started

1. Deploy server with Docker Compose
2. Build and deploy MSI to Windows machines
3. Configure users through web admin interface or sync from Entra ID/AD
4. Test login with password + TOTP code

## Troubleshooting

```bash
# Check server logs
docker-compose logs -f app

# Test server connectivity
curl http://localhost/health
```