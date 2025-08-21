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
    // Server settings (pointing to Go backend)
    struct {
        std::wstring endpoint = L"http://192.168.178.126:8080/api/v1";
        DWORD timeout_seconds = 30;
        DWORD retry_attempts = 3;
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
        DWORD cache_duration_hours = 72;
        DWORD max_cached_codes = 50;
    } offline;

    // Security settings
    struct {
        DWORD max_failed_attempts = 3;
        DWORD lockout_duration_minutes = 30;
    } security;

    // Logging configuration
    struct {
        std::wstring level = L"info"; // "debug", "info", "warn", "error"
        std::wstring local_file = L"C:\\ProgramData\\YourCompany\\2FA\\logs\\credprov.log";
        bool send_to_server = false; // Disabled for local testing
        DWORD buffer_size = 100;
    } logging;

    // UI customization
    struct {
        bool show_registration_help = true;
        std::wstring company_name = L"Your Company";
        std::wstring support_url = L"https://helpdesk.company.com";
        DWORD timeout_seconds = 120;
    } ui;

    // Machine identification
    struct {
        std::wstring guid = L"";
        std::wstring hostname = L"";
        std::wstring client_secret = L"";
        DWORD heartbeat_interval_minutes = 15;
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

    // Get registry key path
    std::wstring GetRegistryKeyPath() const;

    // Get machine identification data
    std::wstring GetMachineGUID() const;
    std::wstring GetClientSecret() const;
    
    // Set machine identification data
    bool SetClientSecret(const std::wstring& clientSecret);
    void UpdateServerConfig(const std::wstring& enforcement, int cacheHours, int maxAttempts, int lockoutMinutes);

    void WriteToLogFile(const std::wstring& message) const;
    void EnsureLogDirectoryExists() const;
    void TestLogging() const;

private:
    ConfigService() = default;
    ~ConfigService() = default;
    ConfigService(const ConfigService&) = delete;
    ConfigService& operator=(const ConfigService&) = delete;

    bool LoadFromRegistry();
    bool SaveToRegistry();
    void CreateDefaultConfig();
    bool ReadRegistryValue(HKEY hKey, const std::wstring& valueName, std::wstring& result, const std::wstring& defaultValue = L"");
    bool ReadRegistryValue(HKEY hKey, const std::wstring& valueName, DWORD& result, DWORD defaultValue = 0);
    bool ReadRegistryValue(HKEY hKey, const std::wstring& valueName, bool& result, bool defaultValue = false);
    bool WriteRegistryValue(HKEY hKey, const std::wstring& valueName, const std::wstring& value);
    bool WriteRegistryValue(HKEY hKey, const std::wstring& valueName, DWORD value);
    bool WriteRegistryValue(HKEY hKey, const std::wstring& valueName, bool value);

    TwoFAConfig config_;
    bool initialized_ = false;
    std::wstring registryKeyPath_;
};