#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <string>
#include <memory>
#include <vector>

#pragma comment(lib, "winhttp.lib")

// Authentication request structure
struct AuthRequest {
    std::string machine_guid;
    std::string username;
    std::string domain;
    std::string otp_code;
    std::string method_type;
    std::string session_id;
};

// Authentication response structure
struct AuthResponse {
    bool success = false;
    std::string message;
    bool requires_registration = false;
    int cache_duration_hours = 0;
    std::vector<std::string> offline_codes;
};

// TOTP Registration request
struct TOTPRegistrationRequest {
    std::string username;
    std::string domain;
    std::string device_name;
};

// TOTP Registration response
struct TOTPRegistrationResponse {
    bool success = false;
    std::string message;
    std::string secret;
    std::string qr_code_data;
    std::string qr_code_url;
    std::string setup_token;
    std::string method_id;
};

// TOTP Verification request
struct TOTPVerificationRequest {
    std::string username;
    std::string domain;
    std::string otp_code;
    std::string setup_token;
    std::string method_id;
};

// YubiKey OATH Registration request
struct YubiKeyOATHRegistrationRequest {
    std::string username;
    std::string domain;
    std::string device_name;
    int slot = 1;
    std::string oath_type = "hotp";
    std::string touch_policy = "NEVER"; // "NEVER" or "ALWAYS"
};

// YubiKey OTP registration request (different from OATH)
struct YubiKeyOTPSetupRequest {
    std::string username;
    std::string domain;
    std::string device_name;
    int slot = 1;
    std::string method_type = "otp";
};

// YubiKey OTP setup response
struct YubiKeyOTPSetupResponse {
    bool success = false;
    std::string message;
    std::string error;
    std::string setup_token;
    std::string method_id;
    std::string aes_key;
    std::string private_id;
    std::string public_id;
    int slot = 1;
    std::string method_type = "otp";
};

// User status request
struct UserStatusRequest {
    std::string machine_guid;
    std::string username;
    std::string domain;
};

// User status response
struct UserStatusResponse {
    bool success = false;
    std::string message;
    std::string error;

    bool user_exists = false;
    bool requires_2fa = false;
    bool has_registered_method = false;

    std::vector<std::string> available_methods;

    std::string enforcement_mode = "all_users";
    bool allow_fallback = true;

    bool show_otp_field = true;
    bool seamless_auth = false;
    std::string primary_method_type;

    bool require_setup = false; // must enroll before continuing
    bool can_enroll = false;    // enrolling here is allowed (the server creates unknown accounts)
};

class NetworkService {
public:
    static NetworkService& GetInstance();

    bool Initialize();
    void Cleanup();

    // Core methods needed for RegisterUI
    bool CheckUserStatus(const UserStatusRequest& request, UserStatusResponse& response);
    bool RegisterTOTP(const TOTPRegistrationRequest& request, TOTPRegistrationResponse& response);
    bool VerifyTOTP(const TOTPVerificationRequest& request, TOTPRegistrationResponse& response);
    bool RegisterYubiKeyOATH(const YubiKeyOATHRegistrationRequest& request, TOTPRegistrationResponse& response);
    bool VerifyYubiKeyOATH(const TOTPVerificationRequest& request, TOTPRegistrationResponse& response);
    bool SetupYubiKeyOTP(const YubiKeyOTPSetupRequest& request, YubiKeyOTPSetupResponse& response);

    // Utility methods
    std::string GetHostname();
    std::string GetLocalIPAddress();
    std::string GetMachineGuid();

    // QR Code utility
    static std::vector<BYTE> DecodeBase64(const std::string& base64String);

private:
    NetworkService() = default;
    ~NetworkService();
    NetworkService(const NetworkService&) = delete;
    NetworkService& operator=(const NetworkService&) = delete;

    // HTTP helper methods
    bool SendHttpRequest(const std::string& path, const std::string& jsonData, std::string& response);
    std::string CreateJsonFromUserStatusRequest(const UserStatusRequest& request);
    std::string CreateJsonFromTOTPRequest(const TOTPRegistrationRequest& request);
    std::string CreateJsonFromTOTPVerifyRequest(const TOTPVerificationRequest& request);
    std::string CreateJsonFromYubiKeyOATHRequest(const YubiKeyOATHRegistrationRequest& request);
    std::string CreateJsonFromYubiKeyOTPRequest(const YubiKeyOTPSetupRequest& request);

    bool ParseUserStatusResponse(const std::string& jsonResponse, UserStatusResponse& response);
    bool ParseTOTPResponse(const std::string& jsonResponse, TOTPRegistrationResponse& response);
    bool ParseYubiKeyOTPResponse(const std::string& jsonResponse, YubiKeyOTPSetupResponse& response);

    std::string UrlEncode(const std::string& value);
    std::string EscapeJsonString(const std::string& str);
    void LogNetworkRequest(const std::string& method, const std::string& path, const std::string& status);

    // Member variables
    HINTERNET hSession_ = nullptr;
    HINTERNET hConnect_ = nullptr;
    std::string serverHost_;
    INTERNET_PORT serverPort_;
    std::string serverPath_;
    DWORD timeoutMs_;
    bool initialized_ = false;
    bool useHttps_;
};