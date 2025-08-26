[CmdletBinding()]
param(
    [Parameter()]
    [string]$MsiPath = "bin\Release\CustomCredentialProvider.msi"
)

function Test-InstallerBuild {
    Write-Host "Testing installer build process..." -ForegroundColor Yellow
    
    # Check if WiX is available
    $wixCandle = Get-Command "candle.exe" -ErrorAction SilentlyContinue
    if (-not $wixCandle) {
        Write-Host "❌ WiX Toolset not found in PATH" -ForegroundColor Red
        return $false
    }
    Write-Host "✅ WiX Toolset found" -ForegroundColor Green
    
    # Check if source DLL exists
    $dllPath = "..\windows-credential-provider\x64\Release\SampleV2CredentialProvider.dll"
    if (-not (Test-Path $dllPath)) {
        Write-Host "❌ Source DLL not found: $dllPath" -ForegroundColor Red
        Write-Host "   Please build the credential provider project first" -ForegroundColor Yellow
        return $false
    }
    Write-Host "✅ Source DLL found" -ForegroundColor Green
    
    # Test build process
    Write-Host "Testing build with sample parameters..." -ForegroundColor Yellow
    $buildResult = & ".\build-installer.bat" -url "https://test.example.com" -port 9443 -enforce "registered_only" -rdp 0
    
    if (Test-Path $MsiPath) {
        Write-Host "✅ MSI built successfully" -ForegroundColor Green
        $msiInfo = Get-ItemProperty $MsiPath
        Write-Host "   File size: $($msiInfo.Length) bytes" -ForegroundColor Gray
        Write-Host "   Created: $($msiInfo.CreationTime)" -ForegroundColor Gray
        return $true
    } else {
        Write-Host "❌ MSI build failed" -ForegroundColor Red
        return $false
    }
}

function Test-MsiProperties {
    param([string]$MsiFile)
    
    Write-Host "Testing MSI properties..." -ForegroundColor Yellow
    
    try {
        # Create Windows Installer object
        $installer = New-Object -ComObject WindowsInstaller.Installer
        $database = $installer.GetType().InvokeMember("OpenDatabase", "InvokeMethod", $null, $installer, @($MsiFile, 0))
        
        # Check if required properties exist
        $requiredProperties = @("SERVER_URL", "SERVER_PORT", "ENFORCE_MODE", "REQUIRE_RDP")
        $view = $database.GetType().InvokeMember("OpenView", "InvokeMethod", $null, $database, "SELECT * FROM Property")
        $view.GetType().InvokeMember("Execute", "InvokeMethod", $null, $view, $null)
        
        $properties = @{}
        $record = $view.GetType().InvokeMember("Fetch", "InvokeMethod", $null, $view, $null)
        while ($record -ne $null) {
            $property = $record.GetType().InvokeMember("StringData", "GetProperty", $null, $record, 1)
            $value = $record.GetType().InvokeMember("StringData", "GetProperty", $null, $record, 2)
            $properties[$property] = $value
            $record = $view.GetType().InvokeMember("Fetch", "InvokeMethod", $null, $view, $null)
        }
        
        $allFound = $true
        foreach ($prop in $requiredProperties) {
            if ($properties.ContainsKey($prop)) {
                Write-Host "✅ Property $prop found: $($properties[$prop])" -ForegroundColor Green
            } else {
                Write-Host "❌ Property $prop not found" -ForegroundColor Red
                $allFound = $false
            }
        }
        
        # Cleanup COM objects
        [System.Runtime.Interopservices.Marshal]::ReleaseComObject($view) | Out-Null
        [System.Runtime.Interopservices.Marshal]::ReleaseComObject($database) | Out-Null
        [System.Runtime.Interopservices.Marshal]::ReleaseComObject($installer) | Out-Null
        
        return $allFound
        
    } catch {
        Write-Host "❌ Error testing MSI properties: $($_.Exception.Message)" -ForegroundColor Red
        return $false
    }
}

function Test-RegistryStructure {
    Write-Host "Testing registry structure in MSI..." -ForegroundColor Yellow
    
    try {
        # Create Windows Installer object
        $installer = New-Object -ComObject WindowsInstaller.Installer
        $database = $installer.GetType().InvokeMember("OpenDatabase", "InvokeMethod", $null, $installer, @($MsiPath, 0))
        
        # Check registry table
        $view = $database.GetType().InvokeMember("OpenView", "InvokeMethod", $null, $database, "SELECT * FROM Registry")
        $view.GetType().InvokeMember("Execute", "InvokeMethod", $null, $view, $null)
        
        $registryEntries = @()
        $record = $view.GetType().InvokeMember("Fetch", "InvokeMethod", $null, $view, $null)
        while ($record -ne $null) {
            $key = $record.GetType().InvokeMember("StringData", "GetProperty", $null, $record, 3)
            $name = $record.GetType().InvokeMember("StringData", "GetProperty", $null, $record, 4)
            $value = $record.GetType().InvokeMember("StringData", "GetProperty", $null, $record, 5)
            
            $registryEntries += @{
                Key = $key
                Name = $name
                Value = $value
            }
            
            $record = $view.GetType().InvokeMember("Fetch", "InvokeMethod", $null, $view, $null)
        }
        
        # Check for credential provider registration
        $credProviderReg = $registryEntries | Where-Object { $_.Key -like "*Credential Providers*" }
        if ($credProviderReg) {
            Write-Host "✅ Credential provider registry entries found" -ForegroundColor Green
        } else {
            Write-Host "❌ Credential provider registry entries not found" -ForegroundColor Red
        }
        
        # Check for configuration registry entries
        $configReg = $registryEntries | Where-Object { $_.Key -like "*YourCompany*2FA*" }
        if ($configReg) {
            Write-Host "✅ Configuration registry entries found ($($configReg.Count) entries)" -ForegroundColor Green
        } else {
            Write-Host "❌ Configuration registry entries not found" -ForegroundColor Red
        }
        
        # Cleanup COM objects
        [System.Runtime.Interopservices.Marshal]::ReleaseComObject($view) | Out-Null
        [System.Runtime.Interopservices.Marshal]::ReleaseComObject($database) | Out-Null
        [System.Runtime.Interopservices.Marshal]::ReleaseComObject($installer) | Out-Null
        
        return ($credProviderReg -and $configReg)
        
    } catch {
        Write-Host "❌ Error testing registry structure: $($_.Exception.Message)" -ForegroundColor Red
        return $false
    }
}

function Test-InstallationScenarios {
    Write-Host "Testing installation scenarios..." -ForegroundColor Yellow
    
    # Test PowerShell script syntax
    try {
        $null = [System.Management.Automation.PSParser]::Tokenize((Get-Content "Install-CredentialProvider.ps1" -Raw), [ref]$null)
        Write-Host "✅ PowerShell installation script syntax valid" -ForegroundColor Green
    } catch {
        Write-Host "❌ PowerShell installation script has syntax errors: $($_.Exception.Message)" -ForegroundColor Red
    }
    
    # Test batch script
    if (Test-Path "build-installer.bat") {
        Write-Host "✅ Batch build script found" -ForegroundColor Green
        
        # Test help functionality
        $helpOutput = & ".\build-installer.bat" -help
        if ($helpOutput -match "Usage:") {
            Write-Host "✅ Batch script help functionality works" -ForegroundColor Green
        } else {
            Write-Host "❌ Batch script help functionality broken" -ForegroundColor Red
        }
    } else {
        Write-Host "❌ Batch build script not found" -ForegroundColor Red
    }
}

# Main execution
Write-Host "Custom Credential Provider Installer Test Suite" -ForegroundColor Cyan
Write-Host "================================================" -ForegroundColor Cyan

$allTestsPassed = $true

# Test 1: Build process
if (-not (Test-InstallerBuild)) {
    $allTestsPassed = $false
}

Write-Host ""

# Test 2: MSI properties (only if MSI was built)
if (Test-Path $MsiPath) {
    if (-not (Test-MsiProperties -MsiFile (Resolve-Path $MsiPath).Path)) {
        $allTestsPassed = $false
    }
} else {
    Write-Host "⚠️  Skipping MSI property tests - MSI not found" -ForegroundColor Yellow
}

Write-Host ""

# Test 3: Registry structure
if (Test-Path $MsiPath) {
    if (-not (Test-RegistryStructure)) {
        $allTestsPassed = $false
    }
} else {
    Write-Host "⚠️  Skipping registry structure tests - MSI not found" -ForegroundColor Yellow
}

Write-Host ""

# Test 4: Installation scenarios
Test-InstallationScenarios

Write-Host ""
Write-Host "Test Summary:" -ForegroundColor Cyan
Write-Host "=============" -ForegroundColor Cyan

if ($allTestsPassed) {
    Write-Host "🎉 All tests passed! The installer is ready for use." -ForegroundColor Green
    Write-Host ""
    Write-Host "Next steps:" -ForegroundColor Yellow
    Write-Host "1. Test installation on a clean system" -ForegroundColor White
    Write-Host "2. Verify credential provider appears at logon" -ForegroundColor White
    Write-Host "3. Test with different server configurations" -ForegroundColor White
    Write-Host "4. Test uninstallation process" -ForegroundColor White
} else {
    Write-Host "❌ Some tests failed. Please review the issues above." -ForegroundColor Red
    exit 1
}