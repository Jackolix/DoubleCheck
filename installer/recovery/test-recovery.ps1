# Tests disable-doublecheck.cmd and DoubleCheckLogon.exe. For CI and throwaway
# virtual machines only: it needs administrator rights, writes the registry keys
# of an installed DoubleCheck and starts userinit.exe. Windows PowerShell 5.1.
#
# The machine must not have DoubleCheck installed. Build RegisterUI.sln in
# Release|x64 first.

$ErrorActionPreference = 'Stop'
$provider = '{5fd3d285-0dd9-4362-8855-e0abaacd4af6}'
$filter = '{ee577068-fb7d-4be2-9f2e-2153b13f415c}'
$auth = 'Microsoft\Windows\CurrentVersion\Authentication'
$winlogon = 'Microsoft\Windows NT\CurrentVersion\Winlogon'
$launcher = Join-Path $PSScriptRoot '..\..\RegisterUI\x64\Release\DoubleCheckLogon.exe'

if (Test-Path "HKLM:\SOFTWARE\$auth\Credential Providers\$provider") { throw 'DoubleCheck is installed here' }

# A folder with a space, like Program Files
$work = Join-Path $env:TEMP "DoubleCheck test $([guid]::NewGuid().ToString('N'))"
$null = New-Item -ItemType Directory $work
$script = Join-Path $work 'disable-doublecheck.cmd'
Copy-Item (Join-Path $PSScriptRoot 'disable-doublecheck.cmd') $script
Copy-Item $launcher $work

$script:failures = 0
function Check([string]$what, $actual, $expected) {
    if ("$actual" -eq "$expected") { Write-Host "ok    $what" }
    else { Write-Host "FAIL  ${what}: '$actual' instead of '$expected'"; $script:failures++ }
}
function Invoke-Recovery([string[]]$arguments, [int]$expected) {
    & $script @arguments | Out-Host
    Check "exit code of '$arguments'" $LASTEXITCODE $expected
}
function Install-Keys([string]$root) {
    $null = New-Item -Force "$root\$auth\Credential Providers\$provider" -Value 'DoubleCheck'
    $null = New-Item -Force "$root\$auth\Credential Provider Filters\$filter" -Value 'DoubleCheck'
}
function Check-Keys([string]$name, [string]$root, [bool]$disabled, [string]$userinit) {
    $value = (Get-ItemProperty "$root\$auth\Credential Providers\$provider").Disabled
    $expectedValue = ''
    if ($disabled) { $expectedValue = '1' }
    Check "${name}: provider's Disabled" $value $expectedValue
    Check "${name}: filter registered" (Test-Path "$root\$auth\Credential Provider Filters\$filter") (-not $disabled)
    Check "${name}: Userinit" (Get-ItemProperty "$root\$winlogon").Userinit $userinit
}

$userinitBefore = (Get-ItemProperty "HKLM:\SOFTWARE\$winlogon").Userinit
$live = 'HKLM:\SOFTWARE'
$fixture = 'HKLM:\SOFTWARE\DoubleCheckTestFixture'
$standard = "$env:SystemRoot\system32\userinit.exe,"
try {
    Write-Host '--- This Windows'
    Install-Keys $live
    $null = New-Item -Force "$live\Classes\CLSID\$provider\InprocServer32" -Value 'none.dll'
    Set-ItemProperty "$live\$winlogon" Userinit "$work\DoubleCheckLogon.exe,"
    Invoke-Recovery @() 0
    Check-Keys 'disabled' $live $true $standard
    Invoke-Recovery @() 0
    Check-Keys 'disabled twice' $live $true $standard
    Invoke-Recovery @('/restore') 0
    Check-Keys 'restored' $live $false "$work\DoubleCheckLogon.exe,"
    Invoke-Recovery @('/nonsense') 2

    Write-Host '--- A Windows that is not running, installed on another drive letter'
    Install-Keys $fixture
    $null = New-Item -Force "$fixture\$winlogon"
    Set-ItemProperty "$fixture\$winlogon" Userinit 'E:\Program Files\DoubleCheck\DoubleCheckLogon.exe,'
    Set-ItemProperty "$fixture\Microsoft\Windows NT\CurrentVersion" SystemRoot 'E:\WINDOWS'
    $config = Join-Path $work 'disk\Windows\System32\config'
    $null = New-Item -ItemType Directory $config
    reg.exe save HKLM\SOFTWARE\DoubleCheckTestFixture "$config\SOFTWARE" | Out-Null
    Check 'fixture saved' $LASTEXITCODE 0
    Invoke-Recovery @('/offline', "$work\disk") 0
    reg.exe load HKLM\DoubleCheckTest "$config\SOFTWARE" | Out-Null
    Check 'fixture loaded' $LASTEXITCODE 0
    Check-Keys 'offline' 'HKLM:\DoubleCheckTest' $true 'E:\WINDOWS\system32\userinit.exe,'
    Check-Keys 'this Windows is untouched' $live $false "$work\DoubleCheckLogon.exe,"
    Invoke-Recovery @('/offline', "$work\none") 1

    Write-Host '--- Desktop launcher'
    $log = "C:\ProgramData\DoubleCheck\logs\logon-${env:USERDOMAIN}_${env:USERNAME}.log"
    $null = New-Item -ItemType Directory -Force (Split-Path $log)
    function Check-Launcher([string]$name, [string]$expected) {
        Remove-Item $log -ErrorAction SilentlyContinue
        $process = Start-Process "$work\DoubleCheckLogon.exe" -PassThru
        if (-not $process.WaitForExit(60000)) { $process.Kill() }
        $line = "$(Get-Content $log -ErrorAction SilentlyContinue)"
        Check "${name} ($line)" ($line -like "*$expected*") $true
    }
    Check-Launcher 'RegisterUI missing' 'RegisterUI did not start*Starting the desktop without RegisterUI'
    foreach ($case in @(@(0, 'ended unexpectedly*Starting the desktop without RegisterUI'),
                        @(1, 'ended unexpectedly*Starting the desktop without RegisterUI'),
                        @(0x4442, 'RegisterUI ended, starting the desktop'), @(0x4443, 'signs the user out, no desktop'))) {
        Remove-Item "$work\RegisterUI.exe" -ErrorAction SilentlyContinue
        Add-Type -OutputType WindowsApplication -OutputAssembly "$work\RegisterUI.exe" -TypeDefinition (
            "public class Stub$($case[0]) { public static int Main(string[] a) { return a.Length == 1 && a[0] == `"--sign-in`" ? $($case[0]) : 99; } }")
        Check-Launcher "RegisterUI returns $($case[0])" $case[1]
    }
}
finally {
    Set-ItemProperty "$live\$winlogon" Userinit $userinitBefore
    Remove-Item -Recurse -Force -ErrorAction SilentlyContinue @(
        "$live\$auth\Credential Providers\$provider", "$live\$auth\Credential Provider Filters\$filter",
        "$live\Classes\CLSID\$provider", $fixture)
    [gc]::Collect(); [gc]::WaitForPendingFinalizers()
    cmd.exe /c 'reg unload HKLM\DoubleCheckTest >nul 2>&1'
    Remove-Item -Recurse -Force -ErrorAction SilentlyContinue $work
}
if ($script:failures) { Write-Host "$($script:failures) check(s) failed"; exit 1 }
Write-Host 'All checks passed'
exit 0
