#pragma once

#include <windows.h>
#include <string>

// Simplified configuration structure for RegisterUI
struct RegisterUIConfig {
    // Server settings
    struct {
        std::string endpoint = "http://localhost:8080/api/v1";
        std::string host = "localhost";
        int port = 8080;
        std::string path = "/api/v1";
        bool useHttps = false;
        int timeoutMs = 30000;
    } server;

    // Machine identification
    struct {
        std::string guid = "";
        std::string hostname = "";
        std::string clientSecret = "";
    } machine;
};

class ConfigService {
public:
    static ConfigService& GetInstance();

    // Initialize and load configuration
    bool Initialize();

    // Validate that all required configuration exists (registry key, server URL, machine key)
    bool ValidateConfiguration();

    // Get current configuration
    const RegisterUIConfig& GetConfig() const;

    // Get individual config values
    std::string GetServerHost() const;
    int GetServerPort() const;
    std::string GetServerPath() const;
    bool UseHttps() const;
    int GetTimeoutMs() const;
    std::string GetMachineGUID() const;
    std::string GetClientSecret() const;

private:
    ConfigService() = default;
    ~ConfigService() = default;
    ConfigService(const ConfigService&) = delete;
    ConfigService& operator=(const ConfigService&) = delete;

    // Registry operations
    bool LoadFromRegistry();
    void CreateDefaultConfig();
    bool ReadRegistryString(HKEY hKey, const std::string& valueName, std::string& result, const std::string& defaultValue = "");
    bool ReadRegistryDWORD(HKEY hKey, const std::string& valueName, DWORD& result, DWORD defaultValue = 0);

    // Parse endpoint URL into components
    void ParseEndpoint(const std::string& endpoint);

    // Generate machine GUID if not exists
    std::string GenerateMachineGUID();

    RegisterUIConfig config_;
    bool initialized_ = false;
    static const std::string REGISTRY_KEY_PATH;
};