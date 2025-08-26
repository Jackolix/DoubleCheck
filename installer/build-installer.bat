@echo off
setlocal enabledelayedexpansion

:: Default values
set "SERVER_URL=https://localhost"
set "SERVER_PORT=8443"
set "ENFORCE_MODE=all_users"
set "REQUIRE_RDP=1"

:: Parse command line arguments
:parse
if "%~1"=="" goto build
if "%~1"=="-url" (
    set "SERVER_URL=%~2"
    shift
    shift
    goto parse
)
if "%~1"=="-port" (
    set "SERVER_PORT=%~2"
    shift
    shift
    goto parse
)
if "%~1"=="-enforce" (
    set "ENFORCE_MODE=%~2"
    shift
    shift
    goto parse
)
if "%~1"=="-rdp" (
    set "REQUIRE_RDP=%~2"
    shift
    shift
    goto parse
)
if "%~1"=="-help" (
    echo Usage: build-installer.bat [options]
    echo.
    echo Options:
    echo   -url ^<server_url^>     Server URL ^(default: https://localhost^)
    echo   -port ^<port^>          Server port ^(default: 8443^)
    echo   -enforce ^<mode^>       Enforcement mode: all_users, registered_only, rdp_only ^(default: all_users^)
    echo   -rdp ^<0^|1^>           Require 2FA for RDP: 0=no, 1=yes ^(default: 1^)
    echo   -help                 Show this help
    echo.
    echo Example:
    echo   build-installer.bat -url https://myserver.com -port 8080 -enforce registered_only -rdp 0
    goto end
)
shift
goto parse

:build
echo Building MSI installer with the following configuration:
echo   Server URL: !SERVER_URL!
echo   Server Port: !SERVER_PORT!
echo   Enforcement Mode: !ENFORCE_MODE!
echo   Require RDP 2FA: !REQUIRE_RDP!
echo.

:: Check if WiX is installed
where candle.exe >nul 2>&1
if errorlevel 1 (
    echo ERROR: WiX Toolset not found in PATH
    echo Please install WiX Toolset v3.11 or newer from https://wixtoolset.org/
    exit /b 1
)

:: Check if DLL exists
if not exist "..\windows-credential-provider\x64\Release\SampleV2CredentialProvider.dll" (
    echo ERROR: Credential provider DLL not found
    echo Please build the credential provider first using Visual Studio
    exit /b 1
)

:: Create output directory
if not exist "bin\Release" mkdir "bin\Release"

:: Compile the WiX source
echo Compiling WiX source...
candle.exe -ext WixUIExtension -ext WixUtilExtension ^
    -dSourceDir=.. ^
    -dSERVER_URL=!SERVER_URL! ^
    -dSERVER_PORT=!SERVER_PORT! ^
    -dENFORCE_MODE=!ENFORCE_MODE! ^
    -dREQUIRE_RDP=!REQUIRE_RDP! ^
    -out "obj\CredentialProvider.wixobj" ^
    "CredentialProvider.wxs"

if errorlevel 1 (
    echo ERROR: Compilation failed
    exit /b 1
)

:: Link the MSI
echo Linking MSI package...
light.exe -ext WixUIExtension -ext WixUtilExtension ^
    -out "bin\Release\CustomCredentialProvider.msi" ^
    "obj\CredentialProvider.wixobj"

if errorlevel 1 (
    echo ERROR: Linking failed
    exit /b 1
)

echo.
echo SUCCESS: MSI installer created at: bin\Release\CustomCredentialProvider.msi
echo.
echo To install with custom parameters:
echo   msiexec /i "bin\Release\CustomCredentialProvider.msi" SERVER_URL=!SERVER_URL! SERVER_PORT=!SERVER_PORT! ENFORCE_MODE=!ENFORCE_MODE! REQUIRE_RDP=!REQUIRE_RDP!

:end
endlocal