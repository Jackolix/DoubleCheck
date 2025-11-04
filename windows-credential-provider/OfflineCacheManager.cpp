#include "OfflineCacheManager.h"
#include "ApplicationLogger.h"
#include <shlobj.h>
#include <sstream>
#include <iomanip>
#include <fstream>
#include <bcrypt.h>

#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "bcrypt.lib")

OfflineCacheManager::OfflineCacheManager() {
}

OfflineCacheManager::~OfflineCacheManager() {
}

bool OfflineCacheManager::CacheOfflineCodes(
    const std::string& username,
    const std::vector<std::string>& codeHashes,
    time_t expiresAt
) {
    ApplicationLogger& logger = ApplicationLogger::GetInstance();
    std::wstring wUsername(username.begin(), username.end());

    logger.LogInfo(L"========== CACHING OFFLINE CODES START ==========", L"OfflineCacheManager");
    logger.LogInfo(L"Username: " + wUsername, L"OfflineCacheManager");
    logger.LogInfo(L"Code count: " + std::to_wstring(codeHashes.size()), L"OfflineCacheManager");

    time_t now = time(NULL);
    time_t hoursUntilExpiry = (expiresAt - now) / 3600;
    logger.LogInfo(L"Valid for " + std::to_wstring(hoursUntilExpiry) + L" hours", L"OfflineCacheManager");

    // Validate inputs
    if (username.empty() || codeHashes.empty() || expiresAt <= time(NULL)) {
        logger.LogError(L"Invalid input parameters for cache operation", L"OfflineCacheManager");
        if (username.empty()) logger.LogError(L"Username is empty", L"OfflineCacheManager");
        if (codeHashes.empty()) logger.LogError(L"Code hashes are empty", L"OfflineCacheManager");
        if (expiresAt <= time(NULL)) logger.LogError(L"Expiration time is in the past", L"OfflineCacheManager");
        return false;
    }

    // Ensure cache directory exists
    if (!EnsureCacheDirectory()) {
        logger.LogError(L"Failed to create cache directory", L"OfflineCacheManager");
        return false;
    }

    // Create cache header
    CacheHeader header = {};
    header.version = 1;
    header.expiresAt = expiresAt;
    header.codeCount = static_cast<DWORD>(codeHashes.size());
    header.usedCount = 0;

    // Initialize used flags (all false)
    std::vector<bool> usedFlags(codeHashes.size(), false);

    // Get cache file path
    std::wstring cachePath = GetCachePath(username);
    logger.LogDebug(L"Cache path: " + cachePath, L"OfflineCacheManager");

    // Save cache
    bool success = SaveCache(cachePath, header, codeHashes, usedFlags);

    if (success) {
        logger.LogInfo(L"========== OFFLINE CODES CACHED SUCCESSFULLY ==========", L"OfflineCacheManager");
    } else {
        logger.LogError(L"========== FAILED TO CACHE OFFLINE CODES ==========", L"OfflineCacheManager");
    }

    return success;
}

bool OfflineCacheManager::ValidateOfflineOTP(
    const std::string& username,
    const std::string& otpCode
) {
    ApplicationLogger& logger = ApplicationLogger::GetInstance();
    std::wstring wUsername(username.begin(), username.end());

    logger.LogInfo(L"========== OFFLINE OTP VALIDATION START ==========", L"OfflineCacheManager");
    logger.LogInfo(L"Username: " + wUsername, L"OfflineCacheManager");
    logger.LogDebug(L"OTP code length: " + std::to_wstring(otpCode.length()), L"OfflineCacheManager");

    // Validate inputs
    if (username.empty() || otpCode.empty()) {
        logger.LogError(L"Invalid input: username or OTP code is empty", L"OfflineCacheManager");
        return false;
    }

    // Hash the entered OTP code
    logger.LogDebug(L"Hashing entered OTP code", L"OfflineCacheManager");
    std::string enteredCodeHash = HashOTPCode(otpCode);
    if (enteredCodeHash.empty()) {
        logger.LogError(L"Failed to hash OTP code", L"OfflineCacheManager");
        return false;
    }

    // Load cached codes
    std::wstring cachePath = GetCachePath(username);
    logger.LogDebug(L"Loading cache from: " + cachePath, L"OfflineCacheManager");

    CacheHeader header;
    std::vector<std::string> codeHashes;
    std::vector<bool> usedFlags;

    if (!LoadCache(cachePath, header, codeHashes, usedFlags)) {
        logger.LogError(L"Failed to load cache file", L"OfflineCacheManager");
        return false;
    }

    logger.LogInfo(L"Cache loaded successfully - Total codes: " + std::to_wstring(header.codeCount) +
                   L", Used: " + std::to_wstring(header.usedCount), L"OfflineCacheManager");

    // Check expiration
    time_t now = time(NULL);
    if (now > header.expiresAt) {
        time_t expiredAgo = (now - header.expiresAt) / 60; // minutes
        logger.LogWarning(L"Cache expired " + std::to_wstring(expiredAgo) + L" minutes ago", L"OfflineCacheManager");
        ClearCache(username);
        return false;
    }

    time_t timeRemaining = (header.expiresAt - now) / 3600; // hours
    logger.LogInfo(L"Cache valid for " + std::to_wstring(timeRemaining) + L" more hours", L"OfflineCacheManager");

    // Search for matching code
    logger.LogDebug(L"Searching for matching code hash", L"OfflineCacheManager");
    for (size_t i = 0; i < codeHashes.size(); i++) {
        if (codeHashes[i] == enteredCodeHash) {
            logger.LogInfo(L"Code hash matched at index " + std::to_wstring(i), L"OfflineCacheManager");

            // Check if already used
            if (usedFlags[i]) {
                logger.LogWarning(L"Code at index " + std::to_wstring(i) + L" was already used (replay attack prevented)", L"OfflineCacheManager");
                logger.LogInfo(L"========== OFFLINE OTP VALIDATION FAILED - CODE REUSED ==========", L"OfflineCacheManager");
                return false;  // Replay attack prevented
            }

            // Mark as used
            logger.LogInfo(L"Marking code at index " + std::to_wstring(i) + L" as used", L"OfflineCacheManager");
            if (MarkCodeAsUsed(cachePath, static_cast<DWORD>(i))) {
                logger.LogInfo(L"========== OFFLINE OTP VALIDATION SUCCESS ==========", L"OfflineCacheManager");
                return true;
            } else {
                logger.LogError(L"Failed to mark code as used at index " + std::to_wstring(i), L"OfflineCacheManager");
                logger.LogInfo(L"========== OFFLINE OTP VALIDATION FAILED - SAVE ERROR ==========", L"OfflineCacheManager");
                return false;
            }
        }
    }

    logger.LogWarning(L"No matching code hash found in cache", L"OfflineCacheManager");
    logger.LogInfo(L"========== OFFLINE OTP VALIDATION FAILED - NO MATCH ==========", L"OfflineCacheManager");
    return false;
}

bool OfflineCacheManager::HasValidCache(const std::string& username) {
    ApplicationLogger& logger = ApplicationLogger::GetInstance();
    std::wstring wUsername(username.begin(), username.end());

    logger.LogDebug(L"Checking if valid offline cache exists for user: " + wUsername, L"OfflineCacheManager");

    std::wstring cachePath = GetCachePath(username);

    // Check if file exists
    DWORD fileAttr = GetFileAttributesW(cachePath.c_str());
    if (fileAttr == INVALID_FILE_ATTRIBUTES) {
        DWORD error = GetLastError();
        logger.LogDebug(L"Cache file does not exist (error: " + std::to_wstring(error) + L")", L"OfflineCacheManager");
        return false;
    }

    logger.LogDebug(L"Cache file exists, checking validity", L"OfflineCacheManager");

    // Load cache to check expiration
    CacheHeader header;
    std::vector<std::string> codeHashes;
    std::vector<bool> usedFlags;

    if (!LoadCache(cachePath, header, codeHashes, usedFlags)) {
        logger.LogDebug(L"Cache file exists but failed to load", L"OfflineCacheManager");
        return false;
    }

    // Check expiration
    time_t now = time(NULL);
    if (now > header.expiresAt) {
        time_t expiredAgo = (now - header.expiresAt) / 60; // minutes
        logger.LogDebug(L"Cache expired " + std::to_wstring(expiredAgo) + L" minutes ago", L"OfflineCacheManager");
        return false;
    }

    time_t hoursRemaining = (header.expiresAt - now) / 3600;
    logger.LogInfo(L"Valid offline cache found for user " + wUsername + L" - valid for " +
                   std::to_wstring(hoursRemaining) + L" more hours", L"OfflineCacheManager");

    return true;
}

bool OfflineCacheManager::GetCacheExpiration(const std::string& username, time_t& expiresAt) {
    std::wstring cachePath = GetCachePath(username);

    CacheHeader header;
    std::vector<std::string> codeHashes;
    std::vector<bool> usedFlags;

    if (!LoadCache(cachePath, header, codeHashes, usedFlags)) {
        return false;
    }

    expiresAt = header.expiresAt;
    return true;
}

void OfflineCacheManager::ClearCache(const std::string& username) {
    ApplicationLogger& logger = ApplicationLogger::GetInstance();
    std::wstring wUsername(username.begin(), username.end());
    std::wstring cachePath = GetCachePath(username);

    logger.LogInfo(L"Clearing offline cache for user: " + wUsername, L"OfflineCacheManager");
    logger.LogDebug(L"Deleting cache file: " + cachePath, L"OfflineCacheManager");

    if (DeleteFileW(cachePath.c_str())) {
        logger.LogInfo(L"Cache file deleted successfully", L"OfflineCacheManager");
    } else {
        DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND) {
            logger.LogDebug(L"Cache file does not exist (already deleted)", L"OfflineCacheManager");
        } else {
            logger.LogWarning(L"Failed to delete cache file (error: " + std::to_wstring(error) + L")", L"OfflineCacheManager");
        }
    }
}

void OfflineCacheManager::CleanupExpiredCaches() {
    ApplicationLogger& logger = ApplicationLogger::GetInstance();
    logger.LogInfo(L"Starting cleanup of expired offline caches", L"OfflineCacheManager");

    // Get cache directory
    wchar_t programData[MAX_PATH];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, 0, programData))) {
        logger.LogError(L"Failed to get ProgramData path for cache cleanup", L"OfflineCacheManager");
        return;
    }

    std::wstring cacheDir = std::wstring(programData) + L"\\Enterprise2FA\\offline_cache\\";
    std::wstring searchPath = cacheDir + L"*.dat";

    logger.LogDebug(L"Searching for cache files in: " + cacheDir, L"OfflineCacheManager");

    WIN32_FIND_DATAW findData;
    HANDLE hFind = FindFirstFileW(searchPath.c_str(), &findData);

    if (hFind == INVALID_HANDLE_VALUE) {
        logger.LogDebug(L"No cache files found for cleanup", L"OfflineCacheManager");
        return;
    }

    int filesChecked = 0;
    int filesDeleted = 0;

    do {
        std::wstring filePath = cacheDir + findData.cFileName;
        filesChecked++;

        logger.LogDebug(L"Checking cache file: " + std::wstring(findData.cFileName), L"OfflineCacheManager");

        // Try to load cache
        CacheHeader header;
        std::vector<std::string> codeHashes;
        std::vector<bool> usedFlags;

        if (LoadCache(filePath, header, codeHashes, usedFlags)) {
            time_t now = time(NULL);
            if (now > header.expiresAt) {
                time_t expiredAgo = (now - header.expiresAt) / 3600; // hours
                logger.LogInfo(L"Deleting expired cache: " + std::wstring(findData.cFileName) +
                              L" (expired " + std::to_wstring(expiredAgo) + L" hours ago)", L"OfflineCacheManager");

                if (DeleteFileW(filePath.c_str())) {
                    filesDeleted++;
                    logger.LogDebug(L"Successfully deleted expired cache", L"OfflineCacheManager");
                } else {
                    DWORD error = GetLastError();
                    logger.LogWarning(L"Failed to delete expired cache (error: " + std::to_wstring(error) + L")", L"OfflineCacheManager");
                }
            }
        } else {
            logger.LogWarning(L"Could not load cache file: " + std::wstring(findData.cFileName), L"OfflineCacheManager");
        }
    } while (FindNextFileW(hFind, &findData));

    FindClose(hFind);

    logger.LogInfo(L"Cache cleanup completed - Checked: " + std::to_wstring(filesChecked) +
                   L", Deleted: " + std::to_wstring(filesDeleted), L"OfflineCacheManager");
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
    ApplicationLogger& logger = ApplicationLogger::GetInstance();

    wchar_t programData[MAX_PATH];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, 0, programData))) {
        logger.LogError(L"Failed to get ProgramData path", L"OfflineCacheManager");
        return false;
    }

    std::wstring baseDir = std::wstring(programData) + L"\\Enterprise2FA";
    std::wstring cacheDir = baseDir + L"\\offline_cache";

    logger.LogDebug(L"Ensuring cache directory exists: " + cacheDir, L"OfflineCacheManager");

    // Create base directory
    if (!CreateDirectoryW(baseDir.c_str(), NULL)) {
        DWORD error = GetLastError();
        if (error != ERROR_ALREADY_EXISTS) {
            logger.LogError(L"Failed to create base directory (error: " + std::to_wstring(error) + L")", L"OfflineCacheManager");
            return false;
        }
        logger.LogDebug(L"Base directory already exists", L"OfflineCacheManager");
    } else {
        logger.LogDebug(L"Created base directory", L"OfflineCacheManager");
    }

    // Create cache subdirectory
    if (!CreateDirectoryW(cacheDir.c_str(), NULL)) {
        DWORD error = GetLastError();
        if (error != ERROR_ALREADY_EXISTS) {
            logger.LogError(L"Failed to create cache directory (error: " + std::to_wstring(error) + L")", L"OfflineCacheManager");
            return false;
        }
        logger.LogDebug(L"Cache directory already exists", L"OfflineCacheManager");
    } else {
        logger.LogDebug(L"Created cache directory", L"OfflineCacheManager");
    }

    logger.LogDebug(L"Cache directory ready", L"OfflineCacheManager");
    return true;
}

bool OfflineCacheManager::EncryptData(const std::vector<BYTE>& plaintext, std::vector<BYTE>& encrypted) {
    ApplicationLogger& logger = ApplicationLogger::GetInstance();

    logger.LogDebug(L"Encrypting data using DPAPI - size: " + std::to_wstring(plaintext.size()) + L" bytes", L"OfflineCacheManager");

    DATA_BLOB dataIn;
    dataIn.pbData = const_cast<BYTE*>(plaintext.data());
    dataIn.cbData = static_cast<DWORD>(plaintext.size());

    DATA_BLOB dataOut;
    ZeroMemory(&dataOut, sizeof(dataOut));

    // Use DPAPI to encrypt (machine-specific)
    if (!CryptProtectData(
        &dataIn,
        L"Enterprise2FA Offline Cache",
        NULL,
        NULL,
        NULL,
        CRYPTPROTECT_LOCAL_MACHINE | CRYPTPROTECT_UI_FORBIDDEN,
        &dataOut
    )) {
        DWORD error = GetLastError();
        logger.LogError(L"DPAPI encryption failed (error: " + std::to_wstring(error) + L")", L"OfflineCacheManager");
        return false;
    }

    // Copy encrypted data
    encrypted.assign(dataOut.pbData, dataOut.pbData + dataOut.cbData);

    // Free the memory allocated by CryptProtectData
    LocalFree(dataOut.pbData);

    logger.LogDebug(L"Encryption successful - encrypted size: " + std::to_wstring(encrypted.size()) + L" bytes", L"OfflineCacheManager");
    return true;
}

bool OfflineCacheManager::DecryptData(const std::vector<BYTE>& encrypted, std::vector<BYTE>& plaintext) {
    ApplicationLogger& logger = ApplicationLogger::GetInstance();

    logger.LogDebug(L"Decrypting data using DPAPI - size: " + std::to_wstring(encrypted.size()) + L" bytes", L"OfflineCacheManager");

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
        NULL,
        NULL,
        NULL,
        CRYPTPROTECT_UI_FORBIDDEN,
        &dataOut
    )) {
        DWORD error = GetLastError();
        logger.LogError(L"DPAPI decryption failed (error: " + std::to_wstring(error) + L")", L"OfflineCacheManager");
        logger.LogError(L"Possible causes: cache created on different machine, cache corruption, or wrong user context", L"OfflineCacheManager");
        return false;
    }

    // Copy decrypted data
    plaintext.assign(dataOut.pbData, dataOut.pbData + dataOut.cbData);

    // Free memory
    if (description) LocalFree(description);
    LocalFree(dataOut.pbData);

    logger.LogDebug(L"Decryption successful - decrypted size: " + std::to_wstring(plaintext.size()) + L" bytes", L"OfflineCacheManager");
    return true;
}

std::string OfflineCacheManager::HashOTPCode(const std::string& otpCode) {
    BCRYPT_ALG_HANDLE hAlg = NULL;
    BCRYPT_HASH_HANDLE hHash = NULL;
    NTSTATUS status = 0;
    DWORD hashLength = 0;
    DWORD resultLength = 0;

    // Open algorithm provider
    status = BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, NULL, 0);
    if (status < 0) {
        return "";
    }

    // Get hash length
    status = BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH, (PBYTE)&hashLength, sizeof(DWORD), &resultLength, 0);
    if (status < 0) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return "";
    }

    // Create hash
    status = BCryptCreateHash(hAlg, &hHash, NULL, 0, NULL, 0, 0);
    if (status < 0) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return "";
    }

    // Hash data
    status = BCryptHashData(hHash, (PBYTE)otpCode.data(), static_cast<ULONG>(otpCode.length()), 0);
    if (status < 0) {
        BCryptDestroyHash(hHash);
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return "";
    }

    // Get hash value
    std::vector<BYTE> hash(hashLength);
    status = BCryptFinishHash(hHash, hash.data(), hashLength, 0);
    if (status < 0) {
        BCryptDestroyHash(hHash);
        BCryptCloseAlgorithmProvider(hAlg, 0);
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

    return ss.str();
}

bool OfflineCacheManager::LoadCache(
    const std::wstring& cachePath,
    CacheHeader& header,
    std::vector<std::string>& codeHashes,
    std::vector<bool>& usedFlags
) {
    ApplicationLogger& logger = ApplicationLogger::GetInstance();

    logger.LogDebug(L"Loading cache from: " + cachePath, L"OfflineCacheManager");

    // Read encrypted file
    std::ifstream file(cachePath, std::ios::binary);
    if (!file.is_open()) {
        logger.LogError(L"Failed to open cache file for reading", L"OfflineCacheManager");
        return false;
    }

    // Get file size
    file.seekg(0, std::ios::end);
    size_t fileSize = file.tellg();
    file.seekg(0, std::ios::beg);

    logger.LogDebug(L"Cache file size: " + std::to_wstring(fileSize) + L" bytes", L"OfflineCacheManager");

    // Read encrypted data
    std::vector<BYTE> encryptedData(fileSize);
    file.read(reinterpret_cast<char*>(encryptedData.data()), fileSize);
    file.close();

    if (file.fail()) {
        logger.LogError(L"Failed to read cache file contents", L"OfflineCacheManager");
        return false;
    }

    logger.LogDebug(L"Cache file read successfully, decrypting...", L"OfflineCacheManager");

    // Decrypt
    std::vector<BYTE> decryptedData;
    if (!DecryptData(encryptedData, decryptedData)) {
        logger.LogError(L"Failed to decrypt cache file", L"OfflineCacheManager");
        return false;
    }

    // Parse decrypted data
    if (decryptedData.size() < sizeof(CacheHeader)) {
        logger.LogError(L"Cache file too small - corrupted or invalid", L"OfflineCacheManager");
        return false;
    }

    // Read header
    memcpy(&header, decryptedData.data(), sizeof(CacheHeader));

    logger.LogDebug(L"Cache header - Version: " + std::to_wstring(header.version) +
                   L", Code count: " + std::to_wstring(header.codeCount) +
                   L", Used count: " + std::to_wstring(header.usedCount), L"OfflineCacheManager");

    // Validate version
    if (header.version != 1) {
        logger.LogError(L"Invalid cache version: " + std::to_wstring(header.version), L"OfflineCacheManager");
        return false;
    }

    // Read code hashes (64 bytes each - SHA256 in hex)
    size_t offset = sizeof(CacheHeader);
    size_t hashSize = 64;

    codeHashes.clear();
    for (DWORD i = 0; i < header.codeCount; i++) {
        if (offset + hashSize > decryptedData.size()) {
            logger.LogError(L"Cache file truncated while reading code hashes", L"OfflineCacheManager");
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
            logger.LogError(L"Cache file truncated while reading used flags", L"OfflineCacheManager");
            return false;
        }

        usedFlags.push_back(decryptedData[offset] != 0);
        offset++;
    }

    logger.LogInfo(L"Cache loaded successfully - " + std::to_wstring(header.codeCount) +
                  L" codes, " + std::to_wstring(header.usedCount) + L" used", L"OfflineCacheManager");

    return true;
}

bool OfflineCacheManager::SaveCache(
    const std::wstring& cachePath,
    const CacheHeader& header,
    const std::vector<std::string>& codeHashes,
    const std::vector<bool>& usedFlags
) {
    ApplicationLogger& logger = ApplicationLogger::GetInstance();

    logger.LogDebug(L"Saving cache to: " + cachePath, L"OfflineCacheManager");
    logger.LogDebug(L"Cache contains " + std::to_wstring(header.codeCount) + L" codes, " +
                   std::to_wstring(header.usedCount) + L" used", L"OfflineCacheManager");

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

    logger.LogDebug(L"Built plaintext cache data - size: " + std::to_wstring(plaintext.size()) + L" bytes", L"OfflineCacheManager");

    // Encrypt
    std::vector<BYTE> encrypted;
    if (!EncryptData(plaintext, encrypted)) {
        logger.LogError(L"Failed to encrypt cache data", L"OfflineCacheManager");
        return false;
    }

    // Write to file
    std::ofstream file(cachePath, std::ios::binary);
    if (!file.is_open()) {
        logger.LogError(L"Failed to open cache file for writing", L"OfflineCacheManager");
        return false;
    }

    file.write(reinterpret_cast<const char*>(encrypted.data()), encrypted.size());
    file.close();

    if (file.fail()) {
        logger.LogError(L"Failed to write cache file", L"OfflineCacheManager");
        return false;
    }

    logger.LogInfo(L"Cache saved successfully - " + std::to_wstring(encrypted.size()) + L" bytes written", L"OfflineCacheManager");
    return true;
}

bool OfflineCacheManager::MarkCodeAsUsed(const std::wstring& cachePath, DWORD codeIndex) {
    ApplicationLogger& logger = ApplicationLogger::GetInstance();

    logger.LogDebug(L"Marking code at index " + std::to_wstring(codeIndex) + L" as used", L"OfflineCacheManager");

    // Load cache
    CacheHeader header;
    std::vector<std::string> codeHashes;
    std::vector<bool> usedFlags;

    if (!LoadCache(cachePath, header, codeHashes, usedFlags)) {
        logger.LogError(L"Failed to load cache for marking code as used", L"OfflineCacheManager");
        return false;
    }

    // Validate index
    if (codeIndex >= usedFlags.size()) {
        logger.LogError(L"Invalid code index " + std::to_wstring(codeIndex) +
                       L" (max: " + std::to_wstring(usedFlags.size() - 1) + L")", L"OfflineCacheManager");
        return false;
    }

    // Mark as used
    usedFlags[codeIndex] = true;
    header.usedCount++;

    logger.LogDebug(L"Code marked as used, updating cache - new used count: " +
                   std::to_wstring(header.usedCount) + L"/" + std::to_wstring(header.codeCount), L"OfflineCacheManager");

    // Save back
    if (!SaveCache(cachePath, header, codeHashes, usedFlags)) {
        logger.LogError(L"Failed to save cache after marking code as used", L"OfflineCacheManager");
        return false;
    }

    logger.LogInfo(L"Code successfully marked as used - " + std::to_wstring(header.usedCount) +
                  L"/" + std::to_wstring(header.codeCount) + L" codes used", L"OfflineCacheManager");

    return true;
}
