//
// LocalSecretManager.cpp - Offline sign-in secret storage (TPM, DPAPI fallback)
//

#include "LocalSecretManager.h"
#include "ApplicationLogger.h"

#include <ncrypt.h>
#include <sddl.h>
#include <algorithm>
#include <ctime>

#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "ncrypt.lib")
#pragma comment(lib, "advapi32.lib")

namespace
{
    const wchar_t* kStorePath = L"SOFTWARE\\DoubleCheck\\2FA\\OfflineSecrets";
    const wchar_t* kTpmKeyName = L"DoubleCheck Offline Sign-in";
    // SYSTEM and Administrators only; protected from inheritance.
    const wchar_t* kStoreSddl = L"D:P(A;OICI;KA;;;SY)(A;OICI;KA;;;BA)";
    const BYTE kMagic[4] = { 'D', 'C', 'S', '2' };
    const int kStepSeconds = 30;

    void Log(const std::wstring& msg, bool error = false)
    {
        if (error)
            ApplicationLogger::GetInstance().LogError(msg, L"LocalSecretManager");
        else
            ApplicationLogger::GetInstance().LogInfo(msg, L"LocalSecretManager");
    }

    std::wstring Widen(const std::string& s)
    {
        if (s.empty()) return L"";
        int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
        std::wstring w(n, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
        return w;
    }

    void PutInt64(std::vector<BYTE>& out, int64_t v)
    {
        for (int i = 0; i < 8; ++i) out.push_back(static_cast<BYTE>((static_cast<uint64_t>(v) >> (8 * i)) & 0xFF));
    }

    int64_t GetInt64(const BYTE* p)
    {
        uint64_t v = 0;
        for (int i = 7; i >= 0; --i) v = (v << 8) | p[i];
        return static_cast<int64_t>(v);
    }

    void Wipe(std::string& s)
    {
        SecureZeroMemory(&s[0], s.size());
        s.clear();
    }
}

LocalSecretManager::LocalSecretManager() {}
LocalSecretManager::~LocalSecretManager() {}

std::string LocalSecretManager::UserKey(const std::string& username, const std::string& domain)
{
    std::string key = domain.empty() ? username : domain + "\\" + username;
    std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return static_cast<char>(::tolower(c)); });
    return key;
}

// ------------------------------------------------------------------ store

HKEY LocalSecretManager::OpenStore(bool write)
{
    HKEY hKey = nullptr;
    if (!write)
    {
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kStorePath, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
            return nullptr;
        return hKey;
    }

    PSECURITY_DESCRIPTOR sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(kStoreSddl, SDDL_REVISION_1, &sd, nullptr))
    {
        _lastError = "Cannot build the registry security descriptor";
        return nullptr;
    }
    SECURITY_ATTRIBUTES sa = { sizeof(sa), sd, FALSE };
    DWORD disposition = 0;
    LONG result = RegCreateKeyExW(HKEY_LOCAL_MACHINE, kStorePath, 0, nullptr, REG_OPTION_NON_VOLATILE,
        KEY_READ | KEY_WRITE | WRITE_DAC, &sa, &hKey, &disposition);
    if (result == ERROR_SUCCESS && disposition == REG_OPENED_EXISTING_KEY)
    {
        // Tighten keys created by older versions.
        RegSetKeySecurity(hKey, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, sd);
    }
    LocalFree(sd);
    if (result != ERROR_SUCCESS)
    {
        _lastError = "Cannot open the offline secret store (error " + std::to_string(result) + ")";
        return nullptr;
    }
    return hKey;
}

bool LocalSecretManager::WriteRecord(const std::string& userKey, const Record& record)
{
    std::vector<BYTE> data(kMagic, kMagic + 4);
    data.push_back(record.tpm ? 1 : 0);
    PutInt64(data, record.maxDays);
    PutInt64(data, record.validUntil);
    PutInt64(data, record.lastStep);
    data.insert(data.end(), record.sealed.begin(), record.sealed.end());

    HKEY hKey = OpenStore(true);
    if (!hKey) return false;
    std::wstring name = Widen(userKey);
    LONG result = RegSetValueExW(hKey, name.c_str(), 0, REG_BINARY, data.data(), static_cast<DWORD>(data.size()));
    RegCloseKey(hKey);
    if (result != ERROR_SUCCESS)
    {
        _lastError = "Cannot write the offline secret (error " + std::to_string(result) + ")";
        return false;
    }
    return true;
}

bool LocalSecretManager::ReadRecord(const std::string& userKey, Record& record)
{
    HKEY hKey = OpenStore(false);
    if (!hKey) return false;
    std::wstring name = Widen(userKey);
    DWORD size = 0;
    LONG result = RegQueryValueExW(hKey, name.c_str(), nullptr, nullptr, nullptr, &size);
    std::vector<BYTE> data(size);
    if (result == ERROR_SUCCESS && size > 0)
        result = RegQueryValueExW(hKey, name.c_str(), nullptr, nullptr, data.data(), &size);
    RegCloseKey(hKey);

    const size_t header = 4 + 1 + 8 * 3;
    if (result != ERROR_SUCCESS || data.size() <= header || memcmp(data.data(), kMagic, 4) != 0)
        return false;
    record.tpm = data[4] == 1;
    record.maxDays = static_cast<int>(GetInt64(&data[5]));
    record.validUntil = GetInt64(&data[13]);
    record.lastStep = GetInt64(&data[21]);
    record.sealed.assign(data.begin() + header, data.end());
    return true;
}

// ------------------------------------------------------------- public API

bool LocalSecretManager::StoreSecret(const std::string& userKey, const std::string& base32Secret, int maxDays)
{
    if (_totpGenerator.GenerateCode(base32Secret).empty())
    {
        _lastError = "Invalid TOTP secret: " + _totpGenerator.GetLastError();
        return false;
    }

    Record record;
    if (!Seal(base32Secret, record.sealed, record.tpm))
        return false;
    record.maxDays = maxDays;
    record.validUntil = maxDays > 0 ? static_cast<int64_t>(time(nullptr)) + int64_t(maxDays) * 86400 : 0;

    Record previous;
    if (ReadRecord(userKey, previous))
        record.lastStep = previous.lastStep; // keep replay protection across refreshes

    if (!WriteRecord(userKey, record))
        return false;
    ClearFailures(userKey); // the user just proved the factor online
    Log(L"Stored offline secret for " + Widen(userKey) + (record.tpm ? L" (TPM)" : L" (DPAPI)"));
    return true;
}

bool LocalSecretManager::HasSecret(const std::string& userKey)
{
    Record record;
    if (!ReadRecord(userKey, record))
        return false;
    return record.validUntil == 0 || record.validUntil > static_cast<int64_t>(time(nullptr));
}

void LocalSecretManager::Touch(const std::string& userKey)
{
    Record record;
    if (!ReadRecord(userKey, record) || record.maxDays <= 0)
        return;
    record.validUntil = static_cast<int64_t>(time(nullptr)) + int64_t(record.maxDays) * 86400;
    WriteRecord(userKey, record);
    ClearFailures(userKey);
}

// ------------------------------------------------- wrong offline codes
//
// Offline, nothing else limits guessing: each wrong code is counted under
// "<user>#failures" (same protected key). From the third one on, the next try
// has to wait (30 s, doubling up to an hour); after kMaxFailures the secret is
// deleted and the user has to sign in online again.

namespace
{
    const int kFreeFailures = 3;
    const int kMaxFailures = 20;
    const int64_t kMaxDelaySeconds = 3600;

    int64_t FailureDelay(int64_t failures)
    {
        if (failures < kFreeFailures)
            return 0;
        int64_t delay = 30;
        for (int64_t i = kFreeFailures; i < failures && delay < kMaxDelaySeconds; ++i)
            delay *= 2;
        return delay < kMaxDelaySeconds ? delay : kMaxDelaySeconds;
    }
}

bool LocalSecretManager::ReadFailures(const std::string& userKey, int64_t& count, int64_t& last)
{
    count = 0;
    last = 0;
    HKEY hKey = OpenStore(false);
    if (!hKey) return false;
    std::wstring name = Widen(userKey + "#failures");
    BYTE data[16] = {};
    DWORD size = sizeof(data);
    LONG result = RegQueryValueExW(hKey, name.c_str(), nullptr, nullptr, data, &size);
    RegCloseKey(hKey);
    if (result != ERROR_SUCCESS || size != sizeof(data))
        return false;
    count = GetInt64(&data[0]);
    last = GetInt64(&data[8]);
    return true;
}

void LocalSecretManager::RecordFailure(const std::string& userKey, int64_t now)
{
    int64_t count = 0, last = 0;
    ReadFailures(userKey, count, last);
    ++count;
    if (count >= kMaxFailures)
    {
        Log(L"Too many wrong offline codes - deleted the offline secret of " + Widen(userKey), true);
        RemoveSecret(userKey);
        return;
    }
    std::vector<BYTE> data;
    PutInt64(data, count);
    PutInt64(data, now);
    HKEY hKey = OpenStore(true);
    if (!hKey) return;
    std::wstring name = Widen(userKey + "#failures");
    RegSetValueExW(hKey, name.c_str(), 0, REG_BINARY, data.data(), static_cast<DWORD>(data.size()));
    RegCloseKey(hKey);
}

void LocalSecretManager::ClearFailures(const std::string& userKey)
{
    HKEY hKey = OpenStore(true);
    if (!hKey) return;
    std::wstring name = Widen(userKey + "#failures");
    RegDeleteValueW(hKey, name.c_str());
    RegCloseKey(hKey);
}

bool LocalSecretManager::ValidateWithLocalSecret(const std::string& userKey, const std::string& code)
{
    Record record;
    if (!ReadRecord(userKey, record))
    {
        _lastError = "No offline secret for this user";
        return false;
    }
    int64_t now = static_cast<int64_t>(time(nullptr));
    if (record.validUntil != 0 && record.validUntil <= now)
    {
        _lastError = "Offline sign-in expired; connect to the network to sign in";
        RemoveSecret(userKey);
        return false;
    }

    int64_t failures = 0, lastFailure = 0;
    if (ReadFailures(userKey, failures, lastFailure))
    {
        const int64_t wait = FailureDelay(failures);
        // A clock set back counts as "not waited yet"
        if (wait > 0 && (now < lastFailure || now - lastFailure < wait))
        {
            const int64_t left = now < lastFailure ? wait : wait - (now - lastFailure);
            _lastError = "Too many wrong codes. Try again in " + std::to_string((left + 59) / 60) + " minute(s)";
            return false;
        }
    }

    std::string secret;
    if (!Unseal(record, secret))
        return false;

    int64_t current = now / kStepSeconds;
    bool ok = false;
    for (int64_t step = current - 1; step <= current + 1; ++step)
    {
        if (step <= record.lastStep)
            continue; // already used
        std::string expected = _totpGenerator.GenerateCode(secret, static_cast<time_t>(step * kStepSeconds));
        if (!expected.empty() && expected == code)
        {
            record.lastStep = step;
            ok = true;
            break;
        }
    }
    Wipe(secret);

    if (!ok)
    {
        _lastError = "The code is not valid";
        RecordFailure(userKey, now);
        return false;
    }
    WriteRecord(userKey, record);
    ClearFailures(userKey);
    return true;
}

bool LocalSecretManager::RemoveSecret(const std::string& userKey)
{
    HKEY hKey = OpenStore(true);
    if (!hKey) return false;
    std::wstring name = Widen(userKey);
    LONG result = RegDeleteValueW(hKey, name.c_str());
    RegDeleteValueW(hKey, (name + L"#failures").c_str());
    RegCloseKey(hKey);
    if (result != ERROR_SUCCESS && result != ERROR_FILE_NOT_FOUND)
    {
        _lastError = "Cannot delete the offline secret (error " + std::to_string(result) + ")";
        return false;
    }
    return true;
}

bool LocalSecretManager::RemoveAll()
{
    // The key has only values; OpenStore creates it again
    const LONG result = RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kStorePath, KEY_WOW64_64KEY, 0);
    if (result != ERROR_SUCCESS && result != ERROR_FILE_NOT_FOUND)
    {
        Log(L"Cannot delete the offline secrets (error " + std::to_wstring(result) + L")", true);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- sealing

bool LocalSecretManager::IsTpmAvailable()
{
    NCRYPT_PROV_HANDLE provider = 0;
    if (NCryptOpenStorageProvider(&provider, MS_PLATFORM_CRYPTO_PROVIDER, 0) != ERROR_SUCCESS)
        return false;
    NCryptFreeObject(provider);
    return true;
}

bool LocalSecretManager::Seal(const std::string& secret, std::vector<BYTE>& sealed, bool& usedTpm)
{
    usedTpm = false;
    if (IsTpmAvailable())
    {
        if (SealWithTpm(secret, sealed))
        {
            usedTpm = true;
            return true;
        }
        Log(L"TPM sealing failed, using DPAPI", true);
    }
    return SealWithDpapi(secret, sealed);
}

bool LocalSecretManager::Unseal(const Record& record, std::string& secret)
{
    return record.tpm ? UnsealWithTpm(record.sealed, secret) : UnsealWithDpapi(record.sealed, secret);
}

static bool OpenTpmKey(NCRYPT_PROV_HANDLE& provider, NCRYPT_KEY_HANDLE& key, bool create)
{
    provider = 0;
    key = 0;
    if (NCryptOpenStorageProvider(&provider, MS_PLATFORM_CRYPTO_PROVIDER, 0) != ERROR_SUCCESS)
        return false;
    if (NCryptOpenKey(provider, &key, kTpmKeyName, 0, NCRYPT_MACHINE_KEY_FLAG) == ERROR_SUCCESS)
        return true;
    if (!create)
    {
        NCryptFreeObject(provider);
        return false;
    }
    // A non-exportable RSA key that lives in the TPM.
    if (NCryptCreatePersistedKey(provider, &key, NCRYPT_RSA_ALGORITHM, kTpmKeyName, 0, NCRYPT_MACHINE_KEY_FLAG) != ERROR_SUCCESS)
    {
        NCryptFreeObject(provider);
        return false;
    }
    DWORD length = 2048;
    NCryptSetProperty(key, NCRYPT_LENGTH_PROPERTY, reinterpret_cast<PBYTE>(&length), sizeof(length), 0);
    DWORD usage = NCRYPT_ALLOW_DECRYPT_FLAG;
    NCryptSetProperty(key, NCRYPT_KEY_USAGE_PROPERTY, reinterpret_cast<PBYTE>(&usage), sizeof(usage), 0);
    if (NCryptFinalizeKey(key, 0) != ERROR_SUCCESS)
    {
        NCryptFreeObject(key);
        NCryptFreeObject(provider);
        key = 0;
        return false;
    }
    return true;
}

bool LocalSecretManager::SealWithTpm(const std::string& secret, std::vector<BYTE>& sealed)
{
    NCRYPT_PROV_HANDLE provider;
    NCRYPT_KEY_HANDLE key;
    if (!OpenTpmKey(provider, key, true))
    {
        _lastError = "Cannot open the TPM key";
        return false;
    }
    BCRYPT_OAEP_PADDING_INFO padding = { BCRYPT_SHA1_ALGORITHM, nullptr, 0 };
    DWORD size = 0;
    SECURITY_STATUS status = NCryptEncrypt(key, (PBYTE)secret.data(), (DWORD)secret.size(), &padding, nullptr, 0, &size, NCRYPT_PAD_OAEP_FLAG);
    if (status == ERROR_SUCCESS)
    {
        sealed.resize(size);
        status = NCryptEncrypt(key, (PBYTE)secret.data(), (DWORD)secret.size(), &padding, sealed.data(), size, &size, NCRYPT_PAD_OAEP_FLAG);
        sealed.resize(size);
    }
    NCryptFreeObject(key);
    NCryptFreeObject(provider);
    if (status != ERROR_SUCCESS)
    {
        _lastError = "TPM encryption failed";
        return false;
    }
    return true;
}

bool LocalSecretManager::UnsealWithTpm(const std::vector<BYTE>& sealed, std::string& secret)
{
    NCRYPT_PROV_HANDLE provider;
    NCRYPT_KEY_HANDLE key;
    if (!OpenTpmKey(provider, key, false))
    {
        _lastError = "The TPM key for offline sign-in is missing";
        return false;
    }
    BCRYPT_OAEP_PADDING_INFO padding = { BCRYPT_SHA1_ALGORITHM, nullptr, 0 };
    std::vector<BYTE> plain(sealed.size());
    DWORD size = 0;
    SECURITY_STATUS status = NCryptDecrypt(key, (PBYTE)sealed.data(), (DWORD)sealed.size(), &padding, plain.data(),
        (DWORD)plain.size(), &size, NCRYPT_PAD_OAEP_FLAG);
    NCryptFreeObject(key);
    NCryptFreeObject(provider);
    if (status != ERROR_SUCCESS)
    {
        _lastError = "TPM decryption failed";
        return false;
    }
    secret.assign(reinterpret_cast<char*>(plain.data()), size);
    SecureZeroMemory(plain.data(), plain.size());
    return true;
}

bool LocalSecretManager::SealWithDpapi(const std::string& secret, std::vector<BYTE>& sealed)
{
    DATA_BLOB in = { static_cast<DWORD>(secret.size()), (BYTE*)secret.data() };
    DATA_BLOB out = {};
    if (!CryptProtectData(&in, L"DoubleCheck offline sign-in", nullptr, nullptr, nullptr,
        CRYPTPROTECT_LOCAL_MACHINE | CRYPTPROTECT_UI_FORBIDDEN, &out))
    {
        _lastError = "DPAPI encryption failed";
        return false;
    }
    sealed.assign(out.pbData, out.pbData + out.cbData);
    LocalFree(out.pbData);
    return true;
}

bool LocalSecretManager::UnsealWithDpapi(const std::vector<BYTE>& sealed, std::string& secret)
{
    DATA_BLOB in = { static_cast<DWORD>(sealed.size()), (BYTE*)sealed.data() };
    DATA_BLOB out = {};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
    {
        _lastError = "DPAPI decryption failed";
        return false;
    }
    secret.assign(reinterpret_cast<char*>(out.pbData), out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return true;
}
