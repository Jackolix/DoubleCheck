# 2FA Credential Provider Installer

Windows MSI installer for the 2FA credential provider.

## Building the MSI

Install WiX v4 and build:
```cmd
dotnet tool install --global wix
cd installer
wix build Product-configurable.wxs -arch x64 -o Product-configurable.msi
```

**Prerequisites:**
- Built credential provider DLL at `../windows-credential-provider/x64/Release/SampleV2CredentialProvider.dll`
- Built RegisterUI at `../RegisterUI/x64/Release/RegisterUI.exe`

## Configuration Properties

| Property | Default | Description |
|----------|---------|-------------|
| `SERVER_ENDPOINT` | `http://localhost:8080/api/v1` | 2FA server URL |
| `TWOFA_ENABLED` | `1` | Enable/disable 2FA (1=enabled, 0=disabled) |
| `ENFORCEMENT_MODE` | `all_users` | Who requires 2FA (`all_users` or `registered_only`) |
| `REQUIRE_FOR_RDP` | `1` | Require 2FA for RDP sessions |
| `LOGGING_LEVEL` | `info` | Log verbosity (`debug`, `info`, `warn`, `error`) |
| `SEND_LOGS_TO_SERVER` | `0` | Send logs to server |
| `MAX_FAILED_ATTEMPTS` | `3` | Max failed attempts before lockout |
| `LOCKOUT_DURATION_MINUTES` | `30` | Lockout duration in minutes |

## Installation Examples

**Basic install:**
```cmd
msiexec /i Product-configurable.msi SERVER_ENDPOINT="https://your-server.com/api/v1"
```

**Silent install with configuration:**
```cmd
msiexec /i Product-configurable.msi /quiet ^
  SERVER_ENDPOINT="https://2fa.company.com/api/v1" ^
  ENFORCEMENT_MODE="all_users" ^
  LOGGING_LEVEL="info"
```

**Development environment:**
```cmd
msiexec /i Product-configurable.msi ^
  SERVER_ENDPOINT="http://localhost:8080/api/v1" ^
  LOGGING_LEVEL="debug" ^
  ENFORCEMENT_MODE="registered_only"
```

## Enterprise Deployment

**Group Policy (GPO):**
1. Copy MSI to network share
2. Create GPO → Software Settings → Software Installation
3. Set install command with properties

**Microsoft Intune:**
```cmd
msiexec /i Product-configurable.msi /quiet SERVER_ENDPOINT="https://your-server.com/api/v1"
```

**SCCM:**
```cmd
msiexec /i Product-configurable.msi /quiet /l*v C:\Windows\Temp\2FA-Install.log ^
  SERVER_ENDPOINT="https://2fa.company.com/api/v1"
```

## What Gets Installed

- **Credential provider DLL:** `C:\Windows\System32\SampleV2CredentialProvider.dll`
- **RegisterUI app:** `C:\Program Files\2FA Credential Provider\RegisterUI.exe`
- **Configuration:** `HKLM\SOFTWARE\DoubleCheck\2FA`
- **Winlogon override:** `HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon\Userinit`
- **Logs directory:** `C:\ProgramData\DoubleCheck\2FA\logs\`

## Verification

After installation, verify configuration:
```cmd
# Check registry
reg query "HKLM\SOFTWARE\DoubleCheck\2FA" /v ServerEndpoint

# Check DLL
dir "C:\Windows\System32\SampleV2CredentialProvider.dll"

# Check RegisterUI
dir "C:\Program Files\2FA Credential Provider\RegisterUI.exe"

# Check Userinit override
reg query "HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon" /v Userinit
```

## Important Notes

- **Requires administrator privileges**
- **Restart or log off/on required** after installation
- Properties are case-sensitive
- URLs must include `http://` or `https://`
- Use quotes for values with spaces
