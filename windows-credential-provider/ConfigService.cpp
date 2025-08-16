//
// ConfigService.cpp - Configuration management implementation
//

#include "ConfigService.h"
#include <fstream>
#include <sstream>
#include <filesystem>
#include <algorithm>
#include <shlobj.h>
#include <comutil.h>
#include <iomanip>

// Simple JSON parsing - for production, use nlohmann/json or similar
// This is a minimal implementation for local testing
class SimpleJsonParser {
public:
    static std::string GetStringValue(const std::string& json, const std::string& key, const std::string& defaultValue = "") {
        std::string searchKey = "\"" + key + "\"";
        size_t pos = json.find(searchKey);
        if (pos == std::string::npos) return defaultValue;

        pos = json.find(":", pos);
        if (pos == std::string::npos) return defaultValue;

        pos = json.find("\"", pos);
        if (pos == std::string::npos) return defaultValue;

        size_t endPos = json.find("\"", pos + 1);
        if (endPos == std::string::npos) return defaultValue;

        return json.substr(pos + 1, endPos - pos - 1);
    }

    static bool GetBoolValue(const std::string& json, const std::string& key, bool defaultValue = false) {
        std::string searchKey = "\"" + key + "\"";
        size_t pos = json.find(searchKey);
        if (pos == std::string::npos) return defaultValue;

        pos = json.find(":", pos);
        if (pos == std::string::npos) return defaultValue;

        size_t truePos = json.find("true", pos);
        size_t falsePos = json.find("false", pos);
        size_t nextKeyPos = json.find("\"", pos + 1);

        if (truePos != std::string::npos && (nextKeyPos == std::string::npos || truePos < nextKeyPos)) {
            return true;
        }
        if (falsePos != std::string::npos && (nextKeyPos == std::string::npos || falsePos < nextKeyPos)) {
            return false;
        }

        return defaultValue;
    }

    static int GetIntValue(const std::string& json, const std::string& key, int defaultValue = 0) {
        std::string strValue = GetStringValue(json, key);
        if (strValue.empty()) {
            // Try to find numeric value without quotes
            std::string searchKey = "\"" + key + "\"";
            size_t pos = json.find(searchKey);
            if (pos == std::string::npos) return defaultValue;

            pos = json.find(":", pos);
            if (pos == std::string::npos) return defaultValue;

            // Skip whitespace
            while (pos < json.length() && (json[pos] == ':' || json[pos] == ' ' || json[pos] == '\t')) pos++;

            size_t endPos = pos;
            while (endPos < json.length() && std::isdigit(json[endPos])) endPos++;

            if (endPos > pos) {
                return std::stoi(json.substr(pos, endPos - pos));
            }
            return defaultValue;
        }
        try {
            return std::stoi(strValue);
        }
        catch (...) {
            return defaultValue;
        }
    }
};

ConfigService& ConfigService::GetInstance() {
    static ConfigService instance;
    return instance;
}

bool ConfigService::Initialize() {
    if (initialized_) return true;

    // Set config file path
    configPath_ = GetConfigFilePath();

    // Ensure directory exists
    EnsureDirectoryExists();

    // Try to load existing config, create default if not found
    if (!LoadFromFile()) {
        CreateDefaultConfig();
        SaveToFile();
    }

    initialized_ = true;
    return true;
}

const TwoFAConfig& ConfigService::GetConfig() const {
    return config_;
}

bool ConfigService::SaveConfig() {
    return SaveToFile();
}

bool ConfigService::ReloadConfig() {
    return LoadFromFile();
}

bool ConfigService::Is2FARequired(const std::wstring& username, const std::wstring& domain) const {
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

std::wstring ConfigService::GetConfigFilePath() const {
    // Use ProgramData for system-wide configuration
    WCHAR programDataPath[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, 0, programDataPath))) {
        std::wstring path = programDataPath;
        path += L"\\YourCompany\\2FA\\config.json";
        return path;
    }

    // Fallback to current directory
    return L".\\config.json";
}

bool ConfigService::LoadFromFile() {
    std::ifstream file(configPath_);
    if (!file.is_open()) {
        return false;
    }

    std::stringstream buffer;
    buffer << file.rdbuf();
    std::string content = buffer.str();
    file.close();

    return ParseJsonConfig(content);
}

bool ConfigService::SaveToFile() {
    std::string jsonContent = ConfigToJson();

    std::ofstream file(configPath_);
    if (!file.is_open()) {
        return false;
    }

    file << jsonContent;
    file.close();

    return true;
}

void ConfigService::CreateDefaultConfig() {
    // Initialize with default values (already set in struct definition)
    config_ = TwoFAConfig();

    // Generate a machine GUID
    GUID guid;
    if (SUCCEEDED(CoCreateGuid(&guid))) {
        WCHAR guidStr[40];
        StringFromGUID2(guid, guidStr, 40);
        config_.machine.guid = guidStr;
    }

    // Get hostname
    WCHAR hostname[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD size = MAX_COMPUTERNAME_LENGTH + 1;
    if (GetComputerNameW(hostname, &size)) {
        config_.machine.hostname = hostname;
    }
}

void ConfigService::EnsureDirectoryExists() {
    std::filesystem::path configFile(configPath_);
    std::filesystem::path directory = configFile.parent_path();

    try {
        std::filesystem::create_directories(directory);
    }
    catch (...) {
        // Directory creation failed, will fallback to current directory
    }
}

void ConfigService::EnsureLogDirectoryExists() const {
    if (config_.logging.local_file.empty()) return;

    std::filesystem::path logFile(config_.logging.local_file);
    std::filesystem::path directory = logFile.parent_path();

    try {
        std::filesystem::create_directories(directory);
    }
    catch (...) {
        // Directory creation failed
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

        std::wostringstream timestampedMessage;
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
        std::wofstream logFile(config_.logging.local_file, std::ios::app);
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

    // Test config path
    std::wstring pathMessage = L"[TEST] Config file path: " + configPath_;
    OutputDebugStringW((pathMessage + L"\n").c_str());
    WriteToLogFile(pathMessage);

    // Test log file path
    std::wstring logPathMessage = L"[TEST] Log file path: " + config_.logging.local_file;
    OutputDebugStringW((logPathMessage + L"\n").c_str());
    WriteToLogFile(logPathMessage);
}

bool ConfigService::ParseJsonConfig(const std::string& jsonContent) {
    try {
        // Find the "2fa" section first
        size_t twofaStart = jsonContent.find("\"2fa\"");
        if (twofaStart == std::string::npos) {
            return false;
        }

        // Find the opening brace of the 2fa section
        size_t braceStart = jsonContent.find("{", twofaStart);
        if (braceStart == std::string::npos) {
            return false;
        }

        // Find the closing brace of the 2fa section (simple approach - find next })
        size_t braceEnd = jsonContent.find("}", braceStart);
        if (braceEnd == std::string::npos) {
            return false;
        }

        // Extract the 2fa section
        std::string twofaSection = jsonContent.substr(braceStart, braceEnd - braceStart + 1);

        // Parse 2FA settings from the extracted section
        config_.twofa.enabled = SimpleJsonParser::GetBoolValue(twofaSection, "enabled", true);
        config_.twofa.require_for_rdp = SimpleJsonParser::GetBoolValue(twofaSection, "require_for_rdp", true);
        config_.twofa.require_for_console = SimpleJsonParser::GetBoolValue(twofaSection, "require_for_console", true);
        config_.twofa.allow_backup_codes = SimpleJsonParser::GetBoolValue(twofaSection, "allow_backup_codes", true);

        std::string enforcementMode = SimpleJsonParser::GetStringValue(twofaSection, "enforcement_mode", "all_users");
        config_.twofa.enforcement_mode = std::wstring(enforcementMode.begin(), enforcementMode.end());

        // Parse other top-level sections

        // Server settings
        size_t serverStart = jsonContent.find("\"server\"");
        if (serverStart != std::string::npos) {
            size_t serverBraceStart = jsonContent.find("{", serverStart);
            size_t serverBraceEnd = jsonContent.find("}", serverBraceStart);
            if (serverBraceStart != std::string::npos && serverBraceEnd != std::string::npos) {
                std::string serverSection = jsonContent.substr(serverBraceStart, serverBraceEnd - serverBraceStart + 1);

                std::string endpoint = SimpleJsonParser::GetStringValue(serverSection, "endpoint", "https://localhost:8443/api/v1");
                config_.server.endpoint = std::wstring(endpoint.begin(), endpoint.end());
                config_.server.timeout_seconds = SimpleJsonParser::GetIntValue(serverSection, "timeout_seconds", 30);
                config_.server.retry_attempts = SimpleJsonParser::GetIntValue(serverSection, "retry_attempts", 3);
                config_.server.tls_verify = SimpleJsonParser::GetBoolValue(serverSection, "tls_verify", true);
            }
        }

        // Logging settings
        size_t loggingStart = jsonContent.find("\"logging\"");
        if (loggingStart != std::string::npos) {
            size_t loggingBraceStart = jsonContent.find("{", loggingStart);
            size_t loggingBraceEnd = jsonContent.find("}", loggingBraceStart);
            if (loggingBraceStart != std::string::npos && loggingBraceEnd != std::string::npos) {
                std::string loggingSection = jsonContent.substr(loggingBraceStart, loggingBraceEnd - loggingBraceStart + 1);

                std::string level = SimpleJsonParser::GetStringValue(loggingSection, "level", "info");
                config_.logging.level = std::wstring(level.begin(), level.end());
                config_.logging.send_to_server = SimpleJsonParser::GetBoolValue(loggingSection, "send_to_server", false);
                config_.logging.buffer_size = SimpleJsonParser::GetIntValue(loggingSection, "buffer_size", 100);

                std::string logFile = SimpleJsonParser::GetStringValue(loggingSection, "local_file", "C:\\ProgramData\\YourCompany\\2FA\\logs\\credprov.log");
                config_.logging.local_file = std::wstring(logFile.begin(), logFile.end());
            }
        }

        // UI settings
        size_t uiStart = jsonContent.find("\"ui\"");
        if (uiStart != std::string::npos) {
            size_t uiBraceStart = jsonContent.find("{", uiStart);
            size_t uiBraceEnd = jsonContent.find("}", uiBraceStart);
            if (uiBraceStart != std::string::npos && uiBraceEnd != std::string::npos) {
                std::string uiSection = jsonContent.substr(uiBraceStart, uiBraceEnd - uiBraceStart + 1);

                config_.ui.show_registration_help = SimpleJsonParser::GetBoolValue(uiSection, "show_registration_help", true);
                config_.ui.timeout_seconds = SimpleJsonParser::GetIntValue(uiSection, "timeout_seconds", 120);

                std::string companyName = SimpleJsonParser::GetStringValue(uiSection, "company_name", "Your Company");
                config_.ui.company_name = std::wstring(companyName.begin(), companyName.end());

                std::string supportUrl = SimpleJsonParser::GetStringValue(uiSection, "support_url", "https://helpdesk.company.com");
                config_.ui.support_url = std::wstring(supportUrl.begin(), supportUrl.end());
            }
        }

        // Offline settings
        size_t offlineStart = jsonContent.find("\"offline\"");
        if (offlineStart != std::string::npos) {
            size_t offlineBraceStart = jsonContent.find("{", offlineStart);
            size_t offlineBraceEnd = jsonContent.find("}", offlineBraceStart);
            if (offlineBraceStart != std::string::npos && offlineBraceEnd != std::string::npos) {
                std::string offlineSection = jsonContent.substr(offlineBraceStart, offlineBraceEnd - offlineBraceStart + 1);

                config_.offline.enabled = SimpleJsonParser::GetBoolValue(offlineSection, "enabled", true);
                config_.offline.cache_duration_hours = SimpleJsonParser::GetIntValue(offlineSection, "cache_duration_hours", 72);
                config_.offline.max_cached_codes = SimpleJsonParser::GetIntValue(offlineSection, "max_cached_codes", 50);
            }
        }

        // Machine settings
        size_t machineStart = jsonContent.find("\"machine\"");
        if (machineStart != std::string::npos) {
            size_t machineBraceStart = jsonContent.find("{", machineStart);
            size_t machineBraceEnd = jsonContent.find("}", machineBraceStart);
            if (machineBraceStart != std::string::npos && machineBraceEnd != std::string::npos) {
                std::string machineSection = jsonContent.substr(machineBraceStart, machineBraceEnd - machineBraceStart + 1);

                std::string guid = SimpleJsonParser::GetStringValue(machineSection, "guid", "");
                config_.machine.guid = std::wstring(guid.begin(), guid.end());

                std::string hostname = SimpleJsonParser::GetStringValue(machineSection, "hostname", "");
                config_.machine.hostname = std::wstring(hostname.begin(), hostname.end());

                config_.machine.heartbeat_interval_minutes = SimpleJsonParser::GetIntValue(machineSection, "heartbeat_interval_minutes", 15);
            }
        }

        return true;
    }
    catch (...) {
        // Parse error, keep default config
        return false;
    }
}

std::string ConfigService::ConfigToJson() const {
    // Simple JSON generation - for production use a proper JSON library
    std::ostringstream json;

    json << "{\n";
    json << "  \"server\": {\n";
    json << "    \"endpoint\": \"" << std::string(config_.server.endpoint.begin(), config_.server.endpoint.end()) << "\",\n";
    json << "    \"timeout_seconds\": " << config_.server.timeout_seconds << ",\n";
    json << "    \"retry_attempts\": " << config_.server.retry_attempts << ",\n";
    json << "    \"tls_verify\": " << (config_.server.tls_verify ? "true" : "false") << "\n";
    json << "  },\n";

    json << "  \"2fa\": {\n";
    json << "    \"enabled\": " << (config_.twofa.enabled ? "true" : "false") << ",\n";
    json << "    \"enforcement_mode\": \"" << std::string(config_.twofa.enforcement_mode.begin(), config_.twofa.enforcement_mode.end()) << "\",\n";
    json << "    \"require_for_rdp\": " << (config_.twofa.require_for_rdp ? "true" : "false") << ",\n";
    json << "    \"require_for_console\": " << (config_.twofa.require_for_console ? "true" : "false") << ",\n";
    json << "    \"allow_backup_codes\": " << (config_.twofa.allow_backup_codes ? "true" : "false") << ",\n";
    json << "    \"valid_local_otps\": [";
    for (size_t i = 0; i < config_.twofa.valid_local_otps.size(); ++i) {
        if (i > 0) json << ", ";
        json << "\"" << std::string(config_.twofa.valid_local_otps[i].begin(), config_.twofa.valid_local_otps[i].end()) << "\"";
    }
    json << "]\n";
    json << "  },\n";

    json << "  \"offline\": {\n";
    json << "    \"enabled\": " << (config_.offline.enabled ? "true" : "false") << ",\n";
    json << "    \"cache_duration_hours\": " << config_.offline.cache_duration_hours << ",\n";
    json << "    \"max_cached_codes\": " << config_.offline.max_cached_codes << "\n";
    json << "  },\n";

    json << "  \"logging\": {\n";
    json << "    \"level\": \"" << std::string(config_.logging.level.begin(), config_.logging.level.end()) << "\",\n";
    json << "    \"local_file\": \"" << std::string(config_.logging.local_file.begin(), config_.logging.local_file.end()) << "\",\n";
    json << "    \"send_to_server\": " << (config_.logging.send_to_server ? "true" : "false") << ",\n";
    json << "    \"buffer_size\": " << config_.logging.buffer_size << "\n";
    json << "  },\n";

    json << "  \"ui\": {\n";
    json << "    \"show_registration_help\": " << (config_.ui.show_registration_help ? "true" : "false") << ",\n";
    json << "    \"company_name\": \"" << std::string(config_.ui.company_name.begin(), config_.ui.company_name.end()) << "\",\n";
    json << "    \"support_url\": \"" << std::string(config_.ui.support_url.begin(), config_.ui.support_url.end()) << "\",\n";
    json << "    \"timeout_seconds\": " << config_.ui.timeout_seconds << "\n";
    json << "  },\n";

    json << "  \"machine\": {\n";
    json << "    \"guid\": \"" << std::string(config_.machine.guid.begin(), config_.machine.guid.end()) << "\",\n";
    json << "    \"hostname\": \"" << std::string(config_.machine.hostname.begin(), config_.machine.hostname.end()) << "\",\n";
    json << "    \"heartbeat_interval_minutes\": " << config_.machine.heartbeat_interval_minutes << "\n";
    json << "  }\n";

    json << "}\n";

    return json.str();
}