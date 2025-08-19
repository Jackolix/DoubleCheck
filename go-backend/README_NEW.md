# Enhanced 2FA Go Backend

## Overview

This is a comprehensive Enterprise 2FA authentication backend written in Go with PostgreSQL support. It implements the complete client registration and authentication flows as described in the project documentation.

## Features

- **Three Registration Modes**:
  - Automatic registration (for development/testing)
  - Deploy token registration (for mass deployment via GPO/Intune)
  - Manual token registration (for high-security environments)

- **Complete Authentication Flow**:
  - User status checking
  - TOTP setup and verification
  - OTP validation with offline caching
  - Account lockout protection

- **Security Features**:
  - Client secret authentication
  - Request signing and validation
  - Brute force protection
  - Audit logging
  - Encrypted secret storage

- **Enterprise Features**:
  - PostgreSQL database with comprehensive schema
  - Automatic data cleanup
  - Health checks
  - Structured logging
  - Middleware for authentication and CORS

## Quick Start

### Prerequisites

- Go 1.23+
- PostgreSQL 15+
- Git

### Database Setup

1. **Install PostgreSQL** (if not already installed)
2. **Create database and user**:
   ```sql
   CREATE DATABASE twofa_db;
   CREATE USER twofa_user WITH PASSWORD 'your_password';
   GRANT ALL PRIVILEGES ON DATABASE twofa_db TO twofa_user;
   ```

3. **Initialize schema**:
   ```bash
   psql -U twofa_user -d twofa_db -f database/schema.sql
   ```

### Backend Setup

1. **Clone and navigate to backend**:
   ```bash
   cd go-backend
   ```

2. **Install dependencies**:
   ```bash
   go mod tidy
   ```

3. **Configure environment**:
   ```bash
   cp .env.example .env
   # Edit .env with your database credentials
   ```

4. **Run the server**:
   ```bash
   go run main.go
   ```

The server will start on `http://localhost:8080`

## API Endpoints

### Machine Registration

#### Automatic Registration
```http
POST /api/v1/machines/register/auto
Content-Type: application/json

{
  "machine_guid": "550e8400-e29b-41d4-a716-446655440000",
  "hostname": "DESKTOP-ABC123",
  "os_version": "Windows 11 Pro 22H2",
  "credential_provider_version": "1.0.0"
}
```

#### Deploy Token Registration
```http
POST /api/v1/machines/register/deploy-token
Content-Type: application/json

{
  "deploy_token": "dt_1234567890abcdef...",
  "machine_guid": "550e8400-e29b-41d4-a716-446655440000",
  "hostname": "DESKTOP-ABC123",
  "os_version": "Windows 11 Pro 22H2",
  "credential_provider_version": "1.0.0"
}
```

#### Manual Token Registration
```http
POST /api/v1/machines/register/manual-token
Content-Type: application/json

{
  "manual_token": "mt_abcdef1234567890...",
  "machine_guid": "550e8400-e29b-41d4-a716-446655440000",
  "hostname": "DESKTOP-ABC123"
}
```

### Authentication

#### Check User Status
```http
POST /api/v1/auth/user/status
Authorization: Bearer cs_your_client_secret
X-Machine-GUID: 550e8400-e29b-41d4-a716-446655440000
Content-Type: application/json

{
  "username": "john.doe",
  "domain": "CONTOSO"
}
```

#### Setup TOTP
```http
POST /api/v1/auth/user/setup-totp
Authorization: Bearer cs_your_client_secret
X-Machine-GUID: 550e8400-e29b-41d4-a716-446655440000
Content-Type: application/json

{
  "username": "john.doe",
  "domain": "CONTOSO",
  "device_name": "iPhone Authenticator"
}
```

#### Validate OTP
```http
POST /api/v1/auth/validate-otp
Authorization: Bearer cs_your_client_secret
X-Machine-GUID: 550e8400-e29b-41d4-a716-446655440000
Content-Type: application/json

{
  "username": "john.doe",
  "domain": "CONTOSO",
  "otp_code": "123456",
  "method_type": "totp",
  "session_id": "sess_12345"
}
```

## Configuration

### Environment Variables

| Variable | Description | Default |
|----------|-------------|---------|
| `DB_HOST` | PostgreSQL host | `localhost` |
| `DB_PORT` | PostgreSQL port | `5432` |
| `DB_USER` | Database user | `postgres` |
| `DB_PASSWORD` | Database password | `password` |
| `DB_NAME` | Database name | `twofa_db` |
| `DB_SSL_MODE` | SSL mode | `disable` |
| `PORT` | Server port | `8080` |

### System Settings

The system behavior can be configured via the `system_settings` table:

```sql
-- Enable/disable automatic registration
UPDATE system_settings SET value = 'true' WHERE key = 'auto_registration_enabled';

-- Set 2FA enforcement mode
UPDATE system_settings SET value = '"all_users"' WHERE key = '2fa_enforcement';

-- Configure offline cache duration
UPDATE system_settings SET value = '72' WHERE key = 'offline_cache_hours';
```

## Project Structure

```
go-backend/
├── main.go                 # Main application entry point
├── database/
│   ├── database.go         # Database connection and utilities
│   └── schema.sql          # PostgreSQL schema
├── models/
│   └── models.go           # Data models and entities
├── services/
│   ├── machine_service.go  # Machine registration logic
│   └── auth_service.go     # Authentication logic
├── .env.example            # Environment template
├── go.mod                  # Go dependencies
└── README_NEW.md           # This file
```

## Database Schema

The system uses a comprehensive PostgreSQL schema with the following main tables:

- **organizations**: Multi-tenancy support
- **machines**: Registered client machines
- **users**: User accounts
- **user_2fa_methods**: TOTP and other 2FA methods
- **deploy_tokens**: Tokens for mass deployment
- **manual_tokens**: Individual machine tokens
- **auth_attempts**: Authentication audit logs
- **offline_otp_cache**: Cached codes for offline validation

## Security Features

### Client Authentication
- All API endpoints (except registration) require client secret authentication
- Client secrets are stored as SHA-256 hashes
- Secrets have configurable expiration (default: 90 days)

### User Protection
- Account lockout after failed attempts (configurable)
- Progressive delays between attempts
- Audit logging of all authentication attempts

### Data Protection
- TOTP secrets encrypted in database
- Offline codes are hashed for security
- All sensitive data properly sanitized in logs

## Testing

### Health Check
```bash
curl http://localhost:8080/api/v1/health
```

### Register a Test Machine
```bash
curl -X POST http://localhost:8080/api/v1/machines/register/auto \
  -H "Content-Type: application/json" \
  -d '{
    "machine_guid": "test-machine-guid",
    "hostname": "TEST-MACHINE",
    "os_version": "Windows 11",
    "credential_provider_version": "1.0.0"
  }'
```

## Deployment

### Development
```bash
go run main.go
```

### Production Build
```bash
go build -o 2fa-backend main.go
./2fa-backend
```

### Docker (Optional)
```dockerfile
FROM golang:1.23-alpine AS builder
WORKDIR /app
COPY go.mod go.sum ./
RUN go mod download
COPY . .
RUN go build -o 2fa-backend main.go

FROM alpine:latest
RUN apk --no-cache add ca-certificates
WORKDIR /root/
COPY --from=builder /app/2fa-backend .
CMD ["./2fa-backend"]
```

## Administration

### Create Deploy Token
```sql
INSERT INTO deploy_tokens (
  id, token_hash, name, max_uses, expires_at, is_enabled, created_by
) VALUES (
  uuid_generate_v4(),
  encode(sha256('dt_your_token_here'::bytea), 'hex'),
  'Test Deployment',
  100,
  NOW() + INTERVAL '7 days',
  true,
  'admin@company.com'
);
```

### Create Manual Token
```sql
INSERT INTO manual_tokens (
  id, token_hash, machine_guid, expires_at, created_by
) VALUES (
  uuid_generate_v4(),
  encode(sha256('mt_manual_token_here'::bytea), 'hex'),
  'target-machine-guid',
  NOW() + INTERVAL '24 hours',
  'admin@company.com'
);
```

### Monitor Authentication Attempts
```sql
SELECT 
  u.username,
  u.domain,
  m.hostname,
  a.success,
  a.failure_reason,
  a.timestamp
FROM auth_attempts a
JOIN users u ON a.user_id = u.id
JOIN machines m ON a.machine_id = m.id
ORDER BY a.timestamp DESC
LIMIT 20;
```

## Troubleshooting

### Common Issues

1. **Database Connection Failed**
   - Check PostgreSQL is running
   - Verify connection credentials in `.env`
   - Ensure database exists and schema is loaded

2. **Machine Registration Failed**
   - Check if automatic registration is enabled
   - Verify token validity and expiration
   - Check logs for detailed error messages

3. **Authentication Failed**
   - Verify client secret is valid and not expired
   - Check user has registered TOTP method
   - Ensure account is not locked

### Debug Mode
Set environment variable for detailed logging:
```bash
export LOG_LEVEL=debug
go run main.go
```

## Performance Notes

- Database connection pool configured for 25 connections
- Automatic cleanup runs hourly to remove expired data
- Offline codes cached efficiently for quick validation
- Indexes optimized for common query patterns

## Legacy Compatibility

The backend maintains compatibility with existing clients through legacy endpoints:
- `/api/v1/auth/validate` - Legacy OTP validation
- `/api/v1/totp/register` - Legacy TOTP setup
- `/api/v1/totp/verify` - Legacy TOTP verification

## Next Steps

1. Set up the database and test the backend
2. Implement the client-side credential provider changes
3. Deploy tokens and configure machines
4. Monitor authentication logs and performance

This backend provides a solid foundation for enterprise 2FA deployment with comprehensive security features and scalability.