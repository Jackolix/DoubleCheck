#pragma once

#include <windows.h>
#include <wincrypt.h>
#include <string>
#include <vector>
#include <ctime>
#include "ApplicationLogger.h"

// Offline Cache Manager - Handles caching and validation of offline OTP codes
// Uses DPAPI for encryption and SHA256 for code hashing

class OfflineCacheManager {
public:
    OfflineCacheManager();
    ~OfflineCacheManager();

    // Cache offline codes received from server after successful authentication
    // codeHashes: Array of SHA256 hashes of pre-generated TOTP codes
    // expiresAt: Unix timestamp when cache expires (typically 72 hours from now)
    bool CacheOfflineCodes(
        const std::string& username,
        const std::vector<std::string>& codeHashes,
        time_t expiresAt
    );

    // Validate an OTP code against cached codes (offline mode)
    // Returns true if code is valid and hasn't been used yet
    bool ValidateOfflineOTP(
        const std::string& username,
        const std::string& otpCode
    );

    // Check if offline cache exists and is valid for user
    bool HasValidCache(const std::string& username);

    // Get cache expiration time
    bool GetCacheExpiration(const std::string& username, time_t& expiresAt);

    // Clear cache for user (logout, expired, etc.)
    void ClearCache(const std::string& username);

    // Clear all expired caches
    void CleanupExpiredCaches();

private:
    ApplicationLogger logger;

    // Cache file structure
    struct CacheHeader {
        DWORD version;           // Cache format version (1)
        time_t expiresAt;        // Expiration timestamp
        DWORD codeCount;         // Number of cached codes
        DWORD usedCount;         // Number of codes already used
    };

    // Get cache file path for user
    std::wstring GetCachePath(const std::string& username);

    // Ensure cache directory exists
    bool EnsureCacheDirectory();

    // Encrypt data using DPAPI (Data Protection API)
    bool EncryptData(const std::vector<BYTE>& plaintext, std::vector<BYTE>& encrypted);

    // Decrypt data using DPAPI
    bool DecryptData(const std::vector<BYTE>& encrypted, std::vector<BYTE>& plaintext);

    // Hash OTP code using SHA256
    std::string HashOTPCode(const std::string& otpCode);

    // Mark a specific code as used in cache
    bool MarkCodeAsUsed(const std::wstring& cachePath, DWORD codeIndex);

    // Load cache from disk and decrypt
    bool LoadCache(
        const std::wstring& cachePath,
        CacheHeader& header,
        std::vector<std::string>& codeHashes,
        std::vector<bool>& usedFlags
    );

    // Save cache to disk with encryption
    bool SaveCache(
        const std::wstring& cachePath,
        const CacheHeader& header,
        const std::vector<std::string>& codeHashes,
        const std::vector<bool>& usedFlags
    );
};
