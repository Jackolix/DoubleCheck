//
// RegistrationService.cpp - Client-side machine registration service
//

#include "RegistrationService.h"
#include "ApplicationLogger.h"
#include "ConfigService.h"
#include <sstream>
#include <iomanip>
#include <regex>

// Constants
const std::string RegistrationService::ENDPOINT_AUTO_REGISTER = "/api/v1/machines/register/auto";
const std::string RegistrationService::ENDPOINT_DEPLOY_TOKEN_REGISTER = "/api/v1/machines/register/deploy-token";
const std::string RegistrationService::ENDPOINT_MANUAL_TOKEN_REGISTER = "/api/v1/machines/register/manual-token";
const std::string RegistrationService::CONFIG_REGISTRATION_MODE = "registration_mode";
const std::string RegistrationService::CONFIG_DEPLOY_TOKEN = "deploy_token";
const std::string RegistrationService::CONFIG_MANUAL_TOKEN = "manual_token";
const std::string RegistrationService::CREDENTIAL_PROVIDER_VERSION = "1.0.0";

RegistrationService::RegistrationService()
{
    _secretStorage = std::make_unique<SecretStorage>();
    _networkService = std::make_unique<NetworkService>();
    
    ApplicationLogger::GetInstance().LogInfo(L"RegistrationService initialized", L"RegistrationService");
}

RegistrationService::~RegistrationService()
{
    ApplicationLogger::LogInfo(L"RegistrationService destroyed");
}

RegistrationResult RegistrationService::PerformRegistration()
{
    ApplicationLogger::LogInfo(L"Starting machine registration process");
    
    // Check if already registered
    if (IsRegistered())
    {
        ApplicationLogger::LogInfo(L"Machine is already registered");
        return RegistrationResult::AlreadyRegistered;
    }
    
    // Get registration mode
    RegistrationMode mode = GetConfiguredRegistrationMode();
    
    RegistrationResult result;
    switch (mode)
    {
        case RegistrationMode::Automatic:
            ApplicationLogger::LogInfo(L"Attempting automatic registration");
            result = RegisterAutomatic();
            break;
            
        case RegistrationMode::DeployToken:
        {
            std::string token = GetDeployToken();
            if (token.empty())
            {
                _lastError = "Deploy token not configured";
                ApplicationLogger::LogError(L"Deploy token registration requested but no token configured");
                return RegistrationResult::InvalidToken;
            }
            ApplicationLogger::LogInfo(L"Attempting deploy token registration");
            result = RegisterWithDeployToken(token);
            break;
        }
        
        case RegistrationMode::ManualToken:
        {
            std::string token = GetManualToken();
            if (token.empty())
            {
                _lastError = "Manual token not configured";
                ApplicationLogger::LogError(L"Manual token registration requested but no token configured");
                return RegistrationResult::InvalidToken;
            }
            ApplicationLogger::LogInfo(L"Attempting manual token registration");
            result = RegisterWithManualToken(token);
            break;
        }
        
        case RegistrationMode::Disabled:
            _lastError = "Machine registration is disabled";
            ApplicationLogger::LogWarning(L"Machine registration is disabled");
            return RegistrationResult::Disabled;
            
        default:
            _lastError = "Unknown registration mode";
            ApplicationLogger::LogError(L"Unknown registration mode encountered");
            return RegistrationResult::InternalError;
    }
    
    LogRegistrationAttempt("", result);
    return result;
}

bool RegistrationService::IsRegistered()
{
    return _secretStorage->HasSecret() && _secretStorage->IsRegistered();
}

RegistrationMode RegistrationService::GetConfiguredRegistrationMode()
{
    std::string modeStr = GetConfigValue(CONFIG_REGISTRATION_MODE, "automatic");
    return ParseRegistrationMode(modeStr);
}

std::string RegistrationService::GetDeployToken()
{
    return GetConfigValue(CONFIG_DEPLOY_TOKEN);
}

std::string RegistrationService::GetManualToken()
{
    return GetConfigValue(CONFIG_MANUAL_TOKEN);
}

bool RegistrationService::CanReachServer()
{
    return _networkService->IsServerReachable();
}

std::string RegistrationService::GetMachineGUID()
{
    return _secretStorage->GetMachineId();
}

std::string RegistrationService::GetHostname()
{
    return _secretStorage->GetHostname();
}

// Private methods

RegistrationResult RegistrationService::RegisterAutomatic()
{
    if (!CanReachServer())
    {
        _lastError = "Cannot reach registration server";
        return RegistrationResult::NetworkError;
    }
    
    std::string requestBody = BuildRegistrationRequest();
    std::string response;
    
    bool success = _networkService->SendPostRequest(ENDPOINT_AUTO_REGISTER, requestBody, response);
    if (!success)
    {
        _lastError = "Network request failed: " + _networkService->GetLastError();
        return RegistrationResult::NetworkError;
    }
    
    RegistrationResponse regResponse;
    if (!ValidateServerResponse(response, regResponse))
    {
        _lastError = "Invalid server response: " + _lastRegistrationError;
        return RegistrationResult::InvalidResponse;
    }
    
    if (!regResponse.success)
    {
        _lastError = regResponse.message;
        _lastRegistrationError = regResponse.errorCode;
        
        if (regResponse.errorCode == "AUTO_REGISTRATION_DISABLED")
        {
            return RegistrationResult::Disabled;
        }
        return RegistrationResult::ServerError;
    }
    
    if (!SaveRegistrationResult(regResponse))
    {
        _lastError = "Failed to save registration result";
        return RegistrationResult::InternalError;
    }
    
    ApplicationLogger::LogInfo(L"Automatic registration completed successfully");
    return RegistrationResult::Success;
}

RegistrationResult RegistrationService::RegisterWithDeployToken(const std::string& token)
{
    if (!CanReachServer())
    {
        _lastError = "Cannot reach registration server";
        return RegistrationResult::NetworkError;
    }
    
    std::string requestBody = BuildDeployTokenRequest(token);
    std::string response;
    
    bool success = _networkService->SendPostRequest(ENDPOINT_DEPLOY_TOKEN_REGISTER, requestBody, response);
    if (!success)
    {
        _lastError = "Network request failed: " + _networkService->GetLastError();
        return RegistrationResult::NetworkError;
    }
    
    RegistrationResponse regResponse;
    if (!ValidateServerResponse(response, regResponse))
    {
        _lastError = "Invalid server response: " + _lastRegistrationError;
        return RegistrationResult::InvalidResponse;
    }
    
    if (!regResponse.success)
    {
        _lastError = regResponse.message;
        _lastRegistrationError = regResponse.errorCode;
        
        if (regResponse.errorCode == "INVALID_DEPLOY_TOKEN")
        {
            return RegistrationResult::InvalidToken;
        }
        return RegistrationResult::ServerError;
    }
    
    if (!SaveRegistrationResult(regResponse))
    {
        _lastError = "Failed to save registration result";
        return RegistrationResult::InternalError;
    }
    
    ApplicationLogger::LogInfo(L"Deploy token registration completed successfully");
    return RegistrationResult::Success;
}

RegistrationResult RegistrationService::RegisterWithManualToken(const std::string& token)
{
    if (!CanReachServer())
    {
        _lastError = "Cannot reach registration server";
        return RegistrationResult::NetworkError;
    }
    
    std::string requestBody = BuildManualTokenRequest(token);
    std::string response;
    
    bool success = _networkService->SendPostRequest(ENDPOINT_MANUAL_TOKEN_REGISTER, requestBody, response);
    if (!success)
    {
        _lastError = "Network request failed: " + _networkService->GetLastError();
        return RegistrationResult::NetworkError;
    }
    
    RegistrationResponse regResponse;
    if (!ValidateServerResponse(response, regResponse))
    {
        _lastError = "Invalid server response: " + _lastRegistrationError;
        return RegistrationResult::InvalidResponse;
    }
    
    if (!regResponse.success)
    {
        _lastError = regResponse.message;
        _lastRegistrationError = regResponse.errorCode;
        
        if (regResponse.errorCode == "INVALID_MANUAL_TOKEN")
        {
            return RegistrationResult::InvalidToken;
        }
        return RegistrationResult::ServerError;
    }
    
    if (!SaveRegistrationResult(regResponse))
    {
        _lastError = "Failed to save registration result";
        return RegistrationResult::InternalError;
    }
    
    ApplicationLogger::LogInfo(L"Manual token registration completed successfully");
    return RegistrationResult::Success;
}

// Simple JSON value extractor
std::string ExtractJsonValue(const std::string& json, const std::string& key, const std::string& defaultValue = "") {
    std::string quotedKey = "\"" + key + "\"";
    size_t keyPos = json.find(quotedKey);
    if (keyPos == std::string::npos) return defaultValue;
    
    size_t colonPos = json.find(':', keyPos);
    if (colonPos == std::string::npos) return defaultValue;
    
    size_t valueStart = colonPos + 1;
    while (valueStart < json.length() && (json[valueStart] == ' ' || json[valueStart] == '\t')) {
        valueStart++;
    }
    
    if (valueStart >= json.length()) return defaultValue;
    
    size_t valueEnd;
    if (json[valueStart] == '"') {
        // String value
        valueStart++; // Skip opening quote
        valueEnd = json.find('"', valueStart);
        if (valueEnd == std::string::npos) return defaultValue;
        return json.substr(valueStart, valueEnd - valueStart);
    } else {
        // Number or boolean value
        valueEnd = json.find_first_of(",}", valueStart);
        if (valueEnd == std::string::npos) valueEnd = json.length();
        std::string value = json.substr(valueStart, valueEnd - valueStart);
        // Trim whitespace
        value.erase(0, value.find_first_not_of(" \t"));
        value.erase(value.find_last_not_of(" \t") + 1);
        return value;
    }
}

bool RegistrationService::ValidateServerResponse(const std::string& response, RegistrationResponse& parsed)
{
    try
    {
        parsed.success = (ExtractJsonValue(response, "success") == "true");
        parsed.clientSecret = ExtractJsonValue(response, "client_secret");
        parsed.machineId = ExtractJsonValue(response, "machine_id");
        parsed.errorCode = ExtractJsonValue(response, "error");
        parsed.message = ExtractJsonValue(response, "message");
        
        std::string tokenUsesStr = ExtractJsonValue(response, "token_remaining_uses", "0");
        parsed.tokenRemainingUses = std::stoi(tokenUsesStr);
        
        // For server config, just extract the whole server_config object as string
        // This is simplified - in a real implementation you'd parse it properly
        parsed.serverConfig = ExtractJsonValue(response, "server_config");
        
        // Parse expiration timestamp if present
        std::string expiresStr = ExtractJsonValue(response, "secret_expires_at");
        if (!expiresStr.empty())
        {
            // Parse ISO 8601 timestamp - simplified implementation
            parsed.secretExpiresAt = time(nullptr) + (90 * 24 * 60 * 60); // Default 90 days
        }
        else
        {
            parsed.secretExpiresAt = time(nullptr) + (90 * 24 * 60 * 60);
        }
        
        return true;
    }
    catch (const std::exception& e)
    {
        _lastRegistrationError = "JSON parse error: " + std::string(e.what());
        ApplicationLogger::LogError(L"Failed to parse registration response JSON");
        return false;
    }
}

std::string RegistrationService::BuildRegistrationRequest()
{
    std::ostringstream json;
    json << "{";
    json << "\"machine_guid\":\"" << GetMachineGUID() << "\",";
    json << "\"hostname\":\"" << GetHostname() << "\",";
    json << "\"os_version\":\"" << GetOSVersion() << "\",";
    json << "\"credential_provider_version\":\"" << CREDENTIAL_PROVIDER_VERSION << "\"";
    json << "}";
    
    return json.str();
}

std::string RegistrationService::BuildDeployTokenRequest(const std::string& token)
{
    std::ostringstream json;
    json << "{";
    json << "\"deploy_token\":\"" << token << "\",";
    json << "\"machine_guid\":\"" << GetMachineGUID() << "\",";
    json << "\"hostname\":\"" << GetHostname() << "\",";
    json << "\"os_version\":\"" << GetOSVersion() << "\",";
    json << "\"credential_provider_version\":\"" << CREDENTIAL_PROVIDER_VERSION << "\"";
    json << "}";
    
    return json.str();
}

std::string RegistrationService::BuildManualTokenRequest(const std::string& token)
{
    std::ostringstream json;
    json << "{";
    json << "\"manual_token\":\"" << token << "\",";
    json << "\"machine_guid\":\"" << GetMachineGUID() << "\",";
    json << "\"hostname\":\"" << GetHostname() << "\",";
    json << "\"os_version\":\"" << GetOSVersion() << "\",";
    json << "\"credential_provider_version\":\"" << CREDENTIAL_PROVIDER_VERSION << "\"";
    json << "}";
    
    return json.str();
}

bool RegistrationService::SaveRegistrationResult(const RegistrationResponse& response)
{
    // Store client secret
    if (!_secretStorage->StoreSecret(response.clientSecret))
    {
        ApplicationLogger::LogError(L"Failed to store client secret");
        return false;
    }
    
    // Store machine info
    if (!_secretStorage->StoreMachineInfo(response.machineId, GetHostname()))
    {
        ApplicationLogger::LogError(L"Failed to store machine info");
        return false;
    }
    
    // Store server config if provided
    if (!response.serverConfig.empty())
    {
        if (!_secretStorage->StoreServerConfig(response.serverConfig))
        {
            ApplicationLogger::LogWarning(L"Failed to store server config");
            // Non-critical, continue
        }
    }
    
    // Mark as registered
    _secretStorage->SetRegistered(true);
    
    ApplicationLogger::LogInfo(L"Registration result saved successfully");
    return true;
}

std::string RegistrationService::GetOSVersion()
{
    OSVERSIONINFOEXA osInfo = { 0 };
    osInfo.dwOSVersionInfoSize = sizeof(osInfo);
    
    // Use RtlGetVersion for accurate version info
    typedef NTSTATUS(WINAPI* RtlGetVersionPtr)(PRTL_OSVERSIONINFOW);
    HMODULE hMod = GetModuleHandleW(L"ntdll.dll");
    if (hMod)
    {
        RtlGetVersionPtr fxPtr = (RtlGetVersionPtr)GetProcAddress(hMod, "RtlGetVersion");
        if (fxPtr)
        {
            fxPtr((PRTL_OSVERSIONINFOW)&osInfo);
        }
    }
    
    std::stringstream ss;
    ss << "Windows " << osInfo.dwMajorVersion << "." << osInfo.dwMinorVersion 
       << " Build " << osInfo.dwBuildNumber;
    
    return ss.str();
}

std::string RegistrationService::GetCredentialProviderVersion()
{
    return CREDENTIAL_PROVIDER_VERSION;
}

RegistrationMode RegistrationService::ParseRegistrationMode(const std::string& modeStr)
{
    if (modeStr == "automatic" || modeStr == "auto")
        return RegistrationMode::Automatic;
    else if (modeStr == "deploy_token" || modeStr == "deploy-token")
        return RegistrationMode::DeployToken;
    else if (modeStr == "manual_token" || modeStr == "manual-token")
        return RegistrationMode::ManualToken;
    else if (modeStr == "disabled" || modeStr == "none")
        return RegistrationMode::Disabled;
    else
        return RegistrationMode::Automatic; // Default fallback
}

std::string RegistrationService::GetConfigValue(const std::string& key, const std::string& defaultValue)
{
    ConfigService configService;
    if (!configService.LoadConfig())
    {
        return defaultValue;
    }
    
    return configService.GetStringValue(key, defaultValue);
}

void RegistrationService::LogRegistrationAttempt(const std::string& method, RegistrationResult result)
{
    std::wstringstream ss;
    ss << L"Registration attempt result: ";
    
    switch (result)
    {
        case RegistrationResult::Success:
            ss << L"Success";
            break;
        case RegistrationResult::AlreadyRegistered:
            ss << L"Already Registered";
            break;
        case RegistrationResult::NetworkError:
            ss << L"Network Error";
            break;
        case RegistrationResult::ServerError:
            ss << L"Server Error";
            break;
        case RegistrationResult::Disabled:
            ss << L"Disabled";
            break;
        case RegistrationResult::InvalidToken:
            ss << L"Invalid Token";
            break;
        case RegistrationResult::InvalidResponse:
            ss << L"Invalid Response";
            break;
        case RegistrationResult::InternalError:
            ss << L"Internal Error";
            break;
    }
    
    if (result == RegistrationResult::Success)
    {
        ApplicationLogger::LogInfo(ss.str());
    }
    else
    {
        ApplicationLogger::LogError(ss.str());
    }
}

void RegistrationService::LogError(const std::string& operation, const std::string& error)
{
    std::wstringstream ss;
    ss << L"RegistrationService::" << operation.c_str() << L" error: " << error.c_str();
    ApplicationLogger::LogError(ss.str());
}