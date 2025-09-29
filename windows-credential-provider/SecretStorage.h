//
// SecretStorage.h - Secure client secret storage using Registry + DPAPI
//

#pragma once

#include <windows.h>
#include <string>
#include <vector>

class SecretStorage
{
public:
    SecretStorage();
    ~SecretStorage();

    // Main interface methods
    bool StoreSecret(const std::string& secret);
    std::string RetrieveSecret();
    bool HasSecret();
    void ClearSecret();

    // Machine information storage
    bool StoreMachineInfo(const std::string& machineId, const std::string& hostname);
    std::string GetMachineId();
    std::string GetHostname();

    // Registration status
    bool IsRegistered();
    void SetRegistered(bool registered);

    // Server configuration storage
    bool StoreServerConfig(const std::string& configJson);
    std::string GetServerConfig();

    // Offline cache management
    bool StoreOfflineCache(const std::string& cacheData);
    std::string GetOfflineCache();
    void ClearOfflineCache();

    // Error handling
    std::string GetLastError() const { return _lastError; }

private:
    // Registry operations
    bool WriteRegistryValue(const std::string& valueName, const std::vector<BYTE>& data);
    bool ReadRegistryValue(const std::string& valueName, std::vector<BYTE>& data);
    bool DeleteRegistryValue(const std::string& valueName);
    bool ValueExists(const std::string& valueName);

    // DPAPI encryption/decryption
    bool EncryptWithDPAPI(const std::string& data, std::vector<BYTE>& encrypted);
    bool DecryptWithDPAPI(const std::vector<BYTE>& encrypted, std::string& data);

    // Utility methods
    std::string GenerateMachineGUID();
    bool IsValidSecret(const std::string& secret);
    void LogError(const std::string& operation, DWORD errorCode);

    // Registry key path
    static const std::string REGISTRY_PATH;
    
    // Value names
    static const std::string VALUE_CLIENT_SECRET;
    static const std::string VALUE_MACHINE_ID;
    static const std::string VALUE_HOSTNAME;
    static const std::string VALUE_REGISTERED;
    static const std::string VALUE_SERVER_CONFIG;
    static const std::string VALUE_OFFLINE_CACHE;
    static const std::string VALUE_SECRET_EXPIRES;

    // Instance variables
    std::string _lastError;
    HKEY _hKey;
    bool _keyOpen;

    // Helper methods
    bool OpenRegistryKey();
    void CloseRegistryKey();
    bool EnsureRegistryKeyExists();
};