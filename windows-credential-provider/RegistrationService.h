//
// RegistrationService.h - Client-side machine registration service
//

#pragma once

#include <windows.h>
#include <string>
#include <memory>
#include "SecretStorage.h"
#include "NetworkService.h"

enum class RegistrationResult
{
    Success,
    AlreadyRegistered,
    NetworkError,
    ServerError,
    Disabled,
    InvalidToken,
    InvalidResponse,
    InternalError
};

enum class RegistrationMode
{
    Automatic,
    DeployToken,
    ManualToken,
    Disabled
};

struct RegistrationResponse
{
    bool success;
    std::string clientSecret;
    std::string machineId;
    std::string errorCode;
    std::string message;
    std::string serverConfig;
    int tokenRemainingUses;
    time_t secretExpiresAt;
};

class RegistrationService
{
public:
    RegistrationService();
    ~RegistrationService();

    // Main registration methods
    RegistrationResult PerformRegistration();
    bool IsRegistered();
    
    // Configuration methods
    RegistrationMode GetConfiguredRegistrationMode();
    std::string GetDeployToken();
    std::string GetManualToken();
    
    // Status methods
    bool CanReachServer();
    std::string GetMachineGUID();
    std::string GetHostname();
    
    // Error handling
    std::string GetLastError() const { return _lastError; }
    std::string GetLastRegistrationError() const { return _lastRegistrationError; }

private:
    // Registration implementations
    RegistrationResult RegisterAutomatic();
    RegistrationResult RegisterWithDeployToken(const std::string& token);
    RegistrationResult RegisterWithManualToken(const std::string& token);
    
    // Helper methods
    bool ValidateServerResponse(const std::string& response, RegistrationResponse& parsed);
    std::string BuildRegistrationRequest();
    std::string BuildDeployTokenRequest(const std::string& token);
    std::string BuildManualTokenRequest(const std::string& token);
    
    bool SaveRegistrationResult(const RegistrationResponse& response);
    std::string GetOSVersion();
    std::string GetCredentialProviderVersion();
    
    // Configuration helpers
    RegistrationMode ParseRegistrationMode(const std::string& modeStr);
    std::string GetConfigValue(const std::string& key, const std::string& defaultValue = "");
    
    // Logging
    void LogRegistrationAttempt(const std::string& method, RegistrationResult result);
    void LogError(const std::string& operation, const std::string& error);

    // Instance variables
    std::unique_ptr<SecretStorage> _secretStorage;
    std::unique_ptr<NetworkService> _networkService;
    std::string _lastError;
    std::string _lastRegistrationError;
    
    // Constants
    static const std::string ENDPOINT_AUTO_REGISTER;
    static const std::string ENDPOINT_DEPLOY_TOKEN_REGISTER;
    static const std::string ENDPOINT_MANUAL_TOKEN_REGISTER;
    static const std::string CONFIG_REGISTRATION_MODE;
    static const std::string CONFIG_DEPLOY_TOKEN;
    static const std::string CONFIG_MANUAL_TOKEN;
    static const std::string CREDENTIAL_PROVIDER_VERSION;
};