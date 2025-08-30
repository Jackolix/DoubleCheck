//
// NetworkService.h - HTTP client for 2FA server communication
//

#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <string>
#include <memory>
#include <vector>

#pragma comment(lib, "winhttp.lib")

// Forward declarations
struct AuthRequest;
struct AuthResponse;
struct MachineRegistrationRequest;
struct MachineRegistrationResponse;

// Authentication request structure
struct AuthRequest {
    std::wstring machine_guid;
    std::wstring username;
    std::wstring domain;
    std::wstring otp_code;
    std::wstring method_type;
    std::wstring session_id;
};

// Authentication response structure
struct AuthResponse {
    bool success = false;
    std::wstring message;
    bool requires_registration = false;
    int cache_duration_hours = 0;
    // For simplicity, we'll handle offline codes as strings for now
    std::vector<std::wstring> offline_codes;
};

// TOTP Registration request
struct TOTPRegistrationRequest {
    std::wstring username;
    std::wstring domain;
    std::wstring device_name;
};

// TOTP Registration response
struct TOTPRegistrationResponse {
    bool success = false;
    std::wstring message;
    std::wstring secret;
    std::wstring qr_code_data;
    std::wstring qr_code_url;
    std::wstring setup_token;
    std::wstring method_id;
};

// TOTP Verification request
struct TOTPVerificationRequest {
    std::wstring username;
    std::wstring domain;
    std::wstring otp_code;
    std::wstring setup_token;
    std::wstring method_id;
};

// YubiKey OATH Registration request
struct YubiKeyOATHRegistrationRequest {
    std::wstring username;
    std::wstring domain;
    std::wstring device_name;
    int slot = 1; // YubiKey OATH slot (1-64)
    std::wstring oath_type = L"hotp"; // "hotp" or "totp"
};

// User status request
struct UserStatusRequest {
    std::wstring machine_guid;
    std::wstring username;
    std::wstring domain;
};

// User status response
struct UserStatusResponse {
    bool success = false;
    std::wstring message;
    std::wstring error;
    
    // User existence and 2FA status
    bool user_exists = false;
    bool requires_2fa = false;
    bool has_2fa_methods = false;
    
    // Available 2FA methods
    std::vector<std::wstring> available_methods; // "totp", "yubikey", etc.
    
    // Enforcement configuration
    std::wstring enforcement_mode = L"all_users"; // "all_users", "registered_only", "disabled"
    bool allow_fallback = true;
};

// Machine registration request
struct MachineRegistrationRequest {
    std::wstring machine_guid;
    std::wstring hostname;
    std::wstring ip_address;
    std::wstring os_version;
    std::wstring credential_provider_version;
};

// Machine registration response
struct MachineRegistrationResponse {
    bool success = false;
    std::wstring message;
    std::wstring machine_id;
    std::wstring client_secret;
    std::wstring error;
    
    // Server configuration
    struct {
        std::wstring twofa_enforcement = L"all_users";
        int offline_cache_hours = 72;
        int max_otp_attempts = 3;
        int lockout_duration_minutes = 30;
    } server_config;
};

class NetworkService {
public:
    static NetworkService& GetInstance();

    // Initialize the network service
    bool Initialize();

    // Cleanup resources
    void Cleanup();

    // Authentication methods
    bool ValidateOTP(const AuthRequest& request, AuthResponse& response);
    bool RegisterMachine(const MachineRegistrationRequest& request, MachineRegistrationResponse& response);
    bool SendHeartbeat(const std::wstring& machineGuid, const std::wstring& status);
    
    // User status check
    bool CheckUserStatus(const UserStatusRequest& request, UserStatusResponse& response);

    // TOTP Registration methods
    bool RegisterTOTP(const TOTPRegistrationRequest& request, TOTPRegistrationResponse& response);
    bool VerifyTOTP(const TOTPVerificationRequest& request, TOTPRegistrationResponse& response);
    
    // YubiKey OATH Registration methods
    bool RegisterYubiKeyOATH(const YubiKeyOATHRegistrationRequest& request, TOTPRegistrationResponse& response);
    bool VerifyYubiKeyOATH(const TOTPVerificationRequest& request, TOTPRegistrationResponse& response);
    
    // QR Code helpers
    HBITMAP CreateQRCodeBitmap(const std::wstring& base64Data);

    // Health check
    bool CheckServerHealth();
    
    // Configuration management
    bool FetchServerConfig(MachineRegistrationResponse& config);
    
    // Logging
    bool SendLogsToServer(const std::wstring& jsonLogs);

    // Configuration
    void SetServerEndpoint(const std::wstring& endpoint);
    void SetTimeout(DWORD timeoutMs);
    
    // Utility methods (public)
    std::wstring GetHostname();
    std::wstring GetLocalIPAddress();

private:
    NetworkService() = default;
    ~NetworkService();
    NetworkService(const NetworkService&) = delete;
    NetworkService& operator=(const NetworkService&) = delete;

    // HTTP helper methods
    bool SendHttpRequest(const std::wstring& path, const std::wstring& jsonData, std::wstring& response);
    std::wstring CreateJsonFromAuthRequest(const AuthRequest& request);
    std::wstring CreateJsonFromMachineRequest(const MachineRegistrationRequest& request);
    std::wstring CreateJsonFromUserStatusRequest(const UserStatusRequest& request);
    std::wstring CreateJsonFromYubiKeyOATHRequest(const YubiKeyOATHRegistrationRequest& request);
    bool ParseAuthResponse(const std::wstring& jsonResponse, AuthResponse& response);
    bool ParseMachineResponse(const std::wstring& jsonResponse, MachineRegistrationResponse& response);
    bool ParseTOTPResponse(const std::wstring& jsonResponse, TOTPRegistrationResponse& response);
    bool ParseUserStatusResponse(const std::wstring& jsonResponse, UserStatusResponse& response);
    void ParseServerConfig(const std::wstring& jsonResponse, size_t configStart, MachineRegistrationResponse& response);
    
    // Utility methods
    std::wstring UrlEncode(const std::wstring& value);
    std::wstring EscapeJsonString(const std::wstring& str);
    std::wstring GetMachineGuid();
    void LogNetworkRequest(const std::wstring& method, const std::wstring& path, const std::wstring& status);

    // Member variables
    HINTERNET hSession_ = nullptr;
    HINTERNET hConnect_ = nullptr;
    std::wstring serverHost_ = L"localhost";
    INTERNET_PORT serverPort_ = 8080;
    std::wstring serverPath_ = L"/api/v1";
    DWORD timeoutMs_ = 30000; // 30 seconds
    bool initialized_ = false;
    bool useHttps_ = false;
};