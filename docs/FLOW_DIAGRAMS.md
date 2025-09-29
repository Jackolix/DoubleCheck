# Flow Diagrams - Enterprise 2FA Solution

## Overview

This document contains visual flow diagrams for the client registration and user authentication processes. These diagrams provide a clear visual representation of the system flows described in the technical documentation.

---

## 1. Client Registration Flows

### 1.1 Overall Registration Decision Flow

```mermaid
flowchart TD
    A[Client Startup] --> B{Has Secret Token?}
    B -->|Yes| C[Validate Token with Server]
    B -->|No| D{Registration Mode?}
    
    C -->|Valid| E[Continue to Auth Flow]
    C -->|Invalid/Expired| F[Clear Token]
    F --> D
    
    D -->|Automatic| G[Auto Registration]
    D -->|Deploy Token| H[Deploy Token Registration]
    D -->|Manual| I[Manual Token Registration]
    D -->|Disabled| J[Deactivate 2FA]
    
    G --> K{Registration Success?}
    H --> K
    I --> K
    
    K -->|Yes| L[Store Secret Token]
    K -->|No| J
    
    L --> E
    J --> M[Password-Only Login]
    
    style A fill:#e1f5fe
    style E fill:#c8e6c9
    style J fill:#ffcdd2
    style M fill:#ffcdd2
```

### 1.2 Automatic Registration Flow

```mermaid
sequenceDiagram
    participant C as Client Machine
    participant S as 2FA Server
    participant DB as Database
    
    Note over C,S: Automatic Registration Mode
    
    C->>S: POST /api/v1/machines/register/auto
    Note right of C: {machine_guid, hostname, os_version}
    
    S->>S: Check if auto-registration enabled
    
    alt Auto-registration enabled
        S->>S: Generate client secret
        S->>DB: Store machine record
        S->>C: 200 OK {client_secret, config}
        C->>C: Store secret in registry (DPAPI)
        C->>C: Cache server config
    else Auto-registration disabled
        S->>C: 403 Forbidden {error: "Auto-registration disabled"}
        C->>C: Deactivate 2FA
    end
```

### 1.3 Deploy Token Registration Flow

```mermaid
sequenceDiagram
    participant A as Admin
    participant S as 2FA Server
    participant G as GPO/Intune
    participant C as Client Machine
    participant DB as Database
    
    Note over A,DB: Deploy Token Registration
    
    A->>S: POST /api/v1/admin/deploy-tokens
    Note right of A: {name, max_uses, expires_in}
    
    S->>S: Generate deploy token
    S->>DB: Store deploy token
    S->>A: 200 OK {deploy_token}
    
    A->>G: Deploy credential provider with token
    G->>C: Install with DEPLOY_TOKEN=xyz123
    
    C->>S: POST /api/v1/machines/register/deploy-token
    Note right of C: {deploy_token, machine_guid, hostname}
    
    S->>DB: Validate deploy token
    
    alt Token valid and has uses remaining
        S->>S: Generate client secret
        S->>DB: Store machine record
        S->>DB: Decrement token usage count
        S->>C: 200 OK {client_secret, config}
        C->>C: Store secret in registry
    else Token invalid/expired/exhausted
        S->>C: 401 Unauthorized {error: "Invalid deploy token"}
        C->>C: Deactivate 2FA
    end
```

### 1.4 Manual Token Registration Flow

```mermaid
sequenceDiagram
    participant A as Admin
    participant S as 2FA Server
    participant IT as IT Team
    participant C as Client Machine
    participant DB as Database
    
    Note over A,DB: Manual Token Registration
    
    A->>S: POST /api/v1/admin/manual-tokens
    Note right of A: {machine_guid, expires_in}
    
    S->>S: Generate manual token (24h expiry)
    S->>DB: Store manual token
    S->>A: 200 OK {manual_token}
    
    A->>IT: Provide token for specific machine
    IT->>C: Configure MANUAL_TOKEN=abc456
    
    C->>S: POST /api/v1/machines/register/manual-token
    Note right of C: {manual_token, machine_guid}
    
    S->>DB: Validate manual token for machine
    
    alt Token valid for this machine
        S->>S: Generate client secret
        S->>DB: Store machine record
        S->>DB: Mark token as used
        S->>C: 200 OK {client_secret, config}
        C->>C: Store secret in registry
    else Token invalid/expired/wrong machine
        S->>C: 401 Unauthorized {error: "Invalid manual token"}
        C->>C: Deactivate 2FA
    end
```

---

## 2. User Authentication Flows

### 2.1 Complete User Authentication Flow

```mermaid
flowchart TD
    A[User Login Attempt] --> B[Enter Username/Password]
    B --> C{Password Correct?}
    C -->|No| D[Login Failed]
    C -->|Yes| E[Check User 2FA Status]
    
    E --> F{2FA Enabled for User?}
    F -->|No| G[Allow Password Login]
    F -->|Yes| H{Has Registered 2FA Method?}
    
    H -->|No| I[Show 2FA Setup Dialog]
    H -->|Yes| J[Show OTP Input Field]
    
    I --> K{User Completes Setup?}
    K -->|No| D
    K -->|Yes| J
    
    J --> L{User Enters OTP?}
    L -->|Timeout/Cancel| D
    L -->|OTP Entered| M[Validate OTP]
    
    M --> N{Server Reachable?}
    N -->|Yes| O[Validate with Server]
    N -->|No| P{Has Cached Codes?}
    
    O --> Q{OTP Valid?}
    P -->|No| R[No Connectivity Error]
    P -->|Yes| S[Validate Against Cache]
    
    Q -->|No| T[Show Error Message]
    Q -->|Yes| U[Cache Offline Codes]
    
    S --> V{Cache Validation Success?}
    V -->|No| T
    V -->|Yes| W[Mark Code as Used]
    
    T --> X{Max Retries Reached?}
    X -->|No| J
    X -->|Yes| Y[Lock Account]
    
    U --> Z[Login Success]
    W --> AA[Login Success - Offline Mode]
    Y --> D
    R --> D
    G --> Z
    
    style A fill:#e1f5fe
    style Z fill:#c8e6c9
    style AA fill:#c8e6c9
    style D fill:#ffcdd2
    style R fill:#ffcdd2
    style Y fill:#ffcdd2
```

### 2.2 User Authentication Sequence

```mermaid
sequenceDiagram
    participant U as User
    participant CP as Credential Provider
    participant W as Windows
    participant S as 2FA Server
    participant DB as Database
    
    Note over U,DB: User Authentication Flow
    
    U->>CP: Enter username/password
    CP->>W: Validate password
    W->>CP: Password valid
    
    CP->>S: GET /api/v1/auth/user/status
    Note right of CP: {username, domain, machine_guid}
    
    S->>DB: Query user 2FA status
    S->>CP: {twofa_enabled: true, has_method: false}
    
    alt User needs 2FA setup
        CP->>U: Show 2FA setup dialog
        U->>CP: Confirm setup
        
        CP->>S: POST /api/v1/auth/user/setup-totp
        S->>S: Generate TOTP secret
        S->>CP: {qr_code, backup_codes, setup_token}
        
        CP->>U: Display QR code
        U->>U: Scan QR with authenticator app
        U->>CP: Enter verification code
        
        CP->>S: POST /api/v1/auth/user/verify-totp-setup
        S->>DB: Store 2FA method
        S->>CP: Setup confirmed
    end
    
    CP->>U: Show OTP input field
    U->>CP: Enter OTP code
    
    CP->>S: POST /api/v1/auth/validate-otp
    Note right of CP: {username, otp_code, machine_guid}
    
    S->>S: Validate OTP
    S->>DB: Log auth attempt
    
    alt OTP valid
        S->>S: Generate offline codes
        S->>CP: {success: true, offline_codes}
        CP->>CP: Cache offline codes
        CP->>W: Complete login
        W->>U: Desktop unlocked
    else OTP invalid
        S->>CP: {success: false, error}
        CP->>U: Show error, allow retry
    end
```

### 2.3 2FA Setup Flow (TOTP)

```mermaid
flowchart TD
    A[User Needs 2FA Setup] --> B[Request TOTP Setup]
    B --> C[Server Generates Secret]
    C --> D[Generate QR Code]
    D --> E[Display QR Code to User]
    E --> F[User Scans QR Code]
    F --> G[User Enters Verification Code]
    G --> H{Code Valid?}
    H -->|No| I[Show Error]
    I --> J{Retry Limit Reached?}
    J -->|No| G
    J -->|Yes| K[Setup Failed]
    H -->|Yes| L[Save 2FA Method]
    L --> M[Show Backup Codes]
    M --> N[Setup Complete]
    
    style A fill:#e1f5fe
    style N fill:#c8e6c9
    style K fill:#ffcdd2
```

---

## 3. Offline Caching Flow

### 3.1 Offline Code Management

```mermaid
flowchart TD
    A[Successful Online Auth] --> B[Server Generates Offline Codes]
    B --> C[Send Codes to Client]
    C --> D[Encrypt and Store Locally]
    
    E[Offline Auth Attempt] --> F{Server Reachable?}
    F -->|Yes| G[Use Online Validation]
    F -->|No| H{Has Cached Codes?}
    
    H -->|No| I[Auth Failed - No Connectivity]
    H -->|Yes| J[Validate Against Cache]
    
    J --> K{Code Valid and Not Used?}
    K -->|No| L[Auth Failed - Invalid Code]
    K -->|Yes| M[Mark Code as Used]
    M --> N[Auth Success - Offline Mode]
    
    O[Cache Cleanup Process] --> P[Remove Expired Codes]
    P --> Q[Remove Used Codes]
    Q --> R[Log Cache Statistics]
    
    style A fill:#e1f5fe
    style G fill:#c8e6c9
    style N fill:#c8e6c9
    style I fill:#ffcdd2
    style L fill:#ffcdd2
```

### 3.2 Cache Validation Sequence

```mermaid
sequenceDiagram
    participant U as User
    participant CP as Credential Provider
    participant C as Local Cache
    participant S as 2FA Server (Offline)
    
    Note over U,S: Offline Authentication
    
    U->>CP: Enter OTP
    CP->>S: Try to reach server
    S--xCP: Connection failed
    
    CP->>C: Query cached codes
    C->>CP: Return valid codes for user
    
    CP->>CP: Hash entered OTP
    CP->>C: Check if hash exists and unused
    
    alt Code found and valid
        C->>CP: Code valid
        CP->>C: Mark code as used
        CP->>U: Authentication successful (offline)
    else Code not found or used
        C->>CP: Invalid code
        CP->>U: Authentication failed
    end
```

---

## 4. Error Handling Flows

### 4.1 Network Error Recovery

```mermaid
flowchart TD
    A[Network Operation] --> B{Connection Successful?}
    B -->|Yes| C[Process Response]
    B -->|No| D[Connection Failed]
    
    D --> E{Retry Count < Max?}
    E -->|Yes| F[Wait (Exponential Backoff)]
    F --> G[Increment Retry Count]
    G --> A
    
    E -->|No| H{Critical Operation?}
    H -->|Yes| I[Fail Operation]
    H -->|No| J{Fallback Available?}
    
    J -->|Yes| K[Use Fallback Method]
    J -->|No| I
    
    K --> L[Log Fallback Usage]
    L --> M[Continue with Degraded Service]
    
    C --> N{Response Valid?}
    N -->|Yes| O[Success]
    N -->|No| P[Invalid Response]
    P --> H
    
    style O fill:#c8e6c9
    style I fill:#ffcdd2
    style M fill:#fff3e0
```

### 4.2 Authentication Error Recovery

```mermaid
flowchart TD
    A[Authentication Failed] --> B{Error Type?}
    
    B -->|Invalid OTP| C[Increment Failure Count]
    B -->|Network Error| D[Check Offline Cache]
    B -->|Server Error| E[Retry After Delay]
    B -->|User Not Found| F[Auto-Create User]
    
    C --> G{Failure Count >= Max?}
    G -->|No| H[Allow Retry]
    G -->|Yes| I[Lock Account]
    
    D --> J{Cache Available?}
    J -->|Yes| K[Validate Offline]
    J -->|No| L[Auth Failed]
    
    E --> M{Retry Count < Max?}
    M -->|Yes| N[Wait and Retry]
    M -->|No| L
    
    F --> O{Auto-Create Enabled?}
    O -->|Yes| P[Create User Record]
    O -->|No| L
    
    P --> Q[Require 2FA Setup]
    H --> R[Show Retry Prompt]
    K --> S{Offline Validation Success?}
    S -->|Yes| T[Auth Success]
    S -->|No| L
    
    style T fill:#c8e6c9
    style L fill:#ffcdd2
    style I fill:#ffcdd2
```

---

## 5. System Integration Flow

### 5.1 Complete System Overview

```mermaid
graph TB
    subgraph "Client Machine"
        A[Windows Credential Provider]
        B[Secret Storage Registry]
        C[Config Cache]
        D[Offline Code Cache]
        E[Application Logger]
    end
    
    subgraph "Network Layer"
        F[TLS 1.3 Connection]
        G[Certificate Validation]
        H[Request Signing]
    end
    
    subgraph "2FA Server"
        I[Load Balancer]
        J[Spring Boot API]
        K[Authentication Service]
        L[User Management]
        M[Token Management]
    end
    
    subgraph "Data Layer"
        N[PostgreSQL Database]
        O[Redis Cache]
        P[Time Series DB]
    end
    
    subgraph "Admin Interface"
        Q[Web Dashboard]
        R[User Management UI]
        S[Reports & Analytics]
    end
    
    A --> F
    F --> I
    I --> J
    J --> K
    J --> L
    J --> M
    K --> N
    K --> O
    L --> N
    M --> N
    E --> P
    
    Q --> J
    R --> J
    S --> P
    
    A -.-> B
    A -.-> C
    A -.-> D
    A -.-> E
    
    style A fill:#e3f2fd
    style J fill:#e8f5e8
    style N fill:#fff3e0
    style Q fill:#f3e5f5
```

This comprehensive set of flow diagrams provides visual clarity for all the major processes in the Enterprise 2FA solution. Each diagram focuses on a specific aspect of the system while maintaining consistency with the overall architecture.

The diagrams use standard flowchart and sequence diagram notation to ensure they're easily understood by developers, administrators, and stakeholders. They can be rendered using tools that support Mermaid syntax for dynamic viewing and editing.