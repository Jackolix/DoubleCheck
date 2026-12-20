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
    // Server settings
    struct {
        std::wstring endpoint = L"http://localhost:8080/api/v1";
    } server;

    // 2FA enforcement settings
    struct {
        bool enabled = true;
        std::wstring enforcement_mode = L"all_users"; // "all_users", "registered_only"
        bool require_for_rdp = true;
        // Whether the server asks any account for a second factor here, at the
        // computer and over Remote Desktop, as of its last answer. Only used
        // while it cannot be reached.
        bool asks_at_computer = true;
        bool asks_over_rdp = true;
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
        std::wstring local_file = L"C:\\ProgramData\\DoubleCheck\\logs\\credprov.log";
        bool send_to_server = false; // Disabled for local testing
        DWORD buffer_size = 100;
    } logging;


    // Machine identification
    struct {
        std::wstring guid = L"";
        std::wstring hostname = L"";
        std::wstring client_secret = L"";
        std::wstring enrollment_token = L""; // set by the installer, removed after registration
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


    // Get registry key path
    std::wstring GetRegistryKeyPath() const;

    // Get machine identification data
    std::wstring GetMachineGUID() const;
    std::wstring GetClientSecret() const;
    
    // Set machine identification data
    bool SetClientSecret(const std::wstring& clientSecret);

    // Enrollment token from the installer (ENROLLMENT_TOKEN). Removed once the
    // machine is registered so it does not stay readable on the machine.
    std::wstring GetEnrollmentToken() const;
    void ClearEnrollmentToken();
    void UpdateServerConfig(const std::wstring& enforcement, int cacheHours, int maxAttempts, int lockoutMinutes);

    // Keeps whether any account is asked on this machine at each place
    void SetAskedPlaces(bool atComputer, bool overRdp);
    
    // Network configuration methods
    bool TryLoadNetworkConfig();
    bool IsNetworkConfigAvailable() const;

    void WriteToLogFile(const std::wstring& message) const;
    void EnsureLogDirectoryExists() const;
    void TestLogging() const;

private:
    ConfigService() = default;
    ~ConfigService() = default;
    ConfigService(const ConfigService&) = delete;
    ConfigService& operator=(const ConfigService&) = delete;
    
    // Helper methods
    bool IsRDPSession() const;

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