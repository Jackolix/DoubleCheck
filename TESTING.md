# Testing the 2FA System

This document describes how to test the network functionality between the Windows Credential Provider and the Go backend.

## Prerequisites

1. **Go Runtime**: Make sure Go is installed on your system
2. **Build Tools**: Visual Studio or Build Tools for Visual Studio for compiling the credential provider
3. **curl**: For testing the backend API (usually available on Windows 10/11)

## Step 1: Start the Go Backend

1. Open a command prompt/PowerShell as Administrator
2. Navigate to the go-backend directory:
   ```cmd
   cd C:\Development\custom-credential-provider\go-backend
   ```

3. Install dependencies and run the server:
   ```cmd
   go mod tidy
   go run main.go
   ```

4. You should see output like:
   ```
   Starting 2FA Go Backend Server on :8080
   Available endpoints:
     POST /api/v1/auth/validate
     POST /api/v1/auth/machine/register
     POST /api/v1/auth/machine/heartbeat
     GET  /api/v1/health
   ```

## Step 2: Test the Backend API

Run the test script to verify the backend is working:

```cmd
cd C:\Development\custom-credential-provider
test-backend.bat
```

This will test:
- Health check endpoint
- Machine registration
- Valid OTP validation (code: 123456)
- Invalid OTP validation (code: 999999)

Expected results:
- Health check should return status "healthy"
- Machine registration should return success: true
- Valid OTP should return success: true
- Invalid OTP should return success: false

## Step 3: Build the Credential Provider

1. Open Visual Studio or Developer Command Prompt
2. Navigate to the credential provider directory:
   ```cmd
   cd C:\Development\custom-credential-provider\windows-credential-provider
   ```

3. Build the project:
   ```cmd
   MSBuild SampleV2CredentialProvider.sln /p:Configuration=Release /p:Platform=x64
   ```

4. The built DLL will be in: `x64\Release\SampleV2CredentialProvider.dll`

## Step 4: Register the Credential Provider (TESTING ONLY)

⚠️ **WARNING**: Only do this on a test machine or VM. Registering a credential provider affects Windows login.

1. Open an elevated command prompt (Run as Administrator)
2. Navigate to the credential provider directory
3. Register the DLL:
   ```cmd
   regsvr32 x64\Release\SampleV2CredentialProvider.dll
   ```

4. Apply the registry settings:
   ```cmd
   reg import register.reg
   ```

## Step 5: Test End-to-End Authentication

1. **Make sure the Go backend is still running** (from Step 1)

2. **Lock the Windows screen** (Windows+L) or **Log out**

3. **Attempt to login** with any valid Windows user

4. **Expected behavior**:
   - You should see the custom 2FA login tile
   - Enter your Windows password first
   - The credential provider should show an OTP field
   - Enter one of the valid test OTP codes: `123456`, `654321`, `111111`, or `000000`
   - The login should proceed if the Go backend validates the OTP

## Step 6: Monitor Logs

### Backend Logs
The Go backend logs all requests to the console. You should see logs like:
```
Auth request from machine test-machine-123 for user DOMAIN\username with OTP 123456
Authentication successful for user DOMAIN\username
```

### Credential Provider Logs
1. Use DebugView from Microsoft Sysinternals to see real-time debug output
2. Or check the application logs in the configured log file location

### Windows Event Logs
Check Windows Event Viewer > Windows Logs > System for any credential provider related events.

## Valid Test OTP Codes

The Go backend accepts these OTP codes for testing:
- `123456`
- `654321`
- `111111` 
- `000000` (emergency code)

## Troubleshooting

### Backend Not Responding
- Check if the Go server is running on port 8080
- Verify no firewall is blocking localhost connections
- Test with: `curl http://localhost:8080/api/v1/health`

### Credential Provider Not Appearing
- Verify the DLL was registered successfully
- Check the registry entries were applied
- Restart the computer if necessary

### Authentication Failing
- Check the backend logs for incoming requests
- Verify the credential provider is using the correct endpoint (localhost:8080)
- Use valid test OTP codes listed above

### Network Fallback
If the network request fails, the credential provider will fall back to local validation using the codes configured in ConfigService.h:
- `123456`
- `654321`
- `111111`

## Cleanup (After Testing)

To remove the credential provider after testing:

1. **Unregister the DLL**:
   ```cmd
   regsvr32 /u x64\Release\SampleV2CredentialProvider.dll
   ```

2. **Remove registry entries**:
   ```cmd
   reg import Unregister.reg
   ```

3. **Restart the computer** to ensure all changes take effect

## Next Steps

After successful testing, you can:

1. **Replace the hardcoded OTP codes** with real TOTP validation
2. **Add proper machine registration** with actual GUIDs
3. **Implement offline caching** for when the backend is unavailable
4. **Add proper error handling** and user feedback
5. **Add HTTPS support** for production deployment

## Security Notes

⚠️ This is a **development/testing version** with:
- Hardcoded OTP codes
- HTTP (not HTTPS) communication
- Minimal error handling
- Debug logging enabled

**Do not use this in production without proper security hardening!**