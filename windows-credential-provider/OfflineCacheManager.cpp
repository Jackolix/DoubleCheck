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
    // Validate inputs
    if (username.empty() || codeHashes.empty() || expiresAt <= time(NULL)) {
        return false;
    }

    // Ensure cache directory exists
    if (!EnsureCacheDirectory()) {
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

    // Save cache
    return SaveCache(cachePath, header, codeHashes, usedFlags);
}

bool OfflineCacheManager::ValidateOfflineOTP(
    const std::string& username,
    const std::string& otpCode
) {
    // Validate inputs
    if (username.empty() || otpCode.empty()) {
        return false;
    }

    // Hash the entered OTP code
    std::string enteredCodeHash = HashOTPCode(otpCode);

    // Load cached codes
    std::wstring cachePath = GetCachePath(username);

    CacheHeader header;
    std::vector<std::string> codeHashes;
    std::vector<bool> usedFlags;

    if (!LoadCache(cachePath, header, codeHashes, usedFlags)) {
        return false;
    }

    // Check expiration
    time_t now = time(NULL);
    if (now > header.expiresAt) {
        ClearCache(username);
        return false;
    }

    // Search for matching code
    for (size_t i = 0; i < codeHashes.size(); i++) {
        if (codeHashes[i] == enteredCodeHash) {
            // Check if already used
            if (usedFlags[i]) {
                return false;  // Replay attack prevented
            }

            // Mark as used
            if (MarkCodeAsUsed(cachePath, static_cast<DWORD>(i))) {
                return true;
            } else {
                return false;
            }
        }
    }

    return false;
}

bool OfflineCacheManager::HasValidCache(const std::string& username) {
    std::wstring cachePath = GetCachePath(username);

    // Check if file exists
    DWORD fileAttr = GetFileAttributesW(cachePath.c_str());
    if (fileAttr == INVALID_FILE_ATTRIBUTES) {
        return false;
    }

    // Load cache to check expiration
    CacheHeader header;
    std::vector<std::string> codeHashes;
    std::vector<bool> usedFlags;

    if (!LoadCache(cachePath, header, codeHashes, usedFlags)) {
        return false;
    }

    // Check expiration
    time_t now = time(NULL);
    if (now > header.expiresAt) {
        return false;
    }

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
    std::wstring cachePath = GetCachePath(username);
    DeleteFileW(cachePath.c_str());
}

void OfflineCacheManager::CleanupExpiredCaches() {
    // Get cache directory
    wchar_t programData[MAX_PATH];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, 0, programData))) {
        return;
    }

    std::wstring cacheDir = std::wstring(programData) + L"\\Enterprise2FA\\offline_cache\\";
    std::wstring searchPath = cacheDir + L"*.dat";

    WIN32_FIND_DATAW findData;
    HANDLE hFind = FindFirstFileW(searchPath.c_str(), &findData);

    if (hFind == INVALID_HANDLE_VALUE) {
        return;
    }

    do {
        std::wstring filePath = cacheDir + findData.cFileName;

        // Try to load cache
        CacheHeader header;
        std::vector<std::string> codeHashes;
        std::vector<bool> usedFlags;

        if (LoadCache(filePath, header, codeHashes, usedFlags)) {
            time_t now = time(NULL);
            if (now > header.expiresAt) {
                // Expired - delete it
                DeleteFileW(filePath.c_str());
            }
        }
    } while (FindNextFileW(hFind, &findData));

    FindClose(hFind);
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
    wchar_t programData[MAX_PATH];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_COMMON_APPDATA, NULL, 0, programData))) {
        return false;
    }

    std::wstring baseDir = std::wstring(programData) + L"\\Enterprise2FA";
    std::wstring cacheDir = baseDir + L"\\offline_cache";

    // Create base directory
    if (!CreateDirectoryW(baseDir.c_str(), NULL)) {
        DWORD error = GetLastError();
        if (error != ERROR_ALREADY_EXISTS) {
            return false;
        }
    }

    // Create cache subdirectory
    if (!CreateDirectoryW(cacheDir.c_str(), NULL)) {
        DWORD error = GetLastError();
        if (error != ERROR_ALREADY_EXISTS) {
            return false;
        }
    }

    return true;
}

bool OfflineCacheManager::EncryptData(const std::vector<BYTE>& plaintext, std::vector<BYTE>& encrypted) {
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
        return false;
    }

    // Copy encrypted data
    encrypted.assign(dataOut.pbData, dataOut.pbData + dataOut.cbData);

    // Free the memory allocated by CryptProtectData
    LocalFree(dataOut.pbData);

    return true;
}

bool OfflineCacheManager::DecryptData(const std::vector<BYTE>& encrypted, std::vector<BYTE>& plaintext) {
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
        return false;
    }

    // Copy decrypted data
    plaintext.assign(dataOut.pbData, dataOut.pbData + dataOut.cbData);

    // Free memory
    if (description) LocalFree(description);
    LocalFree(dataOut.pbData);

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
    // Read encrypted file
    std::ifstream file(cachePath, std::ios::binary);
    if (!file.is_open()) {
        return false;
    }

    // Get file size
    file.seekg(0, std::ios::end);
    size_t fileSize = file.tellg();
    file.seekg(0, std::ios::beg);

    // Read encrypted data
    std::vector<BYTE> encryptedData(fileSize);
    file.read(reinterpret_cast<char*>(encryptedData.data()), fileSize);
    file.close();

    // Decrypt
    std::vector<BYTE> decryptedData;
    if (!DecryptData(encryptedData, decryptedData)) {
        return false;
    }

    // Parse decrypted data
    if (decryptedData.size() < sizeof(CacheHeader)) {
        return false;
    }

    // Read header
    memcpy(&header, decryptedData.data(), sizeof(CacheHeader));

    // Validate version
    if (header.version != 1) {
        return false;
    }

    // Read code hashes (64 bytes each - SHA256 in hex)
    size_t offset = sizeof(CacheHeader);
    size_t hashSize = 64;

    codeHashes.clear();
    for (DWORD i = 0; i < header.codeCount; i++) {
        if (offset + hashSize > decryptedData.size()) {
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
            return false;
        }

        usedFlags.push_back(decryptedData[offset] != 0);
        offset++;
    }

    return true;
}

bool OfflineCacheManager::SaveCache(
    const std::wstring& cachePath,
    const CacheHeader& header,
    const std::vector<std::string>& codeHashes,
    const std::vector<bool>& usedFlags
) {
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

    // Encrypt
    std::vector<BYTE> encrypted;
    if (!EncryptData(plaintext, encrypted)) {
        return false;
    }

    // Write to file
    std::ofstream file(cachePath, std::ios::binary);
    if (!file.is_open()) {
        return false;
    }

    file.write(reinterpret_cast<const char*>(encrypted.data()), encrypted.size());
    file.close();

    return true;
}

bool OfflineCacheManager::MarkCodeAsUsed(const std::wstring& cachePath, DWORD codeIndex) {
    // Load cache
    CacheHeader header;
    std::vector<std::string> codeHashes;
    std::vector<bool> usedFlags;

    if (!LoadCache(cachePath, header, codeHashes, usedFlags)) {
        return false;
    }

    // Validate index
    if (codeIndex >= usedFlags.size()) {
        return false;
    }

    // Mark as used
    usedFlags[codeIndex] = true;
    header.usedCount++;

    // Save back
    return SaveCache(cachePath, header, codeHashes, usedFlags);
}
