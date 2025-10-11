//
// SecretStorage.cpp - Secure client secret storage using Registry + DPAPI
//

#include "SecretStorage.h"
#include "ApplicationLogger.h"
#include <rpc.h>
#include <shlwapi.h>
#include <dpapi.h>
#include <sstream>
#include <iomanip>

#pragma comment(lib, "rpcrt4.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "shlwapi.lib")

// Registry constants
const std::string SecretStorage::REGISTRY_PATH = "SOFTWARE\\DoubleCheck\\2FA";
const std::string SecretStorage::VALUE_CLIENT_SECRET = "ClientSecret";
const std::string SecretStorage::VALUE_MACHINE_ID = "MachineId";
const std::string SecretStorage::VALUE_HOSTNAME = "Hostname";
const std::string SecretStorage::VALUE_REGISTERED = "Registered";
const std::string SecretStorage::VALUE_SERVER_CONFIG = "ServerConfig";
const std::string SecretStorage::VALUE_OFFLINE_CACHE = "OfflineCache";
const std::string SecretStorage::VALUE_SECRET_EXPIRES = "SecretExpires";

SecretStorage::SecretStorage() : _hKey(nullptr), _keyOpen(false)
{
    ApplicationLogger::LogInfo(L"SecretStorage initialized");
}

SecretStorage::~SecretStorage()
{
    CloseRegistryKey();
}

bool SecretStorage::StoreSecret(const std::string& secret)
{
    if (!IsValidSecret(secret))
    {
        _lastError = "Invalid secret format";
        ApplicationLogger::LogError(L"StoreSecret: Invalid secret format");
        return false;
    }

    // Encrypt the secret using DPAPI
    std::vector<BYTE> encryptedSecret;
    if (!EncryptWithDPAPI(secret, encryptedSecret))
    {
        _lastError = "Failed to encrypt secret";
        ApplicationLogger::LogError(L"StoreSecret: Failed to encrypt secret");
        return false;
    }

    // Store encrypted secret in registry
    if (!WriteRegistryValue(VALUE_CLIENT_SECRET, encryptedSecret))
    {
        _lastError = "Failed to write secret to registry";
        ApplicationLogger::LogError(L"StoreSecret: Failed to write to registry");
        return false;
    }

    // Store expiration timestamp (90 days from now)
    SYSTEMTIME systemTime;
    GetSystemTime(&systemTime);
    FILETIME fileTime;
    SystemTimeToFileTime(&systemTime, &fileTime);
    
    ULARGE_INTEGER largeInt;
    largeInt.LowPart = fileTime.dwLowDateTime;
    largeInt.HighPart = fileTime.dwHighDateTime;
    
    // Add 90 days (90 * 24 * 60 * 60 * 10,000,000 = 777,600,000,000,000)
    largeInt.QuadPart += 7776000000000000ULL;
    
    fileTime.dwLowDateTime = largeInt.LowPart;
    fileTime.dwHighDateTime = largeInt.HighPart;

    std::vector<BYTE> expirationData(sizeof(FILETIME));
    memcpy(expirationData.data(), &fileTime, sizeof(FILETIME));
    
    WriteRegistryValue(VALUE_SECRET_EXPIRES, expirationData);

    ApplicationLogger::LogInfo(L"Client secret stored successfully");
    return true;
}

std::string SecretStorage::RetrieveSecret()
{
    // Check if secret exists
    if (!ValueExists(VALUE_CLIENT_SECRET))
    {
        _lastError = "No secret stored";
        return "";
    }

    // Check if secret has expired
    std::vector<BYTE> expirationData;
    if (ReadRegistryValue(VALUE_SECRET_EXPIRES, expirationData) && 
        expirationData.size() == sizeof(FILETIME))
    {
        FILETIME storedExpiration, currentTime;
        memcpy(&storedExpiration, expirationData.data(), sizeof(FILETIME));
        GetSystemTimeAsFileTime(&currentTime);

        if (CompareFileTime(&currentTime, &storedExpiration) > 0)
        {
            _lastError = "Secret has expired";
            ApplicationLogger::LogWarning(L"Client secret has expired");
            ClearSecret(); // Clean up expired secret
            return "";
        }
    }

    // Read encrypted secret from registry
    std::vector<BYTE> encryptedSecret;
    if (!ReadRegistryValue(VALUE_CLIENT_SECRET, encryptedSecret))
    {
        _lastError = "Failed to read secret from registry";
        ApplicationLogger::LogError(L"RetrieveSecret: Failed to read from registry");
        return "";
    }

    // Decrypt the secret using DPAPI
    std::string secret;
    if (!DecryptWithDPAPI(encryptedSecret, secret))
    {
        _lastError = "Failed to decrypt secret";
        ApplicationLogger::LogError(L"RetrieveSecret: Failed to decrypt secret");
        return "";
    }

    return secret;
}

bool SecretStorage::HasSecret()
{
    if (!ValueExists(VALUE_CLIENT_SECRET))
    {
        return false;
    }

    // Check if secret is expired
    std::string secret = RetrieveSecret();
    return !secret.empty();
}

void SecretStorage::ClearSecret()
{
    DeleteRegistryValue(VALUE_CLIENT_SECRET);
    DeleteRegistryValue(VALUE_SECRET_EXPIRES);
    SetRegistered(false);
    ApplicationLogger::LogInfo(L"Client secret cleared");
}

bool SecretStorage::StoreMachineInfo(const std::string& machineId, const std::string& hostname)
{
    std::vector<BYTE> machineIdData;
    std::vector<BYTE> hostnameData;

    if (!EncryptWithDPAPI(machineId, machineIdData) ||
        !EncryptWithDPAPI(hostname, hostnameData))
    {
        _lastError = "Failed to encrypt machine info";
        return false;
    }

    bool success = WriteRegistryValue(VALUE_MACHINE_ID, machineIdData) &&
                   WriteRegistryValue(VALUE_HOSTNAME, hostnameData);

    if (success)
    {
        ApplicationLogger::LogInfo(L"Machine info stored successfully");
    }
    else
    {
        _lastError = "Failed to store machine info";
        ApplicationLogger::LogError(L"StoreMachineInfo: Failed to write to registry");
    }

    return success;
}

std::string SecretStorage::GetMachineId()
{
    std::vector<BYTE> encryptedData;
    if (!ReadRegistryValue(VALUE_MACHINE_ID, encryptedData))
    {
        // Generate new machine GUID if not exists
        std::string newGuid = GenerateMachineGUID();
        if (!newGuid.empty())
        {
            char hostname[MAX_COMPUTERNAME_LENGTH + 1];
            DWORD size = sizeof(hostname);
            GetComputerNameA(hostname, &size);
            
            if (StoreMachineInfo(newGuid, std::string(hostname)))
            {
                return newGuid;
            }
        }
        return "";
    }

    std::string machineId;
    if (!DecryptWithDPAPI(encryptedData, machineId))
    {
        return "";
    }

    return machineId;
}

std::string SecretStorage::GetHostname()
{
    std::vector<BYTE> encryptedData;
    if (!ReadRegistryValue(VALUE_HOSTNAME, encryptedData))
    {
        // Fallback to current computer name
        char hostname[MAX_COMPUTERNAME_LENGTH + 1];
        DWORD size = sizeof(hostname);
        if (GetComputerNameA(hostname, &size))
        {
            return std::string(hostname);
        }
        return "";
    }

    std::string hostname;
    if (!DecryptWithDPAPI(encryptedData, hostname))
    {
        return "";
    }

    return hostname;
}

bool SecretStorage::IsRegistered()
{
    std::vector<BYTE> registeredData;
    if (!ReadRegistryValue(VALUE_REGISTERED, registeredData) || registeredData.empty())
    {
        return false;
    }

    return registeredData[0] != 0;
}

void SecretStorage::SetRegistered(bool registered)
{
    std::vector<BYTE> data(1);
    data[0] = registered ? 1 : 0;
    WriteRegistryValue(VALUE_REGISTERED, data);
}

bool SecretStorage::StoreServerConfig(const std::string& configJson)
{
    std::vector<BYTE> encryptedConfig;
    if (!EncryptWithDPAPI(configJson, encryptedConfig))
    {
        _lastError = "Failed to encrypt server config";
        return false;
    }

    if (!WriteRegistryValue(VALUE_SERVER_CONFIG, encryptedConfig))
    {
        _lastError = "Failed to store server config";
        return false;
    }

    ApplicationLogger::LogInfo(L"Server config stored successfully");
    return true;
}

std::string SecretStorage::GetServerConfig()
{
    std::vector<BYTE> encryptedConfig;
    if (!ReadRegistryValue(VALUE_SERVER_CONFIG, encryptedConfig))
    {
        return "";
    }

    std::string config;
    if (!DecryptWithDPAPI(encryptedConfig, config))
    {
        return "";
    }

    return config;
}

bool SecretStorage::StoreOfflineCache(const std::string& cacheData)
{
    std::vector<BYTE> encryptedCache;
    if (!EncryptWithDPAPI(cacheData, encryptedCache))
    {
        _lastError = "Failed to encrypt offline cache";
        return false;
    }

    if (!WriteRegistryValue(VALUE_OFFLINE_CACHE, encryptedCache))
    {
        _lastError = "Failed to store offline cache";
        return false;
    }

    ApplicationLogger::LogInfo(L"Offline cache stored successfully");
    return true;
}

std::string SecretStorage::GetOfflineCache()
{
    std::vector<BYTE> encryptedCache;
    if (!ReadRegistryValue(VALUE_OFFLINE_CACHE, encryptedCache))
    {
        return "";
    }

    std::string cache;
    if (!DecryptWithDPAPI(encryptedCache, cache))
    {
        return "";
    }

    return cache;
}

void SecretStorage::ClearOfflineCache()
{
    DeleteRegistryValue(VALUE_OFFLINE_CACHE);
    ApplicationLogger::LogInfo(L"Offline cache cleared");
}

// Private methods

bool SecretStorage::WriteRegistryValue(const std::string& valueName, const std::vector<BYTE>& data)
{
    if (!EnsureRegistryKeyExists())
    {
        return false;
    }

    LONG result = RegSetValueExA(_hKey, valueName.c_str(), 0, REG_BINARY,
                                 data.data(), static_cast<DWORD>(data.size()));

    if (result != ERROR_SUCCESS)
    {
        LogError("WriteRegistryValue", result);
        return false;
    }

    return true;
}

bool SecretStorage::ReadRegistryValue(const std::string& valueName, std::vector<BYTE>& data)
{
    if (!OpenRegistryKey())
    {
        return false;
    }

    DWORD dataSize = 0;
    DWORD dataType = 0;

    // Get size first
    LONG result = RegQueryValueExA(_hKey, valueName.c_str(), nullptr, &dataType, nullptr, &dataSize);
    if (result != ERROR_SUCCESS || dataType != REG_BINARY)
    {
        return false;
    }

    // Allocate buffer and read data
    data.resize(dataSize);
    result = RegQueryValueExA(_hKey, valueName.c_str(), nullptr, &dataType, data.data(), &dataSize);

    if (result != ERROR_SUCCESS)
    {
        LogError("ReadRegistryValue", result);
        return false;
    }

    return true;
}

bool SecretStorage::DeleteRegistryValue(const std::string& valueName)
{
    if (!OpenRegistryKey())
    {
        return false;
    }

    LONG result = RegDeleteValueA(_hKey, valueName.c_str());
    return result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND;
}

bool SecretStorage::ValueExists(const std::string& valueName)
{
    if (!OpenRegistryKey())
    {
        return false;
    }

    LONG result = RegQueryValueExA(_hKey, valueName.c_str(), nullptr, nullptr, nullptr, nullptr);
    return result == ERROR_SUCCESS;
}

bool SecretStorage::EncryptWithDPAPI(const std::string& data, std::vector<BYTE>& encrypted)
{
    DATA_BLOB plaintext = { 0 };
    DATA_BLOB ciphertext = { 0 };

    plaintext.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(data.c_str()));
    plaintext.cbData = static_cast<DWORD>(data.length() + 1); // Include null terminator

    // Use DPAPI with machine scope for system-wide access
    BOOL success = CryptProtectData(&plaintext, L"2FA Client Secret", nullptr, nullptr, nullptr,
                                   CRYPTPROTECT_LOCAL_MACHINE, &ciphertext);

    if (!success)
    {
        LogError("CryptProtectData", GetLastError());
        return false;
    }

    // Copy encrypted data to output vector
    encrypted.resize(ciphertext.cbData);
    memcpy(encrypted.data(), ciphertext.pbData, ciphertext.cbData);

    // Free DPAPI allocated memory
    LocalFree(ciphertext.pbData);

    return true;
}

bool SecretStorage::DecryptWithDPAPI(const std::vector<BYTE>& encrypted, std::string& data)
{
    DATA_BLOB ciphertext = { 0 };
    DATA_BLOB plaintext = { 0 };

    ciphertext.pbData = const_cast<BYTE*>(encrypted.data());
    ciphertext.cbData = static_cast<DWORD>(encrypted.size());

    BOOL success = CryptUnprotectData(&ciphertext, nullptr, nullptr, nullptr, nullptr,
                                     CRYPTPROTECT_LOCAL_MACHINE, &plaintext);

    if (!success)
    {
        LogError("CryptUnprotectData", GetLastError());
        return false;
    }

    // Copy decrypted data (excluding null terminator)
    data.assign(reinterpret_cast<char*>(plaintext.pbData), plaintext.cbData - 1);

    // Free DPAPI allocated memory
    LocalFree(plaintext.pbData);

    return true;
}

std::string SecretStorage::GenerateMachineGUID()
{
    UUID uuid;
    RPC_STATUS status = UuidCreate(&uuid);
    
    if (status != RPC_S_OK && status != RPC_S_UUID_LOCAL_ONLY)
    {
        ApplicationLogger::LogError(L"GenerateMachineGUID: Failed to create UUID");
        return "";
    }

    RPC_CSTR uuidString;
    status = UuidToStringA(&uuid, &uuidString);
    
    if (status != RPC_S_OK)
    {
        ApplicationLogger::LogError(L"GenerateMachineGUID: Failed to convert UUID to string");
        return "";
    }

    std::string result(reinterpret_cast<char*>(uuidString));
    RpcStringFreeA(&uuidString);

    ApplicationLogger::LogInfo(L"Generated new machine GUID");
    return result;
}

bool SecretStorage::IsValidSecret(const std::string& secret)
{
    // Check if secret has correct prefix and reasonable length
    return secret.length() > 10 && (secret.substr(0, 3) == "cs_" || secret.substr(0, 3) == "dt_" || secret.substr(0, 3) == "mt_");
}

void SecretStorage::LogError(const std::string& operation, DWORD errorCode)
{
    std::wstringstream ss;
    ss << L"SecretStorage::" << operation.c_str() << L" failed with error code: " << errorCode;
    ApplicationLogger::LogError(ss.str());
    
    std::stringstream errorSs;
    errorSs << operation << " failed with error code: " << errorCode;
    _lastError = errorSs.str();
}

bool SecretStorage::OpenRegistryKey()
{
    if (_keyOpen)
    {
        return true;
    }

    LONG result = RegOpenKeyExA(HKEY_LOCAL_MACHINE, REGISTRY_PATH.c_str(), 0, KEY_READ, &_hKey);
    
    if (result == ERROR_SUCCESS)
    {
        _keyOpen = true;
        return true;
    }

    if (result != ERROR_FILE_NOT_FOUND)
    {
        LogError("RegOpenKeyEx", result);
    }

    return false;
}

void SecretStorage::CloseRegistryKey()
{
    if (_keyOpen && _hKey)
    {
        RegCloseKey(_hKey);
        _hKey = nullptr;
        _keyOpen = false;
    }
}

bool SecretStorage::EnsureRegistryKeyExists()
{
    if (_keyOpen)
    {
        return true;
    }

    HKEY hKey;
    DWORD disposition;
    LONG result = RegCreateKeyExA(HKEY_LOCAL_MACHINE, REGISTRY_PATH.c_str(), 0, nullptr,
                                 REG_OPTION_NON_VOLATILE, KEY_WRITE | KEY_READ, nullptr, &hKey, &disposition);

    if (result == ERROR_SUCCESS)
    {
        _hKey = hKey;
        _keyOpen = true;
        
        if (disposition == REG_CREATED_NEW_KEY)
        {
            ApplicationLogger::LogInfo(L"Created new registry key for 2FA settings");
        }
        
        return true;
    }

    LogError("RegCreateKeyEx", result);
    return false;
}