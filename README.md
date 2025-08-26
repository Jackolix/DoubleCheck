# 2FA Credential Provider

Adds 2FA to Windows login using TOTP (Google Authenticator, Authy, etc).

## Quick Start

**Deploy the server:**
```bash
git clone <repository>
cd custom-credential-provider
cp .env.example .env
# Edit .env with your passwords
docker-compose -f docker-compose.self-host.yml up -d
```

**Install on Windows machines:**
```powershell
# Build MSI
cd installer
wix build Product-configurable.wxs -arch x64

# Deploy with server URL
msiexec /i Enterprise2FACredentialProvider.msi /quiet ^
  SERVER_ENDPOINT="https://your-server.com/api/v1"
```

## What it does

- Adds 2FA prompt to Windows login screen
- Works with TOTP apps (Google Authenticator, Authy, etc.)
- Caches codes for offline use
- Web interface for managing users and machines
- Works over RDP and console logins

## How it works

1. User enters Windows password as normal
2. If password is correct, 2FA prompt appears  
3. User enters 6-digit code from authenticator app
4. System validates code with server
5. Login proceeds as normal

If server is down, cached codes work for up to 72 hours.

## Components

**Windows Client (C++)**
- Credential provider DLL that Windows loads
- Shows 2FA prompt after password
- Caches codes for offline use

**Go Backend** 
- HTTP API for validating codes
- User and machine management
- TOTP setup and QR code generation

**React Frontend**
- Web admin interface
- User management
- View authentication logs
- Create deployment tokens

**PostgreSQL Database**
- Stores users, machines, and audit logs
- Redis for caching

## Deployment

**Server (Docker):**
```bash
# Self-hosted (all-in-one container)
docker-compose -f docker-compose.self-host.yml up -d

# Or cloud deployment (separate services)  
docker-compose -f docker-compose.cloud.yml up -d
```

**Windows machines:**
- Build MSI installer with WiX
- Deploy via GPO, SCCM, or Intune
- Configure server endpoint during installation

## Registration modes

**Automatic** - Machines register themselves (for testing)
**Deploy token** - Create one token, deploy to many machines via GPO
**Manual token** - Create individual tokens for each machine (most secure)

## Security

- All communication uses HTTPS/TLS
- TOTP secrets encrypted in database
- Client secrets stored with Windows DPAPI
- Offline codes are hashed and time-limited  
- Account lockout after failed attempts
- Full audit logging

## Files

```
custom-credential-provider/
├── go-backend/                     # Go API server
├── frontend/                       # React admin interface  
├── windows-credential-provider/    # Windows C++ DLL
├── installer/                      # MSI installer package
├── docs/                          # Documentation
├── config/                        # Configuration files
└── docker-compose*.yml            # Deployment files
```

## Documentation

- **[API Documentation](docs/API_DESIGN.md)** - REST API reference
- **[Implementation Details](docs/IMPLEMENTATION_SUMMARY.md)** - Technical overview
- **[Registration Flow](docs/CLIENT_REGISTRATION_FLOW.md)** - How machines register
- **[Flow Diagrams](docs/FLOW_DIAGRAMS.md)** - Visual process flows
- **[Deployment Guide](DEPLOYMENT.md)** - Server deployment options
- **[MSI Installer](installer/README.md)** - Windows client deployment

## Getting started

1. **[Deploy server](DEPLOYMENT.md)** with Docker Compose
2. **[Build and deploy MSI](installer/README.md)** to Windows machines  
3. **Configure users** through web admin interface
4. **Test login** with TOTP setup

## Requirements

- Server: Docker & Docker Compose
- Database: PostgreSQL 15+  
- Client: Windows 10/11 with admin rights
- Network: HTTPS between clients and server

## Support

Check logs first:
```bash
# Server logs
docker-compose logs -f app

# Test connectivity  
curl http://localhost/health

# Database backup
docker exec enterprise-2fa-db pg_dump -U twofa_user enterprise_2fa > backup.sql
```