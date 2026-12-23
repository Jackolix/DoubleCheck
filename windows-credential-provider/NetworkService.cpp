//
// NetworkService.cpp - HTTP client implementation for 2FA server communication
//

#define WIN32_LEAN_AND_MEAN
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <wincrypt.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <vector>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
#include "NetworkService.h"
#include "ApplicationLogger.h"
#include "ConfigService.h"
#include "RecoveryCode.h"
#include "ServerClock.h"
#include <sstream>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "crypt32.lib")

NetworkService& NetworkService::GetInstance() {
    static NetworkService instance;
    return instance;
}

NetworkService::~NetworkService() {
    Cleanup();
}

bool NetworkService::Initialize() {
    if (initialized_) {
        return true;
    }

    ApplicationLogger& appLogger = ApplicationLogger::GetInstance();
    appLogger.LogInfo(L"Initializing NetworkService", L"NetworkService");
    OutputDebugStringW(L"[2FA-DEBUG] NetworkService::Initialize\n");

    // Initialize WinHTTP session
    hSession_ = WinHttpOpen(
        L"DoubleCheck-CredentialProvider/2.0",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0
    );

    if (!hSession_) {
        DWORD error = GetLastError();
        std::wstring errorMsg = L"Failed to initialize WinHTTP session. Error: " + std::to_wstring(error);
        OutputDebugStringW(errorMsg.c_str());
        ApplicationLogger::GetInstance().LogError(errorMsg, L"NetworkService");
        return false;
    }

    // Set aggressive timeouts for credential provider (avoid UI hangs)
    // Format: WinHttpSetTimeouts(session, resolve, connect, send, receive)
    // - DNS resolution: 2 seconds (fast DNS or fail fast)
    // - Connection: 3 seconds (quick connection or give up)
    // - Send/Receive: use configured timeout (default 5 seconds)
    DWORD quickTimeout = 3000; // 3 seconds for connection attempts
    WinHttpSetTimeouts(hSession_, 2000, quickTimeout, timeoutMs_, timeoutMs_);

    ApplicationLogger::GetInstance().LogInfo(
        L"Network timeouts set: DNS=2s, Connect=3s, Send/Receive=" + std::to_wstring(timeoutMs_) + L"ms",
        L"NetworkService"
    );

    // Read server configuration - ensure ConfigService is initialized first
    ConfigService& configService = ConfigService::GetInstance();
    if (!configService.Initialize()) {
        OutputDebugStringW(L"[2FA-DEBUG] Failed to initialize ConfigService\n");
        ApplicationLogger::GetInstance().LogError(L"Failed to initialize ConfigService", L"NetworkService");
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
        return false;
    }
    const auto& config = configService.GetConfig();
    std::wstring endpoint = config.server.endpoint;
    
    // Parse endpoint URL (https://server/api/v1)
    if (_wcsnicmp(endpoint.c_str(), L"http://", 7) == 0) {
        useHttps_ = false;
        endpoint = endpoint.substr(7); // Remove "http://"
    } else if (_wcsnicmp(endpoint.c_str(), L"https://", 8) == 0) {
        useHttps_ = true;
        endpoint = endpoint.substr(8); // Remove "https://"
    } else {
        ApplicationLogger::GetInstance().LogError(L"The server address must start with https:// - " + config.server.endpoint, L"NetworkService");
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
        return false;
    }

    // Extract host, port, and path
    size_t pathPos = endpoint.find(L'/');
    std::wstring hostPort;
    if (pathPos != std::wstring::npos) {
        hostPort = endpoint.substr(0, pathPos);
        serverPath_ = endpoint.substr(pathPos);
    } else {
        hostPort = endpoint;
        serverPath_ = L"/api/v1";
    }

    size_t portPos = hostPort.find(L':');
    if (portPos != std::wstring::npos) {
        serverHost_ = hostPort.substr(0, portPos);
        serverPort_ = (INTERNET_PORT)_wtoi(hostPort.substr(portPos + 1).c_str());
    } else {
        serverHost_ = hostPort;
        serverPort_ = useHttps_ ? 443 : 80;
    }

    // Plain HTTP only to this machine itself (a test server): over the network,
    // anyone in between could answer that an account needs no second factor,
    // and read the machine credential and the secrets for offline sign-in.
    if (!useHttps_) {
        std::wstring host = serverHost_;
        for (auto& c : host) c = towlower(c);
        const bool loopback = host == L"localhost" || host == L"[::1]" || host.rfind(L"127.", 0) == 0;
        if (!loopback) {
            ApplicationLogger::GetInstance().LogError(L"Refusing plain HTTP to " + serverHost_ + L": the server address must start with https://", L"NetworkService");
            WinHttpCloseHandle(hSession_);
            hSession_ = nullptr;
            return false;
        }
    }

    // Create connection handle
    hConnect_ = WinHttpConnect(
        hSession_,
        serverHost_.c_str(),
        serverPort_,
        0
    );

    if (!hConnect_) {
        DWORD error = GetLastError();
        std::wstring errorMsg = L"Failed to connect to server " + serverHost_ + L":" + std::to_wstring(serverPort_) + L". Error: " + std::to_wstring(error);
        OutputDebugStringW(errorMsg.c_str());
        ApplicationLogger::GetInstance().LogError(errorMsg, L"NetworkService");
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
        return false;
    }

    initialized_ = true;
    OutputDebugStringW(L"[2FA-DEBUG] NetworkService initialized successfully\n");
    ApplicationLogger::GetInstance().LogInfo(L"NetworkService initialized for " + serverHost_ + L":" + std::to_wstring(serverPort_), L"NetworkService");
    
    return true;
}

void NetworkService::Cleanup() {
    if (hConnect_) {
        WinHttpCloseHandle(hConnect_);
        hConnect_ = nullptr;
    }
    if (hSession_) {
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
    }
    initialized_ = false;
}

bool NetworkService::ValidateOTP(const AuthRequest& request, AuthResponse& response) {
    OutputDebugStringW(L"[2FA-DEBUG] NetworkService::ValidateOTP\n");
    
    if (!initialized_ && !Initialize()) {
        response.success = false;
        response.message = L"Network service not initialized";
        return false;
    }

    std::wstring jsonRequest = CreateJsonFromAuthRequest(request);
    std::wstring jsonResponse;
    
    std::wstring path = serverPath_ + L"/client/auth/verify";
    bool ok = SendHttpRequest(path, jsonRequest, jsonResponse);
    response.reached_server = serverAnswered_;
    if (ok) {
        return ParseAuthResponse(jsonResponse, response);
    }
    response.success = false;
    response.message = response.reached_server
        ? L"The server rejected the request (HTTP " + std::to_wstring(lastStatusCode_) + L")"
        : L"Network request failed";
    return false;
}

bool NetworkService::RegisterMachine(const MachineRegistrationRequest& request, MachineRegistrationResponse& response) {
    OutputDebugStringW(L"[2FA-DEBUG] NetworkService::RegisterMachine\n");
    
    if (!initialized_ && !Initialize()) {
        response.success = false;
        response.message = L"Network service not initialized";
        return false;
    }

    std::wstring jsonRequest = CreateJsonFromMachineRequest(request);
    std::wstring jsonResponse;
    
    std::wstring path = serverPath_ + L"/client/register";
    if (SendHttpRequest(path, jsonRequest, jsonResponse)) {
        return ParseMachineResponse(jsonResponse, response);
    } else {
        response.success = false;
        response.message = L"Network request failed";
        return false;
    }
}

bool NetworkService::SendHeartbeat(const MachineRegistrationRequest& machine, MachineRegistrationResponse& config) {
    OutputDebugStringW(L"[2FA-DEBUG] NetworkService::SendHeartbeat\n");

    if (!initialized_ && !Initialize()) {
        return false;
    }

    MachineRegistrationRequest report = machine;
    report.enrollment_token.clear();
    std::wstring jsonResponse;
    if (!SendHttpRequest(serverPath_ + L"/client/heartbeat", CreateJsonFromMachineRequest(report), jsonResponse)) {
        // Only the DoubleCheck server answers with this code (unknownMachine in
        // server/internal/app/machines.go); a proxy's 401 does not have it.
        config.unknown_machine = lastStatusCode_ == 401 &&
            jsonResponse.find(L"\"code\":\"unknown_machine\"") != std::wstring::npos;
        return false;
    }
    // The answer has the policy in the same form as a registration's
    return ParseMachineResponse(jsonResponse, config);
}

bool NetworkService::CheckUserStatus(const UserStatusRequest& request, UserStatusResponse& response) {
    OutputDebugStringW(L"[2FA-DEBUG] NetworkService::CheckUserStatus\n");
    
    if (!initialized_ && !Initialize()) {
        response.success = false;
        response.error = L"Network service not initialized";
        return false;
    }

    std::wstring jsonRequest = CreateJsonFromUserStatusRequest(request);
    std::wstring jsonResponse;
    
    std::wstring path = serverPath_ + L"/client/users/status";
    
    std::wstring debugMsg = L"[2FA-DEBUG] Checking user status for: " + request.account.Display() + L"\n";
    OutputDebugStringW(debugMsg.c_str());
    
    const bool ok = SendHttpRequest(path, jsonRequest, jsonResponse);
    response.reached_server = serverAnswered_;
    if (ok) {
        return ParseUserStatusResponse(jsonResponse, response);
    } else {
        response.success = false;
        response.error = L"Network request failed";
        return false;
    }
}

// Helper function to escape JSON strings
std::wstring NetworkService::EscapeJsonString(const std::wstring& str) {
    std::wstring escaped;
    escaped.reserve(str.length() * 2); // Reserve space to avoid frequent reallocations
    
    for (wchar_t c : str) {
        switch (c) {
            case L'"':  escaped += L"\\\""; break;
            case L'\\': escaped += L"\\\\"; break;
            case L'/':  escaped += L"\\/"; break;
            case L'\b': escaped += L"\\b"; break;
            case L'\f': escaped += L"\\f"; break;
            case L'\n': escaped += L"\\n"; break;
            case L'\r': escaped += L"\\r"; break;
            case L'\t': escaped += L"\\t"; break;
            default:
                if (c < L'\x20') {
                    // Control characters - escape as unicode
                    wchar_t buffer[8];
                    swprintf_s(buffer, L"\\u%04X", (unsigned int)c);
                    escaped += buffer;
                } else {
                    escaped += c;
                }
                break;
        }
    }
    return escaped;
}

// The account fields of every request about a user (see ClientUserRef in api/openapi.yaml).
std::wstring NetworkService::AccountJson(const AccountIdentity& account) {
    std::wstring json = L"\"username\":\"" + EscapeJsonString(account.username) + L"\","
                        L"\"domain\":\"" + EscapeJsonString(account.domain) + L"\"";
    if (!account.type.empty()) {
        json += L",\"account_type\":\"" + EscapeJsonString(account.type) + L"\"";
    }
    if (!account.sid.empty()) {
        json += L",\"sid\":\"" + EscapeJsonString(account.sid) + L"\"";
    }
    if (account.laps_managed) {
        json += L",\"laps_managed\":true";
    }
    return json;
}

bool NetworkService::RegisterTOTP(const TOTPRegistrationRequest& request, TOTPRegistrationResponse& response) {
    OutputDebugStringW(L"[2FA-DEBUG] NetworkService::RegisterTOTP\n");
    
    if (!initialized_ && !Initialize()) {
        response.success = false;
        response.message = L"Network service not initialized";
        return false;
    }

    // Properly escape JSON strings
    std::wstring escapedDeviceName = EscapeJsonString(request.device_name);
    
    std::wstring jsonRequest = L"{" + AccountJson(request.account) +
                              L",\"device_name\":\"" + escapedDeviceName +
                              L"\",\"method_type\":\"totp\"}";
    std::wstring jsonResponse;

    // Debug: Log the exact JSON being sent
    OutputDebugStringW((L"[2FA-DEBUG] TOTP setup JSON request: " + jsonRequest + L"\n").c_str());
    
    std::wstring path = serverPath_ + L"/client/enroll/otp";
    if (SendHttpRequest(path, jsonRequest, jsonResponse)) {
        return ParseTOTPResponse(jsonResponse, response);
    } else {
        response.success = false;
        response.message = L"Network request failed";
        return false;
    }
}

bool NetworkService::VerifyTOTP(const TOTPVerificationRequest& request, TOTPRegistrationResponse& response) {
    OutputDebugStringW(L"[2FA-DEBUG] NetworkService::VerifyTOTP\n");
    
    if (!initialized_ && !Initialize()) {
        response.success = false;
        response.message = L"Network service not initialized";
        return false;
    }

    // Properly escape JSON strings
    std::wstring escapedOtpCode = EscapeJsonString(request.otp_code);
    std::wstring escapedSetupToken = EscapeJsonString(request.setup_token);
    std::wstring escapedMethodId = EscapeJsonString(request.method_id);
    
    std::wstring jsonRequest = L"{" + AccountJson(request.account) +
                              L",\"otp_code\":\"" + escapedOtpCode + 
                              L"\",\"setup_token\":\"" + escapedSetupToken + 
                              L"\",\"method_id\":\"" + escapedMethodId + L"\"}";
    std::wstring jsonResponse;
    
    std::wstring path = serverPath_ + L"/client/enroll/verify";
    if (SendHttpRequest(path, jsonRequest, jsonResponse)) {
        return ParseTOTPResponse(jsonResponse, response);
    } else {
        response.success = false;
        response.message = L"Network request failed";
        return false;
    }
}

bool NetworkService::VerifyYubiKeyOATH(const TOTPVerificationRequest& request, TOTPRegistrationResponse& response) {
    OutputDebugStringW(L"[2FA-DEBUG] NetworkService::VerifyYubiKeyOATH\n");
    
    if (!initialized_ && !Initialize()) {
        response.success = false;
        response.message = L"Network service not initialized";
        return false;
    }

    // Properly escape JSON strings
    std::wstring escapedOtpCode = EscapeJsonString(request.otp_code);
    std::wstring escapedSetupToken = EscapeJsonString(request.setup_token);
    std::wstring escapedMethodId = EscapeJsonString(request.method_id);
    
    std::wstring jsonRequest = L"{" + AccountJson(request.account) +
                              L",\"otp_code\":\"" + escapedOtpCode + 
                              L"\",\"setup_token\":\"" + escapedSetupToken + 
                              L"\",\"method_id\":\"" + escapedMethodId + L"\"}";
    std::wstring jsonResponse;
    
    std::wstring path = serverPath_ + L"/client/enroll/verify";
    if (SendHttpRequest(path, jsonRequest, jsonResponse)) {
        return ParseTOTPResponse(jsonResponse, response);
    } else {
        response.success = false;
        response.message = L"Network request failed";
        return false;
    }
}

bool NetworkService::RegisterYubiKeyOATH(const YubiKeyOATHRegistrationRequest& request, TOTPRegistrationResponse& response) {
    OutputDebugStringW(L"[2FA-DEBUG] NetworkService::RegisterYubiKeyOATH\n");
    
    if (!initialized_ && !Initialize()) {
        response.success = false;
        response.message = L"Network service not initialized";
        return false;
    }

    // Properly escape JSON strings
    std::wstring escapedDeviceName = EscapeJsonString(request.device_name);
    // The server stores counter-based and time-based OATH credentials as different method types.
    std::wstring methodType = (request.oath_type == L"hotp") ? L"yubikey_hotp" : L"yubikey_totp";

    std::wstring jsonRequest = L"{" + AccountJson(request.account) +
                              L",\"device_name\":\"" + escapedDeviceName +
                              L"\",\"method_type\":\"" + methodType + L"\"}";
    std::wstring jsonResponse;
    
    // Debug: Log the exact JSON being sent
    OutputDebugStringW((L"[2FA-DEBUG] YubiKey OATH setup JSON request: " + jsonRequest + L"\n").c_str());
    
    std::wstring path = serverPath_ + L"/client/enroll/otp";
    if (SendHttpRequest(path, jsonRequest, jsonResponse)) {
        return ParseTOTPResponse(jsonResponse, response);
    } else {
        response.success = false;
        response.message = L"Network request failed";
        return false;
    }
}

bool NetworkService::CheckServerHealth() {
    ApplicationLogger& appLogger = ApplicationLogger::GetInstance();
    appLogger.LogDebug(L"Checking server health", L"NetworkService");
    OutputDebugStringW(L"[2FA-DEBUG] NetworkService::CheckServerHealth\n");
    
    if (!initialized_ && !Initialize()) {
        appLogger.LogError(L"NetworkService not initialized and initialization failed", L"NetworkService");
        return false;
    }

    std::wstring jsonResponse;
    std::wstring path = L"/healthz";
    
    // For health check, we'll use GET method
    HINTERNET hRequest = WinHttpOpenRequest(
        hConnect_,
        L"GET",
        path.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        useHttps_ ? WINHTTP_FLAG_SECURE : 0
    );

    if (!hRequest) {
        return false;
    }

    bool success = false;
    if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        if (WinHttpReceiveResponse(hRequest, nullptr)) {
            DWORD statusCode = 0;
            DWORD statusCodeSize = sizeof(statusCode);
            WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                               WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusCodeSize, WINHTTP_NO_HEADER_INDEX);
            
            success = (statusCode == 200);
        }
    }

    WinHttpCloseHandle(hRequest);
    return success;
}

bool NetworkService::FetchServerConfig(MachineRegistrationResponse& config) {
    OutputDebugStringW(L"[2FA-DEBUG] NetworkService::FetchServerConfig\n");
    
    if (!initialized_ && !Initialize()) {
        return false;
    }

    std::wstring jsonResponse;
    std::wstring path = serverPath_ + L"/client/config";
    
    // Send empty POST request (machine auth handled by middleware)
    if (SendHttpRequest(path, L"{}", jsonResponse)) {
        // Parse as if it's a registration response (same config format)
        MachineRegistrationResponse tempResponse;
        if (ParseMachineResponse(jsonResponse, tempResponse)) {
            // Copy the server config
            config.server_config = tempResponse.server_config;
            OutputDebugStringW(L"[2FA-DEBUG] Server config fetched successfully\n");
            return true;
        }
    }
    
    OutputDebugStringW(L"[2FA-DEBUG] Failed to fetch server config\n");
    return false;
}

static_assert(!IsServerAnswer(0, false), "no answer");
static_assert(!IsServerAnswer(502, false) && !IsServerAnswer(503, false) && !IsServerAnswer(504, false), "a proxy without its server");
static_assert(IsServerAnswer(503, true), "the server itself");
static_assert(IsServerAnswer(200, false) && IsServerAnswer(401, false) && IsServerAnswer(403, false) &&
              IsServerAnswer(429, false) && IsServerAnswer(500, false), "refusals stay final");

bool NetworkService::SendHttpRequest(const std::wstring& path, const std::wstring& jsonData, std::wstring& response) {
    lastStatusCode_ = 0;
    serverAnswered_ = false;

    HINTERNET hRequest = WinHttpOpenRequest(
        hConnect_,
        L"POST",
        path.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        useHttps_ ? WINHTTP_FLAG_SECURE : 0
    );

    if (!hRequest) {
        DWORD error = GetLastError();
        std::wstring errorMsg = L"Failed to create HTTP request. Error: " + std::to_wstring(error);
        OutputDebugStringW(errorMsg.c_str());
        return false;
    }

    // Set content type header and authentication headers
    std::wstring headers = L"Content-Type: application/json\r\n";
    
    // Add authentication headers if available
    ConfigService& config = ConfigService::GetInstance();
    std::wstring clientSecret = config.GetClientSecret();
    std::wstring machineGUID = config.GetMachineGUID();
    
    if (!clientSecret.empty()) {
        headers += L"Authorization: Bearer " + clientSecret + L"\r\n";
        std::wstring authDebugMsg = L"[2FA-DEBUG] Adding Authorization header with secret length: " + std::to_wstring(clientSecret.length()) + L"\n";
        OutputDebugStringW(authDebugMsg.c_str());
    } else {
        OutputDebugStringW(L"[2FA-DEBUG] No client secret available - skipping Authorization header\n");
    }
    
    if (!machineGUID.empty()) {
        headers += L"X-Machine-GUID: " + machineGUID + L"\r\n";
        std::wstring guidDebugMsg = L"[2FA-DEBUG] Adding X-Machine-GUID header: " + machineGUID + L"\n";
        OutputDebugStringW(guidDebugMsg.c_str());
    } else {
        OutputDebugStringW(L"[2FA-DEBUG] No machine GUID available - skipping X-Machine-GUID header\n");
    }

    // The PC's clock, so that the console can show machines whose clock is off
    headers += L"X-Client-Time: " + std::to_wstring(static_cast<long long>(time(nullptr))) + L"\r\n";

    // Convert JSON data to UTF-8
    int utf8Length = WideCharToMultiByte(CP_UTF8, 0, jsonData.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::unique_ptr<char[]> utf8Data(new char[utf8Length]);
    WideCharToMultiByte(CP_UTF8, 0, jsonData.c_str(), -1, utf8Data.get(), utf8Length, nullptr, nullptr);

    bool success = false;
    if (WinHttpSendRequest(hRequest, headers.c_str(), (DWORD)headers.length(), 
                          utf8Data.get(), utf8Length - 1, utf8Length - 1, 0)) {
        
        if (WinHttpReceiveResponse(hRequest, nullptr)) {
            DWORD statusCode = 0;
            DWORD statusCodeSize = sizeof(statusCode);
            WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                               WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusCodeSize, WINHTTP_NO_HEADER_INDEX);
            
            lastStatusCode_ = statusCode;
            LogNetworkRequest(L"POST", path, std::to_wstring(statusCode));
            serverAnswered_ = IsServerAnswer(statusCode, LearnServerTime(hRequest));
            if (!serverAnswered_) {
                ApplicationLogger::GetInstance().LogWarning(L"A proxy answered instead of the DoubleCheck server (HTTP " +
                    std::to_wstring(statusCode) + L") - the server counts as unreachable", L"NetworkService");
            }

            // Read response data - handle large responses by reading in chunks
            std::string responseData;
            DWORD bytesAvailable = 0;
            
            do {
                if (!WinHttpQueryDataAvailable(hRequest, &bytesAvailable)) {
                    break;
                }
                
                if (bytesAvailable > 0) {
                    std::unique_ptr<char[]> buffer(new char[bytesAvailable + 1]);
                    DWORD bytesRead = 0;
                    
                    if (WinHttpReadData(hRequest, buffer.get(), bytesAvailable, &bytesRead)) {
                        buffer[bytesRead] = '\0';
                        responseData.append(buffer.get(), bytesRead);
                        OutputDebugStringW((L"[2FA-DEBUG] Read " + std::to_wstring(bytesRead) + L" bytes, total: " + std::to_wstring(responseData.length()) + L"\n").c_str());
                    } else {
                        break;
                    }
                }
            } while (bytesAvailable > 0);
            
            if (!responseData.empty()) {
                // Convert response from UTF-8 to wide string
                int wideLength = MultiByteToWideChar(CP_UTF8, 0, responseData.c_str(), -1, nullptr, 0);
                std::unique_ptr<wchar_t[]> wideBuffer(new wchar_t[wideLength + 1]);
                MultiByteToWideChar(CP_UTF8, 0, responseData.c_str(), -1, wideBuffer.get(), wideLength);
                wideBuffer[wideLength] = L'\0';
                
                response = wideBuffer.get();
                success = (statusCode == 200);
                
                OutputDebugStringW((L"[2FA-DEBUG] Full response length: " + std::to_wstring(response.length()) + L"\n").c_str());
            }
        }
    }

    if (!success) {
        DWORD error = GetLastError();
        std::wstring errorMsg = L"HTTP request failed. Error: " + std::to_wstring(error);
        OutputDebugStringW(errorMsg.c_str());
        ApplicationLogger::GetInstance().LogError(errorMsg, L"NetworkService");
    }

    WinHttpCloseHandle(hRequest);
    return success;
}

std::wstring NetworkService::CreateJsonFromAuthRequest(const AuthRequest& request) {
    std::wostringstream json;
    json << L"{"
         << L"\"machine_guid\":\"" << EscapeJsonString(request.machine_guid) << L"\","
         << AccountJson(request.account) << L","
         << L"\"otp_code\":\"" << EscapeJsonString(request.otp_code) << L"\",";
    if (!request.technician.empty()) {
        json << L"\"technician\":\"" << EscapeJsonString(request.technician) << L"\",";
    }
    json << L"\"method_type\":\"" << EscapeJsonString(request.method_type) << L"\","
         << L"\"session_id\":\"" << EscapeJsonString(request.session_id) << L"\","
         << L"\"request_offline_secret\":" << (request.request_offline_secret ? L"true" : L"false") << L","
         << L"\"tpm_available\":" << (request.tpm_available ? L"true" : L"false")
         << L"}";
    return json.str();
}

std::wstring NetworkService::CreateJsonFromMachineRequest(const MachineRegistrationRequest& request) {
    std::wostringstream json;
    json << L"{";
    if (!request.enrollment_token.empty()) {
        json << L"\"enrollment_token\":\"" << EscapeJsonString(request.enrollment_token) << L"\",";
    }
    json << L"\"tpm_available\":" << (request.tpm_available ? L"true" : L"false") << L","
         << L"\"machine_guid\":\"" << EscapeJsonString(request.machine_guid) << L"\","
         << L"\"hostname\":\"" << EscapeJsonString(request.hostname) << L"\","
         << L"\"ip_address\":\"" << EscapeJsonString(request.ip_address) << L"\","
         << L"\"os_version\":\"" << EscapeJsonString(request.os_version) << L"\","
         << L"\"credential_provider_version\":\"" << EscapeJsonString(request.credential_provider_version) << L"\""
         << L"}";
    return json.str();
}

std::wstring NetworkService::CreateJsonFromUserStatusRequest(const UserStatusRequest& request) {
    OutputDebugStringW(L"[2FA-DEBUG] Creating user status request JSON:\n");
    OutputDebugStringW((L"[2FA-DEBUG]   Machine GUID: " + request.machine_guid + L"\n").c_str());
    OutputDebugStringW((L"[2FA-DEBUG]   Account: " + request.account.Display() + L" (" + request.account.type + L", " + request.account.sid + L")\n").c_str());
    
    // Where the account signs in. Not sent when that is unclear: the server then
    // asks if either place does.
    const char* const place = SignInPlaceName(CurrentSignInPlace());

    std::wostringstream json;
    json << L"{"
         << L"\"machine_guid\":\"" << EscapeJsonString(request.machine_guid) << L"\","
         << AccountJson(request.account);
    if (*place) json << L",\"place\":\"" << place << L"\"";
    json << L",\"microsoft_mfa\":true}"; // this client can ask for it
         
    std::wstring jsonStr = json.str();
    OutputDebugStringW((L"[2FA-DEBUG] Final JSON: " + jsonStr + L"\n").c_str());
    
    return jsonStr;
}

// Extracts the string value of "key" from a flat JSON object ("" if absent).
static std::wstring JsonStringValue(const std::wstring& json, const std::wstring& key) {
    std::wstring needle = L"\"" + key + L"\":\"";
    size_t start = json.find(needle);
    if (start == std::wstring::npos) {
        return L"";
    }
    start += needle.length();
    std::wstring value;
    for (size_t i = start; i < json.length(); ++i) {
        wchar_t c = json[i];
        if (c == L'\\' && i + 1 < json.length()) {
            wchar_t next = json[++i];
            switch (next) {
                case L'n': value += L'\n'; break;
                case L't': value += L'\t'; break;
                case L'r': value += L'\r'; break;
                case L'u':
                    if (i + 4 < json.length()) {
                        value += static_cast<wchar_t>(wcstoul(json.substr(i + 1, 4).c_str(), nullptr, 16));
                        i += 4;
                    }
                    break;
                default: value += next; break;
            }
        } else if (c == L'"') {
            break;
        } else {
            value += c;
        }
    }
    return value;
}

// Extracts the integer value of "key" from a flat JSON object (fallback if absent).
static int JsonIntValue(const std::wstring& json, const std::wstring& key, int fallback) {
    std::wstring needle = L"\"" + key + L"\":";
    size_t start = json.find(needle);
    if (start == std::wstring::npos) {
        return fallback;
    }
    return _wtoi(json.c_str() + start + needle.length());
}

bool NetworkService::SyncRecoveryCode() {
    if (!initialized_ && !Initialize()) {
        return false;
    }
    ApplicationLogger& appLogger = ApplicationLogger::GetInstance();

    // A new code is confirmed with a second request, so that the server forgets
    // the old one only when this machine has the new one. The third is for a
    // code that is already due for replacement when it is confirmed.
    for (int i = 0; i < 3; ++i) {
        RecoveryCode::Code current;
        RecoveryCode::Use use;
        const bool report = RecoveryCode::Load(use) && !use.reported;

        std::wstring json = L"{";
        if (RecoveryCode::Load(current)) {
            json += L"\"code_id\":\"" + current.id + L"\"";
        }
        if (report) {
            json += (json.size() > 1 ? L",\"used\":{" : L"\"used\":{") + AccountJson(use.account) +
                    L",\"code_id\":\"" + use.code.id + L"\",\"used_at\":" + std::to_wstring(RecoveryCode::UnixTime(use.at)) + L"}";
        }
        json += L"}";

        std::wstring jsonResponse;
        if (!SendHttpRequest(serverPath_ + L"/client/recovery-code", json, jsonResponse)) {
            return false; // no connection, or a server without recovery codes
        }
        if (report) {
            RecoveryCode::MarkReported(use.code.id);
        }
        RecoveryCode::Code offered;
        offered.id = JsonStringValue(jsonResponse, L"code_id");
        offered.verifier = JsonStringValue(jsonResponse, L"verifier");
        if (offered.verifier.empty()) {
            return true; // this machine has the right code
        }
        if (!RecoveryCode::Store(offered)) {
            appLogger.LogError(L"Could not store the new recovery code", L"NetworkService");
            return true;
        }
        appLogger.LogInfo(L"Stored a new recovery code", L"NetworkService");
    }
    return true;
}

MicrosoftMfaResponse NetworkService::StartMicrosoftMfa(const AccountIdentity& account) {
    return SendMicrosoftMfa(L"/client/auth/microsoft/start", L"{" + AccountJson(account) + L"}");
}

MicrosoftMfaResponse NetworkService::ContinueMicrosoftMfa(const std::wstring& transactionId, const std::wstring& otpCode) {
    std::wstring json = L"{\"transaction_id\":\"" + EscapeJsonString(transactionId) + L"\"";
    if (!otpCode.empty()) json += L",\"otp_code\":\"" + EscapeJsonString(otpCode) + L"\"";
    return SendMicrosoftMfa(L"/client/auth/microsoft/continue", json + L"}");
}

MicrosoftMfaResponse NetworkService::SendMicrosoftMfa(const wchar_t* path, const std::wstring& json) {
    MicrosoftMfaResponse response;
    if (!initialized_ && !Initialize()) {
        return response;
    }
    std::wstring jsonResponse;
    const bool ok = SendHttpRequest(serverPath_ + path, json, jsonResponse);
    response.reached_server = serverAnswered_;
    if (ok && serverAnswered_) {
        response.transaction_id = JsonStringValue(jsonResponse, L"transaction_id");
        response.status = JsonStringValue(jsonResponse, L"status");
        response.error = JsonStringValue(jsonResponse, L"error");
        response.message = JsonStringValue(jsonResponse, L"message");
        response.qr = JsonStringValue(jsonResponse, L"qr");
    }
    return response;
}

bool NetworkService::ParseAuthResponse(const std::wstring& jsonResponse, AuthResponse& response) {
    OutputDebugStringW((L"[2FA-DEBUG] Parsing auth response (length: " + std::to_wstring(jsonResponse.length()) + L" chars)\n").c_str());

    response.error = JsonStringValue(jsonResponse, L"error");
    response.message = JsonStringValue(jsonResponse, L"message");

    if (jsonResponse.find(L"\"success\":true") != std::wstring::npos) {
        response.success = true;
        if (response.message.empty()) {
            response.message = L"Authentication successful";
        }
        // Present only when this machine asked for it and the policy allows offline sign-in.
        response.offline_secret = JsonStringValue(jsonResponse, L"offline_secret");
        response.offline_max_days = JsonIntValue(jsonResponse, L"offline_max_days", 0);
        if (!response.offline_secret.empty()) {
            OutputDebugStringW(L"[2FA-DEBUG] Server granted an offline secret\n");
        }
        return true;
    }

    response.success = false;
    if (response.message.empty()) {
        response.message = L"Authentication failed";
    }
    return false;
}

bool NetworkService::ParseMachineResponse(const std::wstring& jsonResponse, MachineRegistrationResponse& response) {
    OutputDebugStringW((L"[2FA-DEBUG] Parsing machine response (" + std::to_wstring(jsonResponse.length()) + L" chars)\n").c_str());
    
    if (jsonResponse.find(L"\"success\":true") != std::wstring::npos) {
        response.success = true;
        response.message = L"Machine registered successfully";
        
        // Extract client_secret
        size_t secretStart = jsonResponse.find(L"\"client_secret\":\"");
        if (secretStart != std::wstring::npos) {
            secretStart += 17; // Length of "client_secret":""
            size_t secretEnd = jsonResponse.find(L"\"", secretStart);
            if (secretEnd != std::wstring::npos) {
                response.client_secret = jsonResponse.substr(secretStart, secretEnd - secretStart);
                OutputDebugStringW((L"[2FA-DEBUG] Extracted client secret (length: " + std::to_wstring(response.client_secret.length()) + L")\n").c_str());
            }
        }
        
        // Extract machine_id
        size_t idStart = jsonResponse.find(L"\"machine_id\":\"");
        if (idStart != std::wstring::npos) {
            idStart += 14; // Length of "machine_id":""
            size_t idEnd = jsonResponse.find(L"\"", idStart);
            if (idEnd != std::wstring::npos) {
                response.machine_id = jsonResponse.substr(idStart, idEnd - idStart);
            }
        }
        
        // Extract server_config if present
        size_t configStart = jsonResponse.find(L"\"server_config\":");
        if (configStart != std::wstring::npos) {
            ParseServerConfig(jsonResponse, configStart, response);
        }
        
        return true;
    } else {
        response.success = false;
        response.message = L"Machine registration failed";
        
        // Extract error if present
        size_t errorStart = jsonResponse.find(L"\"error\":\"");
        if (errorStart != std::wstring::npos) {
            errorStart += 9; // Length of "error":""
            size_t errorEnd = jsonResponse.find(L"\"", errorStart);
            if (errorEnd != std::wstring::npos) {
                response.error = jsonResponse.substr(errorStart, errorEnd - errorStart);
            }
        }
        
        // Extract message if present
        size_t messageStart = jsonResponse.find(L"\"message\":\"");
        if (messageStart != std::wstring::npos) {
            messageStart += 11; // Length of "message":""
            size_t messageEnd = jsonResponse.find(L"\"", messageStart);
            if (messageEnd != std::wstring::npos) {
                response.message = jsonResponse.substr(messageStart, messageEnd - messageStart);
            }
        }
        
        return false;
    }
}

bool NetworkService::ParseTOTPResponse(const std::wstring& jsonResponse, TOTPRegistrationResponse& response) {
    OutputDebugStringW((L"[2FA-DEBUG] Parsing TOTP response (" + std::to_wstring(jsonResponse.length()) + L" chars)\n").c_str());
    
    if (jsonResponse.find(L"\"success\":true") != std::wstring::npos) {
        response.success = true;
        
        // Extract message
        size_t messageStart = jsonResponse.find(L"\"message\":\"");
        if (messageStart != std::wstring::npos) {
            messageStart += 11; // Length of "\"message\":\""
            size_t messageEnd = jsonResponse.find(L"\"", messageStart);
            if (messageEnd != std::wstring::npos) {
                response.message = jsonResponse.substr(messageStart, messageEnd - messageStart);
            }
        }
        
        // Extract QR code data if present
        size_t qrStart = jsonResponse.find(L"\"qr_code_image\":\"");
        if (qrStart != std::wstring::npos) {
            qrStart += 17; // Length of "\"qr_code_image\":\""
            size_t qrEnd = jsonResponse.find(L"\"", qrStart);
            if (qrEnd != std::wstring::npos) {
                response.qr_code_data = jsonResponse.substr(qrStart, qrEnd - qrStart);
                OutputDebugStringW((L"[2FA-DEBUG] Extracted QR code data length: " + std::to_wstring(response.qr_code_data.length()) + L"\n").c_str());
            }
        } else {
            OutputDebugStringW(L"[2FA-DEBUG] qr_code_image field not found in response\n");
        }
        
        // Extract secret if present
        size_t secretStart = jsonResponse.find(L"\"secret\":\"");
        if (secretStart != std::wstring::npos) {
            secretStart += 10; // Length of "\"secret\":\""
            size_t secretEnd = jsonResponse.find(L"\"", secretStart);
            if (secretEnd != std::wstring::npos) {
                response.secret = jsonResponse.substr(secretStart, secretEnd - secretStart);
            }
        }
        
        // Extract setup_token if present
        size_t setupTokenStart = jsonResponse.find(L"\"setup_token\":\"");
        if (setupTokenStart != std::wstring::npos) {
            setupTokenStart += 15; // Length of "\"setup_token\":\""
            size_t setupTokenEnd = jsonResponse.find(L"\"", setupTokenStart);
            if (setupTokenEnd != std::wstring::npos) {
                response.setup_token = jsonResponse.substr(setupTokenStart, setupTokenEnd - setupTokenStart);
            }
        } else {
            OutputDebugStringW(L"[2FA-DEBUG] setup_token field not found in response\n");
        }
        
        // Extract method_id if present
        size_t methodIdStart = jsonResponse.find(L"\"method_id\":\"");
        if (methodIdStart != std::wstring::npos) {
            methodIdStart += 13; // Length of "\"method_id\":\""
            size_t methodIdEnd = jsonResponse.find(L"\"", methodIdStart);
            if (methodIdEnd != std::wstring::npos) {
                response.method_id = jsonResponse.substr(methodIdStart, methodIdEnd - methodIdStart);
                OutputDebugStringW((L"[2FA-DEBUG] Extracted method_id: " + response.method_id + L"\n").c_str());
            }
        } else {
            OutputDebugStringW(L"[2FA-DEBUG] method_id field not found in response\n");
        }
        
        return true;
    } else {
        response.success = false;
        
        // Extract error message
        size_t messageStart = jsonResponse.find(L"\"message\":\"");
        if (messageStart != std::wstring::npos) {
            messageStart += 11; // Length of "\"message\":\""
            size_t messageEnd = jsonResponse.find(L"\"", messageStart);
            if (messageEnd != std::wstring::npos) {
                response.message = jsonResponse.substr(messageStart, messageEnd - messageStart);
            } else {
                response.message = L"TOTP operation failed";
            }
        } else {
            response.message = L"TOTP operation failed";
        }
        return false;
    }
}

bool NetworkService::ParseUserStatusResponse(const std::wstring& jsonResponse, UserStatusResponse& response) {
    OutputDebugStringW((L"[2FA-DEBUG] Parsing user status response (" + std::to_wstring(jsonResponse.length()) + L" chars)\n").c_str());
    
    if (jsonResponse.find(L"\"success\":true") != std::wstring::npos) {
        response.success = true;
        
        // Extract message
        size_t messageStart = jsonResponse.find(L"\"message\":\"");
        if (messageStart != std::wstring::npos) {
            messageStart += 11; // Length of "\"message\":\""
            size_t messageEnd = jsonResponse.find(L"\"", messageStart);
            if (messageEnd != std::wstring::npos) {
                response.message = jsonResponse.substr(messageStart, messageEnd - messageStart);
            }
        }
        
        // Extract user_exists
        if (jsonResponse.find(L"\"user_exists\":true") != std::wstring::npos) {
            response.user_exists = true;
        } else if (jsonResponse.find(L"\"user_exists\":false") != std::wstring::npos) {
            response.user_exists = false;
        }
        
        // Extract twofa_enabled (backend sends "twofa_enabled" not "requires_2fa")
        if (jsonResponse.find(L"\"twofa_enabled\":true") != std::wstring::npos) {
            response.requires_2fa = true;
        } else if (jsonResponse.find(L"\"twofa_enabled\":false") != std::wstring::npos) {
            response.requires_2fa = false;
        }
        
        // Extract has_registered_method (backend sends "has_registered_method" not "has_2fa_methods")
        if (jsonResponse.find(L"\"has_registered_method\":true") != std::wstring::npos) {
            response.has_2fa_methods = true;
        } else if (jsonResponse.find(L"\"has_registered_method\":false") != std::wstring::npos) {
            response.has_2fa_methods = false;
        }
        
        // Extract enforcement_mode
        size_t enforcementStart = jsonResponse.find(L"\"enforcement_mode\":\"");
        if (enforcementStart != std::wstring::npos) {
            enforcementStart += 20; // Length of "\"enforcement_mode\":\""
            size_t enforcementEnd = jsonResponse.find(L"\"", enforcementStart);
            if (enforcementEnd != std::wstring::npos) {
                response.enforcement_mode = jsonResponse.substr(enforcementStart, enforcementEnd - enforcementStart);
            }
        }
        
        // Extract allow_fallback
        if (jsonResponse.find(L"\"allow_fallback\":true") != std::wstring::npos) {
            response.allow_fallback = true;
        } else if (jsonResponse.find(L"\"allow_fallback\":false") != std::wstring::npos) {
            response.allow_fallback = false;
        }
        
        // Extract smart login flow fields
        if (jsonResponse.find(L"\"show_otp_field\":true") != std::wstring::npos) {
            response.show_otp_field = true;
        } else if (jsonResponse.find(L"\"show_otp_field\":false") != std::wstring::npos) {
            response.show_otp_field = false;
        }
        
        if (jsonResponse.find(L"\"seamless_auth\":true") != std::wstring::npos) {
            response.seamless_auth = true;
        } else if (jsonResponse.find(L"\"seamless_auth\":false") != std::wstring::npos) {
            response.seamless_auth = false;
        }
        
        // Extract primary_method_type
        size_t methodStart = jsonResponse.find(L"\"primary_method_type\":\"");
        if (methodStart != std::wstring::npos) {
            methodStart += 23; // Length of "\"primary_method_type\":\""
            size_t methodEnd = jsonResponse.find(L"\"", methodStart);
            if (methodEnd != std::wstring::npos) {
                response.primary_method_type = jsonResponse.substr(methodStart, methodEnd - methodStart);
            }
        }

        // Extract touch_policy
        size_t touchStart = jsonResponse.find(L"\"touch_policy\":\"");
        if (touchStart != std::wstring::npos) {
            touchStart += 16; // Length of "\"touch_policy\":\""
            size_t touchEnd = jsonResponse.find(L"\"", touchStart);
            if (touchEnd != std::wstring::npos) {
                response.touch_policy = jsonResponse.substr(touchStart, touchEnd - touchStart);
            }
        }

        // Extract offline_enabled
        if (jsonResponse.find(L"\"offline_enabled\":true") != std::wstring::npos) {
            response.offline_enabled = true;
        } else if (jsonResponse.find(L"\"offline_enabled\":false") != std::wstring::npos) {
            response.offline_enabled = false;
        }

        // Extract local_secret_allowed
        if (jsonResponse.find(L"\"local_secret_allowed\":true") != std::wstring::npos) {
            response.local_secret_allowed = true;
        } else if (jsonResponse.find(L"\"local_secret_allowed\":false") != std::wstring::npos) {
            response.local_secret_allowed = false;
        }

        // Enrollment and account state
        response.require_setup = jsonResponse.find(L"\"require_setup\":true") != std::wstring::npos;
        response.can_enroll = jsonResponse.find(L"\"can_enroll\":true") != std::wstring::npos;
        // Servers that do not send it have no limit
        response.can_skip_setup = jsonResponse.find(L"\"can_skip_setup\":false") == std::wstring::npos;
        response.is_locked = jsonResponse.find(L"\"is_locked\":true") != std::wstring::npos;
        response.message = JsonStringValue(jsonResponse, L"message");

        response.microsoft_mfa = jsonResponse.find(L"\"microsoft_mfa\":true") != std::wstring::npos;

        // LAPS-managed account, and when the policy asks at each place
        response.technician_required = jsonResponse.find(L"\"technician_required\":true") != std::wstring::npos;
        SecondFactorSession::AskRule& computer = response.policy.computer;
        SecondFactorSession::AskRule& remoteDesktop = response.policy.remote_desktop;
        computer.unlock_mode = JsonStringValue(jsonResponse, L"computer_unlock_mode");
        remoteDesktop.unlock_mode = JsonStringValue(jsonResponse, L"rdp_unlock_mode");
        if (!computer.unlock_mode.empty() && !remoteDesktop.unlock_mode.empty()) {
            computer.sign_in = jsonResponse.find(L"\"computer_sign_in\":false") == std::wstring::npos;
            computer.unlock_minutes = JsonIntValue(jsonResponse, L"computer_unlock_minutes", 0);
            remoteDesktop.sign_in = jsonResponse.find(L"\"rdp_sign_in\":false") == std::wstring::npos;
            remoteDesktop.unlock_minutes = JsonIntValue(jsonResponse, L"rdp_unlock_minutes", 0);
        } else {
            // A server up to 2.7.0. One without any rule asks at every unlock.
            const std::wstring unlockMode = JsonStringValue(jsonResponse, L"unlock_mode");
            response.policy = SecondFactorSession::PolicyFromOneRule(unlockMode.empty() ? L"always" : unlockMode,
                JsonIntValue(jsonResponse, L"unlock_minutes", 0), JsonStringValue(jsonResponse, L"remote_desktop_mode"));
        }

        // Extract available_methods array
        size_t methodsArrayStart = jsonResponse.find(L"\"available_methods\":[");
        if (methodsArrayStart != std::wstring::npos) {
            methodsArrayStart += 21; // Length of "\"available_methods\":["
            size_t methodsArrayEnd = jsonResponse.find(L"]", methodsArrayStart);
            if (methodsArrayEnd != std::wstring::npos) {
                std::wstring methodsStr = jsonResponse.substr(methodsArrayStart, methodsArrayEnd - methodsArrayStart);

                // Parse each method object
                size_t pos = 0;
                while (pos < methodsStr.length()) {
                    size_t objStart = methodsStr.find(L"{", pos);
                    if (objStart == std::wstring::npos) break;

                    size_t objEnd = methodsStr.find(L"}", objStart);
                    if (objEnd == std::wstring::npos) break;

                    std::wstring methodObj = methodsStr.substr(objStart, objEnd - objStart + 1);

                    MethodInfo method;

                    // Extract id
                    size_t idStart = methodObj.find(L"\"id\":\"");
                    if (idStart != std::wstring::npos) {
                        idStart += 6;
                        size_t idEnd = methodObj.find(L"\"", idStart);
                        if (idEnd != std::wstring::npos) {
                            method.id = methodObj.substr(idStart, idEnd - idStart);
                        }
                    }

                    // Extract type
                    size_t typeStart = methodObj.find(L"\"type\":\"");
                    if (typeStart != std::wstring::npos) {
                        typeStart += 8;
                        size_t typeEnd = methodObj.find(L"\"", typeStart);
                        if (typeEnd != std::wstring::npos) {
                            method.type = methodObj.substr(typeStart, typeEnd - typeStart);
                        }
                    }

                    // Extract name
                    size_t nameStart = methodObj.find(L"\"name\":\"");
                    if (nameStart != std::wstring::npos) {
                        nameStart += 8;
                        size_t nameEnd = methodObj.find(L"\"", nameStart);
                        if (nameEnd != std::wstring::npos) {
                            method.name = methodObj.substr(nameStart, nameEnd - nameStart);
                        }
                    }

                    // Extract is_primary
                    if (methodObj.find(L"\"is_primary\":true") != std::wstring::npos) {
                        method.is_primary = true;
                    }

                    // Extract allow_offline_cache (defaults to true)
                    if (methodObj.find(L"\"allow_offline_cache\":false") != std::wstring::npos) {
                        method.allow_offline_cache = false;
                    }

                    // Extract allow_local_secret_storage
                    if (methodObj.find(L"\"allow_local_secret_storage\":true") != std::wstring::npos) {
                        method.allow_local_secret_storage = true;
                    }

                    response.methods.push_back(method);

                    pos = objEnd + 1;
                }
            }
        }

        return true;
    } else {
        response.success = false;
        
        // Extract error message
        size_t errorStart = jsonResponse.find(L"\"error\":\"");
        if (errorStart != std::wstring::npos) {
            errorStart += 9; // Length of "\"error\":\""
            size_t errorEnd = jsonResponse.find(L"\"", errorStart);
            if (errorEnd != std::wstring::npos) {
                response.error = jsonResponse.substr(errorStart, errorEnd - errorStart);
            }
        } else {
            // Try message field as fallback
            size_t messageStart = jsonResponse.find(L"\"message\":\"");
            if (messageStart != std::wstring::npos) {
                messageStart += 11; // Length of "\"message\":\""
                size_t messageEnd = jsonResponse.find(L"\"", messageStart);
                if (messageEnd != std::wstring::npos) {
                    response.error = jsonResponse.substr(messageStart, messageEnd - messageStart);
                } else {
                    response.error = L"User status check failed";
                }
            } else {
                response.error = L"User status check failed";
            }
        }
        return false;
    }
}

void NetworkService::ParseServerConfig(const std::wstring& jsonResponse, size_t configStart, MachineRegistrationResponse& response) {
    OutputDebugStringW(L"[2FA-DEBUG] Parsing server config from registration response\n");
    
    // Simple JSON parsing for server_config object
    size_t configObjectStart = jsonResponse.find(L"{", configStart);
    if (configObjectStart == std::wstring::npos) return;
    
    // Extract 2fa_enforcement
    size_t enforcementStart = jsonResponse.find(L"\"2fa_enforcement\":\"", configObjectStart);
    if (enforcementStart != std::wstring::npos) {
        enforcementStart += 19; // Length of "2fa_enforcement":""
        size_t enforcementEnd = jsonResponse.find(L"\"", enforcementStart);
        if (enforcementEnd != std::wstring::npos) {
            response.server_config.twofa_enforcement = jsonResponse.substr(enforcementStart, enforcementEnd - enforcementStart);
        }
    }
    
    // Extract offline_cache_hours
    size_t cacheStart = jsonResponse.find(L"\"offline_cache_hours\":", configObjectStart);
    if (cacheStart != std::wstring::npos) {
        cacheStart += 22; // Length of "offline_cache_hours":
        size_t cacheEnd = jsonResponse.find_first_of(L",}", cacheStart);
        if (cacheEnd != std::wstring::npos) {
            std::wstring cacheStr = jsonResponse.substr(cacheStart, cacheEnd - cacheStart);
            response.server_config.offline_cache_hours = _wtoi(cacheStr.c_str());
        }
    }
    
    // Extract max_otp_attempts
    size_t attemptsStart = jsonResponse.find(L"\"max_otp_attempts\":", configObjectStart);
    if (attemptsStart != std::wstring::npos) {
        attemptsStart += 19; // Length of "max_otp_attempts":
        size_t attemptsEnd = jsonResponse.find_first_of(L",}", attemptsStart);
        if (attemptsEnd != std::wstring::npos) {
            std::wstring attemptsStr = jsonResponse.substr(attemptsStart, attemptsEnd - attemptsStart);
            response.server_config.max_otp_attempts = _wtoi(attemptsStr.c_str());
        }
    }
    
    // Extract lockout_duration_minutes
    size_t lockoutStart = jsonResponse.find(L"\"lockout_duration_minutes\":", configObjectStart);
    if (lockoutStart != std::wstring::npos) {
        lockoutStart += 27; // Length of "lockout_duration_minutes":
        size_t lockoutEnd = jsonResponse.find_first_of(L",}", lockoutStart);
        if (lockoutEnd != std::wstring::npos) {
            std::wstring lockoutStr = jsonResponse.substr(lockoutStart, lockoutEnd - lockoutStart);
            response.server_config.lockout_duration_minutes = _wtoi(lockoutStr.c_str());
        }
    }
    
    // Servers up to 2.7.0 do not send these: they ask at both places
    response.server_config.computer_sign_in = jsonResponse.find(L"\"computer_sign_in\":false", configObjectStart) == std::wstring::npos;
    response.server_config.rdp_sign_in = jsonResponse.find(L"\"rdp_sign_in\":false", configObjectStart) == std::wstring::npos;

    OutputDebugStringW((L"[2FA-DEBUG] Server config parsed - enforcement: " + response.server_config.twofa_enforcement + 
                       L", cache_hours: " + std::to_wstring(response.server_config.offline_cache_hours) + 
                       L", max_attempts: " + std::to_wstring(response.server_config.max_otp_attempts) + L"\n").c_str());
}

std::wstring NetworkService::GetMachineGuid() {
    // Generate or retrieve a unique machine GUID
    // For now, we'll create a simple one based on computer name
    wchar_t computerName[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD size = sizeof(computerName) / sizeof(computerName[0]);
    
    if (GetComputerNameW(computerName, &size)) {
        return std::wstring(computerName) + L"-" + std::to_wstring(GetTickCount64());
    } else {
        return L"unknown-machine-" + std::to_wstring(GetTickCount64());
    }
}

std::wstring NetworkService::GetHostname() {
    wchar_t computerName[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD size = sizeof(computerName) / sizeof(computerName[0]);
    
    if (GetComputerNameW(computerName, &size)) {
        return std::wstring(computerName);
    } else {
        return L"unknown-host";
    }
}

std::wstring NetworkService::GetLocalIPAddress() {
    OutputDebugStringW(L"[2FA-DEBUG] NetworkService::GetLocalIPAddress - detecting local IP via adapters\n");
    
    // Get adapter addresses
    ULONG outBufLen = 15000;
    PIP_ADAPTER_ADDRESSES pAddresses = nullptr;
    ULONG ret = 0;
    
    do {
        pAddresses = (IP_ADAPTER_ADDRESSES*)HeapAlloc(GetProcessHeap(), 0, outBufLen);
        if (pAddresses == nullptr) {
            OutputDebugStringW(L"[2FA-DEBUG] Memory allocation failed for IP_ADAPTER_ADDRESSES\n");
            return L"127.0.0.1";
        }
        
        ret = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_PREFIX, nullptr, pAddresses, &outBufLen);
        
        if (ret == ERROR_BUFFER_OVERFLOW) {
            HeapFree(GetProcessHeap(), 0, pAddresses);
            pAddresses = nullptr;
        } else {
            break;
        }
    } while (ret == ERROR_BUFFER_OVERFLOW);
    
    if (ret != NO_ERROR) {
        OutputDebugStringW(L"[2FA-DEBUG] GetAdaptersAddresses failed\n");
        if (pAddresses) HeapFree(GetProcessHeap(), 0, pAddresses);
        return L"127.0.0.1";
    }
    
    std::wstring resultIP = L"127.0.0.1";
    PIP_ADAPTER_ADDRESSES pCurrAddresses = pAddresses;
    
    while (pCurrAddresses) {
        // Skip loopback and non-operational adapters
        if (pCurrAddresses->OperStatus == IfOperStatusUp &&
            pCurrAddresses->IfType != IF_TYPE_SOFTWARE_LOOPBACK) {
            
            // Look for physical Ethernet or WiFi adapters
            bool isPhysical = (pCurrAddresses->IfType == IF_TYPE_ETHERNET_CSMACD ||
                              pCurrAddresses->IfType == IF_TYPE_IEEE80211);
            
            // Skip virtual adapters by checking description for common virtual adapter keywords
            std::wstring description = pCurrAddresses->Description ? pCurrAddresses->Description : L"";
            bool isVirtual = (description.find(L"Virtual") != std::wstring::npos ||
                             description.find(L"Hyper-V") != std::wstring::npos ||
                             description.find(L"VMware") != std::wstring::npos ||
                             description.find(L"VirtualBox") != std::wstring::npos ||
                             description.find(L"Wi-Fi Direct") != std::wstring::npos ||
                             description.find(L"Bluetooth") != std::wstring::npos);
            
            if (isPhysical && !isVirtual) {
                PIP_ADAPTER_UNICAST_ADDRESS pUnicast = pCurrAddresses->FirstUnicastAddress;
                while (pUnicast) {
                    if (pUnicast->Address.lpSockaddr->sa_family == AF_INET) {
                        sockaddr_in* sockaddr_ipv4 = (sockaddr_in*)pUnicast->Address.lpSockaddr;
                        char* ip = inet_ntoa(sockaddr_ipv4->sin_addr);
                        
                        if (ip) {
                            // Skip localhost addresses
                            std::string ipStr(ip);
                            if (ipStr != "127.0.0.1") {
                                // Convert to wide string
                                int len = MultiByteToWideChar(CP_UTF8, 0, ip, -1, nullptr, 0);
                                if (len > 0) {
                                    std::wstring wideIP(len, L'\0');
                                    MultiByteToWideChar(CP_UTF8, 0, ip, -1, &wideIP[0], len);
                                    wideIP.resize(len - 1); // Remove null terminator
                                    
                                    std::wstring debugMsg = L"[2FA-DEBUG] Found physical adapter IP: " + wideIP + 
                                                          L" (Adapter: " + description + L")\n";
                                    OutputDebugStringW(debugMsg.c_str());
                                    
                                    resultIP = wideIP;
                                    goto cleanup; // Found a good IP, exit
                                }
                            }
                        }
                    }
                    pUnicast = pUnicast->Next;
                }
            }
        }
        pCurrAddresses = pCurrAddresses->Next;
    }
    
cleanup:
    HeapFree(GetProcessHeap(), 0, pAddresses);
    
    std::wstring debugMsg = L"[2FA-DEBUG] Final detected IP address: " + resultIP + L"\n";
    OutputDebugStringW(debugMsg.c_str());
    
    return resultIP;
}

// Reads the server's clock from an answer (X-Server-Time, see ServerClock.h)
// and logs when the PC's clock is off. Returns whether the answer has it.
bool NetworkService::LearnServerTime(HINTERNET hRequest) {
    WCHAR szServerTime[32] = {};
    DWORD cbServerTime = sizeof(szServerTime);
    if (!WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CUSTOM, L"X-Server-Time", szServerTime, &cbServerTime, WINHTTP_NO_HEADER_INDEX)) {
        return false; // a proxy, or a server before X-Server-Time: the key gets the PC's time
    }
    const long long serverTime = _wtoi64(szServerTime);
    if (serverTime <= 0) {
        return false;
    }
    ServerClock::Learn(serverTime);

    // Once per difference, not with every request
    const long long offset = ServerClock::OffsetSeconds();
    const bool off = offset > ServerClock::ToleranceSeconds || offset < -ServerClock::ToleranceSeconds;
    if (off && (offset > loggedClockOffset_ + 5 || offset < loggedClockOffset_ - 5)) {
        loggedClockOffset_ = offset;
        ApplicationLogger::GetInstance().LogWarning(L"This PC's clock is " + std::to_wstring(offset > 0 ? offset : -offset) +
            (offset > 0 ? L" seconds behind" : L" seconds ahead of") + L" the server's. YubiKey codes use the server's time; "
            L"offline sign-in needs the PC's clock to be right.", L"NetworkService");
    }
    return true;
}

void NetworkService::LogNetworkRequest(const std::wstring& method, const std::wstring& path, const std::wstring& status) {
    std::wstring logMsg = method + L" " + path + L" - Status: " + status;
    OutputDebugStringW((L"[2FA-DEBUG] " + logMsg + L"\n").c_str());
    ApplicationLogger::GetInstance().LogInfo(logMsg, L"NetworkService");
}

void NetworkService::SetServerEndpoint(const std::wstring& endpoint) {
    // This would update the server configuration
    // For now, we'll just log it
    OutputDebugStringW((L"[2FA-DEBUG] Server endpoint set to: " + endpoint + L"\n").c_str());
}

// Base64 decode function
std::vector<BYTE> DecodeBase64(const std::string& base64String) {
    DWORD decodedLength = 0;
    
    // First call to get the required buffer size
    if (!CryptStringToBinaryA(base64String.c_str(), 0, CRYPT_STRING_BASE64, nullptr, &decodedLength, nullptr, nullptr)) {
        return {};
    }
    
    std::vector<BYTE> decodedData(decodedLength);
    
    // Second call to actually decode
    if (!CryptStringToBinaryA(base64String.c_str(), 0, CRYPT_STRING_BASE64, decodedData.data(), &decodedLength, nullptr, nullptr)) {
        return {};
    }
    
    decodedData.resize(decodedLength);
    return decodedData;
}

HBITMAP NetworkService::CreateQRCodeBitmap(const std::wstring& base64Data) {
    OutputDebugStringW(L"[2FA-DEBUG] NetworkService::CreateQRCodeBitmap\n");
    
    if (base64Data.empty()) {
        OutputDebugStringW(L"[2FA-DEBUG] base64Data is empty!\n");
        return nullptr;
    }
    
    OutputDebugStringW((L"[2FA-DEBUG] base64Data length: " + std::to_wstring(base64Data.length()) + L"\n").c_str());

    try {
        // Extract base64 data after "data:image/png;base64,"
        std::wstring base64Only = base64Data;
        size_t pos = base64Data.find(L"base64,");
        if (pos != std::wstring::npos) {
            base64Only = base64Data.substr(pos + 7); // Skip "base64,"
        }

        // Convert wide string to regular string for base64 decoding
        int utf8Length = WideCharToMultiByte(CP_UTF8, 0, base64Only.c_str(), -1, nullptr, 0, nullptr, nullptr);
        std::unique_ptr<char[]> utf8Data(new char[utf8Length]);
        WideCharToMultiByte(CP_UTF8, 0, base64Only.c_str(), -1, utf8Data.get(), utf8Length, nullptr, nullptr);

        // Decode base64 to PNG bytes
        std::string base64Str(utf8Data.get());
        std::vector<BYTE> pngData = DecodeBase64(base64Str);
        
        if (pngData.empty()) {
            OutputDebugStringW(L"[2FA-DEBUG] Failed to decode base64 data\n");
            return nullptr;
        }

        // Create a stream from the PNG data
        HGLOBAL hGlobal = GlobalAlloc(GMEM_MOVEABLE, pngData.size());
        if (!hGlobal) {
            return nullptr;
        }
        
        void* pData = GlobalLock(hGlobal);
        memcpy(pData, pngData.data(), pngData.size());
        GlobalUnlock(hGlobal);

        IStream* pStream = nullptr;
        if (CreateStreamOnHGlobal(hGlobal, TRUE, &pStream) != S_OK) {
            GlobalFree(hGlobal);
            return nullptr;
        }

        // Use GDI+ to load the PNG from stream
        ULONG_PTR gdiplusToken = 0;
        Gdiplus::GdiplusStartupInput gdiplusStartupInput;
        if (Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, nullptr) != Gdiplus::Ok) {
            pStream->Release();
            return nullptr;
        }

        Gdiplus::Bitmap* gdiplusBitmap = Gdiplus::Bitmap::FromStream(pStream);
        if (!gdiplusBitmap) {
            pStream->Release();
            Gdiplus::GdiplusShutdown(gdiplusToken);
            return nullptr;
        }

        // Convert GDI+ bitmap to HBITMAP
        HBITMAP hBitmap = nullptr;
        Gdiplus::Color backgroundColor(255, 255, 255, 255); // White background
        if (gdiplusBitmap->GetHBITMAP(backgroundColor, &hBitmap) != Gdiplus::Ok) {
            OutputDebugStringW(L"[2FA-DEBUG] Failed to convert GDI+ bitmap to HBITMAP\n");
            delete gdiplusBitmap;
            pStream->Release();
            Gdiplus::GdiplusShutdown(gdiplusToken);
            return nullptr;
        }

        // Cleanup
        delete gdiplusBitmap;
        pStream->Release();
        Gdiplus::GdiplusShutdown(gdiplusToken);

        OutputDebugStringW(L"[2FA-DEBUG] Successfully created QR code bitmap\n");
        return hBitmap;
    }
    catch (...) {
        OutputDebugStringW(L"[2FA-DEBUG] Exception in CreateQRCodeBitmap\n");
        return nullptr;
    }
}

void NetworkService::SetTimeout(DWORD timeoutMs) {
    timeoutMs_ = timeoutMs;
}

bool NetworkService::SendLogsToServer(const std::wstring& jsonLogs) {
    OutputDebugStringW(L"[2FA-DEBUG] NetworkService::SendLogsToServer\n");
    
    if (!initialized_ && !Initialize()) {
        OutputDebugStringW(L"[2FA-DEBUG] Failed to initialize NetworkService for logs\n");
        return false;
    }

    std::wstring jsonResponse;
    std::wstring path = serverPath_ + L"/client/logs";
    
    if (SendHttpRequest(path, jsonLogs, jsonResponse)) {
        OutputDebugStringW(L"[2FA-DEBUG] Logs sent to server successfully\n");
        return true;
    } else {
        OutputDebugStringW(L"[2FA-DEBUG] Failed to send logs to server\n");
        return false;
    }
}

bool NetworkService::SetupYubiKeyOTP(const YubiKeyOTPSetupRequest& request, YubiKeyOTPSetupResponse& response) {
    OutputDebugStringW(L"[2FA-DEBUG] SetupYubiKeyOTP called\n");
    
    if (!initialized_ && !Initialize()) {
        OutputDebugStringW(L"[2FA-DEBUG] Failed to initialize NetworkService for YubiKey OTP setup\n");
        return false;
    }

    // Build JSON request
    std::wstring jsonData = L"{";
    jsonData += AccountJson(request.account) + L",";
    jsonData += L"\"device_name\":\"" + EscapeJsonString(request.device_name) + L"\",";
    jsonData += L"\"slot\":" + std::to_wstring(request.slot) + L",";
    jsonData += L"\"method_type\":\"" + EscapeJsonString(request.method_type) + L"\"";
    jsonData += L"}";

    std::wstring jsonResponse;
    std::wstring path = serverPath_ + L"/client/enroll/yubikey-otp";
    
    if (!SendHttpRequest(path, jsonData, jsonResponse)) {
        OutputDebugStringW(L"[2FA-DEBUG] Failed to send YubiKey OTP setup request\n");
        return false;
    }

    return ParseYubiKeyOTPResponse(jsonResponse, response);
}

bool NetworkService::ParseYubiKeyOTPResponse(const std::wstring& jsonResponse, YubiKeyOTPSetupResponse& response) {
    OutputDebugStringW((L"[2FA-DEBUG] Parsing YubiKey OTP response (" + std::to_wstring(jsonResponse.length()) + L" chars)\n").c_str());
    
    // Simple JSON parsing for YubiKey OTP response
    response.success = jsonResponse.find(L"\"success\":true") != std::wstring::npos;
    
    // Extract message
    size_t msgStart = jsonResponse.find(L"\"message\":\"");
    if (msgStart != std::wstring::npos) {
        msgStart += 11; // Skip "message":"
        size_t msgEnd = jsonResponse.find(L"\"", msgStart);
        if (msgEnd != std::wstring::npos) {
            response.message = jsonResponse.substr(msgStart, msgEnd - msgStart);
        }
    }
    
    // Extract error
    size_t errStart = jsonResponse.find(L"\"error\":\"");
    if (errStart != std::wstring::npos) {
        errStart += 9; // Skip "error":"
        size_t errEnd = jsonResponse.find(L"\"", errStart);
        if (errEnd != std::wstring::npos) {
            response.error = jsonResponse.substr(errStart, errEnd - errStart);
        }
    }
    
    // Extract setup_token
    size_t tokenStart = jsonResponse.find(L"\"setup_token\":\"");
    if (tokenStart != std::wstring::npos) {
        tokenStart += 15; // Skip "setup_token":"
        size_t tokenEnd = jsonResponse.find(L"\"", tokenStart);
        if (tokenEnd != std::wstring::npos) {
            response.setup_token = jsonResponse.substr(tokenStart, tokenEnd - tokenStart);
        }
    }
    
    // Extract method_id
    size_t methodStart = jsonResponse.find(L"\"method_id\":\"");
    if (methodStart != std::wstring::npos) {
        methodStart += 13; // Skip "method_id":"
        size_t methodEnd = jsonResponse.find(L"\"", methodStart);
        if (methodEnd != std::wstring::npos) {
            response.method_id = jsonResponse.substr(methodStart, methodEnd - methodStart);
        }
    }
    
    // Extract aes_key
    size_t aesStart = jsonResponse.find(L"\"aes_key\":\"");
    if (aesStart != std::wstring::npos) {
        aesStart += 11; // Skip "aes_key":"
        size_t aesEnd = jsonResponse.find(L"\"", aesStart);
        if (aesEnd != std::wstring::npos) {
            response.aes_key = jsonResponse.substr(aesStart, aesEnd - aesStart);
        }
    }
    
    // Extract private_id
    size_t privStart = jsonResponse.find(L"\"private_id\":\"");
    if (privStart != std::wstring::npos) {
        privStart += 14; // Skip "private_id":"
        size_t privEnd = jsonResponse.find(L"\"", privStart);
        if (privEnd != std::wstring::npos) {
            response.private_id = jsonResponse.substr(privStart, privEnd - privStart);
        }
    }
    
    // Extract slot
    size_t slotStart = jsonResponse.find(L"\"slot\":");
    if (slotStart != std::wstring::npos) {
        slotStart += 7; // Skip "slot":
        size_t slotEnd = jsonResponse.find_first_of(L",}", slotStart);
        if (slotEnd != std::wstring::npos) {
            std::wstring slotStr = jsonResponse.substr(slotStart, slotEnd - slotStart);
            response.slot = _wtoi(slotStr.c_str());
        }
    }
    
    // Extract method_type
    size_t typeStart = jsonResponse.find(L"\"method_type\":\"");
    if (typeStart != std::wstring::npos) {
        typeStart += 15; // Skip "method_type":"
        size_t typeEnd = jsonResponse.find(L"\"", typeStart);
        if (typeEnd != std::wstring::npos) {
            response.method_type = jsonResponse.substr(typeStart, typeEnd - typeStart);
        }
    }
    
    std::wstring debugMsg = L"[2FA-DEBUG] YubiKey OTP response parsed: success=";
    debugMsg += response.success ? L"true" : L"false";
    debugMsg += L", slot=" + std::to_wstring(response.slot);
    debugMsg += L", method_type=" + response.method_type;
    debugMsg += L"\n";
    OutputDebugStringW(debugMsg.c_str());
    return true;
}