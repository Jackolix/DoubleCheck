//
// WebSocketService.cpp - WebSocket client implementation
//

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <string>
#include <sstream>
#include <chrono>
#include <iomanip>
#include <random>
#include "WebSocketService.h"
#include "ApplicationLogger.h"
#include "ConfigService.h"

WebSocketService& WebSocketService::GetInstance() {
    static WebSocketService instance;
    return instance;
}

WebSocketService::~WebSocketService() {
    Cleanup();
}

bool WebSocketService::Initialize() {
    LogWebSocketEvent(L"Initializing WebSocket service");

    // Initialize WinHTTP session
    hSession_ = WinHttpOpen(
        L"2FA-CredentialProvider-WS/1.0",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0
    );

    if (!hSession_) {
        DWORD error = GetLastError();
        LogWebSocketEvent(L"Failed to initialize WinHTTP session", std::to_wstring(error));
        return false;
    }

    // Set timeouts
    WinHttpSetTimeouts(hSession_, 0, 60000, 30000, 30000);

    return true;
}

bool WebSocketService::Connect() {
    std::lock_guard<std::mutex> lock(connectionMutex_);
    
    if (connected_.load()) {
        return true;
    }

    LogWebSocketEvent(L"Attempting WebSocket connection", serverHost_ + L":" + std::to_wstring(serverPort_));
    LogWebSocketEvent(L"Server path", serverPath_);

    // Get machine GUID and client secret from config
    ConfigService& config = ConfigService::GetInstance();
    machineGuid_ = config.GetMachineGUID();
    clientSecret_ = config.GetClientSecret();

    if (machineGuid_.empty() || clientSecret_.empty()) {
        LogWebSocketEvent(L"Missing authentication credentials");
        return false;
    }

    if (EstablishWebSocketConnection()) {
        connected_.store(true);
        shouldStop_.store(false);
        currentRetryCount_ = 0;
        
        // Start message loop thread
        messageThread_ = std::thread(&WebSocketService::WebSocketMessageLoop, this);
        
        LogWebSocketEvent(L"WebSocket connected successfully");
        
        // Send initial heartbeat
        SendHeartbeat();
        
        return true;
    }

    return false;
}

void WebSocketService::Disconnect() {
    LogWebSocketEvent(L"Disconnecting WebSocket");
    
    shouldStop_.store(true);
    connected_.store(false);
    
    // Close WebSocket connection
    if (hWebSocket_) {
        WinHttpCloseHandle(hWebSocket_);
        hWebSocket_ = nullptr;
    }
    
    if (hConnect_) {
        WinHttpCloseHandle(hConnect_);
        hConnect_ = nullptr;
    }
    
    // Wait for message thread to finish
    if (messageThread_.joinable()) {
        messageThread_.join();
    }
    
    // Stop reconnection thread
    reconnecting_.store(false);
    reconnectCondition_.notify_all();
    if (reconnectThread_.joinable()) {
        reconnectThread_.join();
    }
}

void WebSocketService::Cleanup() {
    Disconnect();
    
    if (hSession_) {
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
    }
}

bool WebSocketService::EstablishWebSocketConnection() {
    // Connect to server
    hConnect_ = WinHttpConnect(
        hSession_,
        serverHost_.c_str(),
        serverPort_,
        0
    );

    if (!hConnect_) {
        LogWebSocketEvent(L"Failed to connect to server", std::to_wstring(GetLastError()));
        return false;
    }

    // Create request for WebSocket upgrade
    hWebSocket_ = WinHttpOpenRequest(
        hConnect_,
        L"GET",
        serverPath_.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        0
    );

    if (!hWebSocket_) {
        LogWebSocketEvent(L"Failed to create WebSocket request", std::to_wstring(GetLastError()));
        return false;
    }

    // Set WebSocket upgrade option - this is the proper way for WinHTTP WebSockets
    if (!WinHttpSetOption(hWebSocket_, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, NULL, 0)) {
        LogWebSocketEvent(L"Failed to set WebSocket upgrade option", std::to_wstring(GetLastError()));
        return false;
    }

    // Add authentication headers only - WinHTTP will handle WebSocket headers automatically
    std::wstring authHeader = L"Authorization: Bearer " + clientSecret_;
    std::wstring guidHeader = L"X-Machine-GUID: " + machineGuid_;
    
    LogWebSocketEvent(L"Adding authentication headers");
    LogWebSocketEvent(L"Auth", authHeader);
    LogWebSocketEvent(L"GUID", guidHeader);
    
    WinHttpAddRequestHeaders(hWebSocket_, authHeader.c_str(), -1, WINHTTP_ADDREQ_FLAG_ADD);
    WinHttpAddRequestHeaders(hWebSocket_, guidHeader.c_str(), -1, WINHTTP_ADDREQ_FLAG_ADD);

    // Send WebSocket upgrade request
    if (!WinHttpSendRequest(hWebSocket_, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        LogWebSocketEvent(L"Failed to send WebSocket upgrade request", std::to_wstring(GetLastError()));
        return false;
    }

    // Receive response
    if (!WinHttpReceiveResponse(hWebSocket_, nullptr)) {
        LogWebSocketEvent(L"Failed to receive WebSocket upgrade response", std::to_wstring(GetLastError()));
        return false;
    }

    // Check status code
    DWORD statusCode = 0;
    DWORD statusCodeSize = sizeof(statusCode);
    if (WinHttpQueryHeaders(hWebSocket_, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, 
                           nullptr, &statusCode, &statusCodeSize, nullptr)) {
        if (statusCode != 101) { // 101 Switching Protocols
            LogWebSocketEvent(L"WebSocket upgrade failed", L"Status: " + std::to_wstring(statusCode));
            return false;
        }
    }

    // Complete WebSocket upgrade using WinHTTP WebSocket API
    HINTERNET hWebSocketHandle = WinHttpWebSocketCompleteUpgrade(hWebSocket_, 0);
    if (hWebSocketHandle == NULL) {
        LogWebSocketEvent(L"Failed to complete WebSocket upgrade", std::to_wstring(GetLastError()));
        return false;
    }

    // Replace the HTTP handle with the WebSocket handle
    WinHttpCloseHandle(hWebSocket_);
    hWebSocket_ = hWebSocketHandle;

    LogWebSocketEvent(L"WebSocket upgrade successful");
    return true;
}

void WebSocketService::WebSocketMessageLoop() {
    LogWebSocketEvent(L"Starting WebSocket message loop");
    
    auto lastHeartbeat = std::chrono::steady_clock::now();
    const auto heartbeatInterval = std::chrono::seconds(HEARTBEAT_INTERVAL_SECONDS);
    
    while (!shouldStop_.load() && connected_.load()) {
        auto now = std::chrono::steady_clock::now();
        
        // Send periodic heartbeat
        if (now - lastHeartbeat >= heartbeatInterval) {
            if (SendHeartbeat()) {
                lastHeartbeat = now;
            }
        }
        
        // Check for incoming messages (non-blocking)
        std::wstring message;
        if (ReceiveWebSocketMessage(message)) {
            ProcessMessage(message);
        }
        
        // Brief sleep to prevent busy waiting
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    
    LogWebSocketEvent(L"WebSocket message loop ended");
    
    // Start reconnection if not intentionally disconnected
    if (!shouldStop_.load()) {
        connected_.store(false);
        if (!reconnecting_.load()) {
            reconnecting_.store(true);
            reconnectThread_ = std::thread(&WebSocketService::ReconnectionLoop, this);
        }
    }
}

void WebSocketService::ReconnectionLoop() {
    LogWebSocketEvent(L"Starting reconnection attempts");
    
    while (!shouldStop_.load() && reconnecting_.load() && currentRetryCount_ < maxReconnectRetries_) {
        currentRetryCount_++;
        
        LogWebSocketEvent(L"Reconnection attempt", std::to_wstring(currentRetryCount_) + L"/" + std::to_wstring(maxReconnectRetries_));
        
        // Wait before retry
        std::unique_lock<std::mutex> lock(connectionMutex_);
        reconnectCondition_.wait_for(lock, std::chrono::seconds(reconnectDelaySeconds_));
        
        if (shouldStop_.load()) {
            break;
        }
        
        // Close existing connections
        if (hWebSocket_) {
            WinHttpCloseHandle(hWebSocket_);
            hWebSocket_ = nullptr;
        }
        if (hConnect_) {
            WinHttpCloseHandle(hConnect_);
            hConnect_ = nullptr;
        }
        
        // Attempt reconnection
        if (EstablishWebSocketConnection()) {
            connected_.store(true);
            reconnecting_.store(false);
            currentRetryCount_ = 0;
            
            LogWebSocketEvent(L"Reconnection successful");
            
            // Restart message loop
            if (messageThread_.joinable()) {
                messageThread_.join();
            }
            messageThread_ = std::thread(&WebSocketService::WebSocketMessageLoop, this);
            
            // Send heartbeat after reconnection
            SendHeartbeat();
            return;
        }
    }
    
    if (currentRetryCount_ >= maxReconnectRetries_) {
        LogWebSocketEvent(L"Max reconnection attempts reached, giving up");
    }
    
    reconnecting_.store(false);
}

bool WebSocketService::SendHeartbeat() {
    if (!connected_.load()) {
        return false;
    }
    
    std::wstring heartbeatJson = CreateHeartbeatJson();
    return SendWebSocketMessage(heartbeatJson);
}

bool WebSocketService::SendMessage(const WSMessage& message) {
    if (!connected_.load()) {
        return false;
    }
    
    std::wstring messageJson = CreateMessageJson(message);
    return SendWebSocketMessage(messageJson);
}

bool WebSocketService::SendWebSocketMessage(const std::wstring& jsonData) {
    if (!hWebSocket_ || !connected_.load()) {
        return false;
    }
    
    // Convert to UTF-8
    int utf8Length = WideCharToMultiByte(CP_UTF8, 0, jsonData.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (utf8Length == 0) {
        return false;
    }
    
    std::vector<char> utf8Buffer(utf8Length);
    WideCharToMultiByte(CP_UTF8, 0, jsonData.c_str(), -1, utf8Buffer.data(), utf8Length, nullptr, nullptr);
    
    // Send WebSocket frame
    // Note: WinHttpWebSocketSend requires Windows 8.1+
    // For broader compatibility, we could implement manual WebSocket framing
    DWORD error = WinHttpWebSocketSend(
        hWebSocket_,
        WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
        utf8Buffer.data(),
        utf8Length - 1  // Exclude null terminator
    );
    
    BOOL result = (error == NO_ERROR);
    
    if (!result) {
        DWORD error = GetLastError();
        LogWebSocketEvent(L"Failed to send WebSocket message", std::to_wstring(error));
        return false;
    }
    
    return true;
}

bool WebSocketService::ReceiveWebSocketMessage(std::wstring& message) {
    if (!hWebSocket_ || !connected_.load()) {
        return false;
    }
    
    BYTE buffer[8192];
    DWORD bytesRead = 0;
    WINHTTP_WEB_SOCKET_BUFFER_TYPE bufferType;
    
    DWORD error = WinHttpWebSocketReceive(
        hWebSocket_,
        buffer,
        sizeof(buffer),
        &bytesRead,
        &bufferType
    );
    
    if (error != NO_ERROR) {
        if (error != ERROR_WINHTTP_TIMEOUT) {
            LogWebSocketEvent(L"WebSocket receive error", std::to_wstring(error));
            return false;
        }
        return false; // Timeout is expected for non-blocking operation
    }
    
    if (bufferType == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE && bytesRead > 0) {
        // Convert from UTF-8 to wide string
        int wideLength = MultiByteToWideChar(CP_UTF8, 0, (char*)buffer, bytesRead, nullptr, 0);
        if (wideLength > 0) {
            std::vector<wchar_t> wideBuffer(wideLength + 1);
            MultiByteToWideChar(CP_UTF8, 0, (char*)buffer, bytesRead, wideBuffer.data(), wideLength);
            wideBuffer[wideLength] = L'\0';
            message = wideBuffer.data();
            return true;
        }
    }
    
    return false;
}

void WebSocketService::ProcessMessage(const std::wstring& jsonMessage) {
    WSMessage message;
    if (!ParseMessage(jsonMessage, message)) {
        LogWebSocketEvent(L"Failed to parse WebSocket message");
        return;
    }
    
    LogWebSocketEvent(L"Received message", L"Type: " + std::to_wstring(static_cast<int>(message.type)));
    
    switch (message.type) {
        case WSMessageType::POLICY_UPDATE:
            if (policyHandler_) {
                PolicyUpdate policy;
                if (ParsePolicyUpdate(message.data, policy)) {
                    policyHandler_(policy);
                }
            }
            break;
            
        case WSMessageType::ACCOUNT_LOCK:
            if (lockHandler_) {
                AccountLock lock;
                if (ParseAccountLock(message.data, lock)) {
                    lockHandler_(lock);
                }
            }
            break;
            
        case WSMessageType::CONFIG_UPDATE:
            if (configHandler_) {
                ConfigUpdate config;
                if (ParseConfigUpdate(message.data, config)) {
                    configHandler_(config);
                }
            }
            break;
            
        case WSMessageType::SECURITY_EVENT:
            if (securityHandler_) {
                SecurityEvent event;
                if (ParseSecurityEvent(message.data, event)) {
                    securityHandler_(event);
                }
            }
            break;
            
        case WSMessageType::RESPONSE:
            // Handle server responses to heartbeats
            LogWebSocketEvent(L"Received server response");
            break;
            
        case WSMessageType::ERROR_MSG:
            LogWebSocketEvent(L"Received error message", message.data);
            break;
    }
}

std::wstring WebSocketService::CreateHeartbeatJson() {
    std::wostringstream json;
    json << L"{";
    json << L"\"type\":\"heartbeat\",";
    json << L"\"id\":\"" << GenerateMessageId() << L"\",";
    json << L"\"timestamp\":\"" << GetCurrentTimestamp() << L"\",";
    json << L"\"data\":{";
    json << L"\"machine_guid\":\"" << machineGuid_ << L"\",";
    json << L"\"hostname\":\"" << L"WINDOWS-CLIENT" << L"\","; // TODO: Get actual hostname
    json << L"\"os\":\"Windows\",";
    json << L"\"version\":\"1.0.0\",";
    json << L"\"status\":\"active\"";
    json << L"}}";
    return json.str();
}

std::wstring WebSocketService::CreateMessageJson(const WSMessage& message) {
    std::wostringstream json;
    json << L"{";
    json << L"\"type\":\"" << static_cast<int>(message.type) << L"\",";
    if (!message.id.empty()) {
        json << L"\"id\":\"" << message.id << L"\",";
    }
    json << L"\"timestamp\":\"" << message.timestamp << L"\"";
    if (!message.data.empty()) {
        json << L",\"data\":" << message.data;
    }
    json << L"}";
    return json.str();
}

bool WebSocketService::ParseMessage(const std::wstring& json, WSMessage& message) {
    // Simple JSON parsing - in production, use a proper JSON library
    // For now, we'll do basic string parsing
    
    // Extract type
    size_t typeStart = json.find(L"\"type\":\"");
    if (typeStart != std::wstring::npos) {
        typeStart += 8; // Length of "type":"
        size_t typeEnd = json.find(L"\"", typeStart);
        if (typeEnd != std::wstring::npos) {
            std::wstring typeStr = json.substr(typeStart, typeEnd - typeStart);
            
            if (typeStr == L"policy_update") message.type = WSMessageType::POLICY_UPDATE;
            else if (typeStr == L"account_lock") message.type = WSMessageType::ACCOUNT_LOCK;
            else if (typeStr == L"config_update") message.type = WSMessageType::CONFIG_UPDATE;
            else if (typeStr == L"security_event") message.type = WSMessageType::SECURITY_EVENT;
            else if (typeStr == L"response") message.type = WSMessageType::RESPONSE;
            else if (typeStr == L"error") message.type = WSMessageType::ERROR_MSG;
            else return false;
        }
    }
    
    // Extract data section
    size_t dataStart = json.find(L"\"data\":");
    if (dataStart != std::wstring::npos) {
        dataStart += 7; // Length of "data":
        size_t dataEnd = json.rfind(L"}");
        if (dataEnd != std::wstring::npos && dataEnd > dataStart) {
            message.data = json.substr(dataStart, dataEnd - dataStart);
        }
    }
    
    return true;
}

bool WebSocketService::ParsePolicyUpdate(const std::wstring& data, PolicyUpdate& policy) {
    // Simple parsing - look for key fields
    if (data.find(L"\"require_totp\":false") != std::wstring::npos) {
        policy.requireTotp = false;
    }
    
    // Extract session timeout
    size_t timeoutStart = data.find(L"\"session_timeout\":");
    if (timeoutStart != std::wstring::npos) {
        timeoutStart += 18; // Length of "session_timeout":
        size_t timeoutEnd = data.find_first_of(L",}", timeoutStart);
        if (timeoutEnd != std::wstring::npos) {
            std::wstring timeoutStr = data.substr(timeoutStart, timeoutEnd - timeoutStart);
            policy.sessionTimeout = _wtoi(timeoutStr.c_str());
        }
    }
    
    return true;
}

bool WebSocketService::ParseAccountLock(const std::wstring& data, AccountLock& lock) {
    // Extract username
    size_t userStart = data.find(L"\"username\":\"");
    if (userStart != std::wstring::npos) {
        userStart += 12; // Length of "username":"
        size_t userEnd = data.find(L"\"", userStart);
        if (userEnd != std::wstring::npos) {
            lock.username = data.substr(userStart, userEnd - userStart);
        }
    }
    
    // Extract lock duration
    size_t durationStart = data.find(L"\"lock_duration_minutes\":");
    if (durationStart != std::wstring::npos) {
        durationStart += 24; // Length of "lock_duration_minutes":
        size_t durationEnd = data.find_first_of(L",}", durationStart);
        if (durationEnd != std::wstring::npos) {
            std::wstring durationStr = data.substr(durationStart, durationEnd - durationStart);
            lock.lockDurationMinutes = _wtoi(durationStr.c_str());
        }
    }
    
    return true;
}

bool WebSocketService::ParseConfigUpdate(const std::wstring& data, ConfigUpdate& config) {
    // Extract server URL
    size_t urlStart = data.find(L"\"server_url\":\"");
    if (urlStart != std::wstring::npos) {
        urlStart += 14; // Length of "server_url":"
        size_t urlEnd = data.find(L"\"", urlStart);
        if (urlEnd != std::wstring::npos) {
            config.serverUrl = data.substr(urlStart, urlEnd - urlStart);
        }
    }
    
    return true;
}

bool WebSocketService::ParseSecurityEvent(const std::wstring& data, SecurityEvent& event) {
    // Extract event type
    size_t typeStart = data.find(L"\"event_type\":\"");
    if (typeStart != std::wstring::npos) {
        typeStart += 14; // Length of "event_type":"
        size_t typeEnd = data.find(L"\"", typeStart);
        if (typeEnd != std::wstring::npos) {
            event.eventType = data.substr(typeStart, typeEnd - typeStart);
        }
    }
    
    return true;
}

std::wstring WebSocketService::GetCurrentTimestamp() {
    auto now = std::chrono::system_clock::now();
    auto time_t = std::chrono::system_clock::to_time_t(now);
    
    struct tm gmTime;
    if (gmtime_s(&gmTime, &time_t) != 0) {
        return L""; // Error case
    }
    
    std::wostringstream oss;
    oss << std::put_time(&gmTime, L"%Y-%m-%dT%H:%M:%SZ");
    return oss.str();
}

std::wstring WebSocketService::GenerateMessageId() {
    static std::random_device rd;
    static std::mt19937 gen(rd());
    static std::uniform_int_distribution<> dis(1000, 9999);
    
    auto now = std::chrono::system_clock::now();
    auto timestamp = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
    
    return L"msg-" + std::to_wstring(timestamp) + L"-" + std::to_wstring(dis(gen));
}

void WebSocketService::LogWebSocketEvent(const std::wstring& event, const std::wstring& details) {
    std::wstring logMessage = L"WebSocket: " + event;
    if (!details.empty()) {
        logMessage += L" - " + details;
    }
    
    ApplicationLogger::GetInstance().LogInfo(logMessage, L"WebSocketService");
    OutputDebugStringW((L"[WS] " + logMessage + L"\n").c_str());
}

void WebSocketService::SetServerEndpoint(const std::wstring& host, INTERNET_PORT port, const std::wstring& path) {
    serverHost_ = host;
    serverPort_ = port;
    serverPath_ = path;
}

void WebSocketService::SetAuthentication(const std::wstring& machineGuid, const std::wstring& clientSecret) {
    machineGuid_ = machineGuid;
    clientSecret_ = clientSecret;
}

void WebSocketService::SetReconnectSettings(int maxRetries, int retryDelaySeconds) {
    maxReconnectRetries_ = maxRetries;
    reconnectDelaySeconds_ = retryDelaySeconds;
}