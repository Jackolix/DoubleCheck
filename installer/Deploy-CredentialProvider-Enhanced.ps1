#Requires -RunAsAdministrator

<#
.SYNOPSIS
    Deploy Enterprise 2FA Credential Provider MSI package with configurable properties

.DESCRIPTION
    This script deploys the Enterprise 2FA Credential Provider MSI package with proper error handling,
    logging, and full configuration options that can be set during installation.

.PARAMETER MSIPath
    Path to the MSI file. If not specified, looks for MSI in the same directory as the script.

.PARAMETER ServerEndpoint
    2FA server endpoint URL. Default: http://localhost:8080/api/v1

.PARAMETER EnforcementMode
    Who requires 2FA: "all_users" or "registered_only". Default: all_users

.PARAMETER LoggingLevel
    Log verbosity: "debug", "info", "warn", "error". Default: info

.PARAMETER MaxFailedAttempts
    Maximum failed 2FA attempts before lockout. Default: 3

.PARAMETER LockoutDurationMinutes
    Lockout duration in minutes. Default: 30

.PARAMETER RequireForRDP
    Require 2FA for RDP sessions. Default: true

.PARAMETER TwoFAEnabled
    Enable 2FA globally. Default: true

.PARAMETER Silent
    Perform silent installation without user interaction.

.PARAMETER Uninstall
    Uninstall the credential provider instead of installing.

.PARAMETER LogPath
    Path for installation log file. Default: current directory.

.EXAMPLE
    .\Deploy-CredentialProvider-Enhanced.ps1
    # Interactive installation with default settings

.EXAMPLE
    .\Deploy-CredentialProvider-Enhanced.ps1 -Silent -ServerEndpoint "https://2fa.company.com:8443/api/v1"
    # Silent installation with custom server endpoint

.EXAMPLE
    .\Deploy-CredentialProvider-Enhanced.ps1 -Silent -ServerEndpoint "https://2fa.corp.com/api/v1" -EnforcementMode "registered_only" -LoggingLevel "debug"
    # Silent installation with full configuration

.EXAMPLE
    .\Deploy-CredentialProvider-Enhanced.ps1 -Uninstall -Silent
    # Silent uninstallation
#>

param(
    [Parameter(Mandatory=$false)]
    [string]$MSIPath = "",
    
    [Parameter(Mandatory=$false)]
    [string]$ServerEndpoint = "http://localhost:8080/api/v1",
    
    [Parameter(Mandatory=$false)]
    [ValidateSet("all_users", "registered_only")]
    [string]$EnforcementMode = "all_users",
    
    [Parameter(Mandatory=$false)]
    [ValidateSet("debug", "info", "warn", "error")]
    [string]$LoggingLevel = "info",
    
    [Parameter(Mandatory=$false)]
    [ValidateRange(1, 10)]
    [int]$MaxFailedAttempts = 3,
    
    [Parameter(Mandatory=$false)]
    [ValidateRange(1, 1440)]
    [int]$LockoutDurationMinutes = 30,
    
    [Parameter(Mandatory=$false)]
    [bool]$RequireForRDP = $true,
    
    [Parameter(Mandatory=$false)]
    [bool]$TwoFAEnabled = $true,
    
    [Parameter(Mandatory=$false)]
    [switch]$Silent,
    
    [Parameter(Mandatory=$false)]
    [switch]$Uninstall,
    
    [Parameter(Mandatory=$false)]
    [string]$LogPath = ""
)

# Script configuration
$ProductName = "Enterprise 2FA Credential Provider"
$MSIName = "Enterprise2FACredentialProvider.msi"
$LogFileName = "2FA-CredentialProvider-Install-$(Get-Date -Format 'yyyyMMdd-HHmmss').log"

# Functions
function Write-LogMessage {
    param([string]$Message, [string]$Level = "INFO")
    $timestamp = Get-Date -Format "yyyy-MM-dd HH:mm:ss"
    $logMessage = "[$timestamp] [$Level] $Message"
    Write-Host $logMessage
    if ($script:LogFilePath) {
        Add-Content -Path $script:LogFilePath -Value $logMessage -ErrorAction SilentlyContinue
    }
}

function Test-IsAdministrator {
    $currentUser = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = New-Object Security.Principal.WindowsPrincipal($currentUser)
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Find-MSIFile {
    param([string]$ProvidedPath)
    
    if ($ProvidedPath -and (Test-Path $ProvidedPath)) {
        return $ProvidedPath
    }
    
    # Look in script directory
    $scriptDir = Split-Path -Parent $MyInvocation.ScriptName
    $msiInScript = Join-Path $scriptDir $MSIName
    if (Test-Path $msiInScript) {
        return $msiInScript
    }
    
    # Look in bin\Release subdirectory
    $msiInBin = Join-Path $scriptDir "bin\Release\$MSIName"
    if (Test-Path $msiInBin) {
        return $msiInBin
    }
    
    return $null
}

function Install-CredentialProvider {
    param([string]$MSIFilePath, [bool]$SilentInstall)
    
    Write-LogMessage "Starting installation of $ProductName with custom configuration"
    Write-LogMessage "MSI file: $MSIFilePath"
    Write-LogMessage "Configuration:"
    Write-LogMessage "  Server Endpoint: $ServerEndpoint"
    Write-LogMessage "  Enforcement Mode: $EnforcementMode" 
    Write-LogMessage "  2FA Enabled: $TwoFAEnabled"
    Write-LogMessage "  Require for RDP: $RequireForRDP"
    Write-LogMessage "  Logging Level: $LoggingLevel"
    Write-LogMessage "  Max Failed Attempts: $MaxFailedAttempts"
    Write-LogMessage "  Lockout Duration: $LockoutDurationMinutes minutes"
    
    # Build msiexec arguments with properties
    $msiArgs = @("/i", "`"$MSIFilePath`"")
    
    # Add MSI properties
    $msiArgs += "SERVER_ENDPOINT=`"$ServerEndpoint`""
    $msiArgs += "ENFORCEMENT_MODE=`"$EnforcementMode`""
    $msiArgs += "TWOFA_ENABLED=$(if ($TwoFAEnabled) { '1' } else { '0' })"
    $msiArgs += "REQUIRE_FOR_RDP=$(if ($RequireForRDP) { '1' } else { '0' })"
    $msiArgs += "LOGGING_LEVEL=`"$LoggingLevel`""
    $msiArgs += "MAX_FAILED_ATTEMPTS=$MaxFailedAttempts"
    $msiArgs += "LOCKOUT_DURATION_MINUTES=$LockoutDurationMinutes"
    
    if ($SilentInstall) {
        $msiArgs += "/quiet"
        $msiArgs += "/norestart"
    }
    
    # Add logging
    $msiArgs += "/l*v"
    $msiArgs += "`"$script:LogFilePath`""
    
    Write-LogMessage "Running: msiexec $($msiArgs -join ' ')"
    
    try {
        $process = Start-Process -FilePath "msiexec.exe" -ArgumentList $msiArgs -Wait -PassThru -NoNewWindow
        $exitCode = $process.ExitCode
        
        switch ($exitCode) {
            0 { 
                Write-LogMessage "Installation completed successfully" "SUCCESS"
                return $true
            }
            3010 { 
                Write-LogMessage "Installation completed successfully (reboot required)" "SUCCESS"
                return $true
            }
            1641 { 
                Write-LogMessage "Installation completed successfully (installer initiated restart)" "SUCCESS" 
                return $true
            }
            default { 
                Write-LogMessage "Installation failed with exit code: $exitCode" "ERROR"
                return $false
            }
        }
    }
    catch {
        Write-LogMessage "Installation failed with exception: $($_.Exception.Message)" "ERROR"
        return $false
    }
}

function Uninstall-CredentialProvider {
    param([string]$MSIFilePath, [bool]$SilentUninstall)
    
    Write-LogMessage "Starting uninstallation of $ProductName"
    
    # Build msiexec arguments
    $msiArgs = @("/x", "`"$MSIFilePath`"")
    
    if ($SilentUninstall) {
        $msiArgs += "/quiet"
        $msiArgs += "/norestart"
    }
    
    # Add logging
    $msiArgs += "/l*v"
    $msiArgs += "`"$script:LogFilePath`""
    
    Write-LogMessage "Running: msiexec $($msiArgs -join ' ')"
    
    try {
        $process = Start-Process -FilePath "msiexec.exe" -ArgumentList $msiArgs -Wait -PassThru -NoNewWindow
        $exitCode = $process.ExitCode
        
        if ($exitCode -eq 0 -or $exitCode -eq 3010 -or $exitCode -eq 1641) {
            Write-LogMessage "Uninstallation completed successfully" "SUCCESS"
            return $true
        } else {
            Write-LogMessage "Uninstallation failed with exit code: $exitCode" "ERROR"
            return $false
        }
    }
    catch {
        Write-LogMessage "Uninstallation failed with exception: $($_.Exception.Message)" "ERROR"
        return $false
    }
}

function Test-Installation {
    Write-LogMessage "Verifying installation and configuration..."
    
    # Check if DLL exists
    $dllPath = "$env:SystemRoot\System32\SampleV2CredentialProvider.dll"
    if (!(Test-Path $dllPath)) {
        Write-LogMessage "ERROR: Credential provider DLL not found at $dllPath" "ERROR"
        return $false
    }
    
    # Check if registry entries exist
    $providerKey = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\Credential Providers\{5fd3d285-0dd9-4362-8855-e0abaacd4af6}"
    if (!(Test-Path $providerKey)) {
        Write-LogMessage "ERROR: Credential provider not registered in Windows" "ERROR"
        return $false
    }
    
    # Check configuration registry and verify values
    $configKey = "HKLM:\SOFTWARE\YourCompany\2FA"
    if (!(Test-Path $configKey)) {
        Write-LogMessage "ERROR: Configuration registry key not found" "ERROR"
        return $false
    }
    
    # Verify configuration values
    try {
        $actualEndpoint = (Get-ItemProperty -Path $configKey -Name "ServerEndpoint" -ErrorAction Stop).ServerEndpoint
        $actualEnabled = (Get-ItemProperty -Path $configKey -Name "TwoFAEnabled" -ErrorAction Stop).TwoFAEnabled
        $actualEnforcement = (Get-ItemProperty -Path $configKey -Name "TwoFAEnforcementMode" -ErrorAction Stop).TwoFAEnforcementMode
        
        Write-LogMessage "Configuration verification:" "SUCCESS"
        Write-LogMessage "  Server Endpoint: $actualEndpoint" "SUCCESS"  
        Write-LogMessage "  2FA Enabled: $actualEnabled" "SUCCESS"
        Write-LogMessage "  Enforcement Mode: $actualEnforcement" "SUCCESS"
        
        if ($actualEndpoint -eq $ServerEndpoint) {
            Write-LogMessage "Server endpoint configured correctly" "SUCCESS"
        } else {
            Write-LogMessage "WARNING: Server endpoint mismatch. Expected: $ServerEndpoint, Actual: $actualEndpoint" "WARNING"
        }
        
    } catch {
        Write-LogMessage "WARNING: Could not verify all configuration values" "WARNING"
    }
    
    Write-LogMessage "Installation verification completed successfully" "SUCCESS"
    return $true
}

# Main script execution
try {
    Write-LogMessage "Starting enhanced deployment script for $ProductName"
    
    # Check administrator privileges
    if (!(Test-IsAdministrator)) {
        Write-LogMessage "ERROR: This script must be run as Administrator" "ERROR"
        exit 1
    }
    
    # Setup logging
    if (!$LogPath) {
        $LogPath = Split-Path -Parent $MyInvocation.ScriptName
    }
    $script:LogFilePath = Join-Path $LogPath $LogFileName
    Write-LogMessage "Log file: $script:LogFilePath"
    
    # Find MSI file
    $msiFile = Find-MSIFile -ProvidedPath $MSIPath
    if (!$msiFile) {
        Write-LogMessage "ERROR: Could not find MSI file ($MSIName)" "ERROR"
        Write-LogMessage "Please specify the correct path using -MSIPath parameter" "ERROR"
        exit 1
    }
    
    # Perform installation or uninstallation
    if ($Uninstall) {
        $success = Uninstall-CredentialProvider -MSIFilePath $msiFile -SilentUninstall $Silent
    } else {
        $success = Install-CredentialProvider -MSIFilePath $msiFile -SilentInstall $Silent
        
        if ($success) {
            # Verify installation
            Test-Installation | Out-Null
        }
    }
    
    if ($success) {
        Write-LogMessage "Deployment completed successfully!" "SUCCESS"
        
        if (!$Uninstall) {
            Write-LogMessage ""
            Write-LogMessage "NEXT STEPS:" "INFO"
            Write-LogMessage "1. Restart the computer or log off/on to activate the credential provider" "INFO"
            Write-LogMessage "2. Test login with 2FA-enabled user account" "INFO"
            Write-LogMessage "3. Check logs at: C:\ProgramData\2FA\logs\credprov.log" "INFO"
            Write-LogMessage ""
            Write-LogMessage "Configuration Summary:" "INFO"
            Write-LogMessage "  Server: $ServerEndpoint" "INFO"
            Write-LogMessage "  Enforcement: $EnforcementMode" "INFO"
            Write-LogMessage "  RDP Required: $RequireForRDP" "INFO"
        }
        
        exit 0
    } else {
        Write-LogMessage "Deployment failed. Check the log file for details." "ERROR"
        exit 1
    }
}
catch {
    Write-LogMessage "Unexpected error: $($_.Exception.Message)" "ERROR"
    exit 1
}