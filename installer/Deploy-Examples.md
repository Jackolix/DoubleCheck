# MSI Deployment Examples with Custom Configuration

This document shows how to deploy the 2FA Credential Provider MSI with custom configuration during installation.

## 🚀 Available Properties

| Property | Description | Default Value | Example |
|----------|-------------|---------------|---------|
| `SERVER_ENDPOINT` | 2FA server URL | `http://localhost:8080/api/v1` | `https://2fa.company.com:8443/api/v1` |
| `TWOFA_ENABLED` | Enable/disable 2FA | `1` (enabled) | `0` (disabled) |
| `ENFORCEMENT_MODE` | Who requires 2FA | `all_users` | `registered_only` |
| `REQUIRE_FOR_RDP` | Require 2FA for RDP | `1` (enabled) | `0` (disabled) |
| `LOGGING_LEVEL` | Log verbosity | `info` | `debug`, `warn`, `error` |
| `SEND_LOGS_TO_SERVER` | Send logs to server | `0` (disabled) | `1` (enabled) |
| `MAX_FAILED_ATTEMPTS` | Max failed attempts | `3` | Any number |
| `LOCKOUT_DURATION_MINUTES` | Lockout duration | `30` | Minutes |

## 📋 Deployment Examples

### **1. Basic Installation with Custom Server**
```cmd
msiexec /i Enterprise2FACredentialProvider.msi SERVER_ENDPOINT="https://2fa.company.com:8443/api/v1"
```

### **2. Silent Installation for Enterprise**
```cmd
msiexec /i Enterprise2FACredentialProvider.msi /quiet ^
  SERVER_ENDPOINT="https://2fa.internal.corp:8080/api/v1" ^
  ENFORCEMENT_MODE="all_users" ^
  LOGGING_LEVEL="info" ^
  MAX_FAILED_ATTEMPTS="5" ^
  LOCKOUT_DURATION_MINUTES="60"
```

### **3. Development/Test Environment**
```cmd
msiexec /i Enterprise2FACredentialProvider.msi ^
  SERVER_ENDPOINT="http://dev-2fa.company.local:8080/api/v1" ^
  LOGGING_LEVEL="debug" ^
  SEND_LOGS_TO_SERVER="1" ^
  REQUIRE_FOR_RDP="0"
```

### **4. Staging Environment**
```cmd
msiexec /i Enterprise2FACredentialProvider.msi /quiet ^
  SERVER_ENDPOINT="https://staging-2fa.company.com/api/v1" ^
  ENFORCEMENT_MODE="registered_only" ^
  LOGGING_LEVEL="warn"
```

### **5. High Security Production**
```cmd
msiexec /i Enterprise2FACredentialProvider.msi /quiet ^
  SERVER_ENDPOINT="https://2fa-prod.company.com:8443/api/v1" ^
  ENFORCEMENT_MODE="all_users" ^
  REQUIRE_FOR_RDP="1" ^
  MAX_FAILED_ATTEMPTS="2" ^
  LOCKOUT_DURATION_MINUTES="120" ^
  LOGGING_LEVEL="info"
```

## 🖥️ PowerShell Examples

### **Simple PowerShell Deployment**
```powershell
$msiPath = "Enterprise2FACredentialProvider.msi"
$serverEndpoint = "https://2fa.company.com:8443/api/v1"

Start-Process -FilePath "msiexec.exe" -ArgumentList @(
    "/i", $msiPath, 
    "SERVER_ENDPOINT=$serverEndpoint",
    "/quiet"
) -Wait
```

### **Advanced PowerShell Deployment**
```powershell
$installParams = @{
    SERVER_ENDPOINT = "https://2fa.company.com:8443/api/v1"
    ENFORCEMENT_MODE = "all_users"
    LOGGING_LEVEL = "info"
    MAX_FAILED_ATTEMPTS = "3"
    LOCKOUT_DURATION_MINUTES = "30"
    REQUIRE_FOR_RDP = "1"
}

$msiArgs = @("/i", "Enterprise2FACredentialProvider.msi", "/quiet")
foreach ($param in $installParams.GetEnumerator()) {
    $msiArgs += "$($param.Key)=`"$($param.Value)`""
}

Start-Process -FilePath "msiexec.exe" -ArgumentList $msiArgs -Wait -NoNewWindow
```

## 🏢 Enterprise Deployment Scenarios

### **Group Policy Deployment**
```cmd
# GPO Software Installation with transform file
msiexec /i "\\domain\sysvol\software\Enterprise2FACredentialProvider.msi" /quiet ^
  SERVER_ENDPOINT="https://2fa.corp.internal:8443/api/v1" ^
  ENFORCEMENT_MODE="all_users"
```

### **Microsoft Intune Deployment**
```cmd
# Install command for Intune Win32 app
msiexec /i Enterprise2FACredentialProvider.msi /quiet SERVER_ENDPOINT="https://2fa.company.com/api/v1"

# Uninstall command
msiexec /x Enterprise2FACredentialProvider.msi /quiet
```

### **SCCM Deployment**
```cmd
# System Center Configuration Manager
msiexec /i Enterprise2FACredentialProvider.msi /quiet /l*v "C:\Windows\Temp\2FA-Install.log" ^
  SERVER_ENDPOINT="https://2fa.internal.company.com/api/v1" ^
  ENFORCEMENT_MODE="all_users" ^
  LOGGING_LEVEL="info"
```

## 🔧 Verification Commands

After installation, verify the configuration:

```cmd
# Check registry values
reg query "HKLM\SOFTWARE\YourCompany\2FA" /v ServerEndpoint
reg query "HKLM\SOFTWARE\YourCompany\2FA" /v TwoFAEnabled
reg query "HKLM\SOFTWARE\YourCompany\2FA" /v TwoFAEnforcementMode

# Check if credential provider is registered
reg query "HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\Credential Providers\{5fd3d285-0dd9-4362-8855-e0abaacd4af6}"

# Verify DLL installation
dir "C:\Windows\System32\SampleV2CredentialProvider.dll"
```

## 📝 Environment-Specific Examples

### **Development Team**
```cmd
msiexec /i Enterprise2FACredentialProvider.msi ^
  SERVER_ENDPOINT="http://localhost:8080/api/v1" ^
  LOGGING_LEVEL="debug" ^
  ENFORCEMENT_MODE="registered_only"
```

### **QA/Testing Team**
```cmd
msiexec /i Enterprise2FACredentialProvider.msi ^
  SERVER_ENDPOINT="https://qa-2fa.company.com/api/v1" ^
  LOGGING_LEVEL="debug" ^
  SEND_LOGS_TO_SERVER="1" ^
  ENFORCEMENT_MODE="all_users"
```

### **Production Servers**
```cmd
msiexec /i Enterprise2FACredentialProvider.msi /quiet ^
  SERVER_ENDPOINT="https://2fa-prod.company.com:8443/api/v1" ^
  ENFORCEMENT_MODE="all_users" ^
  REQUIRE_FOR_RDP="1" ^
  LOGGING_LEVEL="warn" ^
  MAX_FAILED_ATTEMPTS="3" ^
  LOCKOUT_DURATION_MINUTES="60"
```

## 🚨 Important Notes

1. **Properties are case-sensitive** - Use exact names as shown
2. **URLs must include protocol** - `http://` or `https://`
3. **Quotes are important** - Use quotes around values with spaces or special characters
4. **Restart required** - Log off/on or restart after installation for credential provider to be active
5. **Administrator privileges** - Installation requires administrator rights

## 🛠️ Troubleshooting

If properties don't seem to work:
```cmd
# Check what properties were actually set
reg query "HKLM\SOFTWARE\YourCompany\2FA"

# Reinstall with logging
msiexec /i Enterprise2FACredentialProvider.msi /l*v install.log SERVER_ENDPOINT="your-server-here"
```