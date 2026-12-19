//
// RecoveryCode.cpp - the machine's one-time recovery code.
//

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <sddl.h>
#include <vector>

#include "RecoveryCode.h"
#include "SecondFactorSession.h"

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "advapi32.lib")

namespace RecoveryCode {

namespace {

const wchar_t* const kKey = L"SOFTWARE\\DoubleCheck\\2FA\\Recovery";
// SYSTEM and Administrators only; protected from inheritance.
const wchar_t* const kSddl = L"D:P(A;OICI;KA;;;SY)(A;OICI;KA;;;BA)";
const size_t kCodeLength = 20;

static_assert(UnixTime(116444736000000000ULL) == 0, "FILETIME of 1970-01-01");
static_assert(SessionHadCode(1000, 2000) && SessionHadCode(2000 + 299ULL * 10000000, 2000), "there before, or begun with the code");
static_assert(!SessionHadCode(2000 + 301ULL * 10000000, 2000), "a later sign-in");

// The typed text as the server hashed it: upper case, no dashes or spaces.
std::wstring Normalize(const std::wstring& typed)
{
    std::wstring code;
    for (wchar_t c : typed)
    {
        if (c == L'-' || c == L' ' || c == L'\t') continue;
        code += (c >= L'a' && c <= L'z') ? static_cast<wchar_t>(c - L'a' + L'A') : c;
    }
    return code;
}

// SHA-256 of ASCII text in lower-case hex; empty on failure.
std::wstring Sha256(const std::string& text)
{
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    BYTE digest[32] = {};
    const bool ok =
        BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) &&
        BCRYPT_SUCCESS(BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0)) &&
        BCRYPT_SUCCESS(BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char*>(text.data())), static_cast<ULONG>(text.size()), 0)) &&
        BCRYPT_SUCCESS(BCryptFinishHash(hash, digest, sizeof(digest), 0));
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    std::wstring hex;
    if (!ok) return hex;
    for (BYTE b : digest)
    {
        hex += L"0123456789abcdef"[b >> 4];
        hex += L"0123456789abcdef"[b & 15];
    }
    return hex;
}

bool IsHex(const std::wstring& s)
{
    for (wchar_t c : s)
    {
        if (!((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f'))) return false;
    }
    return true;
}

bool IsWellFormed(const Code& code)
{
    if (code.id.size() != 36 || code.verifier.size() != 64 || !IsHex(code.verifier)) return false;
    for (size_t i = 0; i < code.id.size(); ++i)
    {
        const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash ? code.id[i] != L'-' : !IsHex(std::wstring(1, code.id[i]))) return false;
    }
    return true;
}

// normalized has the form of a code (LooksLike), so it is ASCII
bool Matches(const Code& code, const std::wstring& normalized)
{
    if (!IsWellFormed(code)) return false;
    std::string text = "doublecheck-recovery-code:" + std::string(code.id.begin(), code.id.end()) + ":" +
                       std::string(normalized.begin(), normalized.end());
    const std::wstring verifier = Sha256(text);
    SecureZeroMemory(&text[0], text.size());
    if (verifier.size() != code.verifier.size()) return false;
    wchar_t difference = 0;
    for (size_t i = 0; i < verifier.size(); ++i) difference |= verifier[i] ^ code.verifier[i];
    return difference == 0;
}

HKEY OpenForReading()
{
    HKEY key = nullptr;
    return RegOpenKeyExW(HKEY_LOCAL_MACHINE, kKey, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key) == ERROR_SUCCESS ? key : nullptr;
}

HKEY OpenForWriting()
{
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(kSddl, SDDL_REVISION_1, &sd, nullptr)) return nullptr;
    SECURITY_ATTRIBUTES sa = { sizeof(sa), sd, FALSE };
    HKEY key = nullptr;
    const LONG rc = RegCreateKeyExW(HKEY_LOCAL_MACHINE, kKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
        KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY, &sa, &key, nullptr);
    LocalFree(sd);
    return rc == ERROR_SUCCESS ? key : nullptr;
}

// A value with several fields, one per line.
std::vector<std::wstring> ReadFields(const wchar_t* name)
{
    std::vector<std::wstring> fields;
    HKEY key = OpenForReading();
    if (!key) return fields;
    DWORD type = 0, size = 0;
    std::vector<wchar_t> data;
    if (RegQueryValueExW(key, name, nullptr, &type, nullptr, &size) == ERROR_SUCCESS && type == REG_SZ)
    {
        data.resize(size / sizeof(wchar_t) + 1);
        size = static_cast<DWORD>((data.size() - 1) * sizeof(wchar_t));
        if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(data.data()), &size) != ERROR_SUCCESS) data.clear();
    }
    RegCloseKey(key);
    if (data.empty()) return fields;
    data.back() = L'\0';
    const std::wstring text = data.data();
    for (size_t start = 0;;)
    {
        const size_t end = text.find(L'\n', start);
        fields.push_back(text.substr(start, end == std::wstring::npos ? end : end - start));
        if (end == std::wstring::npos) return fields;
        start = end + 1;
    }
}

bool WriteFields(HKEY key, const wchar_t* name, const std::vector<std::wstring>& fields)
{
    std::wstring text;
    for (const std::wstring& field : fields)
    {
        if (!text.empty()) text += L'\n';
        text += field;
    }
    return RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(text.c_str()),
        static_cast<DWORD>((text.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

bool WriteUse(HKEY key, const Use& use)
{
    return WriteFields(key, L"Used", { use.code.id, use.code.verifier, std::to_wstring(use.at), use.reported ? L"1" : L"0",
        use.account.laps_managed ? L"1" : L"0", use.account.type, use.account.sid, use.account.domain, use.account.username });
}

ULONGLONG Now()
{
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    return (static_cast<ULONGLONG>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}

} // namespace

bool LooksLike(const std::wstring& typed)
{
    const std::wstring code = Normalize(typed);
    if (code.size() != kCodeLength) return false;
    for (wchar_t c : code)
    {
        if (!((c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z'))) return false;
    }
    return true;
}

Result Check(const std::wstring& typed, const AccountIdentity& account)
{
    if (!LooksLike(typed)) return Result::Refused;
    std::wstring normalized = Normalize(typed);
    Result result = Result::Refused;

    Code code;
    Use last;
    if (Load(code) && Matches(code, normalized))
    {
        // Deleting the code decides: it works once, also when two sign-in
        // screens check it at the same moment.
        if (HKEY key = OpenForWriting())
        {
            if (RegDeleteValueW(key, L"Code") == ERROR_SUCCESS)
            {
                Use use;
                use.code = code;
                use.at = Now();
                use.account = account;
                WriteUse(key, use);
                RegFlushKey(key); // a PC that is switched off now must not have the code again
                result = Result::Accepted;
            }
            RegCloseKey(key);
        }
    }
    else if (Load(last) && Matches(last.code, normalized) && !account.sid.empty() &&
             _wcsicmp(last.account.sid.c_str(), account.sid.c_str()) == 0)
    {
        ULONGLONG logon = 0;
        if (SecondFactorSession::SessionLogonTime(account.sid, logon) && SessionHadCode(logon, last.at))
        {
            result = Result::AcceptedAgain;
        }
    }
    SecureZeroMemory(&normalized[0], normalized.size() * sizeof(wchar_t));
    return result;
}

bool Load(Code& code)
{
    const std::vector<std::wstring> fields = ReadFields(L"Code");
    if (fields.size() != 2) return false;
    code.id = fields[0];
    code.verifier = fields[1];
    return IsWellFormed(code);
}

bool Load(Use& use)
{
    const std::vector<std::wstring> fields = ReadFields(L"Used");
    if (fields.size() != 9) return false;
    use.code.id = fields[0];
    use.code.verifier = fields[1];
    use.at = _wcstoui64(fields[2].c_str(), nullptr, 10);
    use.reported = fields[3] == L"1";
    use.account.laps_managed = fields[4] == L"1";
    use.account.type = fields[5];
    use.account.sid = fields[6];
    use.account.domain = fields[7];
    use.account.username = fields[8];
    return IsWellFormed(use.code);
}

bool Store(const Code& code)
{
    if (!IsWellFormed(code)) return false;
    HKEY key = OpenForWriting();
    if (!key) return false;
    const bool ok = WriteFields(key, L"Code", { code.id, code.verifier });
    if (ok) RegFlushKey(key); // the server forgets the old code once this one is confirmed
    RegCloseKey(key);
    return ok;
}

void MarkReported(const std::wstring& id)
{
    Use use;
    if (!Load(use) || use.reported || use.code.id != id) return;
    if (HKEY key = OpenForWriting())
    {
        use.reported = true;
        WriteUse(key, use);
        RegCloseKey(key);
    }
}

} // namespace RecoveryCode
