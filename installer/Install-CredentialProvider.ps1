[CmdletBinding()]
param(
    [Parameter()]
    [string]$ServerUrl = "https://localhost",
    
    [Parameter()]
    [int]$ServerPort = 8443,
    
    [Parameter()]
    [ValidateSet("all_users", "registered_only", "rdp_only")]
    [string]$EnforceMode = "all_users",
    
    [Parameter()]
    [bool]$RequireRdp = $true,
    
    [Parameter()]
    [string]$MsiPath,
    
    [Parameter()]
    [switch]$Uninstall,
    
    [Parameter()]
    [switch]$Silent
)

function Write-Log {
    param([string]$Message, [string]$Level = "Info")
    $timestamp = Get-Date -Format "yyyy-MM-dd HH:mm:ss"
    $logMessage = "[$timestamp] [$Level] $Message"
    Write-Host $logMessage
    Add-Content -Path "$env:TEMP\CredentialProvider-Install.log" -Value $logMessage
}

function Test-Administrator {
    $currentUser = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = New-Object Security.Principal.WindowsPrincipal($currentUser)
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Install-CredentialProvider {
    param(
        [string]$MsiFile,
        [string]$ServerUrl,
        [int]$ServerPort,
        [string]$EnforceMode,
        [bool]$RequireRdp,
        [bool]$Silent
    )
    
    Write-Log "Starting installation of Custom Credential Provider"
    Write-Log "Configuration: URL=$ServerUrl, Port=$ServerPort, Enforce=$EnforceMode, RequireRDP=$RequireRdp"
    
    $msiArgs = @(
        "/i", "`"$MsiFile`""
        "SERVER_URL=$ServerUrl"
        "SERVER_PORT=$ServerPort"
        "ENFORCE_MODE=$EnforceMode"
        "REQUIRE_RDP=$(if($RequireRdp) { '1' } else { '0' })"
    )
    
    if ($Silent) {
        $msiArgs += "/quiet"
    }
    
    $msiArgs += "/log", "`"$env:TEMP\CredentialProvider-MSI.log`""
    
    Write-Log "Executing: msiexec $($msiArgs -join ' ')"
    
    $process = Start-Process -FilePath "msiexec.exe" -ArgumentList $msiArgs -Wait -PassThru
    
    if ($process.ExitCode -eq 0) {
        Write-Log "Installation completed successfully" "Success"
        
        # Verify installation
        $regPath = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\Credential Providers\{5fd3d285-0dd9-4362-8855-e0abaacd4af6}"
        if (Test-Path $regPath) {
            Write-Log "Credential provider registration verified" "Success"
        } else {
            Write-Log "Warning: Credential provider registration not found in registry" "Warning"
        }
        
        # Check if DLL exists in System32
        $dllPath = "$env:SystemRoot\System32\SampleV2CredentialProvider.dll"
        if (Test-Path $dllPath) {
            Write-Log "DLL installed successfully at $dllPath" "Success"
        } else {
            Write-Log "Warning: DLL not found at expected location $dllPath" "Warning"
        }
        
    } else {
        Write-Log "Installation failed with exit code: $($process.ExitCode)" "Error"
        Write-Log "Check log file at: $env:TEMP\CredentialProvider-MSI.log" "Error"
        return $false
    }
    
    return $true
}

function Uninstall-CredentialProvider {
    param([bool]$Silent)
    
    Write-Log "Starting uninstallation of Custom Credential Provider"
    
    # Find the product code
    $productName = "Custom Credential Provider"
    $uninstallKeys = Get-ChildItem "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall"
    $product = $null
    
    foreach ($key in $uninstallKeys) {
        $app = Get-ItemProperty $key.PSPath
        if ($app.DisplayName -eq $productName) {
            $product = $app
            break
        }
    }
    
    if (-not $product) {
        Write-Log "Product not found in registry. It may not be installed." "Warning"
        return $false
    }
    
    $productCode = $product.PSChildName
    Write-Log "Found product code: $productCode"
    
    $msiArgs = @(
        "/x", $productCode
    )
    
    if ($Silent) {
        $msiArgs += "/quiet"
    }
    
    $msiArgs += "/log", "`"$env:TEMP\CredentialProvider-Uninstall.log`""
    
    Write-Log "Executing: msiexec $($msiArgs -join ' ')"
    
    $process = Start-Process -FilePath "msiexec.exe" -ArgumentList $msiArgs -Wait -PassThru
    
    if ($process.ExitCode -eq 0) {
        Write-Log "Uninstallation completed successfully" "Success"
        return $true
    } else {
        Write-Log "Uninstallation failed with exit code: $($process.ExitCode)" "Error"
        return $false
    }
}

# Main execution
try {
    Write-Log "Custom Credential Provider Installation Script Started"
    
    if (-not (Test-Administrator)) {
        Write-Log "This script must be run as Administrator" "Error"
        exit 1
    }
    
    if ($Uninstall) {
        $result = Uninstall-CredentialProvider -Silent:$Silent
        exit $(if($result) { 0 } else { 1 })
    }
    
    if (-not $MsiPath) {
        $scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
        $MsiPath = Join-Path $scriptDir "bin\Release\CustomCredentialProvider.msi"
    }
    
    if (-not (Test-Path $MsiPath)) {
        Write-Log "MSI file not found: $MsiPath" "Error"
        Write-Log "Please build the installer first or specify the correct path with -MsiPath" "Error"
        exit 1
    }
    
    $result = Install-CredentialProvider -MsiFile $MsiPath -ServerUrl $ServerUrl -ServerPort $ServerPort -EnforceMode $EnforceMode -RequireRdp $RequireRdp -Silent:$Silent
    
    Write-Log "Installation script completed"
    exit $(if($result) { 0 } else { 1 })
    
} catch {
    Write-Log "Script failed with error: $($_.Exception.Message)" "Error"
    Write-Log "Stack trace: $($_.ScriptStackTrace)" "Error"
    exit 1
}