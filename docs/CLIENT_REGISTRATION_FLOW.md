# Client Registration & Authentication Flow Documentation

## Overview

This document outlines the comprehensive client registration and user authentication flows for the Enterprise 2FA solution. The system supports multiple registration modes and provides fallback mechanisms for offline scenarios.

## Table of Contents
1. [Client Registration Flows](#client-registration-flows)
2. [User Authentication Flow](#user-authentication-flow)
3. [Security Considerations](#security-considerations)
4. [API Endpoints](#api-endpoints)
5. [Error Handling](#error-handling)

---

## Client Registration Flows

### Registration Modes

The system supports three distinct registration modes:

#### 1. Automatic Registration (Open Registration)
**Use Case**: Development environments, proof-of-concepts
**Security Level**: Low
**Description**: Any machine contacting the server automatically receives a secret token

```
Client Machine → Server: "Hi, I'm MACHINE-123"
Server → Client: "Welcome! Here's your secret: abc123..."
```

#### 2. Deploy Token Registration (Mass Deployment)
**Use Case**: Enterprise deployments via GPO/Intune
**Security Level**: Medium
**Description**: Pre-generated deploy token allows bulk registration

```
Admin → Server: Generate deploy token
Server → Admin: Deploy token: DEPLOY-XYZ789
Admin → GPO/Intune: Deploy with token DEPLOY-XYZ789
Client → Server: "Register me with deploy token DEPLOY-XYZ789"
Server → Client: "Valid deploy token. Here's your secret: def456..."
```

#### 3. Manual Registration (Admin Approval)
**Use Case**: High-security environments
**Security Level**: High
**Description**: Admin manually generates token for specific machine

```
Admin → Server: Create manual token for MACHINE-123
Server → Admin: Manual token: MANUAL-ABC123 (valid for 24h)
Admin → IT Team: Use token MANUAL-ABC123 for MACHINE-123
Client → Server: "Register MACHINE-123 with token MANUAL-ABC123"
Server → Client: "Token valid. Here's your secret: ghi789..."
```

### Client Registration State Machine

```
[Unregistered] → Check Registration Status
       ↓
   Has Secret? ──No──→ [Registration Required]
       ↓ Yes                    ↓
   [Registered] ←──────── Registration Process
       ↓                       ↓
   Continue Flow        [Deactivate 2FA]
```

### Secret Token Storage

**Storage Location Options:**
1. **Windows Registry** (Recommended)
   - Location: `HKLM\SOFTWARE\YourCompany\2FA\ClientSecret`
   - Encrypted with DPAPI (Machine scope)
   - Accessible only to SYSTEM and Administrators

2. **Encrypted File**
   - Location: `C:\ProgramData\YourCompany\2FA\client.dat`
   - AES-256 encrypted with machine-specific key
   - Protected by NTFS permissions

3. **Windows Credential Manager**
   - Stored as Generic Credential
   - Target: `YourCompany_2FA_ClientSecret`
   - Encrypted by Windows automatically

**Recommended Implementation: Registry + DPAPI**

```cpp
// Storage implementation
class SecretStorage {
public:
    bool StoreSecret(const std::string& secret);
    std::string RetrieveSecret();
    bool HasSecret();
    void ClearSecret();
private:
    bool EncryptWithDPAPI(const std::string& data, std::vector<BYTE>& encrypted);
    bool DecryptWithDPAPI(const std::vector<BYTE>& encrypted, std::string& data);
};
```

---

## Client Startup Flow

### Main Flow Diagram

```
[Client Startup]
       ↓
   Check if Registered?
   (Secret exists?)
       ↓
    ┌─[No]────────────────┐
    │                     ↓
    │              [Registration Flow]
    │                     ↓
    │              Registration Success?
    │                     ↓
    │               ┌─[No]─────┐
    │               │          ↓
    │               │   [Deactivate 2FA]
    │               │   [Allow Password Only]
    │               │          ↓
    │               │      [Exit]
    │               │
    │               └─[Yes]────┐
    │                          ↓
    └─[Yes]─────────┐    [Save Secret]
                    │          ↓
                    └─→ [Check Server Connectivity]
                              ↓
                         Server Reachable?
                              ↓
                     ┌─[No]───────────┐
                     │                ↓
                     │         Local Caching Enabled?
                     │                ↓
                     │        ┌─[No]─────────┐
                     │        │              ↓
                     │        │      [Deactivate 2FA]
                     │        │      [Allow Password Only]
                     │        │              ↓
                     │        │          [Exit]
                     │        │
                     │        └─[Yes]───────┐
                     │                      ↓
                     │               [Use Cached Config]
                     │                      ↓
                     └─[Yes]────────────────┐
                                            ↓
                                    [Fetch Server Config]
                                            ↓
                                    [Ready for Authentication]
```

### Detailed Steps

#### Step 1: Registration Check
```cpp
bool IsRegistered() {
    SecretStorage storage;
    return storage.HasSecret() && !storage.RetrieveSecret().empty();
}
```

#### Step 2: Registration Process (if needed)
```cpp
RegistrationResult PerformRegistration() {
    RegistrationMode mode = GetConfiguredRegistrationMode();
    
    switch(mode) {
        case AUTOMATIC:
            return RegisterAutomatic();
        case DEPLOY_TOKEN:
            return RegisterWithDeployToken();
        case MANUAL:
            return RegisterWithManualToken();
        default:
            return REGISTRATION_FAILED;
    }
}
```

#### Step 3: Server Connectivity Check
```cpp
bool CheckServerConnectivity() {
    NetworkService network;
    return network.CanReachServer(GetServerEndpoint(), 30); // 30 second timeout
}
```

#### Step 4: Configuration Fetch
```cpp
ConfigResult FetchConfiguration() {
    if (!CheckServerConnectivity()) {
        if (IsCachingEnabled()) {
            return LoadCachedConfig();
        } else {
            return CONFIG_FAILED_NO_CACHE;
        }
    }
    
    auto config = network.FetchServerConfig();
    if (config.success) {
        CacheConfig(config.data);
        return CONFIG_SUCCESS;
    }
    
    return CONFIG_FAILED;
}
```

---

## User Authentication Flow

### Authentication State Machine

```
[User Login Attempt]
       ↓
   Password Correct? ──No──→ [Login Failed]
       ↓ Yes
   [Check User 2FA Status]
       ↓
   2FA Enabled for User?
       ↓
    ┌─[No]─────────────────┐
    │                     ↓
    │              [Allow Password Login]
    │                     ↓
    │                 [Success]
    │
    └─[Yes]───────────────┐
                          ↓
                  Has 2FA Method Registered?
                          ↓
                   ┌─[No]─────────┐
                   │              ↓
                   │      [Show 2FA Setup Dialog]
                   │              ↓
                   │      User Completes Setup?
                   │              ↓
                   │       ┌─[No]────────┐
                   │       │             ↓
                   │       │     [Login Failed]
                   │       │
                   │       └─[Yes]───────┐
                   │                     ↓
                   └─[Yes]───────────────┐
                                         ↓
                                 [Show OTP Input]
                                         ↓
                                 User Enters OTP?
                                         ↓
                                  ┌─[Timeout/Cancel]─┐
                                  │                  ↓
                                  │          [Login Failed]
                                  │
                                  └─[OTP Entered]────┐
                                                     ↓
                                            [Validate OTP with Server]
                                                     ↓
                                             OTP Valid?
                                                     ↓
                                              ┌─[No]─────┐
                                              │          ↓
                                              │  [Show Error Message]
                                              │          ↓
                                              │  [Allow Retry]
                                              │          ↓
                                              │  Max Retries Reached?
                                              │          ↓
                                              │   ┌─[Yes]────┐
                                              │   │          ↓
                                              │   │  [Lock Account]
                                              │   │  [Login Failed]
                                              │   │
                                              │   └─[No]─────┐
                                              │              ↓
                                              │      [Return to OTP Input]
                                              │
                                              └─[Yes]────────┐
                                                             ↓
                                                     [Cache Offline Codes]
                                                             ↓
                                                     [Login Success]
```

### Detailed Authentication Steps

#### Step 1: Password Validation
- Windows handles password validation through standard mechanisms
- Credential provider only proceeds if password is correct

#### Step 2: User 2FA Status Check
```cpp
User2FAStatus CheckUser2FAStatus(const std::string& username, const std::string& domain) {
    NetworkService network;
    auto response = network.CheckUser2FAStatus(username, domain);
    
    return {
        .enabled = response.twofa_enabled,
        .hasMethod = response.has_registered_method,
        .methods = response.available_methods
    };
}
```

#### Step 3: 2FA Method Registration (if needed)
```cpp
bool Show2FARegistrationDialog(const std::string& username) {
    RegistrationDialog dialog;
    
    auto result = dialog.ShowTOTPSetup(username);
    if (result.success) {
        // QR code displayed, user scanned, verification completed
        return network.Confirm2FARegistration(username, result.verificationCode);
    }
    
    return false;
}
```

#### Step 4: OTP Input and Validation
```cpp
AuthenticationResult ValidateOTP(const std::string& username, const std::string& otp) {
    // First try server validation
    if (network.IsServerReachable()) {
        auto result = network.ValidateOTP(username, otp);
        if (result.success) {
            // Cache offline codes for future use
            CacheOfflineCodes(result.offlineCodes);
            return AUTH_SUCCESS;
        }
        return AUTH_FAILED;
    }
    
    // Fallback to cached validation
    if (HasCachedCodes(username)) {
        if (ValidateAgainstCache(username, otp)) {
            MarkCodeAsUsed(username, otp);
            return AUTH_SUCCESS_OFFLINE;
        }
    }
    
    return AUTH_FAILED_NO_CONNECTIVITY;
}
```

---

## Security Considerations

### 1. Secret Token Security
- **Encryption**: All secrets encrypted with DPAPI (machine scope)
- **Access Control**: Only SYSTEM and Administrators can access
- **Rotation**: Tokens have configurable expiration (default: 90 days)
- **Revocation**: Server can revoke tokens remotely

### 2. Communication Security
- **TLS 1.3**: All client-server communication
- **Certificate Pinning**: Prevent man-in-the-middle attacks
- **Request Signing**: Requests signed with client secret
- **Replay Protection**: Nonce-based request deduplication

### 3. Offline Code Security
- **Limited Scope**: Codes valid for configurable time (default: 72 hours)
- **Usage Tracking**: Each code can only be used once
- **Secure Storage**: Codes hashed and encrypted locally
- **Automatic Cleanup**: Expired codes automatically purged

### 4. Brute Force Protection
- **Rate Limiting**: Maximum 3 OTP attempts per 5 minutes
- **Progressive Delays**: Increasing delays between failed attempts
- **Account Lockout**: Temporary lockout after repeated failures
- **Audit Logging**: All attempts logged for security monitoring

---

## API Endpoints

### Client Registration Endpoints

#### POST /api/v1/machines/register/auto
**Description**: Automatic registration (if enabled)
```json
Request:
{
  "machine_guid": "550e8400-e29b-41d4-a716-446655440000",
  "hostname": "DESKTOP-ABC123",
  "os_version": "Windows 11 Pro 22H2",
  "credential_provider_version": "1.0.0",
  "ip_address": "192.168.1.100"
}

Response:
{
  "success": true,
  "client_secret": "cs_abc123def456...",
  "secret_expires_at": "2024-04-15T10:00:00Z",
  "server_config": {
    "2fa_enforcement": "all_users",
    "offline_cache_hours": 72,
    "heartbeat_interval_minutes": 15
  }
}
```

#### POST /api/v1/machines/register/deploy-token
**Description**: Registration using deploy token
```json
Request:
{
  "deploy_token": "dt_xyz789abc123...",
  "machine_guid": "550e8400-e29b-41d4-a716-446655440000",
  "hostname": "DESKTOP-ABC123",
  "os_version": "Windows 11 Pro 22H2",
  "credential_provider_version": "1.0.0"
}

Response:
{
  "success": true,
  "client_secret": "cs_def456ghi789...",
  "secret_expires_at": "2024-04-15T10:00:00Z",
  "remaining_uses": 99,
  "server_config": { ... }
}
```

#### POST /api/v1/machines/register/manual-token
**Description**: Registration using manual token
```json
Request:
{
  "manual_token": "mt_manual123...",
  "machine_guid": "550e8400-e29b-41d4-a716-446655440000",
  "hostname": "DESKTOP-ABC123"
}

Response:
{
  "success": true,
  "client_secret": "cs_ghi789jkl012...",
  "secret_expires_at": "2024-04-15T10:00:00Z",
  "server_config": { ... }
}
```

### Authentication Endpoints

#### POST /api/v1/auth/user/status
**Description**: Check user 2FA status
```json
Request:
{
  "username": "john.doe",
  "domain": "CONTOSO",
  "machine_guid": "550e8400-e29b-41d4-a716-446655440000"
}

Response:
{
  "success": true,
  "user_exists": true,
  "twofa_enabled": true,
  "has_registered_method": true,
  "available_methods": ["totp", "yubikey"],
  "require_setup": false
}
```

#### POST /api/v1/auth/user/setup-totp
**Description**: Initialize TOTP setup for user
```json
Request:
{
  "username": "john.doe",
  "domain": "CONTOSO",
  "device_name": "iPhone Authenticator"
}

Response:
{
  "success": true,
  "setup_token": "st_setup123...",
  "qr_code_data": "otpauth://totp/CONTOSO:john.doe?secret=JBSWY3DPEHPK3PXP...",
  "qr_code_image": "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAA...",
  "backup_codes": ["123456789", "987654321", ...],
  "expires_at": "2024-01-15T10:05:00Z"
}
```

#### POST /api/v1/auth/user/verify-totp-setup
**Description**: Complete TOTP setup verification
```json
Request:
{
  "setup_token": "st_setup123...",
  "verification_code": "123456"
}

Response:
{
  "success": true,
  "method_id": "550e8400-e29b-41d4-a716-446655440000",
  "message": "TOTP method successfully registered"
}
```

#### POST /api/v1/auth/validate-otp
**Description**: Validate OTP code
```json
Request:
{
  "username": "john.doe",
  "domain": "CONTOSO",
  "otp_code": "123456",
  "method_type": "totp",
  "machine_guid": "550e8400-e29b-41d4-a716-446655440000",
  "session_id": "sess_12345"
}

Response:
{
  "success": true,
  "message": "Authentication successful",
  "cache_offline_codes": [
    {
      "code_hash": "sha256_hash_of_valid_otp",
      "valid_until": "2024-01-15T10:00:00Z"
    }
  ],
  "cache_duration_hours": 72
}
```

---

## Error Handling

### Registration Errors
- `REGISTRATION_DISABLED`: Automatic registration is disabled
- `INVALID_DEPLOY_TOKEN`: Deploy token is invalid or expired
- `INVALID_MANUAL_TOKEN`: Manual token is invalid or expired
- `MACHINE_ALREADY_REGISTERED`: Machine already has a valid secret
- `TOKEN_USAGE_EXCEEDED`: Deploy token has no remaining uses

### Authentication Errors
- `USER_NOT_FOUND`: User doesn't exist in the system
- `TWOFA_NOT_ENABLED`: 2FA is disabled for this user
- `METHOD_NOT_REGISTERED`: User has no registered 2FA methods
- `INVALID_OTP`: OTP code is incorrect
- `OTP_EXPIRED`: OTP code has expired
- `RATE_LIMITED`: Too many failed attempts
- `ACCOUNT_LOCKED`: Account temporarily locked due to failed attempts

### Network Errors
- `SERVER_UNREACHABLE`: Cannot connect to 2FA server
- `TIMEOUT`: Request timed out
- `SSL_ERROR`: TLS/SSL connection error
- `INVALID_RESPONSE`: Server returned invalid response

---

## Implementation Notes

### Client-Side State Management
```cpp
class AuthenticationManager {
private:
    SecretStorage secretStorage_;
    NetworkService networkService_;
    ConfigService configService_;
    CacheService cacheService_;
    
public:
    bool IsRegistered();
    RegistrationResult Register();
    bool IsServerReachable();
    ConfigResult FetchConfiguration();
    AuthenticationResult ValidateUser(const UserCredentials& creds);
};
```

### Error Recovery Strategies
1. **Network Failures**: Fall back to cached configuration and offline codes
2. **Registration Failures**: Deactivate 2FA and allow password-only login
3. **Authentication Failures**: Provide clear error messages and retry options
4. **Configuration Failures**: Use last known good configuration

### Logging and Monitoring
- All registration attempts logged
- Authentication attempts tracked
- Network connectivity issues logged
- Performance metrics collected
- Security events flagged for review

This comprehensive flow ensures secure, reliable 2FA authentication while providing appropriate fallback mechanisms for various failure scenarios.