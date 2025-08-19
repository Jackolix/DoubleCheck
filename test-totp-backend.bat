@echo off
echo Testing 2FA Go Backend with TOTP Support
echo.

echo Testing health endpoint...
curl -X GET http://localhost:8080/api/v1/health
echo.
echo.

echo Testing machine registration...
curl -X POST http://localhost:8080/api/v1/auth/machine/register ^
  -H "Content-Type: application/json" ^
  -d "{\"machine_guid\":\"test-machine-123\",\"hostname\":\"TEST-PC\",\"ip_address\":\"192.168.1.100\",\"os_version\":\"Windows 11\",\"credential_provider_version\":\"2.0.0\"}"
echo.
echo.

echo Testing user status (before registration)...
curl -X GET "http://localhost:8080/api/v1/users/testuser/status?domain=TESTDOMAIN"
echo.
echo.

echo Testing TOTP registration for user testuser@TESTDOMAIN...
curl -X POST http://localhost:8080/api/v1/totp/register ^
  -H "Content-Type: application/json" ^
  -d "{\"username\":\"testuser\",\"domain\":\"TESTDOMAIN\"}"
echo.
echo.

echo ====================================================================
echo IMPORTANT: Copy the QR code data from above and scan with your
echo authenticator app (Google Authenticator, Authy, etc.)
echo Then get the current 6-digit code from your app to test verification.
echo ====================================================================
echo.

set /p otp_code="Enter the 6-digit TOTP code from your authenticator app: "
echo.

echo Testing TOTP verification with code: %otp_code%
curl -X POST http://localhost:8080/api/v1/totp/verify ^
  -H "Content-Type: application/json" ^
  -d "{\"username\":\"testuser\",\"domain\":\"TESTDOMAIN\",\"otp_code\":\"%otp_code%\"}"
echo.
echo.

echo Testing user status (after registration)...
curl -X GET "http://localhost:8080/api/v1/users/testuser/status?domain=TESTDOMAIN"
echo.
echo.

echo Testing authentication with the same TOTP code...
curl -X POST http://localhost:8080/api/v1/auth/validate ^
  -H "Content-Type: application/json" ^
  -d "{\"machine_guid\":\"test-machine-123\",\"username\":\"testuser\",\"domain\":\"TESTDOMAIN\",\"otp_code\":\"%otp_code%\",\"method_type\":\"totp\",\"session_id\":\"test-session\"}"
echo.
echo.

echo Testing authentication with unregistered user...
curl -X POST http://localhost:8080/api/v1/auth/validate ^
  -H "Content-Type: application/json" ^
  -d "{\"machine_guid\":\"test-machine-123\",\"username\":\"newuser\",\"domain\":\"TESTDOMAIN\",\"otp_code\":\"123456\",\"method_type\":\"totp\",\"session_id\":\"test-session\"}"
echo.
echo.

echo Done! Check if TOTP registration and validation worked correctly.
pause