# MSI Installer

Builds Windows installer package for the 2FA credential provider.

## Building

Install WiX v4:
```cmd
dotnet tool install --global wix
```

Build the MSI:
```cmd
cd installer
wix build Product-configurable.wxs -arch x64 -o Enterprise2FACredentialProvider.msi
```

## Installing

Basic install:
```cmd
msiexec /i Enterprise2FACredentialProvider.msi SERVER_ENDPOINT="https://your-server.com/api/v1"
```

Silent install:
```cmd
msiexec /i Enterprise2FACredentialProvider.msi /quiet ^
  SERVER_ENDPOINT="https://your-server.com/api/v1" ^
  ENFORCEMENT_MODE="all_users"
```

## Configuration options

| Property | Default | Description |
|----------|---------|-------------|
| `SERVER_ENDPOINT` | `http://localhost:8080/api/v1` | 2FA server URL |
| `TWOFA_ENABLED` | `1` | Enable/disable 2FA (1=enabled, 0=disabled) |
| `ENFORCEMENT_MODE` | `all_users` | Who requires 2FA (`all_users` or `registered_only`) |
| `REQUIRE_FOR_RDP` | `1` | Require 2FA for RDP sessions (1=yes, 0=no) |
| `LOGGING_LEVEL` | `info` | Log verbosity (`debug`, `info`, `warn`, `error`) |
| `SEND_LOGS_TO_SERVER` | `0` | Send logs to server (1=yes, 0=no) |
| `MAX_FAILED_ATTEMPTS` | `3` | Max failed attempts before lockout |
| `LOCKOUT_DURATION_MINUTES` | `30` | Lockout duration in minutes |

## Mass deployment

**Group Policy (GPO):**
1. Copy MSI to domain folder
2. Create GPO → Software Settings → Software Installation
3. Add MSI with server URL property

**Microsoft Intune:**
- Install command: `msiexec /i Enterprise2FACredentialProvider.msi /quiet SERVER_ENDPOINT="https://your-server.com/api/v1"`
- Detection rule: Registry key `HKLM\SOFTWARE\YourCompany\2FA`

**SCCM:**
```cmd
msiexec /i Enterprise2FACredentialProvider.msi /quiet ^
  SERVER_ENDPOINT="https://your-server.com/api/v1"
```

## Prerequisites

- WiX v4: `dotnet tool install --global wix`
- Built credential provider DLL at `../windows-credential-provider/x64/Release/SampleV2CredentialProvider.dll`

## Build process

```cmd
# 1. Build credential provider first
cd windows-credential-provider
msbuild SampleV2CredentialProvider.sln /p:Configuration=Release /p:Platform=x64

# 2. Build MSI
cd ../installer
wix build Product-configurable.wxs -arch x64 -o Enterprise2FACredentialProvider.msi
```

## What it installs

- Credential provider DLL to `C:\Windows\System32\`
- Registry configuration at `HKLM\SOFTWARE\YourCompany\2FA`
- Program files to `C:\Program Files\2FA Credential Provider\`
- Log directory at `C:\ProgramData\2FA\logs\`

## After installation

Restart or log off/on to activate the credential provider.

Verify installation:
```cmd
# Check registry
reg query "HKLM\SOFTWARE\YourCompany\2FA" /v ServerEndpoint

# Check DLL
dir "C:\Windows\System32\SampleV2CredentialProvider.dll"
```

## Notes

- Requires admin privileges
- Properties are case-sensitive
- URLs must include `http://` or `https://`
- Use quotes for values with spaces