# Enterprise 2FA Credential Provider - MSI Installer

**Configurable MSI installer** for the Enterprise 2FA Credential Provider with full deployment automation support.

## 🚀 Quick Start

### **Install WiX v4**
```cmd
dotnet tool install --global wix
```

### **Build MSI**
```cmd
cd installer
wix build Product-configurable.wxs -arch x64 -o Enterprise2FACredentialProvider.msi
```

### **Deploy with Configuration**
```cmd
# Basic installation with custom server
msiexec /i Enterprise2FACredentialProvider.msi SERVER_ENDPOINT="https://2fa.company.com:8443/api/v1"

# Silent enterprise deployment
msiexec /i Enterprise2FACredentialProvider.msi /quiet ^
  SERVER_ENDPOINT="https://2fa-prod.company.com:8443/api/v1" ^
  ENFORCEMENT_MODE="all_users" ^
  LOGGING_LEVEL="info"
```

## 📁 Files Overview

| File | Purpose |
|------|---------|
| `Product-configurable.wxs` | **Main WiX installer configuration** - builds configurable MSI |
| `Deploy-CredentialProvider-Enhanced.ps1` | **PowerShell deployment script** with full parameter validation |
| `Deploy-Examples.md` | **Complete deployment examples** for all scenarios |
| `README.md` | This file - installation and deployment guide |

## ⚙️ Configuration Properties

**All settings can be configured during MSI installation:**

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

## 📋 Deployment Examples

### **Development Environment**
```cmd
msiexec /i Enterprise2FACredentialProvider.msi ^
  SERVER_ENDPOINT="http://localhost:8080/api/v1" ^
  LOGGING_LEVEL="debug" ^
  ENFORCEMENT_MODE="registered_only"
```

### **Production Environment**
```cmd
msiexec /i Enterprise2FACredentialProvider.msi /quiet ^
  SERVER_ENDPOINT="https://2fa-prod.company.com:8443/api/v1" ^
  ENFORCEMENT_MODE="all_users" ^
  REQUIRE_FOR_RDP="1" ^
  LOGGING_LEVEL="warn" ^
  MAX_FAILED_ATTEMPTS="3" ^
  LOCKOUT_DURATION_MINUTES="60"
```

### **PowerShell Deployment**
```powershell
.\Deploy-CredentialProvider-Enhanced.ps1 -Silent ^
  -ServerEndpoint "https://2fa.company.com:8443/api/v1" ^
  -EnforcementMode "all_users" ^
  -LoggingLevel "info" ^
  -MaxFailedAttempts 5
```

## 🏢 Enterprise Deployment

### **Group Policy (GPO)**
1. Copy MSI to SYSVOL: `\\domain\sysvol\domain\software\`
2. Create GPO → Computer Configuration → Software Settings → Software Installation
3. Add MSI with properties:
   ```
   SERVER_ENDPOINT="https://2fa.corp.internal:8443/api/v1" ENFORCEMENT_MODE="all_users"
   ```

### **Microsoft Intune**
- **Install command:** `msiexec /i Enterprise2FACredentialProvider.msi /quiet SERVER_ENDPOINT="https://2fa.company.com/api/v1"`
- **Uninstall command:** `msiexec /x Enterprise2FACredentialProvider.msi /quiet`
- **Detection rule:** Registry key `HKLM\SOFTWARE\YourCompany\2FA`

### **SCCM (System Center)**
```cmd
msiexec /i Enterprise2FACredentialProvider.msi /quiet /l*v "%TEMP%\2FA-Install.log" ^
  SERVER_ENDPOINT="https://2fa.internal.company.com/api/v1" ^
  ENFORCEMENT_MODE="all_users"
```

## 🛠️ Build Requirements

### **Prerequisites**
- **WiX v4:** `dotnet tool install --global wix`
- **Credential Provider DLL:** Must be built first at `../windows-credential-provider/x64/Release/SampleV2CredentialProvider.dll`

### **Build Process**
```cmd
# 1. Build the credential provider
cd windows-credential-provider
msbuild SampleV2CredentialProvider.sln /p:Configuration=Release /p:Platform=x64

# 2. Build the MSI installer
cd ../installer
wix build Product-configurable.wxs -arch x64 -o Enterprise2FACredentialProvider.msi
```

## 📦 What the MSI Does

### **System Integration**
- ✅ Installs credential provider DLL to `C:\Windows\System32\`
- ✅ Registers with Windows authentication system (GUID: `{5fd3d285-0dd9-4362-8855-e0abaacd4af6}`)
- ✅ Creates program directory at `C:\Program Files\2FA Credential Provider\`
- ✅ Sets up logging directory at `C:\ProgramData\2FA\logs\`

### **Configuration**
- ✅ Creates registry settings at `HKLM\SOFTWARE\YourCompany\2FA`
- ✅ Uses MSI properties for all configuration values
- ✅ No manual registry editing required

### **User Experience**
- ✅ 2FA prompt appears at Windows login
- ✅ Works with RDP sessions (if enabled)
- ✅ Graceful fallback if server unavailable

## 🔍 Verification

After installation, verify configuration:
```cmd
# Check registry values
reg query "HKLM\SOFTWARE\YourCompany\2FA" /v ServerEndpoint
reg query "HKLM\SOFTWARE\YourCompany\2FA" /v TwoFAEnabled

# Verify credential provider registration
reg query "HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\Credential Providers\{5fd3d285-0dd9-4362-8855-e0abaacd4af6}"

# Check DLL installation
dir "C:\Windows\System32\SampleV2CredentialProvider.dll"
```

## 🚨 Important Notes

1. **Administrator privileges required** for installation
2. **Restart or logoff/logon required** to activate credential provider
3. **Properties are case-sensitive** - use exact names
4. **URLs must include protocol** - `http://` or `https://`
5. **Quotes required** for values with spaces or special characters

## 📖 Additional Documentation

- **[Deploy-Examples.md](Deploy-Examples.md)** - Complete deployment scenarios and troubleshooting
- **[Deploy-CredentialProvider-Enhanced.ps1](Deploy-CredentialProvider-Enhanced.ps1)** - PowerShell deployment script

## 🤝 Support

For issues:
- Check installation logs: `/l*v install.log` parameter
- Verify credential provider logs: `C:\ProgramData\2FA\logs\credprov.log`
- Review Windows Event Logs → System and Application

---

**Enterprise-ready MSI installer with full configuration control during deployment** 🚀