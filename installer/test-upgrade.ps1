# Tests upgrading the client MSI: a failed upgrade must leave the old version
# working, also while the sign-in DLL is in use. For CI and throwaway virtual
# machines only: it installs and uninstalls DoubleCheck. Needs administrator
# rights; Windows PowerShell 5.1.
#
#   test-upgrade.ps1 -Old DoubleCheck-2.6.0.msi -New DoubleCheck.msi -NewVersion 2.6.1
#
# The machine must not have DoubleCheck installed. NewVersion has to be higher
# than the old version.

param(
    [Parameter(Mandatory)][string]$Old,
    [Parameter(Mandatory)][string]$New,
    [Parameter(Mandatory)][string]$NewVersion
)

$ErrorActionPreference = 'Stop'
$Old = (Resolve-Path $Old).Path
$New = (Resolve-Path $New).Path
$provider = '{5fd3d285-0dd9-4362-8855-e0abaacd4af6}'
$filter = '{ee577068-fb7d-4be2-9f2e-2153b13f415c}'
$auth = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication'
$winlogon = 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon'
$settings = 'HKLM:\SOFTWARE\DoubleCheck\2FA'
$dll = "$env:SystemRoot\System32\CredentialProvider.dll"
$programs = "$env:ProgramFiles\DoubleCheck"

if (Test-Path "$auth\Credential Providers\$provider") { throw 'DoubleCheck is installed here' }

$work = Join-Path $env:TEMP "DoubleCheck upgrade $([guid]::NewGuid().ToString('N'))"
$null = New-Item -ItemType Directory $work

$script:failures = 0
function Check([string]$what, $actual, $expected) {
    if ("$actual" -eq "$expected") { Write-Host "ok    $what" }
    else { Write-Host "FAIL  ${what}: '$actual' instead of '$expected'"; $script:failures++ }
}

# Runs msiexec and returns its exit code
function Invoke-Msi([string]$name, [string]$arguments) {
    $log = Join-Path $work "$name.log"
    $process = Start-Process msiexec.exe "$arguments /qn /norestart /l*v `"$log`"" -PassThru -Wait
    Write-Host "      ${name}: msiexec returned $($process.ExitCode)"
    if ($process.ExitCode -notin 0, 3010) {
        Select-String -Path $log -Pattern 'Return value 3', 'TestFailure' | Select-Object -First 5 | ForEach-Object { Write-Host "      $($_.Line)" }
    }
    $process.ExitCode
}

function Get-Hash([string]$path) {
    if (Test-Path $path) { (Get-FileHash $path).Hash } else { 'missing' }
}

# What decides whether the sign-in is protected, and what an upgrade must keep
function Get-State {
    $values = Get-ItemProperty $settings -ErrorAction SilentlyContinue
    [ordered]@{
        'sign-in DLL'         = Get-Hash $dll
        'RegisterUI'          = Get-Hash "$programs\RegisterUI.exe"
        'desktop launcher'    = Get-Hash "$programs\DoubleCheckLogon.exe"
        'provider registered' = Test-Path "$auth\Credential Providers\$provider"
        'filter registered'   = Test-Path "$auth\Credential Provider Filters\$filter"
        'DLL registered'      = (Get-ItemProperty "HKLM:\SOFTWARE\Classes\CLSID\$provider\InprocServer32" -ErrorAction SilentlyContinue).'(default)'
        'Userinit'            = (Get-ItemProperty $winlogon).Userinit
        'updater'             = Get-Hash "$programs\DoubleCheckUpdate.exe"
        'updater task'        = "$((Get-ScheduledTask 'DoubleCheck Update' -ErrorAction SilentlyContinue).Actions.Execute)"
        'ServerEndpoint'      = $values.ServerEndpoint
        'HideOtherProviders'  = $values.HideOtherProviders
        'registration'        = $values.UpgradeTest
        'installed versions'  = @(Get-ChildItem HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall |
            Where-Object { $_.GetValue('DisplayName') -eq 'DoubleCheck' } |
            ForEach-Object { $_.GetValue('DisplayVersion') }) -join ', '
    }
}

# Windows must not delete or replace the DLL at the next restart
function Check-Restart([string]$name) {
    $pending = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager' -ErrorAction SilentlyContinue).PendingFileRenameOperations
    Check "${name}: nothing happens to the DLL at the next restart" (@($pending) -like '*\System32\CredentialProvider.dll') ''
}

# Holds the DLL like the sign-in screen does
function Start-DllUser {
    $code = 'Add-Type -Namespace T -Name K -MemberDefinition ''[DllImport("kernel32", CharSet=CharSet.Unicode)] public static extern IntPtr LoadLibrary(string f);'';' +
            "if ([T.K]::LoadLibrary('$dll') -eq [IntPtr]::Zero) { exit 1 }; Set-Content '$work\loaded' 1; Start-Sleep 600"
    Remove-Item "$work\loaded" -ErrorAction SilentlyContinue
    $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($code))
    $process = Start-Process powershell.exe "-NoProfile -EncodedCommand $encoded" -PassThru -WindowStyle Hidden
    for ($i = 0; $i -lt 60 -and -not (Test-Path "$work\loaded"); $i++) { Start-Sleep -Milliseconds 500 }
    Check 'the DLL is in use' (Test-Path "$work\loaded") $true
    $process
}
function Stop-DllUser($process) {
    Write-Host "      the program using the DLL was $(if ($process.HasExited) { 'closed by the installer' } else { 'left running' })"
    if (-not $process.HasExited) { $process.Kill(); $process.WaitForExit() }
}

# Looks all the time whether the sign-in is protected, and notes when it is not
function Start-Watch {
    $code = "`$f = [IO.File]::CreateText('$work\watch'); `$f.AutoFlush = `$true; `$f.WriteLine('started'); `$hklm = [Microsoft.Win32.Registry]::LocalMachine;" +
            "while (`$true) { foreach (`$k in 'Credential Providers\$provider', 'Credential Provider Filters\$filter') {" +
            "`$r = `$hklm.OpenSubKey('SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\' + `$k); if (`$r) { `$r.Close() } else { `$f.WriteLine(`$k) } } }"
    Remove-Item "$work\watch" -ErrorAction SilentlyContinue
    $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($code))
    $process = Start-Process powershell.exe "-NoProfile -EncodedCommand $encoded" -PassThru -WindowStyle Hidden
    for ($i = 0; $i -lt 60 -and -not (Test-Path "$work\watch"); $i++) { Start-Sleep -Milliseconds 500 }
    $process
}
function Stop-Watch($process) {  # returns what was missing at some moment
    $process.Kill(); $process.WaitForExit()
    $lines = @(Get-Content "$work\watch")
    Check 'the sign-in was watched' $lines[0] 'started'
    @($lines | Select-Object -Skip 1 | Select-Object -Unique) -join ', '
}

# Windows Installer's automation interface, which PowerShell can only call by name
function Invoke-Com($object, [string]$name, [object[]]$arguments, [string]$kind = 'InvokeMethod') {
    $object.GetType().InvokeMember($name, $kind, $null, $object, $arguments)
}
function Open-Msi([string]$path, [int]$mode) {  # 0: read, 1: change
    Invoke-Com (New-Object -ComObject WindowsInstaller.Installer) 'OpenDatabase' @($path, $mode)
}
function Invoke-MsiSql($database, [string]$sql) {  # returns the first column of the first row
    $view = Invoke-Com $database 'OpenView' @($sql)
    $null = Invoke-Com $view 'Execute' @()
    if ($sql -like 'SELECT *') {
        $record = Invoke-Com $view 'Fetch' @()
        if ($record) { Invoke-Com $record 'StringData' @(1) 'GetProperty' }
    }
    $null = Invoke-Com $view 'Close' @()
}
function Close-Com { [gc]::Collect(); [gc]::WaitForPendingFinalizers() }
function Get-UpgradeCode([string]$path) {
    Invoke-MsiSql (Open-Msi $path 0) 'SELECT `Value` FROM `Property` WHERE `Property` = ''UpgradeCode'''
    Close-Com
}

# Since 2.7.0 an old version leaves its registration for the new one to overwrite
function Test-KeepsRegistration([string]$path) {
    $condition = Invoke-MsiSql (Open-Msi $path 0) "SELECT ``Condition`` FROM ``InstallExecuteSequence`` WHERE ``Action`` = 'RemoveRegistryValues'"
    Close-Com
    "$condition" -like '*UPGRADINGPRODUCTCODE*'
}

# A copy of the new MSI that fails at the very end, after everything is installed
function New-FailingMsi {
    $path = Join-Path $work 'failing.msi'
    Copy-Item $New $path
    Set-ItemProperty $path IsReadOnly $false
    $database = Open-Msi $path 1
    $end = [int](Invoke-MsiSql $database 'SELECT `Sequence` FROM `InstallExecuteSequence` WHERE `Action` = ''InstallFinalize''')
    # 3106: a deferred command line, run as SYSTEM, whose exit code counts (like RestoreUserinit)
    foreach ($sql in @(
        'INSERT INTO `CustomAction` (`Action`, `Type`, `Source`, `Target`) VALUES (''TestFailure'', 3106, ''System64Folder'', ''"[System64Folder]cmd.exe" /c exit 1'')',
        "INSERT INTO ``InstallExecuteSequence`` (``Action``, ``Sequence``) VALUES ('TestFailure', $($end - 1))")) {
        Invoke-MsiSql $database $sql
    }
    $null = Invoke-Com $database 'Commit' @()
    $null = [Runtime.InteropServices.Marshal]::FinalReleaseComObject($database)
    Close-Com
    $path
}

$user = $null
$watch = $null
$userinitBefore = (Get-ItemProperty $winlogon).Userinit
try {
    Write-Host "--- Install $(Split-Path $Old -Leaf)"
    Check 'install the old version' (Invoke-Msi 'install-old' "/i `"$Old`" SERVER_ENDPOINT=https://2fa.example.com/api/v1 HIDE_OTHER_PROVIDERS=0") 0
    Set-ItemProperty $settings UpgradeTest 'kept'  # the client writes its registration next to the settings
    $before = Get-State
    Check 'the old version is registered' $before['provider registered'] $true

    Write-Host '--- An upgrade that fails, while the DLL is in use'
    $failing = New-FailingMsi
    $user = Start-DllUser
    Check 'the upgrade fails' (Invoke-Msi 'failed-upgrade' "/i `"$failing`"") 1603
    Stop-DllUser $user
    $after = Get-State
    foreach ($key in $before.Keys) { Check "after the failure: $key" $after[$key] $before[$key] }
    Check-Restart 'after the failure'

    Write-Host '--- An upgrade that succeeds, while the DLL is in use'
    $user = Start-DllUser
    $watch = Start-Watch
    $code = Invoke-Msi 'upgrade' "/i `"$New`""
    Check "the upgrade succeeds ($code)" ($code -in 0, 3010) $true
    $missing = Stop-Watch $watch
    if (Test-KeepsRegistration $Old) { Check 'registered all the time during the upgrade' $missing '' }
    else { Write-Host "      not registered for a moment (this old version removes itself first): $missing" }
    Stop-DllUser $user
    $after = Get-State
    foreach ($key in 'provider registered', 'filter registered', 'DLL registered', 'Userinit', 'ServerEndpoint', 'HideOtherProviders', 'registration') {
        $expected = $before[$key]
        if ($key -eq 'Userinit') { $expected = "$programs\DoubleCheckLogon.exe," }
        Check "after the upgrade: $key" $after[$key] $expected
    }
    Check 'after the upgrade: installed versions' $after['installed versions'] $NewVersion
    Check 'after the upgrade: who can open the Update folder' ((Get-Acl "$programs\Update").Access.IdentityReference.Translate([Security.Principal.SecurityIdentifier]).Value -join ' ') 'S-1-5-18 S-1-5-32-544'
    Check 'after the upgrade: updater task' $after['updater task'] "`"$programs\DoubleCheckUpdate.exe`""
    foreach ($file in $dll, "$programs\RegisterUI.exe", "$programs\DoubleCheckLogon.exe", "$programs\DoubleCheckUpdate.exe") {
        Check "after the upgrade: version of $(Split-Path $file -Leaf)" (Get-Item $file).VersionInfo.FileVersion $NewVersion
    }
    Check-Restart 'after the upgrade'

    # 2.4.0 and older cannot see the new version: they have another UpgradeCode
    if ((Get-UpgradeCode $Old) -eq (Get-UpgradeCode $New)) {
        Write-Host '--- The old version does not install over the new one'
        Check 'the downgrade is refused' ((Invoke-Msi 'downgrade' "/i `"$Old`"") -ne 0) $true
        Check 'after the downgrade: installed versions' (Get-State)['installed versions'] $NewVersion
    }

    Write-Host '--- Uninstall'
    $code = Invoke-Msi 'uninstall' "/x `"$New`""
    Check "uninstalling succeeds ($code)" ($code -in 0, 3010) $true
    $after = Get-State
    Check 'after uninstalling: sign-in DLL' $after['sign-in DLL'] 'missing'
    Check 'after uninstalling: provider registered' $after['provider registered'] $false
    Check 'after uninstalling: filter registered' $after['filter registered'] $false
    Check 'after uninstalling: updater task' $after['updater task'] ''
    Check 'after uninstalling: program folder' (Test-Path $programs) $false
    Check 'after uninstalling: Userinit' $after['Userinit'] "$env:SystemRoot\system32\userinit.exe,"
}
finally {
    if ($watch -and -not $watch.HasExited) { $watch.Kill() }
    if ($user -and -not $user.HasExited) { $user.Kill() }
    if ((Get-State)['installed versions']) {
        $null = Invoke-Msi 'cleanup-new' "/x `"$New`""
        $null = Invoke-Msi 'cleanup-old' "/x `"$Old`""
    }
    Remove-Item -Recurse -Force -ErrorAction SilentlyContinue 'HKLM:\SOFTWARE\DoubleCheck'
    Set-ItemProperty $winlogon Userinit $userinitBefore
    if ($script:failures) { Write-Host "Windows Installer logs: $work" }
    else { Remove-Item -Recurse -Force -ErrorAction SilentlyContinue $work }
}
if ($script:failures) { Write-Host "$($script:failures) check(s) failed"; exit 1 }
Write-Host 'All checks passed'
exit 0
