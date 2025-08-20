# WebSocket Implementation Test Guide

## Overview

This guide demonstrates how to test the WebSocket implementation for real-time communication between the 2FA backend server and clients.

## Test Environment Setup

### 1. Start the Backend Server

```bash
cd go-backend
go build -o backend.exe .
.\backend.exe
```

Expected output:
```
Starting Enhanced 2FA Go Backend Server on :8080
Available endpoints:
  WebSocket:
    GET  /api/v1/ws/client
  Machine Registration:
    POST /api/v1/machines/register/auto
    ... (other endpoints)
```

### 2. Register a Test Machine

Before connecting via WebSocket, register a machine to get valid credentials:

```bash
curl -X POST http://localhost:8080/api/v1/machines/register/auto \
  -H "Content-Type: application/json" \
  -d '{
    "machine_guid": "test-guid-1234-5678",
    "hostname": "TEST-MACHINE", 
    "os_version": "Windows 11",
    "credential_provider_version": "1.0.0"
  }'
```

Expected response:
```json
{
  "success": true,
  "message": "Machine registered successfully",
  "client_secret": "generated-client-secret-here",
  "config": {
    "server_url": "http://localhost:8080",
    "cache_duration_hours": 72
  }
}
```

**Save the `client_secret` from the response - you'll need it for WebSocket authentication.**

## WebSocket Connection Test

### 3. Test WebSocket Connection

```bash
cd websocket-test
go run main.go ws://localhost:8080/api/v1/ws/client test-guid-1234-5678 <client_secret>
```

Replace `<client_secret>` with the actual secret from step 2.

Expected output:
```
Connecting to ws://localhost:8080/api/v1/ws/client with machine GUID: test-guid-1234-5678
Connected successfully! Status: 101
Sent heartbeat for machine: test-guid-1234-5678
Received message type: response
Server response: map[next_heartbeat_in_minutes:15 server_time:2024-01-15T10:30:00Z success:true]
Sent heartbeat for machine: test-guid-1234-5678
...
```

### 4. Server-Side Logs

Check the backend server logs for WebSocket activity:

```
[WS] WebSocket client connected for machine: TEST-MACHINE (test-guid-1234-5678)
[WS] Received WebSocket heartbeat from machine: test-guid-1234-5678
[WS] WebSocket heartbeat processed for machine test-guid-1234-5678 with status: active
```

## Testing Real-Time Features

### 5. Test Policy Update Broadcasting

While the test client is running, you can simulate sending policy updates using the global hub functions.

Create a simple policy update test in the Go backend:

```go
// Add this to main.go for testing (temporary)
go func() {
    time.Sleep(30 * time.Second) // Wait for client to connect
    
    policy := PolicyUpdateData{
        RequireTotp:     true,
        SessionTimeout:  1800,
        MaxFailedLogins: 5,
    }
    
    success := SendPolicyUpdate("test-guid-1234-5678", policy)
    log.Printf("Policy update sent, success: %t", success)
}()
```

Expected client output:
```
Received message type: policy_update
Policy update: map[max_failed_logins:5 require_totp:true session_timeout:1800]
```

### 6. Test Account Lock Notification

Add account lock test:

```go
// Add this to main.go for testing (temporary) 
go func() {
    time.Sleep(45 * time.Second)
    
    lock := AccountLockData{
        Username:            "test.user@company.com",
        LockDurationMinutes: 15,
        Reason:              "Testing account lock notification",
        LockedUntil:         time.Now().Add(15 * time.Minute),
    }
    
    success := SendAccountLockNotification("test-guid-1234-5678", lock)
    log.Printf("Account lock notification sent, success: %t", success)
}()
```

Expected client output:
```
Received message type: account_lock  
Account lock: map[lock_duration_minutes:15 locked_until:2024-01-15T10:45:00Z reason:Testing account lock notification username:test.user@company.com]
```

### 7. Test Security Event Broadcasting

Add security event test:

```go
// Add this to main.go for testing (temporary)
go func() {
    time.Sleep(60 * time.Second)
    
    event := SecurityEventData{
        EventType:   "suspicious_activity",
        Username:    "test.user@company.com", 
        MachineGUID: "test-guid-1234-5678",
        Severity:    "high",
        Details: map[string]interface{}{
            "source_ip": "192.168.1.100",
            "attempts":  5,
        },
    }
    
    BroadcastSecurityEvent(event)
    log.Printf("Security event broadcast")
}()
```

Expected client output:
```
Received message type: security_event
Security event: map[details:map[attempts:5 source_ip:192.168.1.100] event_type:suspicious_activity machine_guid:test-guid-1234-5678 severity:high username:test.user@company.com]
```

## Connection Recovery Test

### 8. Test Reconnection Logic

1. Start the backend server and connect the test client
2. Stop the backend server (Ctrl+C)
3. Restart the backend server
4. Observe client reconnection attempts

Expected client behavior:
```
Read error: websocket: close 1006 (abnormal closure): unexpected EOF
Connecting to ws://localhost:8080/api/v1/ws/client with machine GUID: test-guid-1234-5678
Connection error: dial tcp [::1]:8080: connectex: No connection could be made because the target machine actively refused it.
... (retry attempts)
Connected successfully! Status: 101
Sent heartbeat for machine: test-guid-1234-5678
```

## Integration with Windows Credential Provider

### 9. Test Windows Client Integration

To test the WebSocket integration in the actual Windows credential provider:

1. **Build the credential provider** with WebSocket support:
   ```bash
   # In Visual Studio or via MSBuild
   msbuild SampleV2CredentialProvider.vcxproj /p:Configuration=Debug /p:Platform=x64
   ```

2. **Register the credential provider** (requires admin rights):
   ```cmd
   regsvr32 SampleV2CredentialProvider.dll
   ```

3. **Check debug output** using DebugView or Event Viewer:
   ```
   [2FA-DEBUG] CSampleCredential created
   [2FA-DEBUG] WebSocket connected
   [2FA-DEBUG] Heartbeat sent for machine: <machine-guid>
   [2FA-DEBUG] Policy update received via WebSocket
   ```

4. **Test real-time features**:
   - Change 2FA policies via admin interface
   - Lock user accounts
   - Observe immediate updates in credential provider

## Performance Testing

### 10. Load Testing Multiple Clients

Create multiple test clients to verify server scalability:

```bash
# Terminal 1
go run main.go ws://localhost:8080/api/v1/ws/client test-guid-1111 <secret1>

# Terminal 2  
go run main.go ws://localhost:8080/api/v1/ws/client test-guid-2222 <secret2>

# Terminal 3
go run main.go ws://localhost:8080/api/v1/ws/client test-guid-3333 <secret3>
```

Expected server logs:
```
[WS] WebSocket client connected for machine: TEST-MACHINE (test-guid-1111)
[WS] WebSocket client connected for machine: TEST-MACHINE (test-guid-2222) 
[WS] WebSocket client connected for machine: TEST-MACHINE (test-guid-3333)
```

### 11. Message Broadcasting Test

Test that broadcasts reach all connected clients:

```go
// Broadcast security event to all clients
BroadcastSecurityEvent(SecurityEventData{
    EventType: "system_maintenance",
    Severity:  "info", 
    Details: map[string]interface{}{
        "message": "System maintenance starting in 5 minutes",
    },
})
```

All connected clients should receive the message simultaneously.

## Troubleshooting

### Common Issues

#### WebSocket Upgrade Failed (101 Status Not Received)
- **Cause**: Authentication headers missing or invalid
- **Solution**: Verify `Authorization: Bearer <token>` and `X-Machine-GUID` headers

#### Connection Refused
- **Cause**: Backend server not running or wrong port
- **Solution**: Check server is running on correct port (8080 by default)

#### Authentication Failed (401 Status)
- **Cause**: Invalid client secret or machine not registered
- **Solution**: Re-register machine and use correct client secret

#### No Messages Received
- **Cause**: WebSocket connection not established or message handlers not set
- **Solution**: Check connection status and handler registration

### Debug Commands

Check WebSocket connection status:
```bash
# List all listening ports
netstat -an | findstr :8080

# Check WebSocket upgrade in network traffic  
curl -i -N -H "Connection: Upgrade" -H "Upgrade: websocket" -H "Sec-WebSocket-Key: test" -H "Authorization: Bearer <token>" -H "X-Machine-GUID: <guid>" http://localhost:8080/api/v1/ws/client
```

## Success Criteria

A successful WebSocket implementation test should demonstrate:

1. **✅ Connection Establishment**: Client connects successfully with proper authentication
2. **✅ Heartbeat Exchange**: Regular heartbeat messages sent and acknowledged  
3. **✅ Real-Time Messaging**: Policy updates, account locks, and security events received instantly
4. **✅ Connection Recovery**: Automatic reconnection after network disruption
5. **✅ Multiple Clients**: Server handles multiple concurrent WebSocket connections
6. **✅ Broadcasting**: Messages sent to specific clients or broadcast to all clients
7. **✅ Integration**: Windows credential provider receives and processes WebSocket messages
8. **✅ Performance**: Low latency and resource usage under normal load

When all criteria are met, the WebSocket implementation is ready for production deployment.