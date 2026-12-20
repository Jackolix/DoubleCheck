//
// SecondFactorSession.cpp - when a sign-in or an unlock may skip the second factor.
//

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ntsecapi.h>
#include <sddl.h>
#include <wtsapi32.h>
#include <vector>

#include "SecondFactorSession.h"
#include "SetupRequired.h"

#pragma comment(lib, "wtsapi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "secur32.lib")

namespace SecondFactorSession {

namespace {

const wchar_t* const kSessionsKey = L"SOFTWARE\\DoubleCheck\\2FA\\Sessions\\";

// A second factor counts for a session when it is not older than this before
// the session's logon: the code is checked, then Windows signs the user in.
const ULONGLONG kLogonSlack = 5ULL * 60 * 10000000; // 5 minutes in 100 ns units

ULONGLONG Now()
{
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    return (static_cast<ULONGLONG>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}

// SIDs come from Windows or from LookupAccountName; anything else is not a key name.
bool IsSid(const std::wstring& sid)
{
    if (sid.size() < 3 || sid.size() > 184 || (sid[0] != L'S' && sid[0] != L's') || sid[1] != L'-') return false;
    for (wchar_t c : sid.substr(2))
    {
        if (c != L'-' && (c < L'0' || c > L'9')) return false;
    }
    return true;
}

HKEY OpenKey(const std::wstring& sid, bool write)
{
    if (!IsSid(sid)) return nullptr;
    const std::wstring path = kSessionsKey + sid;
    HKEY key = nullptr;
    const LONG rc = write
        ? RegCreateKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_SET_VALUE | KEY_WOW64_64KEY, nullptr, &key, nullptr)
        : RegOpenKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key);
    return rc == ERROR_SUCCESS ? key : nullptr;
}

bool ReadDword(HKEY key, const wchar_t* name, DWORD& value)
{
    DWORD type = 0, data = 0, size = sizeof(data);
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(&data), &size) != ERROR_SUCCESS || type != REG_DWORD) return false;
    value = data;
    return true;
}

std::wstring ReadString(HKEY key, const wchar_t* name)
{
    wchar_t data[64] = {};
    DWORD type = 0, size = sizeof(data) - sizeof(wchar_t);
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(data), &size) != ERROR_SUCCESS || type != REG_SZ) return L"";
    return data;
}

void WriteString(HKEY key, const wchar_t* name, const std::wstring& value)
{
    RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
        static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
}

bool LastSecondFactor(const std::wstring& sid, ULONGLONG& when)
{
    HKEY key = OpenKey(sid, false);
    if (!key) return false;
    ULONGLONG data = 0;
    DWORD type = 0, size = sizeof(data);
    const bool ok = RegQueryValueExW(key, L"LastSecondFactor", nullptr, &type, reinterpret_cast<BYTE*>(&data), &size) == ERROR_SUCCESS &&
                    type == REG_QWORD;
    RegCloseKey(key);
    if (ok) when = data;
    return ok;
}

// One text field of a session, or empty.
std::wstring SessionText(DWORD sessionId, WTS_INFO_CLASS field)
{
    PWSTR buffer = nullptr;
    DWORD bytes = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, sessionId, field, &buffer, &bytes) || !buffer) return L"";
    const std::wstring text = buffer;
    WTSFreeMemory(buffer);
    return text;
}

bool SameText(const LSA_UNICODE_STRING& a, const std::wstring& b)
{
    return a.Buffer && CompareStringOrdinal(a.Buffer, a.Length / sizeof(wchar_t), b.c_str(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

// Whether the account with this SID is the user of a session.
//
// LogonUI runs without SeTcbPrivilege, so WTSQueryUserToken fails there. The
// logons that LSA knows have the SID, and reading them needs no privilege. A
// session can have logons of other accounts too ("Run as administrator"), so
// the logon must also have the name of the session's user.
bool IsSessionOf(DWORD sessionId, const std::wstring& sid)
{
    const std::wstring user = SessionText(sessionId, WTSUserName);
    const std::wstring domain = SessionText(sessionId, WTSDomainName);
    if (user.empty() || domain.empty()) return false; // nobody is signed in

    ULONG count = 0;
    PLUID logons = nullptr;
    if (LsaEnumerateLogonSessions(&count, &logons) != 0) return false;
    bool found = false;
    for (ULONG i = 0; i < count && !found; ++i)
    {
        PSECURITY_LOGON_SESSION_DATA logon = nullptr;
        if (LsaGetLogonSessionData(&logons[i], &logon) != 0 || !logon) continue;
        LPWSTR text = nullptr;
        if (logon->Session == sessionId && logon->Sid && SameText(logon->UserName, user) && SameText(logon->LogonDomain, domain) &&
            ConvertSidToStringSidW(logon->Sid, &text))
        {
            found = _wcsicmp(text, sid.c_str()) == 0;
            LocalFree(text);
        }
        LsaFreeReturnBuffer(logon);
    }
    LsaFreeReturnBuffer(logons);
    return found;
}

// When a session was signed in to, as a FILETIME value.
bool LogonTimeOf(DWORD sessionId, ULONGLONG& logon)
{
    PWSTR buffer = nullptr;
    DWORD bytes = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, sessionId, WTSSessionInfo, &buffer, &bytes) || !buffer) return false;
    const bool ok = bytes >= sizeof(WTSINFOW);
    if (ok) logon = static_cast<ULONGLONG>(reinterpret_cast<WTSINFOW*>(buffer)->LogonTime.QuadPart);
    WTSFreeMemory(buffer);
    return ok;
}

// When this session was signed in to, if it is the account's own: LogonUI then
// shows the lock screen of that session.
bool OwnSessionLogonTime(const std::wstring& sid, ULONGLONG& logon)
{
    DWORD sessionId = 0;
    return ProcessIdToSessionId(GetCurrentProcessId(), &sessionId) && IsSessionOf(sessionId, sid) && LogonTimeOf(sessionId, logon);
}

// The registry values of the rule for one place: ComputerSignIn, ...
void WriteRule(HKEY key, const std::wstring& place, const AskRule& rule)
{
    const DWORD signIn = rule.sign_in ? 1 : 0;
    const DWORD minutes = rule.unlock_minutes > 0 ? static_cast<DWORD>(rule.unlock_minutes) : 0;
    RegSetValueExW(key, (place + L"SignIn").c_str(), 0, REG_DWORD, reinterpret_cast<const BYTE*>(&signIn), sizeof(signIn));
    WriteString(key, (place + L"UnlockMode").c_str(), rule.unlock_mode);
    RegSetValueExW(key, (place + L"UnlockMinutes").c_str(), 0, REG_DWORD, reinterpret_cast<const BYTE*>(&minutes), sizeof(minutes));
}

bool ReadRule(HKEY key, const std::wstring& place, AskRule& rule)
{
    DWORD signIn = 1, minutes = 0;
    rule.unlock_mode = ReadString(key, (place + L"UnlockMode").c_str());
    if (rule.unlock_mode.empty() || !ReadDword(key, (place + L"SignIn").c_str(), signIn)) return false;
    ReadDword(key, (place + L"UnlockMinutes").c_str(), minutes);
    rule.sign_in = signIn != 0;
    rule.unlock_minutes = static_cast<int>(minutes);
    return true;
}

} // namespace

Policy PolicyFromOneRule(const std::wstring& unlock_mode, int unlock_minutes, const std::wstring& remote_desktop_mode)
{
    Policy policy;
    policy.computer.unlock_mode = unlock_mode;
    policy.computer.unlock_minutes = unlock_minutes;
    if (remote_desktop_mode == L"same") policy.remote_desktop = policy.computer;
    return policy;
}

bool SessionLogonTime(const std::wstring& sid, ULONGLONG& logon)
{
    PWTS_SESSION_INFOW sessions = nullptr;
    DWORD count = 0;
    if (!WTSEnumerateSessionsW(WTS_CURRENT_SERVER_HANDLE, 0, 1, &sessions, &count)) return false;
    bool found = false;
    for (DWORD i = 0; i < count; ++i)
    {
        if (sessions[i].State != WTSActive && sessions[i].State != WTSDisconnected) continue;
        ULONGLONG t = 0;
        if (!IsSessionOf(sessions[i].SessionId, sid) || !LogonTimeOf(sessions[i].SessionId, t)) continue;
        if (!found || t > logon) logon = t;
        found = true;
    }
    WTSFreeMemory(sessions);
    return found;
}

void RememberPolicy(const std::wstring& sid, const Policy& policy)
{
    HKEY key = OpenKey(sid, true);
    if (!key) return;
    WriteRule(key, L"Computer", policy.computer);
    WriteRule(key, L"RemoteDesktop", policy.remote_desktop);
    // What clients up to 2.7.0 kept; one that is installed again asks until it has an answer
    for (const wchar_t* old : { L"UnlockMode", L"UnlockMinutes", L"RemoteDesktopMode" }) RegDeleteValueW(key, old);
    RegCloseKey(key);
}

bool CachedPolicy(const std::wstring& sid, Policy& policy)
{
    HKEY key = OpenKey(sid, false);
    if (!key) return false;
    Policy cached;
    bool found = ReadRule(key, L"Computer", cached.computer) && ReadRule(key, L"RemoteDesktop", cached.remote_desktop);
    if (!found)
    {
        // Kept by a client up to 2.7.0
        const std::wstring mode = ReadString(key, L"UnlockMode"), remoteDesktop = ReadString(key, L"RemoteDesktopMode");
        DWORD minutes = 0;
        ReadDword(key, L"UnlockMinutes", minutes);
        cached = PolicyFromOneRule(mode, static_cast<int>(minutes), remoteDesktop);
        found = !mode.empty() && !remoteDesktop.empty();
    }
    RegCloseKey(key);
    if (found) policy = cached;
    return found;
}

void RememberPrimaryMethod(const std::wstring& sid, const PrimaryMethod& method)
{
    HKEY key = OpenKey(sid, true);
    if (!key) return;
    WriteString(key, L"PrimaryMethod", method.type);
    WriteString(key, L"TouchPolicy", method.touch_policy);
    RegCloseKey(key);
}

bool CachedPrimaryMethod(const std::wstring& sid, PrimaryMethod& method)
{
    HKEY key = OpenKey(sid, false);
    if (!key) return false;
    PrimaryMethod cached;
    cached.type = ReadString(key, L"PrimaryMethod");
    cached.touch_policy = ReadString(key, L"TouchPolicy");
    RegCloseKey(key);
    if (cached.type.empty()) return false;
    method = cached;
    return true;
}

void RecordSecondFactor(const std::wstring& sid)
{
    HKEY key = OpenKey(sid, true);
    if (!key) return;
    const ULONGLONG now = Now();
    RegSetValueExW(key, L"LastSecondFactor", 0, REG_QWORD, reinterpret_cast<const BYTE*>(&now), sizeof(now));
    RegCloseKey(key);
}

void RememberSetupRequired(const std::wstring& sid, bool required)
{
    HKEY key = OpenKey(sid, true);
    if (!key) return;
    if (required)
    {
        const ULONGLONG now = Now();
        RegSetValueExW(key, SetupRequired::kValue, 0, REG_QWORD, reinterpret_cast<const BYTE*>(&now), sizeof(now));
    }
    else
    {
        RegDeleteValueW(key, SetupRequired::kValue);
    }
    RegCloseKey(key);
}

bool CanSkipAtUnlock(const std::wstring& sid, const Policy& policy)
{
    ULONGLONG last = 0, logon = 0;
    if (!LastSecondFactor(sid, last) || !OwnSessionLogonTime(sid, logon)) return false;
    const ULONGLONG now = Now();
    if (last > now) return false;                 // the clock was set back
    if (last + kLogonSlack < logon) return false; // the session was signed in to without a second factor

    const auto allows = [&](const AskRule& rule)
    {
        if (!rule.sign_in || rule.unlock_mode == L"never") return true;
        if (rule.unlock_mode != L"after_minutes" || rule.unlock_minutes <= 0) return false; // "always", or a mode this client does not know
        return now - last <= static_cast<ULONGLONG>(rule.unlock_minutes) * 60 * 10000000;
    };
    switch (CurrentSignInPlace())
    {
    case SignInPlace::Computer: return allows(policy.computer);
    case SignInPlace::RemoteDesktop: return allows(policy.remote_desktop);
    default: return allows(policy.computer) && allows(policy.remote_desktop);
    }
}

} // namespace SecondFactorSession
