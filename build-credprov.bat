@echo off
echo Building 2FA Credential Provider...
echo.

cd windows-credential-provider

echo Cleaning previous build...
if exist x64\Release rmdir /s /q x64\Release
if exist SampleV2.98E74D71 rmdir /s /q SampleV2.98E74D71

echo.
echo Building Release x64 configuration...
MSBuild SampleV2CredentialProvider.sln /p:Configuration=Release /p:Platform=x64 /p:UseEnv=true

if %ERRORLEVEL% EQU 0 (
    echo.
    echo ✓ Build successful!
    echo.
    echo Built files:
    dir x64\Release\*.dll
    echo.
    echo To register the credential provider run:
    echo   regsvr32 x64\Release\SampleV2CredentialProvider.dll
    echo.
    echo To apply registry settings run:
    echo   reg import register.reg
    echo.
    echo ⚠️ WARNING: Only do this on a test machine!
) else (
    echo.
    echo ✗ Build failed!
    echo.
    echo Make sure you have:
    echo 1. Visual Studio or Build Tools for Visual Studio installed
    echo 2. Run this from a Developer Command Prompt
    echo.
    echo Or try opening SampleV2CredentialProvider.sln in Visual Studio
)

echo.
pause