# Custom Credential Provider MSI Installer

This directory contains the WiX installer project for the Custom Credential Provider. The installer handles DLL registration, registry configuration, and creates the necessary directory structure.

## Prerequisites

- **WiX Toolset v3.11 or newer**: Download from https://wixtoolset.org/
- **Built Credential Provider DLL**: The DLL must be built first using Visual Studio
- **Administrator privileges**: Required for installation

## Building the Installer

### Option 1: Command Line Build Script

Use the batch file with customizable parameters:

```batch
# Build with defaults (https://localhost:8443)
build-installer.bat

# Build with custom server settings
build-installer.bat -url https://myserver.com -port 8080 -enforce registered_only -rdp 0

# Show help
build-installer.bat -help
```

### Option 2: Direct WiX Commands

```batch
# Compile
candle.exe -ext WixUIExtension -ext WixUtilExtension -dSourceDir=.. CredentialProvider.wxs

# Link
light.exe -ext WixUIExtension -ext WixUtilExtension -out CustomCredentialProvider.msi CredentialProvider.wixobj
```

## Installation Options

### Interactive Installation

Double-click the MSI file for interactive installation with GUI prompts for server configuration.

### Command Line Installation

```batch
# Install with custom parameters
msiexec /i "CustomCredentialProvider.msi" SERVER_URL=https://myserver.com SERVER_PORT=8080 ENFORCE_MODE=all_users REQUIRE_RDP=1

# Silent installation
msiexec /i "CustomCredentialProvider.msi" /quiet SERVER_URL=https://myserver.com SERVER_PORT=8080
```

### PowerShell Installation

```powershell
# Interactive installation with custom settings
.\Install-CredentialProvider.ps1 -ServerUrl "https://myserver.com" -ServerPort 8080 -EnforceMode "registered_only" -RequireRdp $false

# Silent installation
.\Install-CredentialProvider.ps1 -ServerUrl "https://myserver.com" -ServerPort 8080 -Silent

# Uninstall
.\Install-CredentialProvider.ps1 -Uninstall
```

## Configuration Parameters

| Parameter | Description | Default | Valid Values |
|-----------|-------------|---------|--------------|
| `SERVER_URL` | Base server URL | `https://localhost` | Any valid URL |
| `SERVER_PORT` | Server port | `8443` | 1-65535 |
| `ENFORCE_MODE` | 2FA enforcement mode | `all_users` | `all_users`, `registered_only`, `rdp_only` |
| `REQUIRE_RDP` | Require 2FA for RDP | `1` (yes) | `0` (no), `1` (yes) |

## What the Installer Does

### 1. File Installation
- Copies `SampleV2CredentialProvider.dll` to `C:\Windows\System32\`
- Creates log directory at `C:\ProgramData\YourCompany\2FA\logs\`

### 2. Registry Registration
- Registers the credential provider with Windows Authentication
- Creates COM registration entries
- Sets up configuration registry entries with installer parameters

### 3. Registry Configuration
Creates registry entries at `HKLM\SOFTWARE\YourCompany\2FA\CredentialProvider`:

```
ServerEndpoint      = [SERVER_URL]:[SERVER_PORT]/api/v1
ServerPort          = [SERVER_PORT]
ServerProtocol      = https
EnforcementMode     = [ENFORCE_MODE]
RequireForRDP       = [REQUIRE_RDP]
TimeoutSeconds      = 30
RetryAttempts       = 3
TlsVerify           = 1
TwoFAEnabled        = 1
... (additional configuration values)
```

## Configuration Override Behavior

**Important**: The MSI installer will **overwrite** existing configuration values in the registry. This means:

- If you have manually configured settings, they will be replaced with MSI parameters
- Each installation with different parameters will update the configuration
- To preserve custom settings, modify the WiX file to conditionally write registry values

### Preserving Existing Configuration

To modify the installer to preserve existing configuration values, edit `CredentialProvider.wxs` and add conditions like:

```xml
<RegistryValue Name="ServerEndpoint" Type="string" Value="[SERVER_URL]:[SERVER_PORT]/api/v1">
  <Condition>NOT REGISTRY_VALUE_EXISTS</Condition>
</RegistryValue>
```

## Uninstallation

### Using Control Panel
1. Open "Programs and Features"
2. Find "Custom Credential Provider"
3. Click "Uninstall"

### Using Command Line
```batch
# Find product code and uninstall
wmic product where name="Custom Credential Provider" call uninstall

# Or using msiexec with product code
msiexec /x {PRODUCT-CODE-GUID}
```

### Using PowerShell Script
```powershell
.\Install-CredentialProvider.ps1 -Uninstall
```

## Troubleshooting

### Common Issues

1. **"WiX Toolset not found"**
   - Install WiX Toolset and ensure it's in your PATH

2. **"Credential provider DLL not found"**
   - Build the Visual Studio project first
   - Ensure the DLL exists at `windows-credential-provider\x64\Release\SampleV2CredentialProvider.dll`

3. **Installation fails with error code**
   - Run as Administrator
   - Check the MSI log file in `%TEMP%\CredentialProvider-MSI.log`

4. **Credential provider not appearing at logon**
   - Verify registry entries exist
   - Check that the DLL is properly registered
   - Restart the system

### Verification Commands

```powershell
# Check if credential provider is registered
Get-ItemProperty "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\Credential Providers\{5fd3d285-0dd9-4362-8855-e0abaacd4af6}"

# Check configuration
Get-ItemProperty "HKLM:\SOFTWARE\YourCompany\2FA\CredentialProvider"

# Verify DLL exists
Test-Path "$env:SystemRoot\System32\SampleV2CredentialProvider.dll"
```

## Security Considerations

- The installer runs with elevated privileges and modifies system-level components
- Registry entries contain server configuration that may be sensitive
- Consider using Group Policy for enterprise deployments
- The DLL is installed to System32 and will be loaded by the Windows authentication system

## Customization

To customize the installer:

1. Edit `CredentialProvider.wxs` for different registry paths, GUIDs, or additional features
2. Modify the build scripts for different default values
3. Add custom actions for advanced configuration scenarios
4. Update the UI dialog for additional configuration options