@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem ---------------------------------------------------------------------------
rem Takes DoubleCheck out of the Windows sign-in when nobody can sign in with it.
rem
rem   disable-doublecheck.cmd                 this Windows (also in Safe Mode)
rem   disable-doublecheck.cmd /computer PC01  another PC, over the network
rem   disable-doublecheck.cmd /offline C:     a Windows that is not running, from
rem                                           the recovery environment's prompt
rem   disable-doublecheck.cmd /restore        undo it on this Windows
rem
rem It changes three registry values and nothing else. Files, settings and
rem offline secrets stay, so /restore brings DoubleCheck back:
rem
rem   - the credential provider filter is removed: all Windows sign-in options
rem     are back
rem   - the DoubleCheck credential provider is disabled
rem   - Winlogon starts the desktop itself again (Userinit)
rem
rem This is not a way around the second factor for users. It needs administrator
rem rights on the machine, or its disk: whoever has those can change the sign-in
rem anyway. BitLocker keeps the disk of a machine from being changed.
rem
rem Uses only cmd and reg.exe, because the recovery environment has no more.
rem Exit codes: 0 done, 1 failed, 2 wrong arguments.
rem ---------------------------------------------------------------------------

set "PROVIDER={5fd3d285-0dd9-4362-8855-e0abaacd4af6}"
set "FILTER={ee577068-fb7d-4be2-9f2e-2153b13f415c}"
set "AUTH=Microsoft\Windows\CurrentVersion\Authentication"
set "NT=Microsoft\Windows NT\CurrentVersion"
set "HIVE=HKLM\DoubleCheckOffline"
set "ROOT=HKLM\SOFTWARE"
set "CONFIG="
set "FAILED="

if "%~1"=="" goto local
if /i "%~1"=="/offline" goto offline
if /i "%~1"=="/computer" goto computer
if /i "%~1"=="/restore" goto restore
goto usage

:usage
echo Usage:
echo   %~nx0                  this Windows, as administrator (also in Safe Mode)
echo   %~nx0 /computer NAME   another PC, over the network
echo   %~nx0 /offline DRIVE:  a Windows that is not running, from the recovery prompt
echo   %~nx0 /restore         turn DoubleCheck on again on this Windows
exit /b 2

:local
call :require_running_windows
if errorlevel 1 exit /b 1
call :disable
goto result

:computer
if "%~2"=="" goto usage
set "ROOT=\\%~2\HKLM\SOFTWARE"
reg query "%ROOT%\%NT%" /v SystemRoot /reg:64 >nul 2>&1
if errorlevel 1 (
    echo Cannot open the registry of %~2. Check that the PC is on, that its "Remote Registry"
    echo service runs, and that you are an administrator there.
    exit /b 1
)
call :disable
if defined FAILED (
    echo.
    echo If access is denied: over the network, Windows gives no administrator rights to
    echo local accounts other than the built-in Administrator. Use a domain account.
)
goto result

:offline
if "%~2"=="" goto usage
if exist "%~2\Windows\System32\config\SOFTWARE" set "CONFIG=%~2\Windows\System32\config\SOFTWARE"
if exist "%~2\System32\config\SOFTWARE" set "CONFIG=%~2\System32\config\SOFTWARE"
if not defined CONFIG (
    echo No Windows found on %~2. The drive letters can differ in the recovery environment:
    echo try the others. If BitLocker locks the drive, unlock it first:
    echo   manage-bde -unlock %~2 -RecoveryPassword YOUR-RECOVERY-KEY
    exit /b 1
)
reg load "%HIVE%" "%CONFIG%" >nul
if errorlevel 1 (
    echo Cannot open %CONFIG%. It is in use if that Windows is running: start the
    echo script without /offline there.
    exit /b 1
)
set "ROOT=%HIVE%"
call :disable
reg unload "%HIVE%" >nul
if errorlevel 1 (
    echo Cannot close the registry of the other Windows. Run: reg unload "%HIVE%"
    set "FAILED=1"
)
goto result

:restore
call :require_running_windows
if errorlevel 1 exit /b 1
if not exist "%~dp0DoubleCheckLogon.exe" (
    echo DoubleCheckLogon.exe is not next to this script. Start the script from the
    echo folder DoubleCheck is installed in, or install DoubleCheck again.
    exit /b 1
)
reg query "%ROOT%\Classes\CLSID\%PROVIDER%\InprocServer32" /reg:64 >nul 2>&1
if errorlevel 1 (
    echo The DoubleCheck credential provider is not installed. Install DoubleCheck again.
    exit /b 1
)
rem The provider first and the filter last: the filter hides the other sign-in options.
call :delete_value "%ROOT%\%AUTH%\Credential Providers\%PROVIDER%" Disabled
call :set_value "%ROOT%\%NT%\Winlogon" Userinit REG_SZ "%~dp0DoubleCheckLogon.exe,"
if defined FAILED goto result
reg add "%ROOT%\%AUTH%\Credential Provider Filters\%FILTER%" /ve /t REG_SZ /d DoubleCheck /f /reg:64 >nul
if errorlevel 1 set "FAILED=1"
if defined FAILED goto result
echo DoubleCheck is on again from the next sign-in screen. Keep this session open and
echo test the sign-in, for example over Remote Desktop, before you sign out.
exit /b 0

:result
if defined FAILED (
    echo.
    echo NOT everything was changed, see the messages above.
    exit /b 1
)
echo DoubleCheck is out of the sign-in. Restart the PC: sign-ins then need only the
echo Windows password until you run this script with /restore or install DoubleCheck again.
exit /b 0

rem ---------------------------------------------------------------------------

rem Stops in the recovery environment, where HKLM is its own registry, and
rem without administrator rights.
:require_running_windows
reg query HKLM\SYSTEM\CurrentControlSet\Control\MiniNT >nul 2>&1
if not errorlevel 1 (
    echo This is the recovery environment. Name the drive of the Windows to change:
    echo   %~nx0 /offline C:
    exit /b 1
)
reg query HKU\S-1-5-19 >nul 2>&1
if errorlevel 1 (
    echo Run this script as administrator.
    exit /b 1
)
exit /b 0

rem Every step runs, also when one before it failed: each helps by itself.
:disable
rem The other Windows may call its drive C: while it is D: here, so ask its registry.
set "SYSROOT="
for /f "tokens=1,2,*" %%A in ('reg query "%ROOT%\%NT%" /v SystemRoot /reg:64 2^>nul') do if /i "%%A"=="SystemRoot" set "SYSROOT=%%C"
if not defined SYSROOT set "SYSROOT=C:\Windows"

call :set_value "%ROOT%\%NT%\Winlogon" Userinit REG_SZ "%SYSROOT%\system32\userinit.exe,"
call :delete_key "%ROOT%\%AUTH%\Credential Provider Filters\%FILTER%"
reg query "%ROOT%\%AUTH%\Credential Providers\%PROVIDER%" /reg:64 >nul 2>&1
if errorlevel 1 exit /b 0
call :set_value "%ROOT%\%AUTH%\Credential Providers\%PROVIDER%" Disabled REG_DWORD 1
exit /b 0

:set_value
reg add "%~1" /v %2 /t %3 /d "%~4" /f /reg:64 >nul
if errorlevel 1 (
    echo FAILED to set %2 in %~1
    set "FAILED=1"
)
exit /b 0

:delete_key
reg query "%~1" /reg:64 >nul 2>&1
if errorlevel 1 exit /b 0
reg delete "%~1" /f /reg:64 >nul
if errorlevel 1 (
    echo FAILED to delete %~1
    set "FAILED=1"
)
exit /b 0

:delete_value
reg query "%~1" /v %2 /reg:64 >nul 2>&1
if errorlevel 1 exit /b 0
reg delete "%~1" /v %2 /f /reg:64 >nul
if errorlevel 1 (
    echo FAILED to delete %2 in %~1
    set "FAILED=1"
)
exit /b 0
