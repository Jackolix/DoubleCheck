@echo off
echo Testing 2FA Go Backend
echo.

echo Testing health endpoint...
curl -X GET http://localhost:8080/api/v1/health
echo.
echo.

echo Testing machine registration...
curl -X POST http://localhost:8080/api/v1/auth/machine/register ^
  -H "Content-Type: application/json" ^
  -d "{\"machine_guid\":\"test-machine-123\",\"hostname\":\"TEST-PC\",\"ip_address\":\"192.168.1.100\",\"os_version\":\"Windows 11\",\"credential_provider_version\":\"1.0.0\"}"
echo.
echo.

echo Testing OTP validation with valid code (123456)...
curl -X POST http://localhost:8080/api/v1/auth/validate ^
  -H "Content-Type: application/json" ^
  -d "{\"machine_guid\":\"test-machine-123\",\"username\":\"testuser\",\"domain\":\"TESTDOMAIN\",\"otp_code\":\"123456\",\"method_type\":\"totp\",\"session_id\":\"test-session\"}"
echo.
echo.

echo Testing OTP validation with invalid code (999999)...
curl -X POST http://localhost:8080/api/v1/auth/validate ^
  -H "Content-Type: application/json" ^
  -d "{\"machine_guid\":\"test-machine-123\",\"username\":\"testuser\",\"domain\":\"TESTDOMAIN\",\"otp_code\":\"999999\",\"method_type\":\"totp\",\"session_id\":\"test-session\"}"
echo.
echo.

echo Done!
pause