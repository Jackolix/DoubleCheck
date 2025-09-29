# API Design & Data Models

## Overview

This document defines the complete API endpoints and data models for the Enterprise 2FA solution backend. The API follows RESTful principles and uses JSON for data exchange.

---

## Table of Contents
1. [Data Models](#data-models)
2. [Authentication & Registration APIs](#authentication--registration-apis)
3. [User Management APIs](#user-management-apis)
4. [Admin APIs](#admin-apis)
5. [Configuration APIs](#configuration-apis)
6. [Reporting APIs](#reporting-apis)
7. [Error Responses](#error-responses)

---

## Data Models

### Core Entities

#### Machine
```java
@Entity
@Table(name = "machines")
public class Machine {
    @Id
    private UUID id;
    
    @Column(name = "machine_guid", unique = true, nullable = false)
    private String machineGuid;
    
    @Column(nullable = false)
    private String hostname;
    
    @Column(name = "ip_address")
    private String ipAddress;
    
    @Column(name = "os_version")
    private String osVersion;
    
    @Column(name = "credential_provider_version")
    private String credentialProviderVersion;
    
    @Column(name = "client_secret_hash")
    private String clientSecretHash;
    
    @Column(name = "secret_expires_at")
    private LocalDateTime secretExpiresAt;
    
    @Column(name = "last_seen")
    private LocalDateTime lastSeen;
    
    @Column(name = "is_enabled")
    private Boolean isEnabled = true;
    
    @Column(name = "registration_method")
    @Enumerated(EnumType.STRING)
    private RegistrationMethod registrationMethod;
    
    @CreationTimestamp
    @Column(name = "created_at")
    private LocalDateTime createdAt;
    
    @UpdateTimestamp
    @Column(name = "updated_at")
    private LocalDateTime updatedAt;
}

enum RegistrationMethod {
    AUTOMATIC, DEPLOY_TOKEN, MANUAL_TOKEN
}
```

#### User
```java
@Entity
@Table(name = "users")
public class User {
    @Id
    private UUID id;
    
    @Column(nullable = false)
    private String username;
    
    @Column(nullable = false)
    private String domain;
    
    @Column(name = "display_name")
    private String displayName;
    
    @Column(name = "user_sid")
    private String userSid;
    
    @Column(name = "email")
    private String email;
    
    @Column(name = "is_enabled")
    private Boolean isEnabled = true;
    
    @Column(name = "require_2fa")
    private Boolean require2FA = true;
    
    @Column(name = "max_failed_attempts")
    private Integer maxFailedAttempts = 3;
    
    @Column(name = "lockout_duration_minutes")
    private Integer lockoutDurationMinutes = 30;
    
    @Column(name = "locked_until")
    private LocalDateTime lockedUntil;
    
    @OneToMany(mappedBy = "user", cascade = CascadeType.ALL, fetch = FetchType.LAZY)
    private List<TwoFAMethod> twoFAMethods = new ArrayList<>();
    
    @CreationTimestamp
    @Column(name = "created_at")
    private LocalDateTime createdAt;
    
    @UpdateTimestamp
    @Column(name = "updated_at")
    private LocalDateTime updatedAt;
}
```

#### TwoFAMethod
```java
@Entity
@Table(name = "user_2fa_methods")
public class TwoFAMethod {
    @Id
    private UUID id;
    
    @ManyToOne(fetch = FetchType.LAZY)
    @JoinColumn(name = "user_id")
    private User user;
    
    @Column(name = "method_type")
    @Enumerated(EnumType.STRING)
    private MethodType methodType;
    
    @Column(nullable = false)
    private String name;
    
    @Column(name = "secret_encrypted")
    private String secretEncrypted;
    
    @Column(name = "yubikey_public_id")
    private String yubikeyPublicId;
    
    @Column(name = "backup_codes_encrypted")
    private String backupCodesEncrypted;
    
    @Column(name = "is_primary")
    private Boolean isPrimary = false;
    
    @Column(name = "is_enabled")
    private Boolean isEnabled = true;
    
    @Column(name = "last_used")
    private LocalDateTime lastUsed;
    
    @CreationTimestamp
    @Column(name = "created_at")
    private LocalDateTime createdAt;
    
    @UpdateTimestamp
    @Column(name = "updated_at")
    private LocalDateTime updatedAt;
}

enum MethodType {
    TOTP, YUBIKEY, BACKUP_CODE
}
```

#### DeployToken
```java
@Entity
@Table(name = "deploy_tokens")
public class DeployToken {
    @Id
    private UUID id;
    
    @Column(name = "token_hash", unique = true, nullable = false)
    private String tokenHash;
    
    @Column(nullable = false)
    private String name;
    
    @Column(name = "max_uses")
    private Integer maxUses;
    
    @Column(name = "used_count")
    private Integer usedCount = 0;
    
    @Column(name = "expires_at")
    private LocalDateTime expiresAt;
    
    @Column(name = "is_enabled")
    private Boolean isEnabled = true;
    
    @Column(name = "created_by")
    private String createdBy;
    
    @CreationTimestamp
    @Column(name = "created_at")
    private LocalDateTime createdAt;
}
```

#### ManualToken
```java
@Entity
@Table(name = "manual_tokens")
public class ManualToken {
    @Id
    private UUID id;
    
    @Column(name = "token_hash", unique = true, nullable = false)
    private String tokenHash;
    
    @Column(name = "machine_guid", nullable = false)
    private String machineGuid;
    
    @Column(name = "expires_at")
    private LocalDateTime expiresAt;
    
    @Column(name = "is_used")
    private Boolean isUsed = false;
    
    @Column(name = "used_at")
    private LocalDateTime usedAt;
    
    @Column(name = "created_by")
    private String createdBy;
    
    @CreationTimestamp
    @Column(name = "created_at")
    private LocalDateTime createdAt;
}
```

#### AuthAttempt
```java
@Entity
@Table(name = "auth_attempts")
public class AuthAttempt {
    @Id
    private UUID id;
    
    @ManyToOne(fetch = FetchType.LAZY)
    @JoinColumn(name = "user_id")
    private User user;
    
    @ManyToOne(fetch = FetchType.LAZY)
    @JoinColumn(name = "machine_id")
    private Machine machine;
    
    @Column(name = "attempt_type")
    @Enumerated(EnumType.STRING)
    private AttemptType attemptType;
    
    @Column(name = "method_used")
    private String methodUsed;
    
    @Column(nullable = false)
    private Boolean success;
    
    @Column(name = "failure_reason")
    private String failureReason;
    
    @Column(name = "ip_address")
    private String ipAddress;
    
    @Column(name = "user_agent")
    private String userAgent;
    
    @Column(name = "session_id")
    private String sessionId;
    
    @CreationTimestamp
    @Column(name = "timestamp")
    private LocalDateTime timestamp;
}

enum AttemptType {
    PASSWORD, OTP, REGISTRATION, SETUP
}
```

---

## Authentication & Registration APIs

### Machine Registration

#### POST /api/v1/machines/register/auto
**Description**: Automatic machine registration (when enabled)

**Request Body**:
```json
{
  "machine_guid": "550e8400-e29b-41d4-a716-446655440000",
  "hostname": "DESKTOP-ABC123",
  "os_version": "Windows 11 Pro 22H2",
  "credential_provider_version": "1.0.0",
  "ip_address": "192.168.1.100"
}
```

**Response 200**:
```json
{
  "success": true,
  "client_secret": "cs_1234567890abcdef...",
  "secret_expires_at": "2024-04-15T10:00:00Z",
  "machine_id": "550e8400-e29b-41d4-a716-446655440000",
  "server_config": {
    "2fa_enforcement": "all_users",
    "offline_cache_hours": 72,
    "heartbeat_interval_minutes": 15,
    "max_otp_attempts": 3,
    "lockout_duration_minutes": 30
  }
}
```

**Response 403** (Auto-registration disabled):
```json
{
  "success": false,
  "error": "AUTO_REGISTRATION_DISABLED",
  "message": "Automatic registration is disabled. Contact administrator."
}
```

#### POST /api/v1/machines/register/deploy-token
**Description**: Machine registration using deploy token

**Request Body**:
```json
{
  "deploy_token": "dt_xyz789abc123def456...",
  "machine_guid": "550e8400-e29b-41d4-a716-446655440000",
  "hostname": "DESKTOP-ABC123",
  "os_version": "Windows 11 Pro 22H2",
  "credential_provider_version": "1.0.0",
  "ip_address": "192.168.1.100"
}
```

**Response 200**:
```json
{
  "success": true,
  "client_secret": "cs_abcdef1234567890...",
  "secret_expires_at": "2024-04-15T10:00:00Z",
  "machine_id": "550e8400-e29b-41d4-a716-446655440000",
  "token_remaining_uses": 99,
  "server_config": { ... }
}
```

**Response 401** (Invalid token):
```json
{
  "success": false,
  "error": "INVALID_DEPLOY_TOKEN",
  "message": "Deploy token is invalid, expired, or exhausted."
}
```

#### POST /api/v1/machines/register/manual-token
**Description**: Machine registration using manual token

**Request Body**:
```json
{
  "manual_token": "mt_manual123abc456...",
  "machine_guid": "550e8400-e29b-41d4-a716-446655440000",
  "hostname": "DESKTOP-ABC123",
  "os_version": "Windows 11 Pro 22H2",
  "credential_provider_version": "1.0.0"
}
```

**Response 200**:
```json
{
  "success": true,
  "client_secret": "cs_fedcba0987654321...",
  "secret_expires_at": "2024-04-15T10:00:00Z",
  "machine_id": "550e8400-e29b-41d4-a716-446655440000",
  "server_config": { ... }
}
```

#### POST /api/v1/machines/heartbeat
**Description**: Machine status update and configuration refresh

**Request Headers**:
```
Authorization: Bearer <client_secret>
X-Machine-GUID: 550e8400-e29b-41d4-a716-446655440000
```

**Request Body**:
```json
{
  "status": "online",
  "last_auth_count": 42,
  "cache_size": 150,
  "errors": []
}
```

**Response 200**:
```json
{
  "success": true,
  "config_updated": false,
  "server_time": "2024-01-15T10:00:00Z",
  "next_heartbeat_in_minutes": 15
}
```

### User Authentication

#### POST /api/v1/auth/user/status
**Description**: Check user 2FA status and requirements

**Request Headers**:
```
Authorization: Bearer <client_secret>
X-Machine-GUID: 550e8400-e29b-41d4-a716-446655440000
```

**Request Body**:
```json
{
  "username": "john.doe",
  "domain": "CONTOSO"
}
```

**Response 200**:
```json
{
  "success": true,
  "user_id": "550e8400-e29b-41d4-a716-446655440001",
  "user_exists": true,
  "twofa_enabled": true,
  "has_registered_method": true,
  "available_methods": [
    {
      "id": "550e8400-e29b-41d4-a716-446655440002",
      "type": "totp",
      "name": "iPhone Authenticator",
      "is_primary": true
    }
  ],
  "require_setup": false,
  "is_locked": false,
  "locked_until": null
}
```

#### POST /api/v1/auth/user/setup-totp
**Description**: Initialize TOTP setup for user

**Request Headers**:
```
Authorization: Bearer <client_secret>
X-Machine-GUID: 550e8400-e29b-41d4-a716-446655440000
```

**Request Body**:
```json
{
  "username": "john.doe",
  "domain": "CONTOSO",
  "device_name": "iPhone Authenticator"
}
```

**Response 200**:
```json
{
  "success": true,
  "setup_token": "st_setup123abc456...",
  "secret": "JBSWY3DPEHPK3PXP",
  "qr_code_uri": "otpauth://totp/CONTOSO:john.doe?secret=JBSWY3DPEHPK3PXP&issuer=CompanyName",
  "qr_code_image": "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAA...",
  "backup_codes": [
    "12345678", "87654321", "11223344", "44332211", "56789012"
  ],
  "expires_at": "2024-01-15T10:05:00Z"
}
```

#### POST /api/v1/auth/user/verify-totp-setup
**Description**: Complete TOTP setup verification

**Request Headers**:
```
Authorization: Bearer <client_secret>
```

**Request Body**:
```json
{
  "setup_token": "st_setup123abc456...",
  "verification_code": "123456"
}
```

**Response 200**:
```json
{
  "success": true,
  "method_id": "550e8400-e29b-41d4-a716-446655440002",
  "message": "TOTP method successfully registered"
}
```

**Response 400** (Invalid verification code):
```json
{
  "success": false,
  "error": "INVALID_VERIFICATION_CODE",
  "message": "The verification code is incorrect. Please try again."
}
```

#### POST /api/v1/auth/validate-otp
**Description**: Validate OTP code for authentication

**Request Headers**:
```
Authorization: Bearer <client_secret>
X-Machine-GUID: 550e8400-e29b-41d4-a716-446655440000
```

**Request Body**:
```json
{
  "username": "john.doe",
  "domain": "CONTOSO",
  "otp_code": "123456",
  "method_type": "totp",
  "session_id": "sess_12345",
  "ip_address": "192.168.1.100",
  "user_agent": "Windows Credential Provider 1.0.0"
}
```

**Response 200** (Success):
```json
{
  "success": true,
  "message": "Authentication successful",
  "user_id": "550e8400-e29b-41d4-a716-446655440001",
  "cache_offline_codes": [
    {
      "code_hash": "sha256_abc123...",
      "valid_until": "2024-01-15T22:00:00Z"
    },
    {
      "code_hash": "sha256_def456...",
      "valid_until": "2024-01-15T22:30:00Z"
    }
  ],
  "cache_duration_hours": 72
}
```

**Response 401** (Invalid OTP):
```json
{
  "success": false,
  "error": "INVALID_OTP",
  "message": "The OTP code is incorrect.",
  "remaining_attempts": 2,
  "lockout_in_seconds": 0
}
```

**Response 429** (Account locked):
```json
{
  "success": false,
  "error": "ACCOUNT_LOCKED",
  "message": "Account temporarily locked due to too many failed attempts.",
  "locked_until": "2024-01-15T10:30:00Z",
  "lockout_remaining_seconds": 1800
}
```

---

## User Management APIs

#### GET /api/v1/users
**Description**: List users with pagination and filtering

**Query Parameters**:
- `page` (int): Page number (default: 0)
- `size` (int): Page size (default: 20, max: 100)
- `search` (string): Search in username, display name, email
- `domain` (string): Filter by domain
- `2fa_status` (string): Filter by 2FA status ("enabled", "disabled", "not_setup")
- `sort` (string): Sort field (default: "created_at")
- `direction` (string): Sort direction ("asc", "desc", default: "desc")

**Response 200**:
```json
{
  "success": true,
  "data": {
    "content": [
      {
        "id": "550e8400-e29b-41d4-a716-446655440001",
        "username": "john.doe",
        "domain": "CONTOSO",
        "display_name": "John Doe",
        "email": "john.doe@company.com",
        "is_enabled": true,
        "require_2fa": true,
        "has_2fa_methods": true,
        "is_locked": false,
        "last_login": "2024-01-15T09:30:00Z",
        "created_at": "2024-01-01T08:00:00Z"
      }
    ],
    "page": 0,
    "size": 20,
    "total_elements": 150,
    "total_pages": 8,
    "first": true,
    "last": false
  }
}
```

#### GET /api/v1/users/{id}
**Description**: Get detailed user information

**Response 200**:
```json
{
  "success": true,
  "data": {
    "id": "550e8400-e29b-41d4-a716-446655440001",
    "username": "john.doe",
    "domain": "CONTOSO",
    "display_name": "John Doe",
    "user_sid": "S-1-5-21-123456789-1234567890-123456789-1001",
    "email": "john.doe@company.com",
    "is_enabled": true,
    "require_2fa": true,
    "max_failed_attempts": 3,
    "lockout_duration_minutes": 30,
    "is_locked": false,
    "locked_until": null,
    "twofa_methods": [
      {
        "id": "550e8400-e29b-41d4-a716-446655440002",
        "method_type": "totp",
        "name": "iPhone Authenticator",
        "is_primary": true,
        "is_enabled": true,
        "last_used": "2024-01-15T09:30:00Z",
        "created_at": "2024-01-01T08:00:00Z"
      }
    ],
    "recent_auth_attempts": [
      {
        "timestamp": "2024-01-15T09:30:00Z",
        "attempt_type": "OTP",
        "success": true,
        "ip_address": "192.168.1.100",
        "machine_hostname": "DESKTOP-ABC123"
      }
    ],
    "created_at": "2024-01-01T08:00:00Z",
    "updated_at": "2024-01-15T09:30:00Z"
  }
}
```

#### PUT /api/v1/users/{id}
**Description**: Update user settings

**Request Body**:
```json
{
  "require_2fa": true,
  "max_failed_attempts": 5,
  "lockout_duration_minutes": 60,
  "is_enabled": true
}
```

**Response 200**:
```json
{
  "success": true,
  "message": "User updated successfully",
  "data": { /* updated user object */ }
}
```

#### DELETE /api/v1/users/{id}/2fa/{method_id}
**Description**: Remove user's 2FA method

**Response 200**:
```json
{
  "success": true,
  "message": "2FA method removed successfully"
}
```

---

## Admin APIs

#### POST /api/v1/admin/deploy-tokens
**Description**: Create new deploy token

**Request Body**:
```json
{
  "name": "Q1 2024 Deployment",
  "max_uses": 100,
  "expires_in_hours": 168
}
```

**Response 201**:
```json
{
  "success": true,
  "data": {
    "id": "550e8400-e29b-41d4-a716-446655440003",
    "token": "dt_xyz789abc123def456ghi789...",
    "name": "Q1 2024 Deployment",
    "max_uses": 100,
    "used_count": 0,
    "expires_at": "2024-01-22T10:00:00Z",
    "created_at": "2024-01-15T10:00:00Z"
  }
}
```

#### GET /api/v1/admin/deploy-tokens
**Description**: List deploy tokens

**Response 200**:
```json
{
  "success": true,
  "data": [
    {
      "id": "550e8400-e29b-41d4-a716-446655440003",
      "name": "Q1 2024 Deployment",
      "max_uses": 100,
      "used_count": 15,
      "expires_at": "2024-01-22T10:00:00Z",
      "is_enabled": true,
      "created_by": "admin@company.com",
      "created_at": "2024-01-15T10:00:00Z"
    }
  ]
}
```

#### POST /api/v1/admin/manual-tokens
**Description**: Create manual token for specific machine

**Request Body**:
```json
{
  "machine_guid": "550e8400-e29b-41d4-a716-446655440000",
  "expires_in_hours": 24
}
```

**Response 201**:
```json
{
  "success": true,
  "data": {
    "id": "550e8400-e29b-41d4-a716-446655440004",
    "token": "mt_manual123abc456def789...",
    "machine_guid": "550e8400-e29b-41d4-a716-446655440000",
    "expires_at": "2024-01-16T10:00:00Z",
    "created_at": "2024-01-15T10:00:00Z"
  }
}
```

#### POST /api/v1/admin/users/{id}/reset-2fa
**Description**: Reset user's 2FA methods

**Response 200**:
```json
{
  "success": true,
  "message": "All 2FA methods removed. User will be prompted to setup 2FA on next login."
}
```

#### POST /api/v1/admin/users/{id}/unlock
**Description**: Unlock locked user account

**Response 200**:
```json
{
  "success": true,
  "message": "User account unlocked successfully"
}
```

#### GET /api/v1/admin/system/health
**Description**: System health check

**Response 200**:
```json
{
  "success": true,
  "data": {
    "status": "healthy",
    "timestamp": "2024-01-15T10:00:00Z",
    "components": {
      "database": {
        "status": "healthy",
        "response_time_ms": 15
      },
      "redis": {
        "status": "healthy",
        "response_time_ms": 2
      },
      "external_services": {
        "status": "healthy"
      }
    },
    "metrics": {
      "active_machines": 1250,
      "active_users": 850,
      "auth_attempts_last_hour": 2340,
      "success_rate_percent": 98.5
    }
  }
}
```

---

## Configuration APIs

#### GET /api/v1/machines/{id}/config
**Description**: Get machine configuration

**Response 200**:
```json
{
  "success": true,
  "data": {
    "version": 5,
    "config": {
      "server": {
        "endpoint": "https://2fa.company.com/api/v1",
        "timeout_seconds": 30,
        "retry_attempts": 3
      },
      "2fa": {
        "enabled": true,
        "enforcement_mode": "all_users",
        "require_for_rdp": true,
        "require_for_console": true
      },
      "offline": {
        "enabled": true,
        "cache_duration_hours": 72,
        "max_cached_codes": 50
      },
      "logging": {
        "level": "info",
        "send_to_server": true
      }
    },
    "updated_at": "2024-01-15T10:00:00Z"
  }
}
```

---

## Reporting APIs

#### GET /api/v1/reports/auth-attempts
**Description**: Authentication attempts report

**Query Parameters**:
- `start_date` (ISO 8601): Start date for report
- `end_date` (ISO 8601): End date for report
- `group_by` (string): Group by "hour", "day", "week" (default: "day")
- `user_id` (UUID): Filter by specific user
- `machine_id` (UUID): Filter by specific machine

**Response 200**:
```json
{
  "success": true,
  "data": {
    "summary": {
      "total_attempts": 12450,
      "successful_attempts": 12201,
      "failed_attempts": 249,
      "success_rate_percent": 98.0,
      "unique_users": 850,
      "unique_machines": 1250
    },
    "time_series": [
      {
        "date": "2024-01-15",
        "total_attempts": 1245,
        "successful_attempts": 1220,
        "failed_attempts": 25,
        "success_rate_percent": 98.0
      }
    ],
    "top_failure_reasons": [
      {
        "reason": "INVALID_OTP",
        "count": 180,
        "percentage": 72.3
      },
      {
        "reason": "ACCOUNT_LOCKED",
        "count": 45,
        "percentage": 18.1
      }
    ]
  }
}
```

---

## Error Responses

### Standard Error Format
All error responses follow this format:

```json
{
  "success": false,
  "error": "ERROR_CODE",
  "message": "Human-readable error message",
  "details": {
    "field": "Additional error details if applicable"
  },
  "timestamp": "2024-01-15T10:00:00Z",
  "path": "/api/v1/endpoint"
}
```

### Common Error Codes

#### Authentication Errors (401)
- `INVALID_CLIENT_SECRET`: Client secret is invalid or expired
- `MACHINE_NOT_REGISTERED`: Machine is not registered
- `INVALID_OTP`: OTP code is incorrect
- `ACCOUNT_LOCKED`: User account is temporarily locked
- `USER_DISABLED`: User account is disabled

#### Authorization Errors (403)
- `AUTO_REGISTRATION_DISABLED`: Automatic registration is disabled
- `INSUFFICIENT_PERMISSIONS`: User lacks required permissions
- `MACHINE_DISABLED`: Machine is disabled

#### Validation Errors (400)
- `INVALID_REQUEST`: Request body validation failed
- `INVALID_DEPLOY_TOKEN`: Deploy token is invalid or expired
- `INVALID_MANUAL_TOKEN`: Manual token is invalid or expired
- `SETUP_TOKEN_EXPIRED`: 2FA setup token has expired
- `INVALID_VERIFICATION_CODE`: Verification code is incorrect

#### Resource Errors (404)
- `USER_NOT_FOUND`: User does not exist
- `MACHINE_NOT_FOUND`: Machine does not exist
- `METHOD_NOT_FOUND`: 2FA method does not exist

#### Rate Limiting (429)
- `RATE_LIMITED`: Too many requests
- `TOO_MANY_FAILED_ATTEMPTS`: Too many failed authentication attempts

#### Server Errors (500)
- `INTERNAL_ERROR`: Internal server error
- `DATABASE_ERROR`: Database connection or query error
- `ENCRYPTION_ERROR`: Encryption/decryption error

This comprehensive API design provides all the necessary endpoints for the Enterprise 2FA solution while maintaining security, consistency, and ease of use.