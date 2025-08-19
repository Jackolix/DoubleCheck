@echo off
echo Testing QR Code Display System
echo.

echo 1. Testing TOTP registration for testuser@TESTDOMAIN...
curl -X POST http://localhost:8080/api/v1/totp/register ^
  -H "Content-Type: application/json" ^
  -d "{\"username\":\"testuser\",\"domain\":\"TESTDOMAIN\"}"
echo.
echo.

echo 2. Opening QR code in web browser...
start "" "http://localhost:8080/api/v1/qr/testuser?domain=TESTDOMAIN"
echo.

echo 3. QR code should now be visible in your browser!
echo.
echo Scan the QR code with your authenticator app, then test with:
echo.

set /p otp_code="Enter the 6-digit TOTP code from your authenticator app: "
echo.

echo 4. Testing TOTP verification with your code...
curl -X POST http://localhost:8080/api/v1/totp/verify ^
  -H "Content-Type: application/json" ^
  -d "{\"username\":\"testuser\",\"domain\":\"TESTDOMAIN\",\"otp_code\":\"%otp_code%\"}"
echo.
echo.

echo 5. Testing authentication with the same code...
curl -X POST http://localhost:8080/api/v1/auth/validate ^
  -H "Content-Type: application/json" ^
  -d "{\"machine_guid\":\"test-machine-123\",\"username\":\"testuser\",\"domain\":\"TESTDOMAIN\",\"otp_code\":\"%otp_code%\",\"method_type\":\"totp\",\"session_id\":\"test-session\"}"
echo.
echo.

echo Done! Check if everything worked correctly.
pause