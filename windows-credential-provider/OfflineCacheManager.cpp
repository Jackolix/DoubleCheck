#include "OfflineCacheManager.h"
#include <shlobj.h>
#include <sstream>
#include <iomanip>
#include <fstream>
#include <bcrypt.h>

#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "bcrypt.lib")

OfflineCacheManager::OfflineCacheManager() {
    logger.Log(L"OfflineCacheManager: Initialized", LogLevel::Info);
}

OfflineCacheManager::~OfflineCacheManager() {
    logger.Log(L"OfflineCacheManager: Destroyed", LogLevel::Info);
}

bool OfflineCacheManager::CacheOfflineCodes(
    const std::string& username,
    const std::vector<std::string>& codeHashes,
    time_t expiresAt
) {
    logger.Log(L"OfflineCacheManager::CacheOfflineCodes: Starting cache operation", LogLevel::Info);
    logger.Log(L"OfflineCacheManager::CacheOfflineCodes: Username: " + std::wstring(username.begin(), username.end()), LogLevel::Debug);
    logger.Log(L"OfflineCacheManager::CacheOfflineCodes: Code count: " + std::to_wstring(codeHashes.size()), LogLevel::Debug);

    // Validate inputs
    if (username.empty()) {
        logger.Log(L"OfflineCacheManager::CacheOfflineCodes: ERROR - Username is empty", LogLevel::Error);
        return false;
    }

    if (codeHashes.empty()) {
        logger.Log(L"OfflineCacheManager::CacheOfflineCodes: ERROR - No codes to cache", LogLevel::Error);
        return false;
    }

    if (expiresAt <= time(NULL)) {
        logger.Log(L"OfflineCacheManager::CacheOfflineCodes: ERROR - Expiration time is in the past", LogLevel::Error);
        return false;
    }

    // Log expiration info
    time_t now = time(NULL);
    time_t hoursUntilExpiry = (expiresAt - now) / 3600;
    logger.Log(L"OfflineCacheManager::CacheOfflineCodes: Cache expires in " + std::to_wstring(hoursUntilExpiry) + L" hours", LogLevel::Info);

    // Ensure cache directory exists
    if (!EnsureCacheDirectory()) {
        logger.Log(L"OfflineCacheManager::CacheOfflineCodes: ERROR - Failed to create cache directory", LogLevel::Error);
        return false;
    }

    // Create cache header
    CacheHeader header = {};
    header.version = 1;
    header.expiresAt = expiresAt;
    header.codeCount = static_cast<DWORD>(codeHashes.size());
    header.usedCount = 0;

    logger.Log(L"OfflineCacheManager::CacheOfflineCodes: Cache header created - version: " + std::to_wstring(header.version), LogLevel::Debug);

    // Initialize used flags (all false)
    std::vector<bool> usedFlags(codeHashes.size(), false);

    // Get cache file path
    std::wstring cachePath = GetCachePath(username);
    logger.Log(L"OfflineCacheManager::CacheOfflineCodes: Cache path: " + cachePath, LogLevel::Debug);

    // Save cache
    bool success = SaveCache(cachePath, header, codeHashes, usedFlags);

    if (success) {
        logger.Log(L"OfflineCacheManager::CacheOfflineCodes: SUCCESS - Cached " + std::to_wstring(codeHashes.size()) + L" codes", LogLevel::Info);
    } else {
        logger.Log(L"OfflineCacheManager::CacheOfflineCodes: ERROR - Failed to save cache", LogLevel::Error);
    }

    return success;
}

bool OfflineCacheManager::ValidateOfflineOTP(
    const std::string& username,
    const std::string& otpCode
) {
    logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: Starting offline validation", LogLevel::Info);
    logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: Username: " + std::wstring(username.begin(), username.end()), LogLevel::Debug);
    logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: OTP code: " + std::wstring(otpCode.begin(), otpCode.end()), LogLevel::Debug);

    // Validate inputs
    if (username.empty() || otpCode.empty()) {
        logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: ERROR - Invalid input parameters", LogLevel::Error);
        return false;
    }

    // Hash the entered OTP code
    std::string enteredCodeHash = HashOTPCode(otpCode);
    logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: Hashed OTP: " + std::wstring(enteredCodeHash.begin(), enteredCodeHash.end()), LogLevel::Debug);

    // Load cached codes
    std::wstring cachePath = GetCachePath(username);
    logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: Loading cache from: " + cachePath, LogLevel::Debug);

    CacheHeader header;
    std::vector<std::string> codeHashes;
    std::vector<bool> usedFlags;

    if (!LoadCache(cachePath, header, codeHashes, usedFlags)) {
        logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: ERROR - Failed to load cache", LogLevel::Error);
        return false;
    }

    logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: Loaded " + std::to_wstring(codeHashes.size()) + L" cached codes", LogLevel::Debug);

    // Check expiration
    time_t now = time(NULL);
    if (now > header.expiresAt) {
        logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: ERROR - Cache has expired", LogLevel::Error);
        time_t expiredAgo = now - header.expiresAt;
        logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: Expired " + std::to_wstring(expiredAgo / 3600) + L" hours ago", LogLevel::Debug);
        ClearCache(username);
        return false;
    }

    time_t hoursRemaining = (header.expiresAt - now) / 3600;
    logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: Cache valid for " + std::to_wstring(hoursRemaining) + L" more hours", LogLevel::Debug);

    // Search for matching code
    logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: Searching for matching code among " + std::to_wstring(codeHashes.size()) + L" codes", LogLevel::Debug);

    for (size_t i = 0; i < codeHashes.size(); i++) {
        if (codeHashes[i] == enteredCodeHash) {
            logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: Found matching code at index " + std::to_wstring(i), LogLevel::Debug);

            // Check if already used
            if (usedFlags[i]) {
                logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: ERROR - Code has already been used (replay attack prevented)", LogLevel::Warning);
                return false;
            }

            // Mark as used
            logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: Marking code as used", LogLevel::Debug);
            if (MarkCodeAsUsed(cachePath, static_cast<DWORD>(i))) {
                logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: SUCCESS - Code validated and marked as used", LogLevel::Info);
                return true;
            } else {
                logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: ERROR - Failed to mark code as used", LogLevel::Error);
                return false;
            }
        }
    }

    logger.Log(L"OfflineCacheManager::ValidateOfflineOTP: ERROR - No matching code found", LogLevel::Warning);
    return false;
}

bool OfflineCacheManager::HasValidCache(const std::string& username) {
    logger.Log(L"OfflineCacheManager::HasValidCache: Checking cache for " + std::wstring(username.begin(), username.end()), LogLevel::Debug);

    std::wstring cachePath = GetCachePath(username);

    // Check if file exists
    DWORD fileAttr = GetFileAttributesW(cachePath.c_str());
    if (fileAttr == INVALID_FILE_ATTRIBUTES) {
        logger.Log(L"OfflineCacheManager::HasValidCache: No cache file found", LogLevel::Debug);
        return false;
    }

    // Load cache to check expiration
    CacheHeader header;
    std::vector<std::string> codeHashes;
    std::vector<bool> usedFlags;

    if (!LoadCache(cachePath, header, codeHashes, usedFlags)) {
        logger.Log(L"OfflineCacheManager::HasValidCache: Cache exists but failed to load", LogLevel::Warning);
        return false;
    }

    // Check expiration
    time_t now = time(NULL);
    if (now > header.expiresAt) {
        logger.Log(L"OfflineCacheManager::HasValidCache: Cache has expired", LogLevel::Debug);
        return false;
    }

    logger.Log(L"OfflineCacheManager::HasValidCache: Valid cache found with " + std::to_wstring(codeHashes.size()) + L" codes", LogLevel::Debug);
    return true;
}

bool OfflineCacheManager::GetCacheExpiration(const std::string& username, time_t& expiresAt) {
    logger.Log(L"OfflineCacheManager::GetCacheExpiration: Getting expiration for " + std::wstring(username.begin(), username.end()), LogLevel::Debug);

    std::wstring cachePath = GetCachePath(username);

    CacheHeader header;
    std::vector<std::string> codeHashes;
    std::vector<bool> usedFlags;

    if (!LoadCache(cachePath, header, codeHashes, usedFlags)) {
        logger.Log(L"OfflineCacheManager::GetCacheExpiration: Failed to load cache", LogLevel::Debug);
        return false;
    }

    expiresAt = header.expiresAt;
    logger.Log(L"OfflineCacheManager::GetCacheExpiration: Cache expires at timestamp " + std::to_wstring(expiresAt), LogLevel::Debug);
    return true;
}

void OfflineCacheManager::ClearCache(const std::string& username) {
    logger.Log(L"OfflineCacheManager::ClearCache: Clearing cache for " + std::wstring(username.begin(), username.end()), LogLevel::Info);

    std::wstring cachePath = GetCachePath(username);

    if (DeleteFileW(cachePath.c_str())) {
        logger.Log(L"OfflineCacheManager::ClearCache: Cache file deleted successfully", LogLevel::Info);
    } else {
        DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND) {
            logger.Log(L"OfflineCacheManager::ClearCache: No cache file to delete", LogLevel::Debug);
        } else {
            logger.Log(L"OfflineCacheManager::ClearCache: ERROR - Failed to delete cache file, error code: " + std::to_wstring(error), LogLevel::Error);
        }
    }
}

void OfflineCacheManager::CleanupExpiredCaches() {
    logger.Log(L"OfflineCacheManager::CleanupExpiredCaches: Starting cleanup", LogLevel::Info);

    // Get cache directory
    wchar_t programData[MAX_PATH];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, 0, programData))) {
        logger.Log(L"OfflineCacheManager::CleanupExpiredCaches: ERROR - Failed to get ProgramData path", LogLevel::Error);
        return;
    }

    std::wstring cacheDir = std::wstring(programData) + L"\\Enterprise2FA\\offline_cache\\";

    // Find all .dat files
    std::wstring searchPath = cacheDir + L"*.dat";
    WIN32_FIND_DATAW findData;
    HANDLE hFind = FindFirstFileW(searchPath.c_str(), &findData);

    if (hFind == INVALID_HANDLE_VALUE) {
        logger.Log(L"OfflineCacheManager::CleanupExpiredCaches: No cache files found", LogLevel::Debug);
        return;
    }

    int deletedCount = 0;
    int checkedCount = 0;

    do {
        checkedCount++;
        std::wstring filePath = cacheDir + findData.cFileName;

        // Try to load cache
        CacheHeader header;
        std::vector<std::string> codeHashes;
        std::vector<bool> usedFlags;

        if (LoadCache(filePath, header, codeHashes, usedFlags)) {
            time_t now = time(NULL);
            if (now > header.expiresAt) {
                // Expired - delete it
                if (DeleteFileW(filePath.c_str())) {
                    deletedCount++;
                    logger.Log(L"OfflineCacheManager::CleanupExpiredCaches: Deleted expired cache: " + std::wstring(findData.cFileName), LogLevel::Debug);
                }
            }
        }
    } while (FindNextFileW(hFind, &findData));

    FindClose(hFind);

    logger.Log(L"OfflineCacheManager::CleanupExpiredCaches: Checked " + std::to_wstring(checkedCount) + L" files, deleted " + std::to_wstring(deletedCount) + L" expired caches", LogLevel::Info);
}

// Private helper methods

std::wstring OfflineCacheManager::GetCachePath(const std::string& username) {
    wchar_t programData[MAX_PATH];
    SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, 0, programData);

    std::wstring cacheDir = std::wstring(programData) + L"\\Enterprise2FA\\offline_cache\\";

    // Sanitize username for filename
    std::wstring safeUsername;
    for (char c : username) {
        if (isalnum(c) || c == '_' || c == '-' || c == '@' || c == '.') {
            safeUsername += static_cast<wchar_t>(c);
        } else {
            safeUsername += L'_';
        }
    }

    return cacheDir + safeUsername + L".dat";
}

bool OfflineCacheManager::EnsureCacheDirectory() {
    logger.Log(L"OfflineCacheManager::EnsureCacheDirectory: Ensuring cache directory exists", LogLevel::Debug);

    wchar_t programData[MAX_PATH];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, 0, programData))) {
        logger.Log(L"OfflineCacheManager::EnsureCacheDirectory: ERROR - Failed to get ProgramData path", LogLevel::Error);
        return false;
    }

    std::wstring baseDir = std::wstring(programData) + L"\\Enterprise2FA";
    std::wstring cacheDir = baseDir + L"\\offline_cache";

    // Create base directory
    if (!CreateDirectoryW(baseDir.c_str(), NULL)) {
        DWORD error = GetLastError();
        if (error != ERROR_ALREADY_EXISTS) {
            logger.Log(L"OfflineCacheManager::EnsureCacheDirectory: ERROR - Failed to create base directory, error: " + std::to_wstring(error), LogLevel::Error);
            return false;
        }
    }

    // Create cache subdirectory
    if (!CreateDirectoryW(cacheDir.c_str(), NULL)) {
        DWORD error = GetLastError();
        if (error != ERROR_ALREADY_EXISTS) {
            logger.Log(L"OfflineCacheManager::EnsureCacheDirectory: ERROR - Failed to create cache directory, error: " + std::to_wstring(error), LogLevel::Error);
            return false;
        }
    }

    logger.Log(L"OfflineCacheManager::EnsureCacheDirectory: Cache directory ready: " + cacheDir, LogLevel::Debug);
    return true;
}

bool OfflineCacheManager::EncryptData(const std::vector<BYTE>& plaintext, std::vector<BYTE>& encrypted) {
    logger.Log(L"OfflineCacheManager::EncryptData: Encrypting " + std::to_wstring(plaintext.size()) + L" bytes with DPAPI", LogLevel::Debug);

    DATA_BLOB dataIn;
    dataIn.pbData = const_cast<BYTE*>(plaintext.data());
    dataIn.cbData = static_cast<DWORD>(plaintext.size());

    DATA_BLOB dataOut;
    ZeroMemory(&dataOut, sizeof(dataOut));

    // Use DPAPI to encrypt (machine-specific)
    if (!CryptProtectData(
        &dataIn,
        L"Enterprise2FA Offline Cache",
        NULL,  // Optional entropy
        NULL,  // Reserved
        NULL,  // Prompt struct
        CRYPTPROTECT_LOCAL_MACHINE | CRYPTPROTECT_UI_FORBIDDEN,
        &dataOut
    )) {
        DWORD error = GetLastError();
        logger.Log(L"OfflineCacheManager::EncryptData: ERROR - DPAPI encryption failed, error: " + std::to_wstring(error), LogLevel::Error);
        return false;
    }

    // Copy encrypted data
    encrypted.assign(dataOut.pbData, dataOut.pbData + dataOut.cbData);

    // Free the memory allocated by CryptProtectData
    LocalFree(dataOut.pbData);

    logger.Log(L"OfflineCacheManager::EncryptData: SUCCESS - Encrypted to " + std::to_wstring(encrypted.size()) + L" bytes", LogLevel::Debug);
    return true;
}

bool OfflineCacheManager::DecryptData(const std::vector<BYTE>& encrypted, std::vector<BYTE>& plaintext) {
    logger.Log(L"OfflineCacheManager::DecryptData: Decrypting " + std::to_wstring(encrypted.size()) + L" bytes with DPAPI", LogLevel::Debug);

    DATA_BLOB dataIn;
    dataIn.pbData = const_cast<BYTE*>(encrypted.data());
    dataIn.cbData = static_cast<DWORD>(encrypted.size());

    DATA_BLOB dataOut;
    ZeroMemory(&dataOut, sizeof(dataOut));

    LPWSTR description = NULL;

    // Use DPAPI to decrypt
    if (!CryptUnprotectData(
        &dataIn,
        &description,
        NULL,  // Optional entropy
        NULL,  // Reserved
        NULL,  // Prompt struct
        CRYPTPROTECT_UI_FORBIDDEN,
        &dataOut
    )) {
        DWORD error = GetLastError();
        logger.Log(L"OfflineCacheManager::DecryptData: ERROR - DPAPI decryption failed, error: " + std::to_wstring(error), LogLevel::Error);
        return false;
    }

    // Copy decrypted data
    plaintext.assign(dataOut.pbData, dataOut.pbData + dataOut.cbData);

    // Free memory
    if (description) LocalFree(description);
    LocalFree(dataOut.pbData);

    logger.Log(L"OfflineCacheManager::DecryptData: SUCCESS - Decrypted to " + std::to_wstring(plaintext.size()) + L" bytes", LogLevel::Debug);
    return true;
}

std::string OfflineCacheManager::HashOTPCode(const std::string& otpCode) {
    logger.Log(L"OfflineCacheManager::HashOTPCode: Hashing OTP code", LogLevel::Debug);

    BCRYPT_ALG_HANDLE hAlg = NULL;
    BCRYPT_HASH_HANDLE hHash = NULL;
    NTSTATUS status = STATUS_UNSUCCESSFUL;
    DWORD hashLength = 0;
    DWORD resultLength = 0;

    // Open algorithm provider
    status = BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, NULL, 0);
    if (!BCRYPT_SUCCESS(status)) {
        logger.Log(L"OfflineCacheManager::HashOTPCode: ERROR - Failed to open algorithm provider", LogLevel::Error);
        return "";
    }

    // Get hash length
    status = BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH, (PBYTE)&hashLength, sizeof(DWORD), &resultLength, 0);
    if (!BCRYPT_SUCCESS(status)) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        logger.Log(L"OfflineCacheManager::HashOTPCode: ERROR - Failed to get hash length", LogLevel::Error);
        return "";
    }

    // Create hash
    status = BCryptCreateHash(hAlg, &hHash, NULL, 0, NULL, 0, 0);
    if (!BCRYPT_SUCCESS(status)) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        logger.Log(L"OfflineCacheManager::HashOTPCode: ERROR - Failed to create hash", LogLevel::Error);
        return "";
    }

    // Hash data
    status = BCryptHashData(hHash, (PBYTE)otpCode.data(), static_cast<ULONG>(otpCode.length()), 0);
    if (!BCRYPT_SUCCESS(status)) {
        BCryptDestroyHash(hHash);
        BCryptCloseAlgorithmProvider(hAlg, 0);
        logger.Log(L"OfflineCacheManager::HashOTPCode: ERROR - Failed to hash data", LogLevel::Error);
        return "";
    }

    // Get hash value
    std::vector<BYTE> hash(hashLength);
    status = BCryptFinishHash(hHash, hash.data(), hashLength, 0);
    if (!BCRYPT_SUCCESS(status)) {
        BCryptDestroyHash(hHash);
        BCryptCloseAlgorithmProvider(hAlg, 0);
        logger.Log(L"OfflineCacheManager::HashOTPCode: ERROR - Failed to finish hash", LogLevel::Error);
        return "";
    }

    // Cleanup
    BCryptDestroyHash(hHash);
    BCryptCloseAlgorithmProvider(hAlg, 0);

    // Convert to hex string
    std::stringstream ss;
    for (BYTE b : hash) {
        ss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(b);
    }

    logger.Log(L"OfflineCacheManager::HashOTPCode: Hash generated successfully", LogLevel::Debug);
    return ss.str();
}

bool OfflineCacheManager::LoadCache(
    const std::wstring& cachePath,
    CacheHeader& header,
    std::vector<std::string>& codeHashes,
    std::vector<bool>& usedFlags
) {
    logger.Log(L"OfflineCacheManager::LoadCache: Loading cache from " + cachePath, LogLevel::Debug);

    // Read encrypted file
    std::ifstream file(cachePath, std::ios::binary);
    if (!file.is_open()) {
        logger.Log(L"OfflineCacheManager::LoadCache: ERROR - Failed to open cache file", LogLevel::Error);
        return false;
    }

    // Get file size
    file.seekg(0, std::ios::end);
    size_t fileSize = file.tellg();
    file.seekg(0, std::ios::beg);

    logger.Log(L"OfflineCacheManager::LoadCache: File size: " + std::to_wstring(fileSize) + L" bytes", LogLevel::Debug);

    // Read encrypted data
    std::vector<BYTE> encryptedData(fileSize);
    file.read(reinterpret_cast<char*>(encryptedData.data()), fileSize);
    file.close();

    // Decrypt
    std::vector<BYTE> decryptedData;
    if (!DecryptData(encryptedData, decryptedData)) {
        logger.Log(L"OfflineCacheManager::LoadCache: ERROR - Failed to decrypt cache", LogLevel::Error);
        return false;
    }

    // Parse decrypted data
    if (decryptedData.size() < sizeof(CacheHeader)) {
        logger.Log(L"OfflineCacheManager::LoadCache: ERROR - Cache file too small", LogLevel::Error);
        return false;
    }

    // Read header
    memcpy(&header, decryptedData.data(), sizeof(CacheHeader));

    logger.Log(L"OfflineCacheManager::LoadCache: Cache version: " + std::to_wstring(header.version), LogLevel::Debug);
    logger.Log(L"OfflineCacheManager::LoadCache: Code count: " + std::to_wstring(header.codeCount), LogLevel::Debug);
    logger.Log(L"OfflineCacheManager::LoadCache: Used count: " + std::to_wstring(header.usedCount), LogLevel::Debug);

    // Validate version
    if (header.version != 1) {
        logger.Log(L"OfflineCacheManager::LoadCache: ERROR - Unsupported cache version: " + std::to_wstring(header.version), LogLevel::Error);
        return false;
    }

    // Read code hashes (64 bytes each - SHA256 in hex)
    size_t offset = sizeof(CacheHeader);
    size_t hashSize = 64;  // SHA256 in hex = 64 characters

    codeHashes.clear();
    for (DWORD i = 0; i < header.codeCount; i++) {
        if (offset + hashSize > decryptedData.size()) {
            logger.Log(L"OfflineCacheManager::LoadCache: ERROR - Truncated cache file", LogLevel::Error);
            return false;
        }

        std::string hash(reinterpret_cast<char*>(decryptedData.data() + offset), hashSize);
        codeHashes.push_back(hash);
        offset += hashSize;
    }

    // Read used flags (1 byte per code)
    usedFlags.clear();
    for (DWORD i = 0; i < header.codeCount; i++) {
        if (offset >= decryptedData.size()) {
            logger.Log(L"OfflineCacheManager::LoadCache: ERROR - Missing used flags in cache", LogLevel::Error);
            return false;
        }

        usedFlags.push_back(decryptedData[offset] != 0);
        offset++;
    }

    logger.Log(L"OfflineCacheManager::LoadCache: SUCCESS - Loaded " + std::to_wstring(codeHashes.size()) + L" codes", LogLevel::Info);
    return true;
}

bool OfflineCacheManager::SaveCache(
    const std::wstring& cachePath,
    const CacheHeader& header,
    const std::vector<std::string>& codeHashes,
    const std::vector<bool>& usedFlags
) {
    logger.Log(L"OfflineCacheManager::SaveCache: Saving cache to " + cachePath, LogLevel::Debug);
    logger.Log(L"OfflineCacheManager::SaveCache: Code count: " + std::to_wstring(codeHashes.size()), LogLevel::Debug);

    // Build plaintext data
    std::vector<BYTE> plaintext;

    // Write header
    const BYTE* headerBytes = reinterpret_cast<const BYTE*>(&header);
    plaintext.insert(plaintext.end(), headerBytes, headerBytes + sizeof(CacheHeader));

    // Write code hashes
    for (const auto& hash : codeHashes) {
        plaintext.insert(plaintext.end(), hash.begin(), hash.end());
    }

    // Write used flags
    for (bool used : usedFlags) {
        plaintext.push_back(used ? 1 : 0);
    }

    logger.Log(L"OfflineCacheManager::SaveCache: Plaintext size: " + std::to_wstring(plaintext.size()) + L" bytes", LogLevel::Debug);

    // Encrypt
    std::vector<BYTE> encrypted;
    if (!EncryptData(plaintext, encrypted)) {
        logger.Log(L"OfflineCacheManager::SaveCache: ERROR - Failed to encrypt cache", LogLevel::Error);
        return false;
    }

    // Write to file
    std::ofstream file(cachePath, std::ios::binary);
    if (!file.is_open()) {
        logger.Log(L"OfflineCacheManager::SaveCache: ERROR - Failed to create cache file", LogLevel::Error);
        return false;
    }

    file.write(reinterpret_cast<const char*>(encrypted.data()), encrypted.size());
    file.close();

    logger.Log(L"OfflineCacheManager::SaveCache: SUCCESS - Saved " + std::to_wstring(encrypted.size()) + L" encrypted bytes", LogLevel::Info);
    return true;
}

bool OfflineCacheManager::MarkCodeAsUsed(const std::wstring& cachePath, DWORD codeIndex) {
    logger.Log(L"OfflineCacheManager::MarkCodeAsUsed: Marking code index " + std::to_wstring(codeIndex) + L" as used", LogLevel::Debug);

    // Load cache
    CacheHeader header;
    std::vector<std::string> codeHashes;
    std::vector<bool> usedFlags;

    if (!LoadCache(cachePath, header, codeHashes, usedFlags)) {
        logger.Log(L"OfflineCacheManager::MarkCodeAsUsed: ERROR - Failed to load cache", LogLevel::Error);
        return false;
    }

    // Validate index
    if (codeIndex >= usedFlags.size()) {
        logger.Log(L"OfflineCacheManager::MarkCodeAsUsed: ERROR - Invalid code index", LogLevel::Error);
        return false;
    }

    // Mark as used
    usedFlags[codeIndex] = true;
    header.usedCount++;

    logger.Log(L"OfflineCacheManager::MarkCodeAsUsed: Total used codes: " + std::to_wstring(header.usedCount) + L" / " + std::to_wstring(header.codeCount), LogLevel::Debug);

    // Save back
    if (!SaveCache(cachePath, header, codeHashes, usedFlags)) {
        logger.Log(L"OfflineCacheManager::MarkCodeAsUsed: ERROR - Failed to save cache", LogLevel::Error);
        return false;
    }

    logger.Log(L"OfflineCacheManager::MarkCodeAsUsed: SUCCESS - Code marked as used", LogLevel::Info);
    return true;
}
