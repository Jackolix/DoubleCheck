//
// LocalSecretManager.h - Manages locally stored TOTP secrets for indefinite offline validation
//

#pragma once

#include <windows.h>
#include <string>
#include <dpapi.h>
#include "TOTPGenerator.h"

class LocalSecretManager
{
public:
    LocalSecretManager();
    ~LocalSecretManager();

    // Store TOTP secret locally (DPAPI encrypted)
    bool StoreSecret(const std::string& username, const std::string& base32Secret);

    // Check if user has a locally stored secret
    bool HasSecret(const std::string& username);

    // Validate OTP code using locally stored secret
    bool ValidateWithLocalSecret(const std::string& username, const std::string& code);

    // Remove locally stored secret
    bool RemoveSecret(const std::string& username);

    // Get last error message
    std::string GetLastError() const { return _lastError; }

private:
    // Registry operations
    bool WriteEncryptedSecret(const std::string& username, const std::vector<BYTE>& encryptedData);
    bool ReadEncryptedSecret(const std::string& username, std::vector<BYTE>& encryptedData);
    bool DeleteEncryptedSecret(const std::string& username);

    // DPAPI encryption/decryption
    bool EncryptWithDPAPI(const std::string& data, std::vector<BYTE>& encrypted);
    bool DecryptWithDPAPI(const std::vector<BYTE>& encrypted, std::string& data);

    // Utility
    std::string SanitizeUsername(const std::string& username);
    std::wstring GetRegistryPath();

    TOTPGenerator _totpGenerator;
    std::string _lastError;

    static const std::wstring REGISTRY_BASE_PATH;
};
