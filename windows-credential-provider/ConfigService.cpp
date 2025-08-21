//
// ConfigService.cpp - Configuration management implementation
//

#include "ConfigService.h"
#include "ApplicationLogger.h"
#include <shlobj.h>
#include <comutil.h>
#include <objbase.h>
#include <iomanip>
#include <algorithm>
#include <sstream>
#include <fstream>
#include <vector>


ConfigService& ConfigService::GetInstance() {
    static ConfigService instance;
    return instance;
}

bool ConfigService::Initialize() {
    if (initialized_) return true;

    // Set registry key path
    registryKeyPath_ = GetRegistryKeyPath();

    // Try to load existing config, create default if not found
    if (!LoadFromRegistry()) {
        CreateDefaultConfig();
        SaveToRegistry();
    }
    
    initialized_ = true;
    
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
    
    if (!config_.twofa.enabled) {
        return false;
    }

    // For local testing, always require 2FA if enabled
    // In production, this would check enforcement_mode and user registration status
    return true;
}

bool ConfigService::ValidateLocalOTP(const std::wstring& otpCode) const {
    // Local validation for testing
    auto& validCodes = config_.twofa.valid_local_otps;
    return std::find(validCodes.begin(), validCodes.end(), otpCode) != validCodes.end();
}

std::wstring ConfigService::GetRegistryKeyPath() const {
    return L"SOFTWARE\\YourCompany\\2FA";
}

bool ConfigService::LoadFromRegistry() {
    HKEY hKey;
    LONG result = RegOpenKeyExW(HKEY_LOCAL_MACHINE, registryKeyPath_.c_str(), 0, KEY_READ, &hKey);
    if (result != ERROR_SUCCESS) {
        return false;
    }

    // Load server settings
    ReadRegistryValue(hKey, L"ServerEndpoint", config_.server.endpoint, L"https://localhost:8443/api/v1");
    ReadRegistryValue(hKey, L"ServerTimeoutSeconds", config_.server.timeout_seconds, 30);
    ReadRegistryValue(hKey, L"ServerRetryAttempts", config_.server.retry_attempts, 3);
    ReadRegistryValue(hKey, L"ServerTlsVerify", config_.server.tls_verify, true);
    ReadRegistryValue(hKey, L"ServerClientCert", config_.server.client_cert, L"");

    // Load 2FA settings
    ReadRegistryValue(hKey, L"TwoFAEnabled", config_.twofa.enabled, true);
    ReadRegistryValue(hKey, L"TwoFAEnforcementMode", config_.twofa.enforcement_mode, L"all_users");
    ReadRegistryValue(hKey, L"TwoFARequireForRdp", config_.twofa.require_for_rdp, true);
    ReadRegistryValue(hKey, L"TwoFARequireForConsole", config_.twofa.require_for_console, true);
    ReadRegistryValue(hKey, L"TwoFAAllowBackupCodes", config_.twofa.allow_backup_codes, true);

    // Load offline settings
    ReadRegistryValue(hKey, L"OfflineEnabled", config_.offline.enabled, true);
    ReadRegistryValue(hKey, L"OfflineCacheDurationHours", config_.offline.cache_duration_hours, 72);
    ReadRegistryValue(hKey, L"OfflineMaxCachedCodes", config_.offline.max_cached_codes, 50);

    // Load logging settings
    ReadRegistryValue(hKey, L"LoggingLevel", config_.logging.level, L"info");
    ReadRegistryValue(hKey, L"LoggingLocalFile", config_.logging.local_file, L"C:\\ProgramData\\YourCompany\\2FA\\logs\\credprov.log");
    ReadRegistryValue(hKey, L"LoggingSendToServer", config_.logging.send_to_server, false);
    ReadRegistryValue(hKey, L"LoggingBufferSize", config_.logging.buffer_size, 100);

    // Load UI settings
    ReadRegistryValue(hKey, L"UIShowRegistrationHelp", config_.ui.show_registration_help, true);
    ReadRegistryValue(hKey, L"UICompanyName", config_.ui.company_name, L"Your Company");
    ReadRegistryValue(hKey, L"UISupportUrl", config_.ui.support_url, L"https://helpdesk.company.com");
    ReadRegistryValue(hKey, L"UITimeoutSeconds", config_.ui.timeout_seconds, 120);

    // Load machine settings
    ReadRegistryValue(hKey, L"MachineGuid", config_.machine.guid, L"");
    ReadRegistryValue(hKey, L"MachineHostname", config_.machine.hostname, L"");
    ReadRegistryValue(hKey, L"MachineClientSecret", config_.machine.client_secret, L"");
    ReadRegistryValue(hKey, L"MachineHeartbeatIntervalMinutes", config_.machine.heartbeat_interval_minutes, 15);

    // Load security settings
    ReadRegistryValue(hKey, L"SecurityMaxFailedAttempts", config_.security.max_failed_attempts, 3);
    ReadRegistryValue(hKey, L"SecurityLockoutDurationMinutes", config_.security.lockout_duration_minutes, 30);

    RegCloseKey(hKey);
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
    WriteRegistryValue(hKey, L"ServerTimeoutSeconds", config_.server.timeout_seconds);
    WriteRegistryValue(hKey, L"ServerRetryAttempts", config_.server.retry_attempts);
    WriteRegistryValue(hKey, L"ServerTlsVerify", config_.server.tls_verify);
    WriteRegistryValue(hKey, L"ServerClientCert", config_.server.client_cert);

    // Save 2FA settings
    WriteRegistryValue(hKey, L"TwoFAEnabled", config_.twofa.enabled);
    WriteRegistryValue(hKey, L"TwoFAEnforcementMode", config_.twofa.enforcement_mode);
    WriteRegistryValue(hKey, L"TwoFARequireForRdp", config_.twofa.require_for_rdp);
    WriteRegistryValue(hKey, L"TwoFARequireForConsole", config_.twofa.require_for_console);
    WriteRegistryValue(hKey, L"TwoFAAllowBackupCodes", config_.twofa.allow_backup_codes);

    // Save offline settings
    WriteRegistryValue(hKey, L"OfflineEnabled", config_.offline.enabled);
    WriteRegistryValue(hKey, L"OfflineCacheDurationHours", config_.offline.cache_duration_hours);
    WriteRegistryValue(hKey, L"OfflineMaxCachedCodes", config_.offline.max_cached_codes);

    // Save logging settings
    WriteRegistryValue(hKey, L"LoggingLevel", config_.logging.level);
    WriteRegistryValue(hKey, L"LoggingLocalFile", config_.logging.local_file);
    WriteRegistryValue(hKey, L"LoggingSendToServer", config_.logging.send_to_server);
    WriteRegistryValue(hKey, L"LoggingBufferSize", config_.logging.buffer_size);

    // Save UI settings
    WriteRegistryValue(hKey, L"UIShowRegistrationHelp", config_.ui.show_registration_help);
    WriteRegistryValue(hKey, L"UICompanyName", config_.ui.company_name);
    WriteRegistryValue(hKey, L"UISupportUrl", config_.ui.support_url);
    WriteRegistryValue(hKey, L"UITimeoutSeconds", config_.ui.timeout_seconds);

    // Save machine settings
    WriteRegistryValue(hKey, L"MachineGuid", config_.machine.guid);
    WriteRegistryValue(hKey, L"MachineHostname", config_.machine.hostname);
    WriteRegistryValue(hKey, L"MachineClientSecret", config_.machine.client_secret);
    WriteRegistryValue(hKey, L"MachineHeartbeatIntervalMinutes", config_.machine.heartbeat_interval_minutes);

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

void ConfigService::UpdateServerConfig(const std::wstring& enforcement, int cacheHours, int maxAttempts, int lockoutMinutes) {
    try {
        // Update 2FA enforcement
        if (enforcement == L"all_users") {
            config_.twofa.enabled = true;
        } else if (enforcement == L"disabled") {
            config_.twofa.enabled = false;
        }
        // Note: Could add more enforcement modes like "specific_users", "groups", etc.
        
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


