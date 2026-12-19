#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include <string>
#include <memory>
#include <vector>

#include "CurrentAccount.h"

#pragma comment(lib, "winhttp.lib")

// Authentication request structure
struct AuthRequest {
    std::string machine_guid;
    AccountRef account;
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
    AccountRef account;
    std::string device_name;
    std::string enrollment_code; // for a factor next to one the account has (ConfirmForEnrollment)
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
    AccountRef account;
    std::string otp_code;
    std::string setup_token;
    std::string method_id;
};

// YubiKey OATH Registration request
struct YubiKeyOATHRegistrationRequest {
    AccountRef account;
    std::string device_name;
    int slot = 1;
    std::string oath_type = "hotp";
    std::string touch_policy = "NEVER"; // "NEVER" or "ALWAYS"
    std::string enrollment_code; // for a factor next to one the account has (ConfirmForEnrollment)
};

// A code of one of the account's second factors, to add another one
struct EnrollConfirmRequest {
    AccountRef account;
    std::string otp_code;
};

struct EnrollConfirmResponse {
    bool success = false;
    std::string error;           // machine-readable, e.g. INVALID_CODE
    std::string message;
    std::string enrollment_code; // one-time, for the next enrollment request
};

// YubiKey OTP registration request (different from OATH)
struct YubiKeyOTPSetupRequest {
    AccountRef account;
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
    AccountRef account;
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
    std::vector<std::string> allowed_method_types; // what the account's policy lets it enroll

    std::string enforcement_mode = "all_users";
    bool allow_fallback = true;

    bool show_otp_field = true;
    bool seamless_auth = false;
    std::string primary_method_type;

    bool require_setup = false; // must enroll before continuing
    bool can_enroll = false;    // enrolling here is allowed (the server creates unknown accounts)
    bool can_skip_setup = true; // the user may put the enrollment off this time
    int setup_days_left = 0;    // ... and for how many more days; 0: without a limit
    bool can_add_methods = false;  // may add another factor after a code of one it has
    bool has_yubikey_oath = false; // one of its factors is a YubiKey OATH credential (time- or counter-based)
    bool has_yubico_otp = false;   // one of its factors is a YubiKey that types a Yubico OTP when touched
    bool is_locked = false;        // too many wrong codes, or disabled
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
    bool ConfirmForEnrollment(const EnrollConfirmRequest& request, EnrollConfirmResponse& response);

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
    std::string AccountJson(const AccountRef& account);
    void LogNetworkRequest(const std::string& method, const std::string& path, const std::string& status);
    void LearnServerTime(HINTERNET hRequest);

    // Member variables
    HINTERNET hSession_ = nullptr;
    HINTERNET hConnect_ = nullptr;
    std::string serverHost_;
    INTERNET_PORT serverPort_;
    std::string serverPath_;
    DWORD timeoutMs_;
    bool initialized_ = false;
    bool useHttps_;
    long long loggedClockOffset_ = 0; // the clock difference that was last written to the log
};