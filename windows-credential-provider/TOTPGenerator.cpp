//
// TOTPGenerator.cpp - RFC 6238 TOTP code generator implementation
//

#include "TOTPGenerator.h"
#include "ApplicationLogger.h"
#include <wincrypt.h>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <cctype>

#pragma comment(lib, "advapi32.lib")

TOTPGenerator::TOTPGenerator()
{
}

TOTPGenerator::~TOTPGenerator()
{
}

std::string TOTPGenerator::GenerateCode(const std::string& base32Secret)
{
    return GenerateCode(base32Secret, time(nullptr));
}

std::string TOTPGenerator::GenerateCode(const std::string& base32Secret, time_t timestamp)
{
    // Decode base32 secret
    std::vector<BYTE> secretBytes;
    if (!Base32Decode(base32Secret, secretBytes))
    {
        _lastError = "Failed to decode base32 secret";
        return "";
    }

    // Get time counter
    uint64_t timeCounter = GetTimeCounter(timestamp);

    // Generate TOTP code
    return GenerateTOTP(secretBytes, timeCounter, TOTP_DIGITS);
}

bool TOTPGenerator::ValidateCode(const std::string& base32Secret, const std::string& code, int timeWindowTolerance)
{
    time_t now = time(nullptr);
    uint64_t currentCounter = GetTimeCounter(now);

    // Check current time window and adjacent windows
    for (int offset = -timeWindowTolerance; offset <= timeWindowTolerance; offset++)
    {
        uint64_t testCounter = currentCounter + offset;
        std::string testCode = GenerateCode(base32Secret, testCounter * TIME_STEP);

        if (testCode == code)
        {
            ApplicationLogger::GetInstance().LogInfo(L"TOTP code validated successfully with offset " + std::to_wstring(offset), L"TOTPGenerator");
            return true;
        }
    }

    _lastError = "Code does not match any time window";
    return false;
}

bool TOTPGenerator::Base32Decode(const std::string& encoded, std::vector<BYTE>& decoded)
{
    // Base32 alphabet (RFC 4648)
    const std::string BASE32_ALPHABET = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

    // Remove spaces and convert to uppercase
    std::string cleanedInput;
    for (char c : encoded)
    {
        if (!isspace(c))
        {
            cleanedInput += toupper(c);
        }
    }

    // Remove padding
    size_t padPos = cleanedInput.find('=');
    if (padPos != std::string::npos)
    {
        cleanedInput = cleanedInput.substr(0, padPos);
    }

    decoded.clear();
    int buffer = 0;
    int bitsLeft = 0;

    for (char c : cleanedInput)
    {
        size_t value = BASE32_ALPHABET.find(c);
        if (value == std::string::npos)
        {
            _lastError = "Invalid base32 character: " + std::string(1, c);
            return false;
        }

        buffer = (buffer << 5) | (value & 0x1F);
        bitsLeft += 5;

        if (bitsLeft >= 8)
        {
            decoded.push_back((buffer >> (bitsLeft - 8)) & 0xFF);
            bitsLeft -= 8;
        }
    }

    return true;
}

bool TOTPGenerator::ComputeHMACSHA1(const std::vector<BYTE>& key, const std::vector<BYTE>& message, std::vector<BYTE>& hmac)
{
    HCRYPTPROV hProv = 0;
    HCRYPTHASH hHash = 0;
    HCRYPTKEY hKey = 0;
    bool success = false;

    // Get cryptographic context
    if (!CryptAcquireContext(&hProv, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT))
    {
        _lastError = "CryptAcquireContext failed";
        return false;
    }

    // Prepare key blob for HMAC
    struct {
        BLOBHEADER hdr;
        DWORD keySize;
        BYTE keyData[1]; // Variable length
    } *keyBlob;

    DWORD blobSize = sizeof(BLOBHEADER) + sizeof(DWORD) + key.size();
    keyBlob = (decltype(keyBlob))malloc(blobSize);
    if (!keyBlob)
    {
        CryptReleaseContext(hProv, 0);
        return false;
    }

    keyBlob->hdr.bType = PLAINTEXTKEYBLOB;
    keyBlob->hdr.bVersion = CUR_BLOB_VERSION;
    keyBlob->hdr.reserved = 0;
    keyBlob->hdr.aiKeyAlg = CALG_RC2;
    keyBlob->keySize = key.size();
    memcpy(keyBlob->keyData, key.data(), key.size());

    // Import key
    if (CryptImportKey(hProv, (BYTE*)keyBlob, blobSize, 0, CRYPT_IPSEC_HMAC_KEY, &hKey))
    {
        // Create hash object
        if (CryptCreateHash(hProv, CALG_HMAC, hKey, 0, &hHash))
        {
            // Set HMAC algorithm to SHA1
            HMAC_INFO hmacInfo;
            ZeroMemory(&hmacInfo, sizeof(hmacInfo));
            hmacInfo.HashAlgid = CALG_SHA1;

            if (CryptSetHashParam(hHash, HP_HMAC_INFO, (BYTE*)&hmacInfo, 0))
            {
                // Hash the message
                if (CryptHashData(hHash, message.data(), message.size(), 0))
                {
                    // Get HMAC result
                    DWORD hmacLen = 0;
                    if (CryptGetHashParam(hHash, HP_HASHVAL, NULL, &hmacLen, 0))
                    {
                        hmac.resize(hmacLen);
                        if (CryptGetHashParam(hHash, HP_HASHVAL, hmac.data(), &hmacLen, 0))
                        {
                            success = true;
                        }
                    }
                }
            }
            CryptDestroyHash(hHash);
        }
        CryptDestroyKey(hKey);
    }

    free(keyBlob);
    CryptReleaseContext(hProv, 0);

    if (!success)
    {
        _lastError = "HMAC-SHA1 computation failed";
    }

    return success;
}

std::string TOTPGenerator::GenerateTOTP(const std::vector<BYTE>& secret, uint64_t timeCounter, int digits)
{
    // Convert time counter to bytes (big-endian)
    std::vector<BYTE> counterBytes;
    Uint64ToBytes(timeCounter, counterBytes);

    // Compute HMAC-SHA1
    std::vector<BYTE> hmac;
    if (!ComputeHMACSHA1(secret, counterBytes, hmac))
    {
        return "";
    }

    // Dynamic truncation
    uint32_t code = DynamicTruncate(hmac);

    // Generate N-digit code
    uint32_t modulo = 1;
    for (int i = 0; i < digits; i++)
    {
        modulo *= 10;
    }
    code = code % modulo;

    // Format with leading zeros
    std::ostringstream oss;
    oss << std::setfill('0') << std::setw(digits) << code;
    return oss.str();
}

uint64_t TOTPGenerator::GetTimeCounter(time_t timestamp) const
{
    return static_cast<uint64_t>(timestamp) / TIME_STEP;
}

void TOTPGenerator::Uint64ToBytes(uint64_t value, std::vector<BYTE>& bytes)
{
    bytes.resize(8);
    for (int i = 7; i >= 0; i--)
    {
        bytes[i] = value & 0xFF;
        value >>= 8;
    }
}

uint32_t TOTPGenerator::DynamicTruncate(const std::vector<BYTE>& hmac)
{
    // Get offset from last nibble
    int offset = hmac[hmac.size() - 1] & 0x0F;

    // Extract 4 bytes starting at offset
    uint32_t code = ((hmac[offset] & 0x7F) << 24)
                  | ((hmac[offset + 1] & 0xFF) << 16)
                  | ((hmac[offset + 2] & 0xFF) << 8)
                  | (hmac[offset + 3] & 0xFF);

    return code;
}
