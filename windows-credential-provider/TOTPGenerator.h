//
// TOTPGenerator.h - RFC 6238 TOTP code generator for offline validation
//

#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include <ctime>

class TOTPGenerator
{
public:
    TOTPGenerator();
    ~TOTPGenerator();

    // Generate TOTP code from base32-encoded secret
    std::string GenerateCode(const std::string& base32Secret);
    std::string GenerateCode(const std::string& base32Secret, time_t timestamp);

    // Validate a code against the secret (checks current time window and adjacent windows)
    bool ValidateCode(const std::string& base32Secret, const std::string& code, int timeWindowTolerance = 1);

    // Get error message
    std::string GetLastError() const { return _lastError; }

private:
    // Base32 decoding
    bool Base32Decode(const std::string& encoded, std::vector<BYTE>& decoded);

    // HMAC-SHA1 computation
    bool ComputeHMACSHA1(const std::vector<BYTE>& key, const std::vector<BYTE>& message, std::vector<BYTE>& hmac);

    // TOTP algorithm implementation
    std::string GenerateTOTP(const std::vector<BYTE>& secret, uint64_t timeCounter, int digits = 6);

    // Get current time counter (Unix time / 30)
    uint64_t GetTimeCounter(time_t timestamp) const;

    // Convert uint64 to bytes (big-endian)
    void Uint64ToBytes(uint64_t value, std::vector<BYTE>& bytes);

    // Dynamic truncation (RFC 6238)
    uint32_t DynamicTruncate(const std::vector<BYTE>& hmac);

    std::string _lastError;

    // TOTP parameters
    static const int TOTP_DIGITS = 6;
    static const int TIME_STEP = 30; // seconds
};
