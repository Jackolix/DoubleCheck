//
// ConfigService.cpp - Configuration management implementation
//

#include "ConfigService.h"
#include "ApplicationLogger.h"
#include "NetworkService.h"
#include <shlobj.h>
#include <comutil.h>
#include <objbase.h>
#include <iomanip>
#include <algorithm>
#include <sstream>
#include <fstream>
#include <vector>
#include <wtsapi32.h>

#pragma comment(lib, "wtsapi32.lib")


ConfigService& ConfigService::GetInstance() {
    static ConfigService instance;
    return instance;
}

bool ConfigService::Initialize() {
    if (initialized_) return true;

    // Set registry key path
    registryKeyPath_ = GetRegistryKeyPath();

    // Try to load existing config from registry first, create default if not found
    if (!LoadFromRegistry()) {
        CreateDefaultConfig();
        SaveToRegistry();
    }
    
    // Initialize application logger
    ApplicationLogger& appLogger = ApplicationLogger::GetInstance();
    appLogger.Initialize();
    
    // Generate a unique machine GUID if none exists or if it's the old hardcoded one
    if (config_.machine.guid.empty() || config_.machine.guid == L"test-machine-123") {
        // Generate a unique GUID using Windows API
        GUID guid;
        if (CoCreateGuid(&guid) == S_OK) {
            WCHAR guidString[64];
            swprintf_s(guidString, 64, L"%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                guid.Data1, guid.Data2, guid.Data3,
                guid.Data4[0], guid.Data4[1], guid.Data4[2], guid.Data4[3],
                guid.Data4[4], guid.Data4[5], guid.Data4[6], guid.Data4[7]);
            config_.machine.guid = guidString;
        } else {
            // Fallback to timestamp-based ID
            config_.machine.guid = L"machine-" + std::to_wstring(GetTickCount64());
        }
        appLogger.LogInfo(L"Generated new unique machine GUID", L"ConfigService");
        SaveToRegistry(); // Save the new GUID
    }
    
    initialized_ = true;
    
    // Try to fetch network configuration first, fallback to local if failed
    if (!TryLoadNetworkConfig()) {
        appLogger.LogInfo(L"Using local registry configuration (network config unavailable)", L"ConfigService");
    } else {
        appLogger.LogInfo(L"Network configuration loaded successfully", L"ConfigService");
    }
    
    appLogger.LogInfo(L"ConfigService initialized successfully", L"ConfigService");
    
    return true;
}

const TwoFAConfig& ConfigService::GetConfig() const {
    return config_;
}

bool ConfigService::SaveConfig() {
    return SaveToRegistry();
}

bool ConfigService::ReloadConfig() {
    return LoadFromRegistry();
}

bool ConfigService::Is2FARequired(const std::wstring& username, const std::wstring& domain) const {
    UNREFERENCED_PARAMETER(username);
    UNREFERENCED_PARAMETER(domain);
    
    ApplicationLogger& appLogger = ApplicationLogger::GetInstance();
    appLogger.LogDebug(L"Checking if 2FA is required for user: " + username, L"ConfigService");
    
    if (!config_.twofa.enabled) {
        appLogger.LogInfo(L"2FA is globally disabled", L"ConfigService");
        return false;
    }

    // Check if this is an RDP session and if RDP 2FA is required
    if (IsRDPSession() && !config_.twofa.require_for_rdp) {
        appLogger.LogInfo(L"RDP session detected but 2FA not required for RDP", L"ConfigService");
        OutputDebugStringW(L"[2FA-DEBUG] RDP session detected but 2FA not required for RDP\n");
        return false;
    }

    // For local testing, always require 2FA if enabled
    // In production, this would check enforcement_mode and user registration status
    appLogger.LogInfo(L"2FA is required", L"ConfigService");
    return true;
}


std::wstring ConfigService::GetRegistryKeyPath() const {
    return L"SOFTWARE\\DoubleCheck\\2FA";
}

bool ConfigService::LoadFromRegistry() {
    ApplicationLogger& appLogger = ApplicationLogger::GetInstance();
    appLogger.LogInfo(L"Loading configuration from registry", L"ConfigService");
    
    HKEY hKey;
    appLogger.LogDebug(L"Attempting to open registry key: HKLM\\" + registryKeyPath_, L"ConfigService");
    LONG result = RegOpenKeyExW(HKEY_LOCAL_MACHINE, registryKeyPath_.c_str(), 0, KEY_READ, &hKey);
    
    // If failed, try with 32-bit registry view (WOW64 redirection)
    if (result != ERROR_SUCCESS) {
        appLogger.LogDebug(L"Trying 32-bit registry view (KEY_WOW64_32KEY)", L"ConfigService");
        result = RegOpenKeyExW(HKEY_LOCAL_MACHINE, registryKeyPath_.c_str(), 0, KEY_READ | KEY_WOW64_32KEY, &hKey);
        if (result == ERROR_SUCCESS) {
            appLogger.LogInfo(L"Registry key opened successfully using 32-bit view", L"ConfigService");
            OutputDebugStringW(L"[2FA-DEBUG] Registry key opened using 32-bit view\n");
        }
    }
    if (result != ERROR_SUCCESS) {
        std::wstring errorMsg = L"Failed to open registry key for reading configuration. Error: " + std::to_wstring(result);
        appLogger.LogWarning(errorMsg, L"ConfigService");
        OutputDebugStringW((L"[2FA-DEBUG] " + errorMsg + L"\n").c_str());
        return false;
    }
    appLogger.LogDebug(L"Registry key opened successfully", L"ConfigService");

    // Load server settings - only use hardcoded default if no registry value exists
    appLogger.LogDebug(L"Reading ServerEndpoint from registry", L"ConfigService");
    if (!ReadRegistryValue(hKey, L"ServerEndpoint", config_.server.endpoint, L"")) {
        // Registry value doesn't exist, check if we should use localhost or error
        config_.server.endpoint = L"http://localhost:8080/api/v1";
        appLogger.LogWarning(L"No ServerEndpoint in registry, using localhost default", L"ConfigService");
        OutputDebugStringW(L"[2FA-DEBUG] ServerEndpoint not found in registry - using localhost fallback\n");
    } else {
        std::wstring debugMsg = L"Successfully read ServerEndpoint from registry: " + config_.server.endpoint;
        appLogger.LogInfo(debugMsg, L"ConfigService");
        OutputDebugStringW((L"[2FA-DEBUG] " + debugMsg + L"\n").c_str());
    }

    // Load 2FA settings
    ReadRegistryValue(hKey, L"TwoFAEnabled", config_.twofa.enabled, true);
    ReadRegistryValue(hKey, L"TwoFAEnforcementMode", config_.twofa.enforcement_mode, L"all_users");
    ReadRegistryValue(hKey, L"TwoFARequireForRdp", config_.twofa.require_for_rdp, true);
    ReadRegistryValue(hKey, L"ServerAsksAtComputer", config_.twofa.asks_at_computer, true);
    ReadRegistryValue(hKey, L"ServerAsksOverRdp", config_.twofa.asks_over_rdp, true);

    // Load offline settings
    ReadRegistryValue(hKey, L"OfflineEnabled", config_.offline.enabled, true);
    ReadRegistryValue(hKey, L"OfflineCacheDurationHours", config_.offline.cache_duration_hours, 72);
    ReadRegistryValue(hKey, L"OfflineMaxCachedCodes", config_.offline.max_cached_codes, 50);

    // Load logging settings
    ReadRegistryValue(hKey, L"LoggingLevel", config_.logging.level, L"info");
    ReadRegistryValue(hKey, L"LoggingLocalFile", config_.logging.local_file, L"C:\\ProgramData\\DoubleCheck\\logs\\credprov.log");
    ReadRegistryValue(hKey, L"LoggingSendToServer", config_.logging.send_to_server, false);
    ReadRegistryValue(hKey, L"LoggingBufferSize", config_.logging.buffer_size, 100);


    // Load machine settings
    ReadRegistryValue(hKey, L"MachineGuid", config_.machine.guid, L"");
    ReadRegistryValue(hKey, L"MachineHostname", config_.machine.hostname, L"");
    ReadRegistryValue(hKey, L"MachineClientSecret", config_.machine.client_secret, L"");
    ReadRegistryValue(hKey, L"EnrollmentToken", config_.machine.enrollment_token, L"");

    // Load security settings
    ReadRegistryValue(hKey, L"SecurityMaxFailedAttempts", config_.security.max_failed_attempts, 3);
    ReadRegistryValue(hKey, L"SecurityLockoutDurationMinutes", config_.security.lockout_duration_minutes, 30);

    RegCloseKey(hKey);
    appLogger.LogInfo(L"Configuration loaded successfully from registry", L"ConfigService");
    return true;
}

bool ConfigService::SaveToRegistry() {
    HKEY hKey;
    LONG result = RegCreateKeyExW(HKEY_LOCAL_MACHINE, registryKeyPath_.c_str(), 0, NULL, 0, KEY_WRITE, NULL, &hKey, NULL);
    if (result != ERROR_SUCCESS) {
        return false;
    }

    // Save server settings
    WriteRegistryValue(hKey, L"ServerEndpoint", config_.server.endpoint);

    // Save 2FA settings
    WriteRegistryValue(hKey, L"TwoFAEnabled", config_.twofa.enabled);
    WriteRegistryValue(hKey, L"TwoFAEnforcementMode", config_.twofa.enforcement_mode);
    WriteRegistryValue(hKey, L"TwoFARequireForRdp", config_.twofa.require_for_rdp);
    WriteRegistryValue(hKey, L"ServerAsksAtComputer", config_.twofa.asks_at_computer);
    WriteRegistryValue(hKey, L"ServerAsksOverRdp", config_.twofa.asks_over_rdp);

    // Save offline settings
    WriteRegistryValue(hKey, L"OfflineEnabled", config_.offline.enabled);
    WriteRegistryValue(hKey, L"OfflineCacheDurationHours", config_.offline.cache_duration_hours);
    WriteRegistryValue(hKey, L"OfflineMaxCachedCodes", config_.offline.max_cached_codes);

    // Save logging settings
    WriteRegistryValue(hKey, L"LoggingLevel", config_.logging.level);
    WriteRegistryValue(hKey, L"LoggingLocalFile", config_.logging.local_file);
    WriteRegistryValue(hKey, L"LoggingSendToServer", config_.logging.send_to_server);
    WriteRegistryValue(hKey, L"LoggingBufferSize", config_.logging.buffer_size);


    // Save machine settings
    WriteRegistryValue(hKey, L"MachineGuid", config_.machine.guid);
    WriteRegistryValue(hKey, L"MachineHostname", config_.machine.hostname);
    WriteRegistryValue(hKey, L"MachineClientSecret", config_.machine.client_secret);

    // Save security settings
    WriteRegistryValue(hKey, L"SecurityMaxFailedAttempts", config_.security.max_failed_attempts);
    WriteRegistryValue(hKey, L"SecurityLockoutDurationMinutes", config_.security.lockout_duration_minutes);

    RegCloseKey(hKey);
    return true;
}

void ConfigService::CreateDefaultConfig() {
    // Initialize with default values (already set in struct definition)
    config_ = TwoFAConfig();

    // Generate a unique machine GUID
    GUID guid;
    if (SUCCEEDED(CoCreateGuid(&guid))) {
        WCHAR guidStr[40];
        StringFromGUID2(guid, guidStr, 40);
        config_.machine.guid = guidStr;
    } else {
        // Fallback to timestamp-based ID
        config_.machine.guid = L"machine-" + std::to_wstring(GetTickCount64());
    }

    // Get hostname
    WCHAR hostname[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD size = MAX_COMPUTERNAME_LENGTH + 1;
    if (GetComputerNameW(hostname, &size)) {
        config_.machine.hostname = hostname;
    }
}


void ConfigService::EnsureLogDirectoryExists() const {
    if (config_.logging.local_file.empty()) return;

    std::wstring logPath = config_.logging.local_file;
    size_t lastSlash = logPath.find_last_of(L'\\');
    if (lastSlash != std::wstring::npos) {
        std::wstring directory = logPath.substr(0, lastSlash);
        SHCreateDirectoryExW(NULL, directory.c_str(), NULL);
    }
}

void ConfigService::WriteToLogFile(const std::wstring& message) const {
    if (config_.logging.local_file.empty()) return;

    try {
        // Ensure log directory exists
        const_cast<ConfigService*>(this)->EnsureLogDirectoryExists();

        // Get current timestamp
        SYSTEMTIME st;
        GetLocalTime(&st);

        std::wstringstream timestampedMessage;
        timestampedMessage << L"["
            << std::setfill(L'0') << std::setw(4) << st.wYear << L"-"
            << std::setfill(L'0') << std::setw(2) << st.wMonth << L"-"
            << std::setfill(L'0') << std::setw(2) << st.wDay << L" "
            << std::setfill(L'0') << std::setw(2) << st.wHour << L":"
            << std::setfill(L'0') << std::setw(2) << st.wMinute << L":"
            << std::setfill(L'0') << std::setw(2) << st.wSecond << L"] "
            << message;

        if (!timestampedMessage.str().empty() && timestampedMessage.str().back() != L'\n') {
            timestampedMessage << L"\n";
        }

        // Append to log file
        std::wofstream logFile(config_.logging.local_file.c_str(), std::ios::app);
        if (logFile.is_open()) {
            logFile << timestampedMessage.str();
            logFile.close();
        }
    }
    catch (...) {
        // Failed to write to log file, continue silently
    }
}

void ConfigService::TestLogging() const {
    // Test both debug output and file logging
    std::wstring testMessage = L"[TEST] Logging system test - 2FA Enabled: " +
        std::wstring(config_.twofa.enabled ? L"TRUE" : L"FALSE");

    // Write to debug output
    OutputDebugStringW((testMessage + L"\n").c_str());

    // Write to log file
    WriteToLogFile(testMessage);

    // Test registry path
    std::wstring pathMessage = L"[TEST] Registry key path: HKLM\\" + registryKeyPath_;
    OutputDebugStringW((pathMessage + L"\n").c_str());
    WriteToLogFile(pathMessage);

    // Test log file path
    std::wstring logPathMessage = L"[TEST] Log file path: " + config_.logging.local_file;
    OutputDebugStringW((logPathMessage + L"\n").c_str());
    WriteToLogFile(logPathMessage);
}

bool ConfigService::ReadRegistryValue(HKEY hKey, const std::wstring& valueName, std::wstring& result, const std::wstring& defaultValue) {
    DWORD dataSize = 0;
    LONG regResult = RegQueryValueExW(hKey, valueName.c_str(), NULL, NULL, NULL, &dataSize);
    if (regResult != ERROR_SUCCESS || dataSize == 0) {
        result = defaultValue;
        return false;
    }

    std::vector<WCHAR> buffer(dataSize / sizeof(WCHAR));
    regResult = RegQueryValueExW(hKey, valueName.c_str(), NULL, NULL, (LPBYTE)buffer.data(), &dataSize);
    if (regResult == ERROR_SUCCESS) {
        result = std::wstring(buffer.data());
        return true;
    }

    result = defaultValue;
    return false;
}

bool ConfigService::ReadRegistryValue(HKEY hKey, const std::wstring& valueName, DWORD& result, DWORD defaultValue) {
    DWORD dataSize = sizeof(DWORD);
    LONG regResult = RegQueryValueExW(hKey, valueName.c_str(), NULL, NULL, (LPBYTE)&result, &dataSize);
    if (regResult != ERROR_SUCCESS) {
        result = defaultValue;
        return false;
    }
    return true;
}

bool ConfigService::ReadRegistryValue(HKEY hKey, const std::wstring& valueName, bool& result, bool defaultValue) {
    DWORD value;
    if (ReadRegistryValue(hKey, valueName, value, defaultValue ? 1 : 0)) {
        result = (value != 0);
        return true;
    }
    result = defaultValue;
    return false;
}

bool ConfigService::WriteRegistryValue(HKEY hKey, const std::wstring& valueName, const std::wstring& value) {
    LONG regResult = RegSetValueExW(hKey, valueName.c_str(), 0, REG_SZ, 
        (const BYTE*)value.c_str(), (DWORD)((value.length() + 1) * sizeof(WCHAR)));
    return regResult == ERROR_SUCCESS;
}

bool ConfigService::WriteRegistryValue(HKEY hKey, const std::wstring& valueName, DWORD value) {
    LONG regResult = RegSetValueExW(hKey, valueName.c_str(), 0, REG_DWORD, 
        (const BYTE*)&value, sizeof(DWORD));
    return regResult == ERROR_SUCCESS;
}

bool ConfigService::WriteRegistryValue(HKEY hKey, const std::wstring& valueName, bool value) {
    DWORD dwordValue = value ? 1 : 0;
    return WriteRegistryValue(hKey, valueName, dwordValue);
}

std::wstring ConfigService::GetMachineGUID() const {
    return config_.machine.guid;
}

std::wstring ConfigService::GetClientSecret() const {
    return config_.machine.client_secret;
}

std::wstring ConfigService::GetEnrollmentToken() const {
    return config_.machine.enrollment_token;
}

void ConfigService::ClearEnrollmentToken() {
    config_.machine.enrollment_token.clear();
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, GetRegistryKeyPath().c_str(), 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
        RegDeleteValueW(hKey, L"EnrollmentToken");
        RegCloseKey(hKey);
    }
}

bool ConfigService::SetClientSecret(const std::wstring& clientSecret) {
    try {
        config_.machine.client_secret = clientSecret;
        
        // Save the updated configuration to registry
        if (SaveToRegistry()) {
            ApplicationLogger::GetInstance().LogInfo(L"Client secret saved successfully", L"ConfigService");
            OutputDebugStringW(L"[2FA-DEBUG] Client secret saved to registry\n");
            return true;
        } else {
            ApplicationLogger::GetInstance().LogError(L"Failed to save client secret to registry", L"ConfigService");
            OutputDebugStringW(L"[2FA-DEBUG] Failed to save client secret to registry\n");
            return false;
        }
    }
    catch (...) {
        ApplicationLogger::GetInstance().LogError(L"Exception while saving client secret", L"ConfigService");
        OutputDebugStringW(L"[2FA-DEBUG] Exception while saving client secret\n");
        return false;
    }
}

void ConfigService::SetAskedPlaces(bool atComputer, bool overRdp) {
    config_.twofa.asks_at_computer = atComputer;
    config_.twofa.asks_over_rdp = overRdp;
    SaveToRegistry();
}

void ConfigService::UpdateServerConfig(const std::wstring& enforcement, int cacheHours, int maxAttempts, int lockoutMinutes) {
    try {
        // The enforcement is not stored: TwoFAEnabled is the installer's local
        // switch, and the server decides per account at every sign-in. Writing
        // "disabled" here would keep the second factor off on this machine
        // after the server turned it back on.
        
        // Update cache settings  
        if (cacheHours > 0) {
            config_.offline.cache_duration_hours = cacheHours;
        }
        
        // Update security settings
        if (maxAttempts > 0) {
            config_.security.max_failed_attempts = maxAttempts;
        }
        if (lockoutMinutes > 0) {
            config_.security.lockout_duration_minutes = lockoutMinutes;
        }
        
        // Save updated config to registry
        SaveToRegistry();
        
        ApplicationLogger::GetInstance().LogInfo(
            L"Server config updated - enforcement: " + enforcement + 
            L", cache: " + std::to_wstring(cacheHours) + L"h" +
            L", max_attempts: " + std::to_wstring(maxAttempts) +
            L", lockout: " + std::to_wstring(lockoutMinutes) + L"min",
            L"ConfigService"
        );
        
        OutputDebugStringW(L"[2FA-DEBUG] Server config applied to local settings\n");
    }
    catch (...) {
        ApplicationLogger::GetInstance().LogError(L"Exception while updating server config", L"ConfigService");
        OutputDebugStringW(L"[2FA-DEBUG] Exception while updating server config\n");
    }
}

bool ConfigService::TryLoadNetworkConfig() {
    ApplicationLogger& appLogger = ApplicationLogger::GetInstance();
    appLogger.LogInfo(L"Attempting to load network configuration", L"ConfigService");
    
    try {
        // Only try network config if we have a client secret (machine is registered)
        if (config_.machine.client_secret.empty()) {
            appLogger.LogInfo(L"No client secret found - machine not registered, skipping network config fetch", L"ConfigService");
            OutputDebugStringW(L"[2FA-DEBUG] No client secret - skipping network config fetch\n");
            return false;
        }
        
        appLogger.LogDebug(L"Machine has client secret - proceeding with network config fetch", L"ConfigService");
        
        // Initialize NetworkService if needed
        NetworkService& networkService = NetworkService::GetInstance();
        if (!networkService.Initialize()) {
            appLogger.LogError(L"Failed to initialize NetworkService for config fetch", L"ConfigService");
            OutputDebugStringW(L"[2FA-DEBUG] Failed to initialize NetworkService for config fetch\n");
            return false;
        }
        
        // Check server health first
        appLogger.LogDebug(L"Checking server health before config fetch", L"ConfigService");
        if (!networkService.CheckServerHealth()) {
            appLogger.LogWarning(L"Server health check failed - using local config", L"ConfigService");
            OutputDebugStringW(L"[2FA-DEBUG] Server health check failed - using local config\n");
            return false;
        }
        
        appLogger.LogDebug(L"Server health check passed - fetching configuration", L"ConfigService");
        
        // Fetch server configuration
        MachineRegistrationResponse serverConfig;
        if (networkService.FetchServerConfig(serverConfig)) {
            appLogger.LogInfo(L"Network config fetched successfully - applying settings", L"ConfigService");
            OutputDebugStringW(L"[2FA-DEBUG] Network config fetched successfully - applying settings\n");
            
            // Apply network configuration to current config (but don't save to registry yet)
            UpdateServerConfig(
                serverConfig.server_config.twofa_enforcement,
                serverConfig.server_config.offline_cache_hours,
                serverConfig.server_config.max_otp_attempts,
                serverConfig.server_config.lockout_duration_minutes
            );
            SetAskedPlaces(serverConfig.server_config.computer_sign_in, serverConfig.server_config.rdp_sign_in);
            
            appLogger.LogInfo(L"Network configuration applied successfully", L"ConfigService");
            return true;
        } else {
            appLogger.LogWarning(L"Failed to fetch network config - using local config", L"ConfigService");
            OutputDebugStringW(L"[2FA-DEBUG] Failed to fetch network config - using local config\n");
            return false;
        }
    }
    catch (...) {
        OutputDebugStringW(L"[2FA-DEBUG] Exception during network config fetch - using local config\n");
        ApplicationLogger::GetInstance().LogError(L"Exception during network config fetch", L"ConfigService");
        return false;
    }
}

bool ConfigService::IsNetworkConfigAvailable() const {
    if (!initialized_ || config_.machine.client_secret.empty()) {
        return false;
    }
    
    try {
        NetworkService& networkService = NetworkService::GetInstance();
        return networkService.CheckServerHealth();
    }
    catch (...) {
        return false;
    }
}

bool ConfigService::IsRDPSession() const {
    ApplicationLogger& appLogger = ApplicationLogger::GetInstance();
    appLogger.LogDebug(L"Checking if current session is RDP", L"ConfigService");
    
    // Check if we're running in a Terminal Services session
    DWORD sessionId = WTSGetActiveConsoleSessionId();
    DWORD currentSessionId;
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &currentSessionId)) {
        appLogger.LogWarning(L"Failed to get current session ID", L"ConfigService");
        return false;
    }
    
    appLogger.LogDebug(L"Console session: " + std::to_wstring(sessionId) + L", Current session: " + std::to_wstring(currentSessionId), L"ConfigService");
    
    // If current session is not the console session, it's likely RDP
    if (currentSessionId != sessionId && currentSessionId != 0) {
        // Additional check: Query session information to confirm it's RDP
        LPWSTR pBuffer = nullptr;
        DWORD bytesReturned = 0;
        
        if (WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, currentSessionId, 
                                        WTSClientProtocolType, &pBuffer, &bytesReturned)) {
            if (pBuffer) {
                USHORT protocolType = *((USHORT*)pBuffer);
                WTSFreeMemory(pBuffer);
                
                appLogger.LogDebug(L"WTS Protocol type: " + std::to_wstring(protocolType), L"ConfigService");
                
                // Protocol type 2 = RDP
                if (protocolType == 2) {
                    appLogger.LogInfo(L"RDP session detected via WTS protocol check", L"ConfigService");
                    OutputDebugStringW(L"[2FA-DEBUG] RDP session detected via WTS protocol check\n");
                    return true;
                }
            }
        }
        
        // Fallback: if not console session and session ID > 0, assume RDP
        appLogger.LogInfo(L"Remote session detected (non-console session)", L"ConfigService");
        OutputDebugStringW(L"[2FA-DEBUG] Remote session detected (non-console session)\n");
        return true;
    }
    
    appLogger.LogDebug(L"Console session detected - not RDP", L"ConfigService");
    return false;
}


