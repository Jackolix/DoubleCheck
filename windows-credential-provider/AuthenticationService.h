//
// AuthenticationService.h - Enhanced client-side authentication service
//

#pragma once

#include <windows.h>
#include <string>
#include <memory>
#include <vector>
#include "SecretStorage.h"
#include "NetworkService.h"
#include "OfflineCacheManager.h"

enum class AuthenticationResult
{
    Success,
    SuccessOffline,
    UserNotRegistered,
    InvalidOTP,
    AccountLocked,
    NetworkError,
    ServerError,
    InternalError,
    TwoFactorRequired,
    SetupRequired
};

struct UserStatus
{
    bool userExists;
    bool twoFAEnabled;
    bool hasRegisteredMethod;
    bool requireSetup;
    bool isLocked;
    time_t lockedUntil;
    std::vector<std::string> availableMethods;
};

struct TOTPSetupResult
{
    bool success;
    std::string methodId;
    std::string secret;
    std::string qrCodeData;
    std::string qrCodeUri;
    std::vector<std::string> backupCodes;
    std::string setupToken;
    time_t expiresAt;
    std::string errorCode;
    std::string message;
};

struct AuthResponse
{
    bool success;
    std::string userId;
    std::string message;
    std::string errorCode;
    int remainingAttempts;
    int lockoutSeconds;
    time_t lockedUntil;
    std::vector<std::string> offlineCodes;
    int cacheDurationHours;
};

class AuthenticationService
{
public:
    AuthenticationService();
    ~AuthenticationService();

    // Main authentication flow
    AuthenticationResult AuthenticateUser(const std::string& username, const std::string& domain, const std::string& otpCode);
    
    // User status checking
    UserStatus CheckUserStatus(const std::string& username, const std::string& domain);
    
    // 2FA setup flow
    TOTPSetupResult SetupTOTP(const std::string& username, const std::string& domain, const std::string& deviceName);
    bool VerifyTOTPSetup(const std::string& setupToken, const std::string& verificationCode, const std::string& methodId);
    
    // Offline validation
    bool ValidateOfflineOTP(const std::string& username, const std::string& domain, const std::string& otpCode);
    bool HasOfflineCache(const std::string& username, const std::string& domain);

    // Offline cache fetching (synchronous, fast timeout)
    bool TryFetchOfflineCodesWithTimeout(const std::string& username, const std::string& domain, int timeoutSeconds);

    // Configuration and status
    bool IsServerReachable();
    bool Is2FAEnabled();
    bool ShouldDeactivate2FA();
    
    // Machine authentication
    bool IsClientAuthenticated();
    bool AuthenticateClient();
    
    // Error handling
    std::string GetLastError() const { return _lastError; }
    std::string GetLastAuthError() const { return _lastAuthError; }

private:
    // Internal authentication methods
    AuthenticationResult ValidateOTPWithServer(const std::string& username, const std::string& domain, const std::string& otpCode);
    AuthenticationResult ValidateOTPOffline(const std::string& username, const std::string& domain, const std::string& otpCode);
    
    // Request builders
    std::string BuildUserStatusRequest(const std::string& username, const std::string& domain);
    std::string BuildTOTPSetupRequest(const std::string& username, const std::string& domain, const std::string& deviceName);
    std::string BuildTOTPVerifyRequest(const std::string& setupToken, const std::string& verificationCode, const std::string& methodId);
    std::string BuildOTPValidationRequest(const std::string& username, const std::string& domain, const std::string& otpCode);
    
    // Response parsers
    bool ParseUserStatusResponse(const std::string& response, UserStatus& status);
    bool ParseTOTPSetupResponse(const std::string& response, TOTPSetupResult& result);
    bool ParseOTPValidationResponse(const std::string& response, AuthResponse& authResponse);
    
    // Offline cache management
    void StoreOfflineCache(const std::vector<std::string>& codes, const std::string& username, const std::string& domain);
    std::vector<std::string> GetOfflineCache(const std::string& username, const std::string& domain);
    void MarkOfflineCodeUsed(const std::string& username, const std::string& domain, const std::string& code);
    void CleanupExpiredOfflineCache();
    
    // Utility methods
    std::string GetUserCacheKey(const std::string& username, const std::string& domain);
    bool IsValidOTP(const std::string& otp);
    std::string HashOTP(const std::string& otp);
    
    // Logging and error handling
    void LogAuthenticationAttempt(const std::string& username, const std::string& domain, AuthenticationResult result, const std::string& method);
    void LogError(const std::string& operation, const std::string& error);

    // Instance variables
    std::unique_ptr<SecretStorage> _secretStorage;
    std::unique_ptr<NetworkService> _networkService;
    std::unique_ptr<OfflineCacheManager> _offlineCacheManager;
    std::string _lastError;
    std::string _lastAuthError;
    
    // Configuration
    bool _serverReachable;
    time_t _lastServerCheck;
    
    // Constants
    static const std::string ENDPOINT_USER_STATUS;
    static const std::string ENDPOINT_SETUP_TOTP;
    static const std::string ENDPOINT_VERIFY_TOTP;
    static const std::string ENDPOINT_VALIDATE_OTP;
    static const std::string ENDPOINT_FETCH_OFFLINE_CACHE;
    static const int SERVER_CHECK_INTERVAL;
    static const int MAX_OTP_LENGTH;
    static const int MIN_OTP_LENGTH;
};