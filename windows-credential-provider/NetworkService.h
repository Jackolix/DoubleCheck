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

#include "AccountIdentity.h"
#include "SecondFactorSession.h"

#pragma comment(lib, "winhttp.lib")

// Forward declarations
struct AuthRequest;
struct AuthResponse;
struct MachineRegistrationRequest;
struct MachineRegistrationResponse;

// Authentication request structure
struct AuthRequest {
    std::wstring machine_guid;
    AccountIdentity account;
    std::wstring otp_code;
    std::wstring method_type;
    std::wstring session_id;
    // Ask the server for the method secret so this machine can verify
    // codes while offline (only honoured when the tenant policy allows it).
    bool request_offline_secret = false;
    bool tpm_available = false;
    // LAPS-managed account in "technician's code" mode: the user name of the
    // person signing in; otp_code is then a code of their own second factor.
    std::wstring technician;
};

// Whether an HTTP answer came from the DoubleCheck server. A reverse proxy or
// load balancer whose server is down answers in its place, with 502, 503 or
// 504. That must count as a server that cannot be reached: otherwise offline
// sign-in and the LAPS-managed account, the ways in while the server is down,
// are refused on every machine. Any other answer is the server's, and final;
// so is one of these three with X-Server-Time, which every API answer of the
// server carries. status is 0 when there was no answer at all.
constexpr bool IsServerAnswer(unsigned long status, bool hasServerTime) {
    return status != 0 && (hasServerTime || (status != 502 && status != 503 && status != 504));
}

// Authentication response structure
struct AuthResponse {
    bool success = false;
    std::wstring message;
    std::wstring error;            // machine-readable reason, e.g. INVALID_CODE, ACCOUNT_LOCKED
    bool reached_server = false;   // the server answered (IsServerAnswer); offline fallback is only allowed when false
    bool requires_registration = false;
    std::wstring offline_secret;   // base32 TOTP secret for offline sign-in (empty if not granted)
    int offline_max_days = 0;      // 0 = no limit
};

// Where a sign-in with Microsoft's MFA stands
struct MicrosoftMfaResponse {
    bool reached_server = false;
    std::wstring transaction_id;
    std::wstring status;   // "waiting", "code", "accepted" or "rejected"; empty without a valid answer
    std::wstring error;    // machine-readable reason
    std::wstring message;  // for the user
    std::wstring qr;       // while waiting: the QR code to show, if the user has to scan one
};

// TOTP Registration request
struct TOTPRegistrationRequest {
    AccountIdentity account;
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
    AccountIdentity account;
    std::wstring otp_code;
    std::wstring setup_token;
    std::wstring method_id;
};

// YubiKey OATH Registration request
struct YubiKeyOATHRegistrationRequest {
    AccountIdentity account;
    std::wstring device_name;
    int slot = 1; // YubiKey OATH slot (1-64)
    std::wstring oath_type = L"hotp"; // "hotp" or "totp"
};

// YubiKey OTP registration request (different from OATH)
struct YubiKeyOTPSetupRequest {
    AccountIdentity account;
    std::wstring device_name;
    int slot = 1; // YubiKey OTP slot (1 or 2)
    std::wstring method_type = L"otp"; // "otp" or "oath"
};

// YubiKey OTP setup response
struct YubiKeyOTPSetupResponse {
    bool success = false;
    std::wstring message;
    std::wstring error;
    std::wstring setup_token;
    std::wstring method_id;
    std::wstring aes_key;      // 32-char hex string
    std::wstring private_id;   // 12-char hex string
    std::wstring public_id;    // Will be set after programming
    int slot = 1;              // YubiKey slot (1 or 2)
    std::wstring method_type = L"otp"; // "otp" or "oath"
};

// User status request
struct UserStatusRequest {
    std::wstring machine_guid;
    AccountIdentity account;
};

// Method info for user status response
struct MethodInfo {
    std::wstring id;
    std::wstring type;
    std::wstring name;
    bool is_primary = false;
    bool allow_offline_cache = true;
    bool allow_local_secret_storage = false;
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
    std::vector<MethodInfo> methods; // Detailed method information

    // Enforcement configuration
    std::wstring enforcement_mode = L"all_users"; // "all_users", "registered_only", "disabled"
    bool allow_fallback = true;

    // Smart login flow controls
    bool show_otp_field = true;         // Whether to show OTP input field
    bool seamless_auth = false;         // Skip OTP field entirely
    std::wstring primary_method_type;   // Type of user's primary method
    std::wstring touch_policy = L"NEVER";  // YubiKey touch policy: "NEVER" or "ALWAYS"

    // Offline authentication settings
    bool offline_enabled = false;       // Whether offline cache is enabled
    bool local_secret_allowed = false;  // Whether local secret storage is allowed

    // Enrollment and account state
    bool require_setup = false;         // must enroll a second factor before the sign-in completes
    bool can_enroll = false;            // enrolling at this workstation is allowed now
    bool can_skip_setup = true;         // the user may put the enrollment off this time
    bool is_locked = false;             // locked out or disabled

    // The server answered (IsServerAnswer). Rules for an unreachable server apply only when false.
    bool reached_server = false;

    // Microsoft can ask the account for its MFA (StartMicrosoftMfa)
    bool microsoft_mfa = false;

    // LAPS-managed account: ask who is signing in, and for a code of their second factor
    bool technician_required = false;

    // When the account's policy asks, at the computer and over Remote Desktop
    SecondFactorSession::Policy policy;
};

// Machine registration request
struct MachineRegistrationRequest {
    std::wstring enrollment_token;  // from the installer (ENROLLMENT_TOKEN); required by the server
    std::wstring machine_guid;
    std::wstring hostname;
    std::wstring ip_address;
    std::wstring os_version;
    std::wstring credential_provider_version;
    bool tpm_available = false;
};

// Machine registration response
struct MachineRegistrationResponse {
    bool success = false;
    std::wstring message;
    std::wstring machine_id;
    std::wstring client_secret;
    std::wstring error;
    // The server does not know this machine's credential: it was removed in the
    // console or registered again. False for a blocked machine, a disabled
    // organization, and every error in between.
    bool unknown_machine = false;
    
    // Server configuration
    struct {
        std::wstring twofa_enforcement = L"all_users";
        int offline_cache_hours = 72;
        int max_otp_attempts = 3;
        int lockout_duration_minutes = 30;
        // Whether any account is asked for a second factor here
        bool computer_sign_in = true;
        bool rdp_sign_in = true;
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
    // Reports what this machine is and which client it runs, and returns the
    // server's policy. The enrollment token of the request is not used.
    // Sets config.unknown_machine when the credential is no longer valid.
    bool SendHeartbeat(const MachineRegistrationRequest& machine, MachineRegistrationResponse& config);
    
    // Has Microsoft ask the user of the account for the second factor, and
    // tells how that goes; otpCode answers status "code".
    MicrosoftMfaResponse StartMicrosoftMfa(const AccountIdentity& account);
    MicrosoftMfaResponse ContinueMicrosoftMfa(const std::wstring& transactionId, const std::wstring& otpCode);

    // User status check
    bool CheckUserStatus(const UserStatusRequest& request, UserStatusResponse& response);
    
    // TOTP Registration methods
    bool RegisterTOTP(const TOTPRegistrationRequest& request, TOTPRegistrationResponse& response);
    bool VerifyTOTP(const TOTPVerificationRequest& request, TOTPRegistrationResponse& response);
    
    // YubiKey OATH Registration methods
    bool RegisterYubiKeyOATH(const YubiKeyOATHRegistrationRequest& request, TOTPRegistrationResponse& response);
    bool VerifyYubiKeyOATH(const TOTPVerificationRequest& request, TOTPRegistrationResponse& response);
    
    // YubiKey OTP methods (different from OATH)
    bool SetupYubiKeyOTP(const YubiKeyOTPSetupRequest& request, YubiKeyOTPSetupResponse& response);
    
    // QR Code helpers
    HBITMAP CreateQRCodeBitmap(const std::wstring& base64Data);

    // Health check
    bool CheckServerHealth();
    
    // Configuration management
    bool FetchServerConfig(MachineRegistrationResponse& config);

    // Reports a used recovery code and fetches a new one when the server has
    // one (see RecoveryCode.h). Returns whether the server answered.
    bool SyncRecoveryCode();

    // Whether the last request was answered by the server (IsServerAnswer)
    bool ServerAnswered() const { return serverAnswered_; }
    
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
    MicrosoftMfaResponse SendMicrosoftMfa(const wchar_t* path, const std::wstring& json);
    bool ParseAuthResponse(const std::wstring& jsonResponse, AuthResponse& response);
    bool ParseMachineResponse(const std::wstring& jsonResponse, MachineRegistrationResponse& response);
    bool ParseTOTPResponse(const std::wstring& jsonResponse, TOTPRegistrationResponse& response);
    bool ParseYubiKeyOTPResponse(const std::wstring& jsonResponse, YubiKeyOTPSetupResponse& response);
    bool ParseUserStatusResponse(const std::wstring& jsonResponse, UserStatusResponse& response);
    void ParseServerConfig(const std::wstring& jsonResponse, size_t configStart, MachineRegistrationResponse& response);
    
    // Utility methods
    std::wstring UrlEncode(const std::wstring& value);
    std::wstring EscapeJsonString(const std::wstring& str);
    std::wstring AccountJson(const AccountIdentity& account);
    std::wstring GetMachineGuid();
    void LogNetworkRequest(const std::wstring& method, const std::wstring& path, const std::wstring& status);
    bool LearnServerTime(HINTERNET hRequest);

    // Member variables
    HINTERNET hSession_ = nullptr;
    HINTERNET hConnect_ = nullptr;
    std::wstring serverHost_ = L"localhost";
    INTERNET_PORT serverPort_ = 8080;
    std::wstring serverPath_ = L"/api/v1";
    DWORD timeoutMs_ = 30000; // 30 seconds
    bool initialized_ = false;
    bool useHttps_ = false;
    DWORD lastStatusCode_ = 0; // HTTP status of the last request, 0 without an answer
    bool serverAnswered_ = false; // the last request's answer came from the server (IsServerAnswer)
    long long loggedClockOffset_ = 0; // the clock difference that was last written to the log
};