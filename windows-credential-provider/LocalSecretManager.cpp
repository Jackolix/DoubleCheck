//
// LocalSecretManager.cpp - Implementation of local TOTP secret storage
//

#include "LocalSecretManager.h"
#include "ApplicationLogger.h"
#include <sstream>
#include <algorithm>

#pragma comment(lib, "crypt32.lib")

const std::wstring LocalSecretManager::REGISTRY_BASE_PATH = L"SOFTWARE\\DoubleCheck\\2FA\\LocalSecrets";

LocalSecretManager::LocalSecretManager()
{
}

LocalSecretManager::~LocalSecretManager()
{
}

bool LocalSecretManager::StoreSecret(const std::string& username, const std::string& base32Secret)
{
    ApplicationLogger::GetInstance().LogInfo(L"========== STORING LOCAL SECRET START ==========", L"LocalSecretManager");
    ApplicationLogger::GetInstance().LogInfo(L"Username: " + std::wstring(username.begin(), username.end()), L"LocalSecretManager");

    // Validate the secret by trying to generate a code
    std::string testCode = _totpGenerator.GenerateCode(base32Secret);
    if (testCode.empty())
    {
        _lastError = "Invalid TOTP secret: " + _totpGenerator.GetLastError();
        ApplicationLogger::GetInstance().LogError(L"Invalid TOTP secret - cannot store", L"LocalSecretManager");
        return false;
    }

    ApplicationLogger::GetInstance().LogInfo(L"TOTP secret validated - test code generated successfully", L"LocalSecretManager");

    // Encrypt the secret with DPAPI
    std::vector<BYTE> encryptedData;
    if (!EncryptWithDPAPI(base32Secret, encryptedData))
    {
        _lastError = "Failed to encrypt secret with DPAPI";
        ApplicationLogger::GetInstance().LogError(L"DPAPI encryption failed", L"LocalSecretManager");
        return false;
    }

    ApplicationLogger::GetInstance().LogInfo(L"Secret encrypted successfully - " + std::to_wstring(encryptedData.size()) + L" bytes", L"LocalSecretManager");

    // Store in registry
    if (!WriteEncryptedSecret(username, encryptedData))
    {
        _lastError = "Failed to write encrypted secret to registry";
        ApplicationLogger::GetInstance().LogError(L"Registry write failed", L"LocalSecretManager");
        return false;
    }

    ApplicationLogger::GetInstance().LogInfo(L"========== LOCAL SECRET STORED SUCCESSFULLY ==========", L"LocalSecretManager");
    return true;
}

bool LocalSecretManager::HasSecret(const std::string& username)
{
    std::vector<BYTE> dummy;
    return ReadEncryptedSecret(username, dummy);
}

bool LocalSecretManager::ValidateWithLocalSecret(const std::string& username, const std::string& code)
{
    ApplicationLogger::GetInstance().LogInfo(L"========== LOCAL SECRET VALIDATION START ==========", L"LocalSecretManager");
    ApplicationLogger::GetInstance().LogInfo(L"Username: " + std::wstring(username.begin(), username.end()), L"LocalSecretManager");

    // Read encrypted secret
    std::vector<BYTE> encryptedData;
    if (!ReadEncryptedSecret(username, encryptedData))
    {
        _lastError = "No local secret found for user";
        ApplicationLogger::GetInstance().LogWarning(L"No local secret found for user", L"LocalSecretManager");
        return false;
    }

    ApplicationLogger::GetInstance().LogInfo(L"Encrypted secret retrieved - " + std::to_wstring(encryptedData.size()) + L" bytes", L"LocalSecretManager");

    // Decrypt with DPAPI
    std::string base32Secret;
    if (!DecryptWithDPAPI(encryptedData, base32Secret))
    {
        _lastError = "Failed to decrypt secret";
        ApplicationLogger::GetInstance().LogError(L"DPAPI decryption failed", L"LocalSecretManager");
        return false;
    }

    ApplicationLogger::GetInstance().LogInfo(L"Secret decrypted successfully", L"LocalSecretManager");

    // Validate code using TOTP generator
    bool isValid = _totpGenerator.ValidateCode(base32Secret, code, 1); // Allow 1 time window tolerance

    if (isValid)
    {
        ApplicationLogger::GetInstance().LogInfo(L"========== LOCAL SECRET VALIDATION SUCCESS ==========", L"LocalSecretManager");
    }
    else
    {
        ApplicationLogger::GetInstance().LogWarning(L"========== LOCAL SECRET VALIDATION FAILED ==========", L"LocalSecretManager");
        _lastError = "Code validation failed: " + _totpGenerator.GetLastError();
    }

    return isValid;
}

bool LocalSecretManager::RemoveSecret(const std::string& username)
{
    ApplicationLogger::GetInstance().LogInfo(L"Removing local secret for user: " + std::wstring(username.begin(), username.end()), L"LocalSecretManager");

    if (!DeleteEncryptedSecret(username))
    {
        _lastError = "Failed to delete secret from registry";
        return false;
    }

    ApplicationLogger::GetInstance().LogInfo(L"Local secret removed successfully", L"LocalSecretManager");
    return true;
}

bool LocalSecretManager::EncryptWithDPAPI(const std::string& data, std::vector<BYTE>& encrypted)
{
    DATA_BLOB DataIn;
    DATA_BLOB DataOut;

    DataIn.pbData = (BYTE*)data.data();
    DataIn.cbData = static_cast<DWORD>(data.size());

    // Encrypt using DPAPI (LocalMachine scope for system-wide access)
    if (!CryptProtectData(&DataIn, L"2FA Local Secret", NULL, NULL, NULL,
        CRYPTPROTECT_LOCAL_MACHINE, &DataOut))
    {
        DWORD error = ::GetLastError();
        ApplicationLogger::GetInstance().LogError(L"CryptProtectData failed with error: " + std::to_wstring(error), L"LocalSecretManager");
        return false;
    }

    // Copy to output vector
    encrypted.assign(DataOut.pbData, DataOut.pbData + DataOut.cbData);

    // Free DPAPI allocated memory
    LocalFree(DataOut.pbData);

    return true;
}

bool LocalSecretManager::DecryptWithDPAPI(const std::vector<BYTE>& encrypted, std::string& data)
{
    DATA_BLOB DataIn;
    DATA_BLOB DataOut;

    DataIn.pbData = (BYTE*)encrypted.data();
    DataIn.cbData = static_cast<DWORD>(encrypted.size());

    // Decrypt using DPAPI
    if (!CryptUnprotectData(&DataIn, NULL, NULL, NULL, NULL,
        CRYPTPROTECT_LOCAL_MACHINE, &DataOut))
    {
        DWORD error = ::GetLastError();
        ApplicationLogger::GetInstance().LogError(L"CryptUnprotectData failed with error: " + std::to_wstring(error), L"LocalSecretManager");
        return false;
    }

    // Copy to output string
    data.assign((char*)DataOut.pbData, DataOut.cbData);

    // Free DPAPI allocated memory
    LocalFree(DataOut.pbData);

    return true;
}

bool LocalSecretManager::WriteEncryptedSecret(const std::string& username, const std::vector<BYTE>& encryptedData)
{
    std::wstring sanitized = std::wstring(SanitizeUsername(username).begin(), SanitizeUsername(username).end());
    std::wstring regPath = REGISTRY_BASE_PATH;

    HKEY hKey;
    LONG result = RegCreateKeyExW(HKEY_LOCAL_MACHINE, regPath.c_str(), 0, NULL,
        REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL);

    if (result != ERROR_SUCCESS)
    {
        ApplicationLogger::GetInstance().LogError(L"Failed to create registry key: " + std::to_wstring(result), L"LocalSecretManager");
        return false;
    }

    result = RegSetValueExW(hKey, sanitized.c_str(), 0, REG_BINARY,
        encryptedData.data(), static_cast<DWORD>(encryptedData.size()));

    RegCloseKey(hKey);

    if (result != ERROR_SUCCESS)
    {
        ApplicationLogger::GetInstance().LogError(L"Failed to write registry value: " + std::to_wstring(result), L"LocalSecretManager");
        return false;
    }

    return true;
}

bool LocalSecretManager::ReadEncryptedSecret(const std::string& username, std::vector<BYTE>& encryptedData)
{
    std::wstring sanitized = std::wstring(SanitizeUsername(username).begin(), SanitizeUsername(username).end());
    std::wstring regPath = REGISTRY_BASE_PATH;

    HKEY hKey;
    LONG result = RegOpenKeyExW(HKEY_LOCAL_MACHINE, regPath.c_str(), 0, KEY_READ, &hKey);

    if (result != ERROR_SUCCESS)
    {
        return false; // Key doesn't exist
    }

    DWORD dataSize = 0;
    result = RegQueryValueExW(hKey, sanitized.c_str(), NULL, NULL, NULL, &dataSize);

    if (result != ERROR_SUCCESS || dataSize == 0)
    {
        RegCloseKey(hKey);
        return false;
    }

    encryptedData.resize(dataSize);
    result = RegQueryValueExW(hKey, sanitized.c_str(), NULL, NULL, encryptedData.data(), &dataSize);

    RegCloseKey(hKey);

    return (result == ERROR_SUCCESS);
}

bool LocalSecretManager::DeleteEncryptedSecret(const std::string& username)
{
    std::wstring sanitized = std::wstring(SanitizeUsername(username).begin(), SanitizeUsername(username).end());
    std::wstring regPath = REGISTRY_BASE_PATH;

    HKEY hKey;
    LONG result = RegOpenKeyExW(HKEY_LOCAL_MACHINE, regPath.c_str(), 0, KEY_WRITE, &hKey);

    if (result != ERROR_SUCCESS)
    {
        return false;
    }

    result = RegDeleteValueW(hKey, sanitized.c_str());
    RegCloseKey(hKey);

    return (result == ERROR_SUCCESS);
}

std::string LocalSecretManager::SanitizeUsername(const std::string& username)
{
    std::string sanitized = username;
    // Remove domain prefix if present (e.g., "DOMAIN\user" -> "user")
    size_t backslashPos = sanitized.find('\\');
    if (backslashPos != std::string::npos)
    {
        sanitized = sanitized.substr(backslashPos + 1);
    }

    // Convert to lowercase for consistency
    std::transform(sanitized.begin(), sanitized.end(), sanitized.begin(), ::tolower);

    return sanitized;
}

std::wstring LocalSecretManager::GetRegistryPath()
{
    return REGISTRY_BASE_PATH;
}
