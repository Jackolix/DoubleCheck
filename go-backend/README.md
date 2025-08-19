# 2FA Go Backend

A simple Go backend for testing the Windows Credential Provider's network functionality.

## Features

- Basic OTP validation
- Machine registration
- Health checks
- CORS enabled for testing
- Simple in-memory storage

## Running the server

```bash
# Install dependencies
go mod tidy

# Run the server
go run main.go
```

The server will start on `http://localhost:8080`

## API Endpoints

### POST /api/v1/auth/validate
Validate an OTP code for authentication.

**Request:**
```json
{
  "machine_guid": "550e8400-e29b-41d4-a716-446655440000",
  "username": "john.doe",
  "domain": "CONTOSO",
  "otp_code": "123456",
  "method_type": "totp",
  "session_id": "sess_12345"
}
```

**Response:**
```json
{
  "success": true,
  "message": "Authentication successful",
  "cache_duration_hours": 24,
  "offline_codes": [
    {
      "otp_hash": "hash_of_valid_otp_1",
      "valid_until": "2024-01-15T10:00:00Z"
    }
  ]
}
```

### POST /api/v1/auth/machine/register
Register a new machine with the backend.

**Request:**
```json
{
  "machine_guid": "550e8400-e29b-41d4-a716-446655440000",
  "hostname": "DESKTOP-ABC123",
  "ip_address": "192.168.1.100",
  "os_version": "Windows 11",
  "credential_provider_version": "1.0.0"
}
```

### GET /api/v1/health
Health check endpoint.

## Valid OTP Codes (for testing)

- `123456`
- `654321` 
- `111111`
- `000000` (emergency code)

## Testing with curl

```bash
# Test authentication
curl -X POST http://localhost:8080/api/v1/auth/validate \
  -H "Content-Type: application/json" \
  -d '{
    "machine_guid": "test-machine-123",
    "username": "testuser",
    "domain": "TESTDOMAIN", 
    "otp_code": "123456",
    "method_type": "totp",
    "session_id": "test-session"
  }'

# Test machine registration
curl -X POST http://localhost:8080/api/v1/auth/machine/register \
  -H "Content-Type: application/json" \
  -d '{
    "machine_guid": "test-machine-123",
    "hostname": "TEST-PC",
    "ip_address": "192.168.1.100",
    "os_version": "Windows 11",
    "credential_provider_version": "1.0.0"
  }'

# Test health check
curl http://localhost:8080/api/v1/health
```