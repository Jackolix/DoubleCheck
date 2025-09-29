# Go Backend API

HTTP API server for the 2FA credential provider system.

## What it does

- Validates TOTP codes from Windows clients
- Manages users and their 2FA settings  
- Handles machine registration
- Generates offline codes for caching
- Provides admin API for the web interface

## Running

```bash
# Install dependencies
go mod tidy

# Run in development
go run main.go

# Build for production
go build -o 2fa-backend main.go
```

Server starts on `http://localhost:8080`

## Main endpoints

**Authentication:**
- `POST /api/v1/auth/validate` - Validate TOTP code
- `POST /api/v1/auth/user/setup-totp` - Set up TOTP for user
- `POST /api/v1/auth/user/status` - Check if user needs setup

**Machines:**
- `POST /api/v1/machines/register/auto` - Register machine  
- `POST /api/v1/machines/heartbeat` - Machine check-in
- `GET /api/v1/health` - Health check

**Admin:**
- `GET /api/v1/users` - List users
- `GET /api/v1/machines` - List machines
- `POST /api/v1/tokens/deploy` - Create deploy token

## Database

Uses PostgreSQL with these main tables:
- `users` - User accounts and settings
- `machines` - Registered Windows machines  
- `user_2fa_methods` - TOTP secrets and backup codes
- `auth_attempts` - Login attempt logs
- `deploy_tokens` - Machine registration tokens

## Configuration

Set environment variables:
- `DB_URL` - PostgreSQL connection string
- `JWT_SECRET` - Token signing secret
- `PORT` - Server port (default 8080)

## Testing

```bash
# Test auth endpoint
curl -X POST http://localhost:8080/api/v1/auth/validate \
  -H "Content-Type: application/json" \
  -d '{
    "machine_guid": "test-123",
    "username": "testuser", 
    "domain": "TESTDOMAIN",
    "otp_code": "123456"
  }'

# Health check
curl http://localhost:8080/api/v1/health
```