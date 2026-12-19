//
// LocalSecretManager.h - Offline sign-in: keeps a user's TOTP secret on this machine
//
// The server hands out the secret after a successful online sign-in when the
// tenant allows offline sign-in. It is sealed with a TPM-resident key when the
// machine has a TPM (Microsoft Platform Crypto Provider), otherwise with
// machine-scope DPAPI, and stored under a registry key that only SYSTEM and
// Administrators can read.
//
// Each record also stores:
//   - how many days offline sign-in keeps working without contact to the server
//     (refreshed by every successful online sign-in), and
//   - the last accepted TOTP time step, so a code cannot be used twice.
//
// Wrong offline codes are counted per user: after three, each try waits
// longer (up to an hour); after twenty the secret is deleted.
//

#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include <cstdint>
#include "TOTPGenerator.h"

class LocalSecretManager
{
public:
    LocalSecretManager();
    ~LocalSecretManager();

    // Store (or replace) a user's secret. maxDays = 0 means no expiry.
    bool StoreSecret(const std::string& userKey, const std::string& base32Secret, int maxDays);

    // Whether an unexpired secret exists for the user.
    bool HasSecret(const std::string& userKey);

    // Verify a 6-digit code offline, against the PC's clock. Rejects expired
    // records and reused codes.
    bool ValidateWithLocalSecret(const std::string& userKey, const std::string& code);

    // Extend the expiry after a successful online sign-in.
    void Touch(const std::string& userKey);

    // Remove a user's secret.
    bool RemoveSecret(const std::string& userKey);

    // Remove the secrets of all users.
    static bool RemoveAll();

    // True when the Microsoft Platform Crypto Provider (TPM) is usable.
    static bool IsTpmAvailable();

    // Builds the key used for a Windows account ("domain\user", lowercase).
    static std::string UserKey(const std::string& username, const std::string& domain);

    std::string GetLastError() const { return _lastError; }

private:
    struct Record
    {
        bool tpm = false;
        int maxDays = 0;
        int64_t validUntil = 0;   // unix time, 0 = no expiry
        int64_t lastStep = 0;     // last accepted TOTP time step
        std::vector<BYTE> sealed; // TPM- or DPAPI-protected base32 secret
    };

    bool ReadRecord(const std::string& userKey, Record& record);

    // Wrong offline codes of a user: count, time of the last one (unix time)
    bool ReadFailures(const std::string& userKey, int64_t& count, int64_t& last);
    void RecordFailure(const std::string& userKey, int64_t now);
    void ClearFailures(const std::string& userKey);
    bool WriteRecord(const std::string& userKey, const Record& record);

    bool Seal(const std::string& secret, std::vector<BYTE>& sealed, bool& usedTpm);
    bool Unseal(const Record& record, std::string& secret);
    bool SealWithTpm(const std::string& secret, std::vector<BYTE>& sealed);
    bool UnsealWithTpm(const std::vector<BYTE>& sealed, std::string& secret);
    bool SealWithDpapi(const std::string& secret, std::vector<BYTE>& sealed);
    bool UnsealWithDpapi(const std::vector<BYTE>& sealed, std::string& secret);

    HKEY OpenStore(bool write);

    TOTPGenerator _totpGenerator;
    std::string _lastError;
};
