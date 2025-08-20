# Enterprise 2FA Solution - Implementation Plan

## Table of Contents
1. [Architecture Overview](#architecture-overview)
2. [Technology Stack](#technology-stack)
3. [System Components](#system-components)
4. [WebSocket Real-Time Communication](#websocket-real-time-communication)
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

### **Server Technology Recommendation: Java Spring Boot + PostgreSQL**

**Why Java Spring Boot?**
- **Familiar Technology**: Leverages your existing Java expertise
- **Enterprise Ready**: Mature ecosystem with excellent enterprise integration
- **Rapid Development**: Spring Boot's auto-configuration speeds development
- **Security**: Spring Security provides robust authentication/authorization
- **Database Integration**: Excellent JPA/Hibernate support with PostgreSQL
- **Migration Path**: Can easily migrate to Go later if performance becomes critical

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
  Language: Java 17+
  Framework: Spring Boot 3.x + Spring Security
  Database: PostgreSQL 15+ with Spring Data JPA
  Cache: Redis with Spring Data Redis
  Message Queue: RabbitMQ with Spring AMQP
  OTP Library: Java TOTP implementations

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

### **1. Server Components (Java Spring Boot)**

```java
// Spring Boot project structure
src/main/java/com/yourcompany/twofa/
├── TwoFAApplication.java           # Main Spring Boot application
├── config/
│   ├── SecurityConfig.java        # Spring Security configuration
│   ├── RedisConfig.java          # Redis configuration
│   └── DatabaseConfig.java       # JPA configuration
├── controller/
│   ├── AuthController.java       # Authentication endpoints
│   ├── UserController.java       # User management endpoints
│   ├── ConfigController.java     # Configuration management
│   └── ReportController.java     # Reporting endpoints
├── service/
│   ├── AuthService.java          # Authentication business logic
│   ├── TOTPService.java          # TOTP validation
│   ├── YubiKeyService.java       # YubiKey validation
│   ├── UserService.java          # User management
│   ├── MachineService.java       # Machine management
│   └── AuditService.java         # Logging & audit trails
├── repository/
│   ├── UserRepository.java       # JPA repository for users
│   ├── MachineRepository.java    # JPA repository for machines
│   ├── AuthAttemptRepository.java # JPA repository for auth attempts
│   └── ConfigRepository.java     # JPA repository for configurations
├── model/
│   ├── User.java                 # User entity
│   ├── Machine.java              # Machine entity
│   ├── AuthAttempt.java          # Auth attempt entity
│   ├── TwoFAMethod.java          # 2FA method entity
│   └── ConfigTemplate.java       # Configuration template entity
├── dto/
│   ├── AuthRequest.java          # Request DTOs
│   ├── AuthResponse.java         # Response DTOs
│   └── UserDTO.java              # User transfer objects
└── util/
    ├── CryptoUtils.java          # Encryption utilities
    ├── TOTPUtils.java            # TOTP generation/validation
    └── JsonUtils.java            # JSON processing utilities
```

### **2. Client Components (Credential Provider)**

```cpp
// Enhanced credential provider structure
├── Core/
│   ├── CSampleCredential.cpp    # Main credential logic
│   ├── CSampleProvider.cpp      # Provider implementation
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

### **Java Spring Boot Code Examples**

```java
// AuthController.java - Main authentication endpoint
@RestController
@RequestMapping("/api/v1/auth")
@Validated
public class AuthController {
    
    @Autowired
    private AuthService authService;
    
    @PostMapping("/validate")
    public ResponseEntity<AuthResponse> validateOTP(@Valid @RequestBody AuthRequest request) {
        try {
            AuthResponse response = authService.validateOTP(request);
            return ResponseEntity.ok(response);
        } catch (InvalidOTPException e) {
            return ResponseEntity.badRequest()
                .body(AuthResponse.error("Invalid OTP code"));
        } catch (UserNotFoundException e) {
            return ResponseEntity.notFound().build();
        }
    }
    
    @PostMapping("/machine/register")
    public ResponseEntity<MachineResponse> registerMachine(@Valid @RequestBody MachineRequest request) {
        MachineResponse response = authService.registerMachine(request);
        return ResponseEntity.ok(response);
    }
}

// AuthService.java - Business logic
@Service
@Transactional
public class AuthService {
    
    @Autowired
    private UserRepository userRepository;
    
    @Autowired
    private TOTPService totpService;
    
    @Autowired
    private RedisTemplate<String, Object> redisTemplate;
    
    public AuthResponse validateOTP(AuthRequest request) {
        // Find or create user
        User user = userRepository.findByUsernameAndDomain(
            request.getUsername(), request.getDomain())
            .orElseGet(() -> createUserFromRequest(request));
        
        // Validate OTP
        boolean isValid = totpService.validateOTP(user, request.getOtpCode());
        
        if (isValid) {
            // Generate offline cache
            List<String> offlineCodes = totpService.generateOfflineCodes(user);
            
            // Log successful attempt
            auditService.logAuthAttempt(user, request.getMachineGuid(), true);
            
            return AuthResponse.success(offlineCodes);
        } else {
            auditService.logAuthAttempt(user, request.getMachineGuid(), false);
            throw new InvalidOTPException("Invalid OTP code");
        }
    }
}

// User.java - JPA Entity
@Entity
@Table(name = "users")
public class User {
    @Id
    @GeneratedValue(strategy = GenerationType.UUID)
    private UUID id;
    
    @Column(nullable = false)
    private String username;
    
    @Column(nullable = false)
    private String domain;
    
    @Column(name = "display_name")
    private String displayName;
    
    @Column(name = "user_sid")
    private String userSid;
    
    @Column(name = "is_enabled")
    private Boolean isEnabled = true;
    
    @Column(name = "require_2fa")
    private Boolean require2FA = true;
    
    @OneToMany(mappedBy = "user", cascade = CascadeType.ALL, fetch = FetchType.LAZY)
    private List<TwoFAMethod> twoFAMethods = new ArrayList<>();
    
    @CreationTimestamp
    @Column(name = "created_at")
    private LocalDateTime createdAt;
    
    @UpdateTimestamp
    @Column(name = "updated_at")
    private LocalDateTime updatedAt;
    
    // Getters and setters...
}

// application.yml - Spring Boot configuration
server:
  port: 8443
  ssl:
    enabled: true
    key-store: classpath:keystore.p12
    key-store-password: ${SSL_KEYSTORE_PASSWORD}
    key-store-type: PKCS12

spring:
  datasource:
    url: jdbc:postgresql://${DB_HOST:localhost}:${DB_PORT:5432}/${DB_NAME:twofa_db}
    username: ${DB_USERNAME:twofa_user}
    password: ${DB_PASSWORD}
    
  jpa:
    hibernate:
      ddl-auto: validate
    show-sql: false
    properties:
      hibernate:
        dialect: org.hibernate.dialect.PostgreSQLDialect
        
  redis:
    host: ${REDIS_HOST:localhost}
    port: ${REDIS_PORT:6379}
    password: ${REDIS_PASSWORD:}
    
  security:
    oauth2:
      resourceserver:
        jwt:
          issuer-uri: ${JWT_ISSUER_URI}

logging:
  level:
    com.yourcompany.twofa: INFO
    org.springframework.security: DEBUG
```

#### **Maven Dependencies (pom.xml)**
```xml
<?xml version="1.0" encoding="UTF-8"?>
<project xmlns="http://maven.apache.org/POM/4.0.0">
    <modelVersion>4.0.0</modelVersion>
    
    <parent>
        <groupId>org.springframework.boot</groupId>
        <artifactId>spring-boot-starter-parent</artifactId>
        <version>3.2.0</version>
        <relativePath/>
    </parent>
    
    <groupId>com.yourcompany</groupId>
    <artifactId>twofa-server</artifactId>
    <version>1.0.0</version>
    <name>2FA Authentication Server</name>
    
    <properties>
        <java.version>17</java.version>
    </properties>
    
    <dependencies>
        <!-- Spring Boot Starters -->
        <dependency>
            <groupId>org.springframework.boot</groupId>
            <artifactId>spring-boot-starter-web</artifactId>
        </dependency>
        <dependency>
            <groupId>org.springframework.boot</groupId>
            <artifactId>spring-boot-starter-security</artifactId>
        </dependency>
        <dependency>
            <groupId>org.springframework.boot</groupId>
            <artifactId>spring-boot-starter-data-jpa</artifactId>
        </dependency>
        <dependency>
            <groupId>org.springframework.boot</groupId>
            <artifactId>spring-boot-starter-data-redis</artifactId>
        </dependency>
        <dependency>
            <groupId>org.springframework.boot</groupId>
            <artifactId>spring-boot-starter-validation</artifactId>
        </dependency>
        <dependency>
            <groupId>org.springframework.boot</groupId>
            <artifactId>spring-boot-starter-actuator</artifactId>
        </dependency>
        
        <!-- Database -->
        <dependency>
            <groupId>org.postgresql</groupId>
            <artifactId>postgresql</artifactId>
            <scope>runtime</scope>
        </dependency>
        
        <!-- TOTP Libraries -->
        <dependency>
            <groupId>dev.samstevens.totp</groupId>
            <artifactId>totp</artifactId>
            <version>1.7.1</version>
        </dependency>
        
        <!-- QR Code Generation -->
        <dependency>
            <groupId>com.google.zxing</groupId>
            <artifactId>core</artifactId>
            <version>3.5.2</version>
        </dependency>
        <dependency>
            <groupId>com.google.zxing</groupId>
            <artifactId>javase</artifactId>
            <version>3.5.2</version>
        </dependency>
        
        <!-- JWT for API authentication -->
        <dependency>
            <groupId>io.jsonwebtoken</groupId>
            <artifactId>jjwt-api</artifactId>
            <version>0.12.3</version>
        </dependency>
        <dependency>
            <groupId>io.jsonwebtoken</groupId>
            <artifactId>jjwt-impl</artifactId>
            <version>0.12.3</version>
            <scope>runtime</scope>
        </dependency>
        <dependency>
            <groupId>io.jsonwebtoken</groupId>
            <artifactId>jjwt-jackson</artifactId>
            <version>0.12.3</version>
            <scope>runtime</scope>
        </dependency>
        
        <!-- Testing -->
        <dependency>
            <groupId>org.springframework.boot</groupId>
            <artifactId>spring-boot-starter-test</artifactId>
            <scope>test</scope>
        </dependency>
        <dependency>
            <groupId>org.springframework.security</groupId>
            <artifactId>spring-security-test</artifactId>
            <scope>test</scope>
        </dependency>
    </dependencies>
    
    <build>
        <plugins>
            <plugin>
                <groupId>org.springframework.boot</groupId>
                <artifactId>spring-boot-maven-plugin</artifactId>
            </plugin>
        </plugins>
    </build>
</project>
```

## WebSocket Real-Time Communication

The system now includes WebSocket support for real-time communication between the backend server and Windows credential provider clients.

### **Features**
- **Instant Policy Updates**: Changes to 2FA policies are immediately pushed to all connected clients
- **Real-Time Account Locks**: Users are notified immediately when accounts are locked across all sessions
- **Live Configuration Updates**: Server configuration changes applied without client restart
- **Security Event Broadcasting**: Critical security events are broadcast to all clients instantly

### **Architecture**

```
┌─────────────────┐    WebSocket     ┌─────────────────┐
│ Windows Client  │◄────────────────►│  Go Backend     │
│                 │                  │                 │
│ ┌─────────────┐ │   Heartbeat      │ ┌─────────────┐ │
│ │ WebSocket   │ │   Every 30s      │ │    Hub      │ │
│ │ Service     │ │◄────────────────►│ │ Manager     │ │
│ └─────────────┘ │                  │ └─────────────┘ │
│                 │   Policy Update  │                 │
│ ┌─────────────┐ │   Account Lock   │ ┌─────────────┐ │
│ │ Credential  │ │   Config Change  │ │ Message     │ │
│ │ Provider    │ │   Security Event │ │ Router      │ │
│ └─────────────┘ │◄────────────────►│ └─────────────┘ │
└─────────────────┘                  └─────────────────┘
```

### **Connection Management**
- **Persistent Connections**: WebSocket connections maintained throughout client lifetime
- **Automatic Reconnection**: Exponential backoff with maximum 5 retry attempts
- **Authentication**: Uses same Bearer token system as HTTP API
- **Health Monitoring**: Heartbeat messages every 30 seconds

### **Message Types**

#### **1. Heartbeat (Client → Server)**
```json
{
  "type": "heartbeat",
  "id": "msg-1234567890-1234",
  "timestamp": "2024-01-15T10:30:00Z",
  "data": {
    "machine_guid": "12345678-1234-5678-9abc-123456789012",
    "hostname": "CLIENT-PC",
    "status": "active"
  }
}
```

#### **2. Policy Update (Server → Client)**
```json
{
  "type": "policy_update", 
  "timestamp": "2024-01-15T10:30:00Z",
  "data": {
    "require_totp": true,
    "session_timeout": 3600,
    "max_failed_logins": 3
  }
}
```

#### **3. Account Lock (Server → Client)**
```json
{
  "type": "account_lock",
  "timestamp": "2024-01-15T10:30:00Z", 
  "data": {
    "username": "john.doe@company.com",
    "lock_duration_minutes": 15,
    "reason": "Too many failed login attempts"
  }
}
```

### **Implementation Details**

#### **Server Side (Go)**
- **WebSocket Endpoint**: `GET /api/v1/ws/client`
- **Client Registry**: Hub maintains active connections by machine GUID
- **Message Broadcasting**: Efficient routing to specific clients or all clients
- **Integration**: Seamlessly works with existing HTTP authentication system

#### **Client Side (Windows C++)**
- **WebSocketService Class**: Manages connection lifecycle and message handling
- **Thread-Safe Operations**: Separate threads for message processing and reconnection
- **Event Handlers**: Callbacks for different message types (policy, lock, config, security)
- **UI Integration**: Real-time updates to credential provider interface

### **Security Features**
- **Same Authentication**: WebSocket uses existing Bearer token + Machine GUID validation
- **Message Validation**: JSON schema validation on all messages
- **Connection Encryption**: Supports WSS (WebSocket Secure) for encrypted communication
- **Audit Trail**: All WebSocket events logged for compliance

### **Performance Benefits**
- **Eliminates Polling**: Replaces 30-second HTTP polling with real-time push notifications
- **Reduced Server Load**: Persistent connections reduce overhead compared to frequent HTTP requests
- **Instant Updates**: Policy changes take effect immediately without waiting for next poll cycle
- **Efficient Broadcasting**: Single message reaches all affected clients simultaneously

### **Deployment Configuration**

#### **Server Configuration**
```go
// Automatic WebSocket endpoint registration
api.HandleFunc("/ws/client", func(w http.ResponseWriter, r *http.Request) {
    wsClientHandler(hub, w, r)
}).Methods("GET")
```

#### **Client Configuration** 
```cpp
// WebSocket service initialization in credential provider
wsService.SetServerEndpoint(host, port, "/api/v1/ws/client");
wsService.SetAuthentication(machineGuid, clientSecret); 
wsService.SetReconnectSettings(5, 30); // 5 retries, 30 seconds delay
```

For detailed implementation information, see:
- [WebSocket Implementation Guide](docs/WEBSOCKET_IMPLEMENTATION.md)
- [WebSocket Flow Diagrams](docs/WEBSOCKET_FLOW_DIAGRAMS.md)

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
      - SPRING_PROFILES_ACTIVE=production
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

#### **Dockerfile for Spring Boot**
```dockerfile
FROM openjdk:17-jre-slim

WORKDIR /app

# Copy the JAR file
COPY target/twofa-server-*.jar app.jar

# Create non-root user
RUN groupadd -r twofa && useradd -r -g twofa twofa
RUN chown -R twofa:twofa /app
USER twofa

# Expose port
EXPOSE 8443

# Health check
HEALTHCHECK --interval=30s --timeout=3s --start-period=30s --retries=3 \
  CMD curl -f http://localhost:8443/actuator/health || exit 1

# Run the application
ENTRYPOINT ["java", "-jar", "app.jar"]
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
- [ ] **Spring Boot Server Setup**
  - Spring Boot project with Spring Security
  - PostgreSQL database schema with JPA entities
  - Basic REST API with Spring Web
  - Docker containerization with Spring Boot

- [ ] **Enhanced Credential Provider**
  - Multi-user support (completed ✅)
  - HTTP client for server communication
  - Configuration service
  - Basic logging

- [ ] **TOTP Implementation**
  - Server-side TOTP validation with Java libraries
  - Client-side registration UI
  - QR code generation with Spring Boot

### **Phase 2: Core Functionality (Weeks 5-8)**
- [ ] **User Registration Flow**
  - Auto-user creation with JPA repositories
  - TOTP setup dialog in credential provider
  - Backup code generation

- [ ] **Spring Boot Web Admin Interface**
  - User management REST APIs
  - 2FA method overview endpoints
  - Basic reporting with Spring Data

- [ ] **Offline Caching with Redis**
  - OTP cache generation
  - Client-side cache validation
  - Expiration handling with Spring Cache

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

## **Final Recommendation: Java Spring Boot → Go Migration Path**

### **Start with Java Spring Boot** ✅
- **Immediate productivity**: Leverage your existing expertise
- **Faster MVP**: Get working 2FA system in 4-6 weeks
- **Enterprise features**: Mature ecosystem for your requirements
- **Risk mitigation**: Proven technology stack

### **Optional Go Migration** (Month 6-12)
Once you have a working system and understand the performance requirements:

**When to consider Go migration:**
- **High load**: >1000 concurrent authentications
- **Resource constraints**: Want to reduce server costs
- **Container optimization**: Better Docker performance
- **Learning goal**: Team wants to expand skillset

**Migration benefits:**
- **5-10x lower memory usage**: 50MB vs 500MB for Java
- **Faster startup**: <1 second vs 10+ seconds
- **Simpler deployment**: Single binary vs JVM + dependencies
- **Better containerization**: Smaller Docker images

### **Go Learning Path** (If you choose to learn)
```
Week 1: Go syntax, types, functions (2-3 hours/day)
Week 2: Goroutines, channels, error handling
Week 3: HTTP servers, JSON, database
Week 4: Building your first Go web API

Resources:
- "A Tour of Go" (official tutorial)
- "Go by Example" (practical examples)
- "Let's Go" book (web development focused)
```

## Migration Strategy Summary

```
Phase 1 (Month 1-4): Java Spring Boot
├── Working 2FA system
├── User management
├── Basic reporting
└── Docker deployment

Phase 2 (Month 5-8): Features & Polish
├── Advanced reporting
├── YubiKey support
├── Configuration management
└── Enterprise deployment

Phase 3 (Month 9-12): Optional Go Migration
├── Performance testing
├── Go rewrite (if needed)
├── A/B testing
└── Full migration
```

**Bottom Line**: Start with Java Spring Boot for speed and reliability. Consider Go later if you need the performance benefits or want to learn something new. Both will work excellently for your use case!