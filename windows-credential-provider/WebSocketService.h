//
// WebSocketService.h - WebSocket client for real-time communication with 2FA server
//

#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <string>
#include <memory>
#include <vector>
#include <thread>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <functional>

#pragma comment(lib, "winhttp.lib")

// WebSocket message types
enum class WSMessageType {
    HEARTBEAT,
    POLICY_UPDATE,
    ACCOUNT_LOCK,
    CONFIG_UPDATE,
    SECURITY_EVENT,
    RESPONSE,
    ERROR_MSG
};

// WebSocket message structure
struct WSMessage {
    WSMessageType type;
    std::wstring id;
    std::wstring timestamp;
    std::wstring data;
};

// Policy update data
struct PolicyUpdate {
    bool requireTotp = true;
    int sessionTimeout = 3600;
    int maxFailedLogins = 3;
};

// Account lock data
struct AccountLock {
    std::wstring username;
    int lockDurationMinutes = 15;
    std::wstring reason;
    std::wstring lockedUntil;
};

// Configuration update data
struct ConfigUpdate {
    std::wstring serverUrl;
    int cacheDuration = 72;
    int retryAttempts = 3;
    int timeoutSeconds = 30;
};

// Security event data
struct SecurityEvent {
    std::wstring eventType;
    std::wstring username;
    std::wstring machineGuid;
    std::wstring severity;
    std::wstring details;
};

// WebSocket message handlers
using PolicyUpdateHandler = std::function<void(const PolicyUpdate&)>;
using AccountLockHandler = std::function<void(const AccountLock&)>;
using ConfigUpdateHandler = std::function<void(const ConfigUpdate&)>;
using SecurityEventHandler = std::function<void(const SecurityEvent&)>;

class WebSocketService {
public:
    static WebSocketService& GetInstance();

    // Initialize and connect
    bool Initialize();
    bool Connect();
    void Disconnect();
    void Cleanup();

    // Connection status
    bool IsConnected() const { return connected_.load(); }
    bool IsReconnecting() const { return reconnecting_.load(); }

    // Send messages
    bool SendHeartbeat();
    bool SendMessage(const WSMessage& message);

    // Message handlers
    void SetPolicyUpdateHandler(PolicyUpdateHandler handler) { policyHandler_ = handler; }
    void SetAccountLockHandler(AccountLockHandler handler) { lockHandler_ = handler; }
    void SetConfigUpdateHandler(ConfigUpdateHandler handler) { configHandler_ = handler; }
    void SetSecurityEventHandler(SecurityEventHandler handler) { securityHandler_ = handler; }

    // Configuration
    void SetServerEndpoint(const std::wstring& host, INTERNET_PORT port, const std::wstring& path);
    void SetAuthentication(const std::wstring& machineGuid, const std::wstring& clientSecret);
    void SetReconnectSettings(int maxRetries, int retryDelaySeconds);

private:
    WebSocketService() = default;
    ~WebSocketService();
    WebSocketService(const WebSocketService&) = delete;
    WebSocketService& operator=(const WebSocketService&) = delete;

    // WebSocket operations
    bool EstablishWebSocketConnection();
    void WebSocketMessageLoop();
    void ReconnectionLoop();
    
    // Message handling
    bool SendWebSocketMessage(const std::wstring& jsonData);
    bool ReceiveWebSocketMessage(std::wstring& message);
    void ProcessMessage(const std::wstring& jsonMessage);
    
    // JSON helpers
    std::wstring CreateHeartbeatJson();
    std::wstring CreateMessageJson(const WSMessage& message);
    bool ParseMessage(const std::wstring& json, WSMessage& message);
    bool ParsePolicyUpdate(const std::wstring& data, PolicyUpdate& policy);
    bool ParseAccountLock(const std::wstring& data, AccountLock& lock);
    bool ParseConfigUpdate(const std::wstring& data, ConfigUpdate& config);
    bool ParseSecurityEvent(const std::wstring& data, SecurityEvent& event);
    
    // Utility methods
    std::wstring GetCurrentTimestamp();
    std::wstring GenerateMessageId();
    void LogWebSocketEvent(const std::wstring& event, const std::wstring& details = L"");

    // Threading and connection management
    std::thread messageThread_;
    std::thread reconnectThread_;
    std::atomic<bool> connected_{false};
    std::atomic<bool> reconnecting_{false};
    std::atomic<bool> shouldStop_{false};
    mutable std::mutex connectionMutex_;
    std::condition_variable reconnectCondition_;

    // WebSocket connection
    HINTERNET hSession_ = nullptr;
    HINTERNET hConnect_ = nullptr;
    HINTERNET hWebSocket_ = nullptr;

    // Configuration
    std::wstring serverHost_ = L"localhost";
    INTERNET_PORT serverPort_ = 8080;
    std::wstring serverPath_ = L"/api/v1/ws/client";
    std::wstring machineGuid_;
    std::wstring clientSecret_;
    
    // Reconnection settings
    int maxReconnectRetries_ = 5;
    int reconnectDelaySeconds_ = 30;
    int currentRetryCount_ = 0;
    
    // Message handlers
    PolicyUpdateHandler policyHandler_;
    AccountLockHandler lockHandler_;
    ConfigUpdateHandler configHandler_;
    SecurityEventHandler securityHandler_;
    
    // Heartbeat settings
    static const int HEARTBEAT_INTERVAL_SECONDS = 30;
    std::chrono::steady_clock::time_point lastHeartbeat_;
};