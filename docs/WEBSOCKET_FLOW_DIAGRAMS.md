# WebSocket Communication Flow Diagrams

## 1. Initial Connection Establishment

```mermaid
sequenceDiagram
    participant C as Windows Client
    participant S as Go Backend Server
    participant DB as Database

    Note over C: Credential Provider Starts
    C->>C: Initialize WebSocketService
    C->>C: Load machine GUID & client secret
    
    C->>S: WebSocket Upgrade Request<br/>GET /api/v1/ws/client<br/>Authorization: Bearer <token><br/>X-Machine-GUID: <guid>
    
    S->>S: Validate Bearer token
    S->>DB: Verify machine credentials
    DB-->>S: Validation result
    
    alt Valid Credentials
        S->>C: 101 Switching Protocols<br/>WebSocket connection established
        Note over C,S: WebSocket connection active
        C->>C: Start message thread
        C->>C: Start heartbeat timer
        C->>S: Initial heartbeat message
        S->>C: Heartbeat acknowledgment
    else Invalid Credentials
        S->>C: 401 Unauthorized
        C->>C: Log error and retry later
    end
```

## 2. Heartbeat Cycle

```mermaid
sequenceDiagram
    participant C as Windows Client
    participant S as Go Backend Server
    participant H as WebSocket Hub
    participant DB as Database

    loop Every 30 seconds
        Note over C: Heartbeat Timer Expires
        C->>S: Heartbeat Message<br/>{<br/>"type": "heartbeat",<br/>"data": {<br/>"machine_guid": "...",<br/>"hostname": "...",<br/>"status": "active"<br/>}<br/>}
        
        S->>H: Process heartbeat
        H->>DB: Update machine last_seen
        H->>S: Generate response
        S->>C: Response<br/>{<br/>"type": "response",<br/>"data": {<br/>"success": true,<br/>"server_time": "...",<br/>"next_heartbeat_in_minutes": 15<br/>}<br/>}
        
        Note over C: Reset heartbeat timer
    end
```

## 3. Real-Time Policy Update

```mermaid
sequenceDiagram
    participant A as Administrator
    participant S as Go Backend Server
    participant H as WebSocket Hub
    participant C as Windows Client
    participant UI as Credential Provider UI

    A->>S: Update 2FA policy via Admin API<br/>POST /api/v1/admin/policy
    S->>S: Save policy to database
    S->>H: Broadcast policy update
    
    Note over H: Identify affected clients
    H->>C: Policy Update Message<br/>{<br/>"type": "policy_update",<br/>"data": {<br/>"require_totp": true,<br/>"session_timeout": 1800<br/>}<br/>}
    
    C->>C: Process policy update
    C->>UI: Update credential provider behavior
    Note over UI: New policy takes effect immediately
```

## 4. Account Lock Notification

```mermaid
sequenceDiagram
    participant C1 as Windows Client 1
    participant S as Go Backend Server  
    participant H as WebSocket Hub
    participant C2 as Windows Client 2 (Same User)
    participant UI as Login UI

    C1->>S: Authentication attempt with wrong OTP
    S->>S: Track failed attempts
    S->>S: User exceeds max failed attempts
    S->>S: Lock user account
    
    S->>H: Send account lock notification
    Note over H: Find clients for this user
    H->>C2: Account Lock Message<br/>{<br/>"type": "account_lock",<br/>"data": {<br/>"username": "john.doe",<br/>"lock_duration_minutes": 15,<br/>"reason": "Too many failed attempts"<br/>}<br/>}
    
    C2->>C2: Process lock notification
    C2->>UI: Update UI to show account locked
    Note over UI: User sees lock message immediately
```

## 5. Connection Recovery Flow

```mermaid
sequenceDiagram
    participant C as Windows Client
    participant N as Network
    participant S as Go Backend Server
    participant R as Reconnection Thread

    Note over C,S: Normal WebSocket operation
    N->>C: Network disruption
    C->>C: Detect connection loss
    C->>C: Set connected = false
    C->>R: Start reconnection thread
    
    loop Retry with exponential backoff
        R->>R: Wait (30 seconds)
        R->>S: Attempt WebSocket connection
        
        alt Connection Successful
            S->>R: WebSocket established
            R->>C: Restart message thread
            C->>S: Send heartbeat
            S->>C: Heartbeat acknowledgment
            Note over C,S: Normal operation resumed
        else Connection Failed
            Note over R: Increment retry count
            alt Max retries reached
                R->>R: Give up reconnection
                Note over C: Service goes dormant
            else Continue retrying
                Note over R: Continue loop
            end
        end
    end
```

## 6. Configuration Update Flow

```mermaid
sequenceDiagram
    participant A as Administrator
    participant S as Go Backend Server
    participant H as WebSocket Hub
    participant C as Windows Client
    participant CS as ConfigService

    A->>S: Update client configuration<br/>POST /api/v1/admin/config
    S->>S: Save configuration changes
    S->>H: Send config update to specific client
    
    H->>C: Config Update Message<br/>{<br/>"type": "config_update",<br/>"data": {<br/>"server_url": "new-server:8080",<br/>"cache_duration": 48,<br/>"timeout_seconds": 45<br/>}<br/>}
    
    C->>CS: Apply configuration changes
    CS->>CS: Update registry settings
    CS->>CS: Update cached values
    Note over C: Configuration active without restart
```

## 7. Security Event Broadcasting

```mermaid
sequenceDiagram
    participant M as Monitoring System
    participant S as Go Backend Server
    participant H as WebSocket Hub
    participant C1 as Client 1
    participant C2 as Client 2
    participant C3 as Client N
    participant L as Local Security Log

    M->>S: Detect security threat<br/>POST /api/v1/events/security
    S->>S: Analyze threat severity
    S->>H: Broadcast security event
    
    par Broadcast to all clients
        H->>C1: Security Event<br/>{<br/>"type": "security_event",<br/>"data": {<br/>"event_type": "brute_force_attack",<br/>"severity": "critical"<br/>}<br/>}
        H->>C2: Security Event Message
        H->>C3: Security Event Message
    end
    
    par Client responses
        C1->>L: Log security event locally
        C2->>L: Log security event locally  
        C3->>L: Log security event locally
    end
    
    Note over C1,C3: All clients aware of threat immediately
```

## 8. Client Lifecycle Management

```mermaid
stateDiagram-v2
    [*] --> Initializing
    
    Initializing --> Connecting : WebSocket service initialized
    Initializing --> Failed : Initialization error
    
    Connecting --> Connected : WebSocket established
    Connecting --> Retrying : Connection failed
    
    Connected --> Heartbeating : Start heartbeat cycle
    Connected --> Disconnected : Connection lost
    
    Heartbeating --> Heartbeating : Regular heartbeats
    Heartbeating --> Disconnected : Connection error
    Heartbeating --> ProcessingMessage : Incoming message
    
    ProcessingMessage --> Heartbeating : Message processed
    ProcessingMessage --> Disconnected : Processing error
    
    Disconnected --> Retrying : Start reconnection
    
    Retrying --> Connected : Reconnection successful
    Retrying --> Failed : Max retries exceeded
    Retrying --> Retrying : Retry attempt failed
    
    Failed --> [*] : Service shutdown
```

## 9. Message Processing Architecture

```mermaid
graph TB
    subgraph "Windows Client"
        WS[WebSocket Connection] --> ML[Message Loop Thread]
        ML --> MP[Message Processor]
        MP --> PH[Policy Handler]
        MP --> LH[Lock Handler]  
        MP --> CH[Config Handler]
        MP --> SH[Security Handler]
        
        PH --> UI1[Update UI]
        LH --> UI2[Show Lock Message]
        CH --> CS[ConfigService]
        SH --> LOG[Security Log]
    end
    
    subgraph "Go Backend Server"
        API[Admin API] --> HUB[WebSocket Hub]
        AUTH[Auth System] --> HUB
        DB[Database] --> HUB
        
        HUB --> BC[Broadcast Channel]
        HUB --> TC[Target Client]
        
        BC --> WS
        TC --> WS
    end
    
    subgraph "Message Types"
        MT1[heartbeat] --> ML
        MT2[policy_update] --> ML
        MT3[account_lock] --> ML
        MT4[config_update] --> ML
        MT5[security_event] --> ML
    end
```

## 10. Error Handling and Recovery

```mermaid
graph TD
    START[WebSocket Operation] --> CHECK{Connection OK?}
    
    CHECK -->|Yes| SEND[Send Message]
    CHECK -->|No| RECONN[Start Reconnection]
    
    SEND --> SUCCESS{Send Successful?}
    SUCCESS -->|Yes| WAIT[Wait for Response]
    SUCCESS -->|No| ERROR[Log Error]
    
    WAIT --> RECV{Response Received?}
    RECV -->|Yes| PROC[Process Response]
    RECV -->|Timeout| TIMEOUT[Handle Timeout]
    
    PROC --> START
    TIMEOUT --> ERROR
    ERROR --> RECONN
    
    RECONN --> RETRY{Retry Count < Max?}
    RETRY -->|Yes| ATTEMPT[Attempt Connection]
    RETRY -->|No| FAIL[Mark as Failed]
    
    ATTEMPT --> CONN{Connection OK?}
    CONN -->|Yes| RESET[Reset Retry Count]
    CONN -->|No| WAIT_RETRY[Wait Retry Delay]
    
    RESET --> START
    WAIT_RETRY --> RETRY
    FAIL --> DORMANT[Service Dormant]
```

## Key Features Illustrated

### Real-Time Communication
- Immediate policy enforcement without polling
- Instant account lock notifications across all client sessions
- Live configuration updates without service restart

### Resilient Connection Management  
- Automatic reconnection with exponential backoff
- Graceful handling of network interruptions  
- Connection health monitoring via heartbeats

### Scalable Architecture
- Hub-based message routing for efficient broadcasting
- Per-client message queuing and delivery
- Minimal resource usage with persistent connections

### Security Integration
- Authentication using existing Bearer token system
- Secure message validation and processing
- Audit trail through comprehensive logging

These diagrams show how WebSocket implementation enhances the 2FA system with real-time capabilities while maintaining security and reliability.