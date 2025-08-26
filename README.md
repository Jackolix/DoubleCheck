# Enterprise 2FA Solution - Implementation Plan

## Table of Contents
1. [Architecture Overview](#architecture-overview)
2. [Technology Stack](#technology-stack)
3. [System Components](#system-components)
4. [REST API Communication](#rest-api-communication)
5. [Database Design](#database-design)
6. [API Design](#api-design)
7. [Configuration Management](#configuration-management)
8. [Security Considerations](#security-considerations)
9. [Deployment Strategy](#deployment-strategy)
10. [Development Phases](#development-phases)
11. [Reporting & Analytics](#reporting--analytics)

## Architecture Overview

```
┌─────────────────┐    ┌─────────────────┐    ┌─────────────────┐
│   Web Admin UI  │    │  Client Config  │    │   SIEM/Logs     │
│                 │    │     Portal      │    │                 │
└─────────┬───────┘    └─────────┬───────┘    └─────────┬───────┘
          │                      │                      │
          └──────────┬───────────┴──────────┬───────────┘
                     │                      │
         ┌───────────▼──────────────────────▼───────────┐
         │            2FA Management Server             │
         │  ┌─────────┐ ┌─────────┐ ┌─────────────────┐ │
         │  │   API   │ │ Config  │ │  Log Collector  │ │
         │  │Gateway  │ │ Manager │ │                 │ │
         │  └─────────┘ └─────────┘ └─────────────────┘ │
         └─────────────────┬───────────────────────────┘
                           │
         ┌─────────────────▼───────────────────────────┐
         │              Load Balancer                  │
         └─────────────────┬───────────────────────────┘
                           │
    ┌──────────────────────┼──────────────────────┐
    │                      │                      │
┌───▼────┐           ┌─────▼─────┐           ┌───▼────┐
│Server  │           │  Server   │           │Server  │
│Instance│◄─────────►│ Instance  │◄─────────►│Instance│
│   1    │           │     2     │           │   N    │
└────────┘           └───────────┘           └────────┘
                           │
         ┌─────────────────▼───────────────────────────┐
         │              Database Cluster               │
         │  ┌─────────┐ ┌─────────┐ ┌─────────────────┐ │
         │  │ Primary │ │Secondary│ │   Time Series   │ │
         │  │   DB    │ │   DB    │ │   (Metrics)     │ │
         │  └─────────┘ └─────────┘ └─────────────────┘ │
         └─────────────────────────────────────────────┘
                           │
    ┌──────────────────────┼──────────────────────┐
    │                      │                      │
┌───▼────┐           ┌─────▼─────┐           ┌───▼────┐
│Windows │           │  Windows  │           │Windows │
│Machine │           │  Machine  │           │Machine │
│   A    │           │     B     │           │   N    │
└────────┘           └───────────┘           └────────┘
```

## Technology Stack

### **Server Technology Recommendation: Go + PostgreSQL**

**Why Go?**
- **High Performance**: Superior performance and lower resource usage
- **Simple Deployment**: Single binary deployment with no dependencies
- **Excellent Concurrency**: Built-in goroutines for handling multiple requests
- **Strong Standard Library**: Robust HTTP server and JSON handling built-in
- **Container Optimized**: Smaller Docker images and faster startup times
- **Modern Language**: Clean syntax and excellent tooling ecosystem

**Why PostgreSQL over MongoDB?**
- **ACID Compliance**: Critical for authentication data
- **Better Performance**: For read-heavy workloads (auth validation)
- **JSON Support**: Best of both worlds (relational + document)
- **Time Series**: Excellent for logging with TimescaleDB extension
- **Mature Ecosystem**: Better monitoring, backup, replication tools
- **Spring Integration**: Excellent Spring Data JPA support

### **Complete Stack**
```yaml
Backend:
  Language: Go 1.21+
  Framework: Gin/Echo or net/http
  Database: PostgreSQL 15+ with GORM or pgx
  Cache: Redis with go-redis
  Message Queue: RabbitMQ with go-amqp
  OTP Library: Go TOTP implementations (otp package)

Frontend:
  Framework: React + TypeScript
  UI Library: Ant Design or Material-UI
  State Management: Redux Toolkit or Zustand
  Charts: Chart.js or Recharts

Infrastructure:
  Containerization: Docker + Docker Compose
  Orchestration: Kubernetes (for cloud scale)
  Load Balancer: Traefik or NGINX
  Monitoring: Prometheus + Grafana
  Logging: ELK Stack (Elasticsearch, Logstash, Kibana)

Security:
  TLS: Automatic HTTPS with Let's Encrypt
  API Security: JWT tokens + Rate limiting
  Database: Encrypted at rest (TDE)
  Secrets: HashiCorp Vault or Kubernetes secrets
```

## System Components

### **1. Server Components (Go)**

```go
// Go project structure
cmd/
├── server/
│   └── main.go                   # Main application entry point

internal/
├── api/
│   ├── handlers/
│   │   ├── auth.go              # Authentication handlers
│   │   ├── user.go              # User management handlers
│   │   ├── config.go            # Configuration management
│   │   └── report.go            # Reporting handlers
│   ├── middleware/
│   │   ├── auth.go              # Authentication middleware
│   │   ├── cors.go              # CORS middleware
│   │   └── logging.go           # Request logging
│   └── routes/
│       └── routes.go            # Route definitions
├── models/
│   ├── user.go                  # User model
│   ├── machine.go               # Machine model
│   ├── auth_attempt.go          # Auth attempt model
│   ├── twofa_method.go          # 2FA method model
│   └── config_template.go       # Configuration template model
├── services/
│   ├── auth_service.go          # Authentication business logic
│   ├── totp_service.go          # TOTP validation
│   ├── yubikey_service.go       # YubiKey validation
│   ├── user_service.go          # User management
│   ├── machine_service.go       # Machine management
│   └── audit_service.go         # Logging & audit trails
├── repository/
│   ├── user_repo.go             # User repository
│   ├── machine_repo.go          # Machine repository
│   ├── auth_attempt_repo.go     # Auth attempt repository
│   └── config_repo.go           # Configuration repository
├── config/
│   ├── database.go              # Database configuration
│   ├── redis.go                 # Redis configuration
│   └── server.go                # Server configuration
└── utils/
    ├── crypto.go                # Encryption utilities
    ├── totp.go                  # TOTP generation/validation
    └── json.go                  # JSON processing utilities

pkg/
├── database/
│   └── postgres.go              # Database connection
├── cache/
│   └── redis.go                 # Redis connection
└── logger/
    └── logger.go                # Structured logging
```

### **2. Client Components (Credential Provider)**

```cpp
// Enhanced credential provider structure
├── Core/
│   ├── CustomCredential.cpp    # Main credential logic
│   ├── CustomProvider.cpp      # Provider implementation
│   └── NetworkClient.cpp        # HTTP client for server communication
├── Services/
│   ├── ConfigService.cpp        # Local configuration management
│   ├── CacheService.cpp         # Offline OTP caching
│   ├── LoggingService.cpp       # Local logging
│   └── RegistrationService.cpp  # 2FA registration flow
├── UI/
│   ├── RegistrationDialog.cpp   # QR code display for TOTP setup
│   └── MessageDialog.cpp        # Status messages
└── Utils/
    ├── CryptoUtils.cpp          # TOTP generation, encryption
    ├── HttpClient.cpp           # REST API communication
    └── JsonParser.cpp           # Configuration parsing
```

### **Go Code Examples**

```go
// cmd/server/main.go - Main application entry point
package main

import (
    "log"
    "2fa-server/internal/api/routes"
    "2fa-server/internal/config"
    "2fa-server/pkg/database"
    "2fa-server/pkg/cache"
)

func main() {
    cfg := config.Load()
    
    db, err := database.Connect(cfg.DatabaseURL)
    if err != nil {
        log.Fatal("Failed to connect to database:", err)
    }
    
    redis := cache.Connect(cfg.RedisURL)
    
    router := routes.Setup(db, redis, cfg)
    
    log.Printf("Server starting on port %s", cfg.Port)
    log.Fatal(router.Run(":" + cfg.Port))
}

// internal/api/handlers/auth.go - Authentication handlers
package handlers

import (
    "net/http"
    "2fa-server/internal/services"
    "2fa-server/internal/models"
    "github.com/gin-gonic/gin"
)

type AuthHandler struct {
    authService *services.AuthService
}

func NewAuthHandler(authService *services.AuthService) *AuthHandler {
    return &AuthHandler{authService: authService}
}

func (h *AuthHandler) ValidateOTP(c *gin.Context) {
    var req models.AuthRequest
    if err := c.ShouldBindJSON(&req); err != nil {
        c.JSON(http.StatusBadRequest, gin.H{"error": err.Error()})
        return
    }
    
    response, err := h.authService.ValidateOTP(&req)
    if err != nil {
        c.JSON(http.StatusUnauthorized, gin.H{"error": err.Error()})
        return
    }
    
    c.JSON(http.StatusOK, response)
}

func (h *AuthHandler) RegisterMachine(c *gin.Context) {
    var req models.MachineRequest
    if err := c.ShouldBindJSON(&req); err != nil {
        c.JSON(http.StatusBadRequest, gin.H{"error": err.Error()})
        return
    }
    
    response, err := h.authService.RegisterMachine(&req)
    if err != nil {
        c.JSON(http.StatusInternalServerError, gin.H{"error": err.Error()})
        return
    }
    
    c.JSON(http.StatusOK, response)
}

// internal/services/auth_service.go - Business logic
package services

import (
    "errors"
    "2fa-server/internal/models"
    "2fa-server/internal/repository"
)

type AuthService struct {
    userRepo    *repository.UserRepository
    totpService *TOTPService
    auditService *AuditService
}

func NewAuthService(userRepo *repository.UserRepository, totpService *TOTPService, auditService *AuditService) *AuthService {
    return &AuthService{
        userRepo:    userRepo,
        totpService: totpService,
        auditService: auditService,
    }
}

func (s *AuthService) ValidateOTP(req *models.AuthRequest) (*models.AuthResponse, error) {
    user, err := s.userRepo.FindByUsernameAndDomain(req.Username, req.Domain)
    if err != nil {
        user, err = s.createUserFromRequest(req)
        if err != nil {
            return nil, err
        }
    }
    
    isValid, err := s.totpService.ValidateOTP(user, req.OTPCode)
    if err != nil {
        return nil, err
    }
    
    if isValid {
        offlineCodes, err := s.totpService.GenerateOfflineCodes(user)
        if err != nil {
            return nil, err
        }
        
        s.auditService.LogAuthAttempt(user.ID, req.MachineGUID, true)
        
        return &models.AuthResponse{
            Success:           true,
            CacheDurationHours: 24,
            OfflineCodes:      offlineCodes,
        }, nil
    }
    
    s.auditService.LogAuthAttempt(user.ID, req.MachineGUID, false)
    return nil, errors.New("invalid OTP code")
}

// internal/models/user.go - User model
package models

import (
    "time"
    "github.com/google/uuid"
)

type User struct {
    ID          uuid.UUID `json:"id" gorm:"type:uuid;primary_key;default:gen_random_uuid()"`
    Username    string    `json:"username" gorm:"not null"`
    Domain      string    `json:"domain" gorm:"not null"`
    DisplayName *string   `json:"display_name"`
    UserSID     *string   `json:"user_sid"`
    IsEnabled   bool      `json:"is_enabled" gorm:"default:true"`
    Require2FA  bool      `json:"require_2fa" gorm:"default:true"`
    
    TwoFAMethods []TwoFAMethod `json:"twofa_methods" gorm:"foreignKey:UserID"`
    
    CreatedAt time.Time `json:"created_at"`
    UpdatedAt time.Time `json:"updated_at"`
}

// config.yaml - Application configuration
server:
  port: "8443"
  host: "0.0.0.0"
  tls:
    enabled: true
    cert_file: "/app/certs/server.crt"
    key_file: "/app/certs/server.key"

database:
  url: "postgresql://twofa_user:${DB_PASSWORD}@${DB_HOST:localhost}:${DB_PORT:5432}/${DB_NAME:twofa_db}?sslmode=prefer"
  max_open_conns: 25
  max_idle_conns: 10
  conn_max_lifetime: "1h"

redis:
  url: "redis://:${REDIS_PASSWORD}@${REDIS_HOST:localhost}:${REDIS_PORT:6379}/0"
  pool_size: 10
  min_idle_conns: 2

jwt:
  secret: "${JWT_SECRET}"
  issuer: "2fa-server"
  expiry: "24h"

logging:
  level: "info"
  format: "json"
```

#### **Go Module Dependencies (go.mod)**
```go
module 2fa-server

go 1.21

require (
    github.com/gin-gonic/gin v1.9.1
    github.com/go-redis/redis/v8 v8.11.5
    github.com/google/uuid v1.3.0
    github.com/lib/pq v1.10.9
    github.com/pquerna/otp v1.4.0
    github.com/skip2/go-qrcode v0.0.0-20200617195104-da1b6568686e
    github.com/golang-jwt/jwt/v5 v5.0.0
    github.com/spf13/viper v1.16.0
    github.com/sirupsen/logrus v1.9.3
    gorm.io/gorm v1.25.4
    gorm.io/driver/postgres v1.5.2
    golang.org/x/crypto v0.13.0
)

require (
    github.com/bytedance/sonic v1.9.1 // indirect
    github.com/cespare/xxhash/v2 v2.2.0 // indirect
    github.com/chenzhuoyu/base64x v0.0.0-20221115062448-fe3a3abad311 // indirect
    github.com/dgryski/go-rendezvous v0.0.0-20200823014737-9f7001d12a5f // indirect
    github.com/fsnotify/fsnotify v1.6.0 // indirect
    github.com/gabriel-vasile/mimetype v1.4.2 // indirect
    github.com/gin-contrib/sse v0.1.0 // indirect
    github.com/go-playground/locales v0.14.1 // indirect
    github.com/go-playground/universal-translator v0.18.1 // indirect
    github.com/go-playground/validator/v10 v10.14.0 // indirect
    github.com/goccy/go-json v0.10.2 // indirect
    github.com/hashicorp/hcl v1.0.0 // indirect
    github.com/jackc/pgpassfile v1.0.0 // indirect
    github.com/jackc/pgservicefile v0.0.0-20221227161230-091c0ba34f0a // indirect
    github.com/jackc/pgx/v5 v5.4.3 // indirect
    github.com/jinzhu/inflection v1.0.0 // indirect
    github.com/jinzhu/now v1.1.5 // indirect
    github.com/json-iterator/go v1.1.12 // indirect
    github.com/klauspost/cpuid/v2 v2.2.4 // indirect
    github.com/leodido/go-urn v1.2.4 // indirect
    github.com/magiconair/properties v1.8.7 // indirect
    github.com/mattn/go-isatty v0.0.19 // indirect
    github.com/mitchellh/mapstructure v1.5.0 // indirect
    github.com/modern-go/concurrent v0.0.0-20180306012644-bacd9c7ef1dd // indirect
    github.com/modern-go/reflect2 v1.0.2 // indirect
    github.com/pelletier/go-toml/v2 v2.0.8 // indirect
    github.com/spf13/afero v1.9.5 // indirect
    github.com/spf13/cast v1.5.1 // indirect
    github.com/spf13/jwalterweatherman v1.1.0 // indirect
    github.com/spf13/pflag v1.0.5 // indirect
    github.com/subosito/gotenv v1.4.2 // indirect
    github.com/twitchyliquid64/golang-asm v0.15.1 // indirect
    github.com/ugorji/go/codec v1.2.11 // indirect
    golang.org/x/arch v0.3.0 // indirect
    golang.org/x/net v0.15.0 // indirect
    golang.org/x/sys v0.12.0 // indirect
    golang.org/x/text v0.13.0 // indirect
    gopkg.in/ini.v1 v1.67.0 // indirect
    gopkg.in/yaml.v3 v3.0.1 // indirect
)
```

## REST API Communication

The system uses a simple and efficient REST API for communication between the Windows credential provider and the Go backend server.

### **Features**
- **Simple HTTP Requests**: Standard POST/GET requests for all operations
- **Stateless**: No persistent connections - perfect for credential providers that only run during login
- **Reliable**: Built-in HTTP error handling and timeouts
- **Fast**: Quick request/response for authentication operations

### **Architecture**

```
┌─────────────────┐    HTTP/HTTPS    ┌─────────────────┐
│ Windows Client  │◄────────────────►│  Go Backend     │
│                 │                  │                 │
│ ┌─────────────┐ │   POST Request   │ ┌─────────────┐ │
│ │ Network     │ │   JSON Payload   │ │ HTTP        │ │
│ │ Service     │ │◄────────────────►│ │ Handlers    │ │
│ └─────────────┘ │                  │ └─────────────┘ │
│                 │   JSON Response  │                 │
│ ┌─────────────┐ │                  │ ┌─────────────┐ │
│ │ Credential  │ │                  │ │ Auth        │ │
│ │ Provider    │ │                  │ │ Service     │ │
│ └─────────────┘ │                  │ └─────────────┘ │
└─────────────────┘                  └─────────────────┘
```

### **Key Endpoints**

#### **Authentication**
- `POST /api/v1/auth/validate` - Validate user credentials and OTP
- `POST /api/v1/auth/user/status` - Check if user needs 2FA setup
- `POST /api/v1/auth/user/setup-totp` - Setup TOTP for user
- `POST /api/v1/auth/user/verify-totp-setup` - Verify TOTP setup

#### **Machine Management**  
- `POST /api/v1/machines/register/auto` - Register new machine
- `POST /api/v1/machines/heartbeat` - Send machine status
- `GET /api/v1/health` - Server health check

### **Example Request/Response**

#### **Authentication Request**
```json
POST /api/v1/auth/validate
{
  "machine_guid": "12345678-1234-5678-9abc-123456789012",
  "username": "john.doe",
  "domain": "COMPANY",
  "otp_code": "123456",
  "method_type": "totp",
  "session_id": "session-123"
}
```

#### **Authentication Response**
```json
{
  "success": true,
  "message": "Authentication successful",
  "cache_duration_hours": 24,
  "requires_registration": false
}
```

### **Client Implementation**

The Windows credential provider uses the `NetworkService` class to handle all HTTP communication:

```cpp
// Example usage in credential provider
NetworkService& network = NetworkService::GetInstance();

AuthRequest request;
request.machine_guid = machineGuid;
request.username = username;
request.otp_code = otpCode;

AuthResponse response;
if (network.ValidateOTP(request, response)) {
    if (response.success) {
        // Authentication successful
    }
}
```

### **Benefits of REST API Approach**

- **Simplicity**: No connection management, heartbeats, or reconnection logic
- **Reliability**: HTTP has built-in error handling and retry mechanisms  
- **Performance**: Faster for short-lived operations like credential validation
- **Compatibility**: Works with any HTTP client/proxy setup
- **Debugging**: Easy to test with standard HTTP tools like curl or Postman

## Database Design

### **PostgreSQL Schema**

```sql
-- Organizations (for multi-tenancy in cloud version)
CREATE TABLE organizations (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    name VARCHAR(255) NOT NULL,
    domain VARCHAR(255) UNIQUE,
    settings JSONB DEFAULT '{}',
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Machines/Endpoints
CREATE TABLE machines (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    organization_id UUID REFERENCES organizations(id),
    hostname VARCHAR(255) NOT NULL,
    ip_address INET,
    machine_guid VARCHAR(255) UNIQUE NOT NULL,
    os_version VARCHAR(100),
    credential_provider_version VARCHAR(50),
    last_seen TIMESTAMP,
    is_enabled BOOLEAN DEFAULT true,
    settings JSONB DEFAULT '{}',
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Users (minimal info, main data from AD/Entra)
CREATE TABLE users (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    organization_id UUID REFERENCES organizations(id),
    username VARCHAR(255) NOT NULL,
    display_name VARCHAR(255),
    email VARCHAR(255),
    user_sid VARCHAR(255), -- Windows SID
    domain VARCHAR(255),
    is_enabled BOOLEAN DEFAULT true,
    require_2fa BOOLEAN DEFAULT true,
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW(),
    UNIQUE(organization_id, username, domain)
);

-- 2FA Methods
CREATE TABLE user_2fa_methods (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    user_id UUID REFERENCES users(id) ON DELETE CASCADE,
    method_type VARCHAR(50) NOT NULL, -- 'totp', 'yubikey'
    name VARCHAR(255), -- User-friendly name "iPhone Authenticator"
    secret_encrypted TEXT, -- Encrypted TOTP secret
    yubikey_public_id VARCHAR(255), -- YubiKey public ID
    backup_codes_encrypted TEXT, -- Encrypted JSON array of backup codes
    is_primary BOOLEAN DEFAULT false,
    is_enabled BOOLEAN DEFAULT true,
    last_used TIMESTAMP,
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Authentication attempts (time-series table)
CREATE TABLE auth_attempts (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    user_id UUID REFERENCES users(id),
    machine_id UUID REFERENCES machines(id),
    attempt_type VARCHAR(50) NOT NULL, -- 'password', 'otp', 'complete'
    method_used VARCHAR(50), -- '2fa_method_id' or 'password'
    success BOOLEAN NOT NULL,
    failure_reason VARCHAR(255),
    ip_address INET,
    user_agent TEXT,
    session_id VARCHAR(255),
    timestamp TIMESTAMP DEFAULT NOW()
);

-- Convert to hypertable for time-series optimization
SELECT create_hypertable('auth_attempts', 'timestamp');

-- Configuration templates (pushed to machines)
CREATE TABLE config_templates (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    organization_id UUID REFERENCES organizations(id),
    name VARCHAR(255) NOT NULL,
    description TEXT,
    config_json JSONB NOT NULL,
    is_default BOOLEAN DEFAULT false,
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Machine configurations (actual configs deployed)
CREATE TABLE machine_configs (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    machine_id UUID REFERENCES machines(id) ON DELETE CASCADE,
    template_id UUID REFERENCES config_templates(id),
    config_json JSONB NOT NULL,
    version INTEGER DEFAULT 1,
    deployed_at TIMESTAMP,
    is_active BOOLEAN DEFAULT true,
    created_at TIMESTAMP DEFAULT NOW()
);

-- Offline OTP cache (for machines to validate when offline)
CREATE TABLE offline_otp_cache (
    id UUID PRIMARY KEY DEFAULT gen_random_uuid(),
    user_id UUID REFERENCES users(id) ON DELETE CASCADE,
    machine_id UUID REFERENCES machines(id) ON DELETE CASCADE,
    otp_hash VARCHAR(255) NOT NULL, -- Hashed OTP codes
    valid_until TIMESTAMP NOT NULL,
    used_at TIMESTAMP,
    created_at TIMESTAMP DEFAULT NOW(),
    UNIQUE(user_id, machine_id, otp_hash)
);

-- Indexes for performance
CREATE INDEX idx_auth_attempts_timestamp ON auth_attempts (timestamp);
CREATE INDEX idx_auth_attempts_user_machine ON auth_attempts (user_id, machine_id);
CREATE INDEX idx_machines_organization ON machines (organization_id);
CREATE INDEX idx_users_organization ON users (organization_id);
CREATE INDEX idx_offline_cache_user_machine ON offline_otp_cache (user_id, machine_id);
CREATE INDEX idx_offline_cache_valid_until ON offline_otp_cache (valid_until);
```

## API Design

### **REST API Endpoints**

```yaml
# Authentication & Machine Registration
POST   /api/v1/auth/machine/register     # Machine registration
POST   /api/v1/auth/machine/heartbeat    # Machine status update
POST   /api/v1/auth/validate             # OTP validation
POST   /api/v1/auth/cache                # Request offline OTP cache

# User Management
GET    /api/v1/users                     # List users
POST   /api/v1/users                     # Create user (auto from first login)
GET    /api/v1/users/{id}               # Get user details
PUT    /api/v1/users/{id}               # Update user
DELETE /api/v1/users/{id}               # Disable user

# 2FA Methods
GET    /api/v1/users/{id}/2fa           # List user's 2FA methods
POST   /api/v1/users/{id}/2fa/totp      # Setup TOTP (returns QR code)
POST   /api/v1/users/{id}/2fa/yubikey   # Register YubiKey
DELETE /api/v1/users/{id}/2fa/{method_id} # Remove 2FA method
POST   /api/v1/users/{id}/2fa/{method_id}/verify # Verify setup

# Configuration Management
GET    /api/v1/machines                 # List machines
GET    /api/v1/machines/{id}/config     # Get machine config
PUT    /api/v1/machines/{id}/config     # Update machine config
GET    /api/v1/config/templates         # List config templates
POST   /api/v1/config/templates         # Create config template

# Reporting & Analytics
GET    /api/v1/reports/auth-attempts    # Authentication reports
GET    /api/v1/reports/users            # User activity reports
GET    /api/v1/reports/machines         # Machine status reports
GET    /api/v1/audit/logs              # Audit trail

# Admin Operations
POST   /api/v1/admin/users/{id}/reset-2fa # Reset user's 2FA
POST   /api/v1/admin/machines/{id}/disable # Disable 2FA for machine
GET    /api/v1/admin/health             # System health check
```

### **API Request/Response Examples**

```json
// POST /api/v1/auth/validate
{
  "machine_guid": "550e8400-e29b-41d4-a716-446655440000",
  "username": "john.doe",
  "domain": "CONTOSO",
  "otp_code": "123456",
  "method_type": "totp",
  "session_id": "sess_12345"
}

// Response
{
  "success": true,
  "cache_duration_hours": 24,
  "offline_codes": [
    {
      "otp_hash": "sha256_hash_of_valid_otp",
      "valid_until": "2024-01-15T10:00:00Z"
    }
  ]
}

// POST /api/v1/users/123/2fa/totp
{
  "name": "iPhone Authenticator"
}

// Response
{
  "secret": "JBSWY3DPEHPK3PXP",
  "qr_code": "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAA...",
  "backup_codes": ["123456789", "987654321", ...],
  "method_id": "550e8400-e29b-41d4-a716-446655440000"
}
```

## Configuration Management

### **Client Configuration Structure**

```json
{
  "server": {
    "endpoint": "https://2fa.company.com/api/v1",
    "timeout_seconds": 30,
    "retry_attempts": 3,
    "tls_verify": true,
    "client_cert": "/path/to/cert.pem" // Optional for mTLS
  },
  "2fa": {
    "enabled": true,
    "enforcement_mode": "all_users", // "all_users", "registered_only", "rdp_only"
    "require_for_rdp": true,
    "require_for_console": true,
    "allow_backup_codes": true
  },
  "offline": {
    "enabled": true,
    "cache_duration_hours": 72,
    "max_cached_codes": 50
  },
  "logging": {
    "level": "info", // "debug", "info", "warn", "error"
    "local_file": "C:\\ProgramData\\YourCompany\\2FA\\logs\\credprov.log",
    "send_to_server": true,
    "buffer_size": 100
  },
  "ui": {
    "show_registration_help": true,
    "company_name": "Your Company",
    "support_url": "https://helpdesk.company.com",
    "timeout_seconds": 120
  },
  "machine": {
    "guid": "550e8400-e29b-41d4-a716-446655440000",
    "hostname": "DESKTOP-ABC123",
    "heartbeat_interval_minutes": 15
  }
}
```

### **Configuration Deployment Strategy**

1. **Local Config File**: `C:\ProgramData\YourCompany\2FA\config.json`
2. **Encrypted Storage**: Use Windows DPAPI to encrypt sensitive values
3. **Centralized Push**: Server can push config updates via API
4. **GPO Support**: Registry values for basic settings
5. **Fallback**: Hardcoded defaults in credential provider

```cpp
// ConfigService.cpp
class ConfigService {
private:
    std::string configPath_;
    nlohmann::json config_;
    
public:
    bool LoadConfig();
    bool SaveConfig();
    void PullFromServer();
    std::string GetServerEndpoint();
    bool Is2FAEnabled();
    int GetCacheDurationHours();
    // ... other getters
};
```

## Security Considerations

### **1. Communication Security**
- **TLS 1.3**: All client-server communication
- **Certificate Pinning**: Prevent MITM attacks
- **mTLS**: Optional client certificates for high-security environments
- **API Rate Limiting**: Prevent brute force attacks

### **2. Data Protection**
- **Encryption at Rest**: Database TDE + application-level encryption
- **TOTP Secrets**: AES-256 encrypted with organization key
- **Local Storage**: Windows DPAPI for client-side encryption
- **Backup Codes**: Encrypted and hashed

### **3. Authentication Flow Security**
```
1. User enters Windows password
2. Credential provider validates password locally (Windows auth)
3. If valid, request OTP from user
4. Send OTP to server for validation over TLS
5. Server validates and returns success + offline cache
6. Credential provider completes Windows login
7. Cache valid OTPs locally for offline use
```

### **4. Offline Security**
- **Time-based Validation**: Cached OTPs expire after configurable time
- **Hash Storage**: Store OTP hashes, not plaintext
- **Replay Protection**: Mark used OTPs to prevent reuse
- **Limited Cache**: Configurable number of cached codes

## Deployment Strategy

### **1. Credential Provider Deployment**

#### **Group Policy (On-Premises)**
```powershell
# GPO PowerShell script
$msiPath = "\\domain\sysvol\software\2FA-CredProvider.msi"
Start-Process msiexec.exe -ArgumentList "/i $msiPath /quiet /qn" -Wait

# Registry configuration
New-ItemProperty -Path "HKLM:\SOFTWARE\YourCompany\2FA" -Name "ServerEndpoint" -Value "https://2fa.company.com/api/v1"
New-ItemProperty -Path "HKLM:\SOFTWARE\YourCompany\2FA" -Name "Enabled" -Value 1 -PropertyType DWORD
```

#### **Intune Deployment (Cloud)**
```xml
<!-- Intune Win32 app deployment -->
<Application>
  <InstallCommand>msiexec.exe /i "2FA-CredProvider.msi" /quiet</InstallCommand>
  <UninstallCommand>msiexec.exe /x "{GUID}" /quiet</UninstallCommand>
  <DetectionMethod>
    <Registry>
      <Path>HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\Credential Providers\{YOUR-GUID}</Path>
    </Registry>
  </DetectionMethod>
</Application>
```

### **2. Server Deployment**

#### **Docker Compose (On-Premises)**
```yaml
version: '3.8'
services:
  app:
    image: yourcompany/2fa-server:latest
    ports:
      - "8443:8443"
    environment:
      - DB_HOST=postgres
      - DB_USERNAME=twofa_user
      - DB_PASSWORD=${DB_PASSWORD}
      - REDIS_HOST=redis
      - GO_ENV=production
    depends_on:
      - postgres
      - redis
    volumes:
      - ./certs:/app/certs
      - ./logs:/app/logs

  postgres:
    image: timescale/timescaledb:latest-pg15
    environment:
      POSTGRES_DB: twofa_db
      POSTGRES_USER: twofa_user
      POSTGRES_PASSWORD: ${DB_PASSWORD}
    volumes:
      - postgres_data:/var/lib/postgresql/data
      - ./init.sql:/docker-entrypoint-initdb.d/init.sql

  redis:
    image: redis:7-alpine
    command: redis-server --requirepass ${REDIS_PASSWORD}
    volumes:
      - redis_data:/data

volumes:
  postgres_data:
  redis_data:
```

#### **Dockerfile for Go**
```dockerfile
# Build stage
FROM golang:1.21-alpine AS builder

WORKDIR /app

# Copy go mod and sum files
COPY go.mod go.sum ./

# Download dependencies
RUN go mod download

# Copy source code
COPY . .

# Build the application
RUN CGO_ENABLED=0 GOOS=linux go build -a -installsuffix cgo -o 2fa-server cmd/server/main.go

# Final stage
FROM alpine:latest

# Install ca-certificates for HTTPS requests
RUN apk --no-cache add ca-certificates

WORKDIR /app

# Create non-root user
RUN addgroup -g 1001 -S twofa && \
    adduser -u 1001 -S twofa -G twofa

# Copy the binary from builder stage
COPY --from=builder /app/2fa-server .
COPY --from=builder /app/config ./config

# Change ownership
RUN chown -R twofa:twofa /app
USER twofa

# Expose port
EXPOSE 8443

# Health check
HEALTHCHECK --interval=30s --timeout=3s --start-period=5s --retries=3 \
  CMD wget --no-verbose --tries=1 --spider http://localhost:8443/api/v1/health || exit 1

# Run the application
ENTRYPOINT ["./2fa-server"]
```

#### **Kubernetes (Cloud Scale)**
```yaml
apiVersion: apps/v1
kind: Deployment
metadata:
  name: 2fa-server
spec:
  replicas: 3
  selector:
    matchLabels:
      app: 2fa-server
  template:
    spec:
      containers:
      - name: 2fa-server
        image: yourcompany/2fa-server:latest
        ports:
        - containerPort: 8443
        env:
        - name: DB_HOST
          value: "postgres-service"
        - name: REDIS_HOST
          value: "redis-service"
```

## Development Phases

### **Phase 1: Core Foundation (Weeks 1-4)**
- [ ] **Go Server Setup**
  - Go project with Gin/Echo framework
  - PostgreSQL database schema with GORM
  - Basic REST API with standard HTTP handlers
  - Docker containerization with multi-stage build

- [ ] **Enhanced Credential Provider**
  - Multi-user support (completed ✅)
  - HTTP client for server communication
  - Configuration service
  - Basic logging

- [ ] **TOTP Implementation**
  - Server-side TOTP validation with Go OTP libraries
  - Client-side registration UI
  - QR code generation with Go QR libraries

### **Phase 2: Core Functionality (Weeks 5-8)**
- [ ] **User Registration Flow**
  - Auto-user creation with GORM repositories
  - TOTP setup dialog in credential provider
  - Backup code generation

- [ ] **Go Web Admin Interface**
  - User management REST APIs
  - 2FA method overview endpoints
  - Basic reporting with Go database queries

- [ ] **Offline Caching with Redis**
  - OTP cache generation
  - Client-side cache validation
  - Expiration handling with Redis TTL

### **Phase 3: Enterprise Features (Weeks 9-12)**
- [ ] **YubiKey Support**
  - YubiKey OTP validation
  - Registration process
  - Hardware token management

- [ ] **Configuration Management**
  - Centralized config templates
  - Push configuration to clients
  - GPO/Intune deployment scripts

- [ ] **Advanced Reporting**
  - Authentication analytics
  - Security reports
  - Audit trails

### **Phase 4: Scale & Polish (Weeks 13-16)**
- [ ] **High Availability**
  - Load balancing
  - Database clustering
  - Redis clustering

- [ ] **Security Hardening**
  - Security audit
  - Penetration testing
  - Compliance documentation

- [ ] **Monitoring & Alerting**
  - Prometheus metrics
  - Grafana dashboards
  - Alert notifications

## Reporting & Analytics

### **Essential Reports**

1. **Authentication Overview**
   - Success/failure rates
   - Authentication methods used
   - Peak usage times
   - Geographic distribution (by IP)

2. **User Activity**
   - Users without 2FA setup
   - Last login times
   - Failed authentication attempts
   - Most active users

3. **Machine Health**
   - Offline machines
   - Credential provider versions
   - Last heartbeat times
   - Configuration compliance

4. **Security Reports**
   - Suspicious login patterns
   - Brute force attempts
   - Disabled/locked accounts
   - Emergency access usage

### **Dashboard Widgets**
```javascript
// React dashboard components
<DashboardGrid>
  <MetricCard 
    title="Total Authentications Today"
    value={dailyAuthCount}
    trend="+12% vs yesterday"
  />
  <ChartWidget
    title="Authentication Success Rate"
    type="line"
    data={authSuccessRate}
    period="7d"
  />
  <AlertsWidget
    title="Active Alerts"
    alerts={securityAlerts}
  />
  <UsersTable
    title="Recent Registrations"
    users={recentUsers}
  />
</DashboardGrid>
```

## **Final Recommendation: Go Implementation**

### **Why Go for This Project** ✅
- **High Performance**: Superior performance and lower resource usage for authentication workloads
- **Simple Deployment**: Single binary deployment with no dependencies
- **Container Optimized**: Smaller Docker images and faster startup times
- **Modern Concurrency**: Built-in goroutines perfect for handling multiple authentication requests
- **Strong Standard Library**: Excellent HTTP server and JSON handling built-in
- **Growing Ecosystem**: Mature libraries for all required functionality

### **Go Benefits for 2FA System:**
- **Low Memory Footprint**: ~20-50MB vs 200-500MB for Java
- **Fast Startup**: <1 second vs 10+ seconds for JVM
- **Simple Deployment**: Single binary vs JVM + dependencies
- **Better Performance**: Higher throughput for authentication requests
- **Excellent Docker Support**: Multi-stage builds and minimal base images

### **Go Learning Path** (Recommended)
```
Week 1: Go syntax, types, functions (2-3 hours/day)
Week 2: HTTP servers, JSON, error handling
Week 3: Database integration with GORM
Week 4: Building complete REST APIs

Resources:
- "A Tour of Go" (official tutorial)
- "Go by Example" (practical examples)
- "Let's Go" book (web development focused)
- "Effective Go" (best practices)
```

## Implementation Strategy Summary

```
Phase 1 (Month 1-4): Go Foundation
├── Go server with Gin framework
├── PostgreSQL integration with GORM
├── TOTP implementation
└── Docker deployment

Phase 2 (Month 5-8): Core Features
├── User management APIs
├── Web admin interface
├── Offline caching with Redis
└── Configuration management

Phase 3 (Month 9-12): Enterprise Features
├── YubiKey support
├── Advanced reporting
├── High availability setup
└── Security hardening
```

**Bottom Line**: Go is an excellent choice for this 2FA system, offering superior performance, simpler deployment, and modern development experience. The learning curve is manageable and the benefits are significant!