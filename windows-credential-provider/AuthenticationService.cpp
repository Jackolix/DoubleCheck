//
// AuthenticationService.cpp - Enhanced client-side authentication service
//

#include "AuthenticationService.h"
#include "ApplicationLogger.h"
#include "RegistrationService.h"
#include <nlohmann/json.hpp>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <regex>
#include <thread>
#include <chrono>

using json = nlohmann::json;

// Constants
const std::string AuthenticationService::ENDPOINT_USER_STATUS = "/api/v1/auth/user/status";
const std::string AuthenticationService::ENDPOINT_SETUP_TOTP = "/api/v1/auth/user/setup-totp";
const std::string AuthenticationService::ENDPOINT_VERIFY_TOTP = "/api/v1/auth/user/verify-totp-setup";
const std::string AuthenticationService::ENDPOINT_VALIDATE_OTP = "/api/v1/auth/validate-otp";
const std::string AuthenticationService::ENDPOINT_FETCH_OFFLINE_CACHE = "/api/v1/auth/fetch-offline-cache";
const int AuthenticationService::SERVER_CHECK_INTERVAL = 300; // 5 minutes
const int AuthenticationService::MAX_OTP_LENGTH = 8;
const int AuthenticationService::MIN_OTP_LENGTH = 6;

AuthenticationService::AuthenticationService() : _serverReachable(false), _lastServerCheck(0)
{
    _secretStorage = std::make_unique<SecretStorage>();
    _networkService = std::make_unique<NetworkService>();
    _offlineCacheManager = std::make_unique<OfflineCacheManager>();

    ApplicationLogger::LogInfo(L"AuthenticationService initialized with offline cache support");

    // Cleanup expired caches on startup
    _offlineCacheManager->CleanupExpiredCaches();
}

AuthenticationService::~AuthenticationService()
{
    ApplicationLogger::LogInfo(L"AuthenticationService destroyed");
}

AuthenticationResult AuthenticationService::AuthenticateUser(const std::string& username, const std::string& domain, const std::string& otpCode)
{
    ApplicationLogger::LogInfo(L"Starting user authentication process");
    
    // Validate OTP format
    if (!IsValidOTP(otpCode))
    {
        _lastError = "Invalid OTP format";
        LogAuthenticationAttempt(username, domain, AuthenticationResult::InvalidOTP, "format_validation");
        return AuthenticationResult::InvalidOTP;
    }
    
    // Check if client is authenticated with server
    if (!IsClientAuthenticated())
    {
        _lastError = "Client not authenticated with server";
        ApplicationLogger::LogError(L"Client not authenticated with server");
        return AuthenticationResult::InternalError;
    }
    
    // Try server validation first
    if (IsServerReachable())
    {
        AuthenticationResult result = ValidateOTPWithServer(username, domain, otpCode);
        LogAuthenticationAttempt(username, domain, result, "server");
        return result;
    }
    
    // Fall back to offline validation
    if (HasOfflineCache(username, domain))
    {
        AuthenticationResult result = ValidateOTPOffline(username, domain, otpCode);
        LogAuthenticationAttempt(username, domain, result, "offline");
        return result;
    }
    
    // No connectivity and no offline cache
    _lastError = "No server connectivity and no offline cache available";
    ApplicationLogger::LogWarning(L"Authentication failed: No connectivity and no offline cache");
    return AuthenticationResult::NetworkError;
}

UserStatus AuthenticationService::CheckUserStatus(const std::string& username, const std::string& domain)
{
    UserStatus status = { false, false, false, true, false, 0 };
    
    if (!IsClientAuthenticated())
    {
        _lastError = "Client not authenticated";
        return status;
    }
    
    if (!IsServerReachable())
    {
        _lastError = "Server not reachable";
        return status;
    }
    
    std::string requestBody = BuildUserStatusRequest(username, domain);
    std::string response;
    
    bool success = _networkService->SendAuthenticatedPostRequest(ENDPOINT_USER_STATUS, requestBody, response,
                                                                 _secretStorage->RetrieveSecret(), _secretStorage->GetMachineId());
    if (!success)
    {
        _lastError = "Failed to check user status: " + _networkService->GetLastError();
        return status;
    }
    
    if (!ParseUserStatusResponse(response, status))
    {
        _lastError = "Failed to parse user status response";
        return status;
    }
    
    return status;
}

TOTPSetupResult AuthenticationService::SetupTOTP(const std::string& username, const std::string& domain, const std::string& deviceName)
{
    TOTPSetupResult result = { false };
    
    if (!IsClientAuthenticated())
    {
        result.errorCode = "CLIENT_NOT_AUTHENTICATED";
        result.message = "Client not authenticated with server";
        return result;
    }
    
    if (!IsServerReachable())
    {
        result.errorCode = "SERVER_UNREACHABLE";
        result.message = "Cannot reach authentication server";
        return result;
    }
    
    std::string requestBody = BuildTOTPSetupRequest(username, domain, deviceName);
    std::string response;
    
    bool success = _networkService->SendAuthenticatedPostRequest(ENDPOINT_SETUP_TOTP, requestBody, response,
                                                                 _secretStorage->RetrieveSecret(), _secretStorage->GetMachineId());
    if (!success)
    {
        result.errorCode = "NETWORK_ERROR";
        result.message = "Network request failed: " + _networkService->GetLastError();
        return result;
    }
    
    if (!ParseTOTPSetupResponse(response, result))
    {
        result.errorCode = "INVALID_RESPONSE";
        result.message = "Failed to parse server response";
        return result;
    }
    
    if (result.success)
    {
        ApplicationLogger::LogInfo(L"TOTP setup initiated successfully");
    }
    
    return result;
}

bool AuthenticationService::VerifyTOTPSetup(const std::string& setupToken, const std::string& verificationCode, const std::string& methodId)
{
    if (!IsClientAuthenticated() || !IsServerReachable())
    {
        _lastError = "Client not authenticated or server unreachable";
        return false;
    }
    
    std::string requestBody = BuildTOTPVerifyRequest(setupToken, verificationCode, methodId);
    std::string response;
    
    bool success = _networkService->SendAuthenticatedPostRequest(ENDPOINT_VERIFY_TOTP, requestBody, response,
                                                                 _secretStorage->RetrieveSecret(), _secretStorage->GetMachineId());
    if (!success)
    {
        _lastError = "Network request failed: " + _networkService->GetLastError();
        return false;
    }
    
    try
    {
        json j = json::parse(response);
        bool setupSuccess = j.value("success", false);
        
        if (!setupSuccess)
        {
            _lastError = j.value("message", "TOTP verification failed");
        }
        else
        {
            ApplicationLogger::LogInfo(L"TOTP setup verification completed successfully");
        }
        
        return setupSuccess;
    }
    catch (const json::exception& e)
    {
        _lastError = "Failed to parse verification response";
        return false;
    }
}

bool AuthenticationService::ValidateOfflineOTP(const std::string& username, const std::string& domain, const std::string& otpCode)
{
    ApplicationLogger::LogInfo(L"========== OFFLINE OTP VALIDATION START ==========");
    ApplicationLogger::LogInfo(L"Validating offline OTP for user: " + std::wstring(username.begin(), username.end()));

    // Use the OfflineCacheManager for validation
    bool valid = _offlineCacheManager->ValidateOfflineOTP(username, otpCode);

    if (valid) {
        ApplicationLogger::LogInfo(L"========== OFFLINE OTP VALIDATION SUCCESS ==========");
    } else {
        ApplicationLogger::LogWarning(L"========== OFFLINE OTP VALIDATION FAILED ==========");
    }

    return valid;
}

bool AuthenticationService::HasOfflineCache(const std::string& username, const std::string& domain)
{
    ApplicationLogger::LogInfo(L"Checking if offline cache exists for user: " + std::wstring(username.begin(), username.end()));

    bool hasCache = _offlineCacheManager->HasValidCache(username);

    if (hasCache) {
        time_t expiresAt;
        if (_offlineCacheManager->GetCacheExpiration(username, expiresAt)) {
            time_t now = time(NULL);
            time_t hoursRemaining = (expiresAt - now) / 3600;
            ApplicationLogger::LogInfo(L"Offline cache found, valid for " + std::to_wstring(hoursRemaining) + L" more hours");
        }
    } else {
        ApplicationLogger::LogDebug(L"No valid offline cache found for user");
    }

    return hasCache;
}

bool AuthenticationService::IsServerReachable()
{
    time_t now = time(nullptr);
    
    // Only check server connectivity every SERVER_CHECK_INTERVAL seconds
    if (now - _lastServerCheck < SERVER_CHECK_INTERVAL)
    {
        return _serverReachable;
    }
    
    _serverReachable = _networkService->IsServerReachable();
    _lastServerCheck = now;
    
    return _serverReachable;
}

bool AuthenticationService::Is2FAEnabled()
{
    // Check if 2FA is enabled in configuration
    // For now, assume it's always enabled if client is registered
    return _secretStorage->IsRegistered();
}

bool AuthenticationService::ShouldDeactivate2FA()
{
    // Deactivate 2FA if:
    // 1. Not registered with server
    // 2. Server unreachable and no offline cache
    // 3. Configuration explicitly disables 2FA
    
    if (!_secretStorage->IsRegistered())
    {
        return true;
    }
    
    if (!IsServerReachable() && !HasOfflineCache("", ""))
    {
        // Check if offline caching is enabled in config
        // For now, assume we should deactivate if no server and no cache
        return true;
    }
    
    return false;
}

bool AuthenticationService::IsClientAuthenticated()
{
    return _secretStorage->HasSecret() && _secretStorage->IsRegistered();
}

bool AuthenticationService::AuthenticateClient()
{
    if (IsClientAuthenticated())
    {
        return true;
    }
    
    // Try to register if not authenticated
    RegistrationService registrationService;
    RegistrationResult result = registrationService.PerformRegistration();
    
    if (result == RegistrationResult::Success)
    {
        ApplicationLogger::LogInfo(L"Client registration completed successfully");
        return true;
    }
    
    _lastError = "Client registration failed: " + registrationService.GetLastError();
    ApplicationLogger::LogError(L"Client registration failed");
    return false;
}

// Private methods

AuthenticationResult AuthenticationService::ValidateOTPWithServer(const std::string& username, const std::string& domain, const std::string& otpCode)
{
    std::string requestBody = BuildOTPValidationRequest(username, domain, otpCode);
    std::string response;
    
    bool success = _networkService->SendAuthenticatedPostRequest(ENDPOINT_VALIDATE_OTP, requestBody, response,
                                                                 _secretStorage->RetrieveSecret(), _secretStorage->GetMachineId());
    if (!success)
    {
        _lastError = "Network request failed: " + _networkService->GetLastError();
        return AuthenticationResult::NetworkError;
    }
    
    AuthResponse authResponse;
    if (!ParseOTPValidationResponse(response, authResponse))
    {
        _lastError = "Failed to parse authentication response";
        return AuthenticationResult::InternalError;
    }
    
    if (!authResponse.success)
    {
        _lastAuthError = authResponse.errorCode;
        
        if (authResponse.errorCode == "INVALID_OTP")
        {
            return AuthenticationResult::InvalidOTP;
        }
        else if (authResponse.errorCode == "ACCOUNT_LOCKED")
        {
            return AuthenticationResult::AccountLocked;
        }
        else if (authResponse.errorCode == "METHOD_NOT_REGISTERED")
        {
            return AuthenticationResult::SetupRequired;
        }
        else if (authResponse.errorCode == "USER_NOT_FOUND")
        {
            return AuthenticationResult::UserNotRegistered;
        }
        
        return AuthenticationResult::ServerError;
    }
    
    // Success! Try to fetch offline codes with fast timeout (2 seconds max)
    // Backend responds instantly with ready/not-ready status
    ApplicationLogger::LogInfo(L"Server OTP validation successful - checking for offline codes...");

    bool codesFetched = TryFetchOfflineCodesWithTimeout(username, domain, 2);

    if (codesFetched) {
        ApplicationLogger::LogInfo(L"Offline codes fetched and stored successfully!");
    } else {
        ApplicationLogger::LogInfo(L"Offline codes not ready yet - will be available on next login");
    }

    return AuthenticationResult::Success;
}

AuthenticationResult AuthenticationService::ValidateOTPOffline(const std::string& username, const std::string& domain, const std::string& otpCode)
{
    if (ValidateOfflineOTP(username, domain, otpCode))
    {
        return AuthenticationResult::SuccessOffline;
    }
    
    return AuthenticationResult::InvalidOTP;
}

std::string AuthenticationService::BuildUserStatusRequest(const std::string& username, const std::string& domain)
{
    json request;
    request["username"] = username;
    request["domain"] = domain;
    return request.dump();
}

std::string AuthenticationService::BuildTOTPSetupRequest(const std::string& username, const std::string& domain, const std::string& deviceName)
{
    json request;
    request["username"] = username;
    request["domain"] = domain;
    request["device_name"] = deviceName;
    return request.dump();
}

std::string AuthenticationService::BuildTOTPVerifyRequest(const std::string& setupToken, const std::string& verificationCode, const std::string& methodId)
{
    json request;
    request["setup_token"] = setupToken;
    request["verification_code"] = verificationCode;
    request["method_id"] = methodId;
    return request.dump();
}

std::string AuthenticationService::BuildOTPValidationRequest(const std::string& username, const std::string& domain, const std::string& otpCode)
{
    json request;
    request["username"] = username;
    request["domain"] = domain;
    request["otp_code"] = otpCode;
    request["method_type"] = "totp";
    request["session_id"] = "credprov_" + std::to_string(time(nullptr));
    return request.dump();
}

bool AuthenticationService::ParseUserStatusResponse(const std::string& response, UserStatus& status)
{
    try
    {
        json j = json::parse(response);
        
        status.userExists = j.value("user_exists", false);
        status.twoFAEnabled = j.value("twofa_enabled", false);
        status.hasRegisteredMethod = j.value("has_registered_method", false);
        status.requireSetup = j.value("require_setup", true);
        status.isLocked = j.value("is_locked", false);
        
        if (j.contains("locked_until") && !j["locked_until"].is_null())
        {
            // Parse timestamp - simplified implementation
            status.lockedUntil = time(nullptr) + 1800; // Default 30 minutes if can't parse
        }
        
        if (j.contains("available_methods") && j["available_methods"].is_array())
        {
            for (const auto& method : j["available_methods"])
            {
                if (method.contains("type"))
                {
                    status.availableMethods.push_back(method["type"]);
                }
            }
        }
        
        return true;
    }
    catch (const json::exception& e)
    {
        _lastError = "JSON parse error: " + std::string(e.what());
        return false;
    }
}

bool AuthenticationService::ParseTOTPSetupResponse(const std::string& response, TOTPSetupResult& result)
{
    try
    {
        json j = json::parse(response);
        
        result.success = j.value("success", false);
        result.methodId = j.value("method_id", "");
        result.secret = j.value("secret", "");
        result.qrCodeData = j.value("qr_code_image", "");
        
        // Debug log to see what we got
        if (result.qrCodeData.empty()) {
            OutputDebugStringA("[2FA-DEBUG] qr_code_image field is empty in JSON response\n");
        } else {
            OutputDebugStringA(("[2FA-DEBUG] qr_code_image field length: " + std::to_string(result.qrCodeData.length()) + "\n").c_str());
        }
        result.qrCodeUri = j.value("qr_code_uri", "");
        result.setupToken = j.value("setup_token", "");
        result.errorCode = j.value("error", "");
        result.message = j.value("message", "");
        
        if (j.contains("backup_codes") && j["backup_codes"].is_array())
        {
            for (const auto& code : j["backup_codes"])
            {
                result.backupCodes.push_back(code);
            }
        }
        
        if (j.contains("expires_at"))
        {
            // Parse timestamp - simplified implementation
            result.expiresAt = time(nullptr) + 300; // Default 5 minutes
        }
        
        return true;
    }
    catch (const json::exception& e)
    {
        result.errorCode = "JSON_PARSE_ERROR";
        result.message = "Failed to parse server response";
        return false;
    }
}

bool AuthenticationService::ParseOTPValidationResponse(const std::string& response, AuthResponse& authResponse)
{
    ApplicationLogger::LogInfo(L"========== PARSING OTP VALIDATION RESPONSE ==========");

    try
    {
        json j = json::parse(response);

        authResponse.success = j.value("success", false);
        authResponse.userId = j.value("user_id", "");
        authResponse.message = j.value("message", "");
        authResponse.errorCode = j.value("error", "");
        authResponse.remainingAttempts = j.value("remaining_attempts", 0);
        authResponse.lockoutSeconds = j.value("lockout_in_seconds", 0);
        authResponse.cacheDurationHours = j.value("cache_duration_hours", 72);

        ApplicationLogger::LogInfo(L"Response success: " + std::wstring(authResponse.success ? L"TRUE" : L"FALSE"));
        ApplicationLogger::LogInfo(L"Cache duration hours: " + std::to_wstring(authResponse.cacheDurationHours));

        if (j.contains("locked_until") && !j["locked_until"].is_null())
        {
            // Parse timestamp - simplified implementation
            authResponse.lockedUntil = time(nullptr) + authResponse.lockoutSeconds;
        }

        if (j.contains("cache_offline_codes") && j["cache_offline_codes"].is_array())
        {
            ApplicationLogger::LogInfo(L"Found cache_offline_codes array in response");

            for (const auto& codeObj : j["cache_offline_codes"])
            {
                if (codeObj.contains("code_hash"))
                {
                    std::string codeHash = codeObj["code_hash"];
                    authResponse.offlineCodes.push_back(codeHash);
                }
            }

            ApplicationLogger::LogInfo(L"Parsed " + std::to_wstring(authResponse.offlineCodes.size()) + L" offline code hashes from server");
        }
        else
        {
            ApplicationLogger::LogWarning(L"No cache_offline_codes in server response");
        }

        ApplicationLogger::LogInfo(L"========== RESPONSE PARSING COMPLETE ==========");
        return true;
    }
    catch (const json::exception& e)
    {
        _lastError = "JSON parse error: " + std::string(e.what());
        ApplicationLogger::LogError(L"JSON parse error: " + std::wstring(e.what(), e.what() + strlen(e.what())));
        return false;
    }
}

void AuthenticationService::StoreOfflineCache(const std::vector<std::string>& codes, const std::string& username, const std::string& domain)
{
    ApplicationLogger::LogInfo(L"========== STORING OFFLINE CACHE ==========");
    ApplicationLogger::LogInfo(L"User: " + std::wstring(username.begin(), username.end()));
    ApplicationLogger::LogInfo(L"Code count: " + std::to_wstring(codes.size()));

    if (codes.empty()) {
        ApplicationLogger::LogWarning(L"No codes to cache (server may not have sent offline codes)");
        return;
    }

    // Calculate expiration time (72 hours from now)
    time_t expiresAt = time(NULL) + (72 * 3600);

    // Use OfflineCacheManager to store codes
    bool success = _offlineCacheManager->CacheOfflineCodes(username, codes, expiresAt);

    if (success) {
        ApplicationLogger::LogInfo(L"========== OFFLINE CACHE STORED SUCCESSFULLY ==========");
        ApplicationLogger::LogInfo(L"Cache expires in 72 hours");
    } else {
        ApplicationLogger::LogError(L"========== FAILED TO STORE OFFLINE CACHE ==========");
    }
}

std::vector<std::string> AuthenticationService::GetOfflineCache(const std::string& username, const std::string& domain)
{
    std::vector<std::string> codes;
    std::string cacheData = _secretStorage->GetOfflineCache();
    
    if (cacheData.empty())
    {
        return codes;
    }
    
    try
    {
        json j = json::parse(cacheData);
        
        // Check if cache is for the correct user
        if (j.value("username", "") == username && j.value("domain", "") == domain)
        {
            if (j.contains("codes") && j["codes"].is_array())
            {
                for (const auto& code : j["codes"])
                {
                    codes.push_back(code);
                }
            }
        }
    }
    catch (const json::exception& e)
    {
        ApplicationLogger::LogError(L"Failed to parse offline cache");
    }
    
    return codes;
}

void AuthenticationService::MarkOfflineCodeUsed(const std::string& username, const std::string& domain, const std::string& code)
{
    std::vector<std::string> codes = GetOfflineCache(username, domain);
    
    // Remove the used code
    codes.erase(std::remove(codes.begin(), codes.end(), code), codes.end());
    
    // Store updated cache
    StoreOfflineCache(codes, username, domain);
}

void AuthenticationService::CleanupExpiredOfflineCache()
{
    // This would check timestamps and remove expired cache entries
    // For now, just clear the cache if it's older than the configured duration
    std::string cacheData = _secretStorage->GetOfflineCache();
    
    if (!cacheData.empty())
    {
        try
        {
            json j = json::parse(cacheData);
            time_t cacheTimestamp = j.value("timestamp", 0);
            time_t now = time(nullptr);
            
            // Default cache duration: 72 hours
            if (now - cacheTimestamp > (72 * 60 * 60))
            {
                _secretStorage->ClearOfflineCache();
                ApplicationLogger::LogInfo(L"Expired offline cache cleared");
            }
        }
        catch (const json::exception& e)
        {
            // Clear invalid cache
            _secretStorage->ClearOfflineCache();
        }
    }
}

bool AuthenticationService::TryFetchOfflineCodesWithTimeout(
    const std::string& username,
    const std::string& domain,
    int timeoutSeconds)
{
    ApplicationLogger& logger = ApplicationLogger::GetInstance();
    std::wstring wUsername(username.begin(), username.end());

    logger.LogDebug(L"Attempting to fetch offline codes (timeout: " + std::to_wstring(timeoutSeconds) + L"s)...", L"AuthenticationService");

    // Build request
    json request;
    request["username"] = username;
    request["domain"] = domain;
    std::string requestBody = request.dump();

    // Make ONE request with timeout
    // Backend responds instantly with ready=true/false
    std::string response;
    bool success = _networkService->SendAuthenticatedPostRequest(
        ENDPOINT_FETCH_OFFLINE_CACHE,
        requestBody,
        response,
        _secretStorage->RetrieveSecret(),
        _secretStorage->GetMachineId()
    );

    if (!success)
    {
        logger.LogWarning(L"Network request failed: " +
                         std::wstring(_networkService->GetLastError().begin(), _networkService->GetLastError().end()),
                         L"AuthenticationService");
        return false;
    }

    // Parse response
    try
    {
        json j = json::parse(response);

        bool ready = j.value("ready", false);
        std::string message = j.value("message", "");

        if (!ready)
        {
            // Codes not ready yet - backend is still generating
            std::wstring wMessage(message.begin(), message.end());
            logger.LogDebug(L"Backend response: " + wMessage, L"AuthenticationService");
            return false;
        }

        // Codes are ready! Extract and store them
        logger.LogInfo(L"Offline codes are ready! Storing locally...", L"AuthenticationService");

        if (!j.contains("cache_offline_codes") || !j["cache_offline_codes"].is_array())
        {
            logger.LogWarning(L"Response marked as ready but no codes found", L"AuthenticationService");
            return false;
        }

        std::vector<std::string> codeHashes;
        for (const auto& code : j["cache_offline_codes"])
        {
            if (code.contains("code_hash"))
            {
                codeHashes.push_back(code["code_hash"]);
            }
        }

        if (codeHashes.empty())
        {
            logger.LogWarning(L"No code hashes found in response", L"AuthenticationService");
            return false;
        }

        int cacheDurationHours = j.value("cache_duration_hours", 24);
        time_t expiresAt = time(NULL) + (cacheDurationHours * 3600);

        logger.LogInfo(L"Received " + std::to_wstring(codeHashes.size()) +
                      L" offline codes, storing locally", L"AuthenticationService");

        // Store codes using OfflineCacheManager
        bool storeSuccess = _offlineCacheManager->CacheOfflineCodes(username, codeHashes, expiresAt);

        if (storeSuccess)
        {
            logger.LogInfo(L"Offline codes stored successfully - " + std::to_wstring(codeHashes.size()) +
                          L" codes available for " + std::to_wstring(cacheDurationHours) + L" hours",
                          L"AuthenticationService");
            return true;
        }
        else
        {
            logger.LogError(L"Failed to store offline codes locally", L"AuthenticationService");
            return false;
        }
    }
    catch (const json::exception& e)
    {
        std::string error = e.what();
        logger.LogError(L"JSON parse error: " + std::wstring(error.begin(), error.end()), L"AuthenticationService");
        return false;
    }
}

std::string AuthenticationService::GetUserCacheKey(const std::string& username, const std::string& domain)
{
    return username + "@" + domain;
}

bool AuthenticationService::IsValidOTP(const std::string& otp)
{
    // Check length
    if (otp.length() < MIN_OTP_LENGTH || otp.length() > MAX_OTP_LENGTH)
    {
        return false;
    }
    
    // Check if all characters are digits
    return std::all_of(otp.begin(), otp.end(), ::isdigit);
}

std::string AuthenticationService::HashOTP(const std::string& otp)
{
    // Simple hash implementation - in production, use a proper crypto library
    std::hash<std::string> hasher;
    size_t hashValue = hasher(otp);
    
    std::stringstream ss;
    ss << std::hex << hashValue;
    return ss.str();
}

void AuthenticationService::LogAuthenticationAttempt(const std::string& username, const std::string& domain, AuthenticationResult result, const std::string& method)
{
    std::wstringstream ss;
    ss << L"Authentication attempt for " << username.c_str() << L"@" << domain.c_str() 
       << L" using " << method.c_str() << L" method: ";
    
    switch (result)
    {
        case AuthenticationResult::Success:
            ss << L"Success";
            ApplicationLogger::LogInfo(ss.str());
            break;
        case AuthenticationResult::SuccessOffline:
            ss << L"Success (Offline)";
            ApplicationLogger::LogInfo(ss.str());
            break;
        case AuthenticationResult::InvalidOTP:
            ss << L"Invalid OTP";
            ApplicationLogger::LogWarning(ss.str());
            break;
        case AuthenticationResult::AccountLocked:
            ss << L"Account Locked";
            ApplicationLogger::LogWarning(ss.str());
            break;
        default:
            ss << L"Failed";
            ApplicationLogger::LogError(ss.str());
            break;
    }
}

void AuthenticationService::LogError(const std::string& operation, const std::string& error)
{
    std::wstringstream ss;
    ss << L"AuthenticationService::" << operation.c_str() << L" error: " << error.c_str();
    ApplicationLogger::LogError(ss.str());
}