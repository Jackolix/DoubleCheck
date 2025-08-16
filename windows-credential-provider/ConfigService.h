//
// ConfigService.h - Configuration management for 2FA Credential Provider
//

#pragma once

#include <windows.h>
#include <string>
#include <memory>
#include <vector>

// Configuration structure matching the README specification
struct TwoFAConfig {
    // Server settings (for future HTTPS implementation)
    struct {
        std::wstring endpoint = L"https://localhost:8443/api/v1";
        int timeout_seconds = 30;
        int retry_attempts = 3;
        bool tls_verify = true;
        std::wstring client_cert = L"";
    } server;

    // 2FA enforcement settings
    struct {
        bool enabled = true;
        std::wstring enforcement_mode = L"all_users"; // "all_users", "registered_only", "rdp_only"
        bool require_for_rdp = true;
        bool require_for_console = true;
        bool allow_backup_codes = true;
        // For local testing - valid OTP codes
        std::vector<std::wstring> valid_local_otps = { L"123456", L"654321", L"111111" };
    } twofa;

    // Offline caching (for future implementation)
    struct {
        bool enabled = true;
        int cache_duration_hours = 72;
        int max_cached_codes = 50;
    } offline;

    // Logging configuration
    struct {
        std::wstring level = L"info"; // "debug", "info", "warn", "error"
        std::wstring local_file = L"C:\\ProgramData\\YourCompany\\2FA\\logs\\credprov.log";
        bool send_to_server = false; // Disabled for local testing
        int buffer_size = 100;
    } logging;

    // UI customization
    struct {
        bool show_registration_help = true;
        std::wstring company_name = L"Your Company";
        std::wstring support_url = L"https://helpdesk.company.com";
        int timeout_seconds = 120;
    } ui;

    // Machine identification
    struct {
        std::wstring guid = L"";
        std::wstring hostname = L"";
        int heartbeat_interval_minutes = 15;
    } machine;
};

class ConfigService {
public:
    static ConfigService& GetInstance();

    // Load configuration from file or create default
    bool Initialize();

    // Get current configuration
    const TwoFAConfig& GetConfig() const;

    // Save configuration to file
    bool SaveConfig();

    // Reload configuration from file
    bool ReloadConfig();

    // Check if 2FA is enabled for this user/scenario
    bool Is2FARequired(const std::wstring& username, const std::wstring& domain) const;

    // Validate OTP code (local validation for testing)
    bool ValidateLocalOTP(const std::wstring& otpCode) const;

    // Get configuration file path
    std::wstring GetConfigFilePath() const;

    void WriteToLogFile(const std::wstring& message) const;
    void EnsureLogDirectoryExists() const;
    void TestLogging() const;

private:
    ConfigService() = default;
    ~ConfigService() = default;
    ConfigService(const ConfigService&) = delete;
    ConfigService& operator=(const ConfigService&) = delete;

    bool LoadFromFile();
    bool SaveToFile();
    void CreateDefaultConfig();
    void EnsureDirectoryExists();
    bool ParseJsonConfig(const std::string& jsonContent);
    std::string ConfigToJson() const;

    TwoFAConfig config_;
    bool initialized_ = false;
    std::wstring configPath_;
};