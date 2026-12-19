#pragma once

// "This account must set up a second factor now", from the sign-in screen to
// the programs that run after it (DoubleCheckLogon.exe and RegisterUI).
//
// The organization can limit how long users may put the setup off. Once the
// time is over, there is no desktop before a second factor exists. RegisterUI
// asks the server about that itself, but it runs as the user: pulling the
// network cable after the password, or ending RegisterUI, must not be a way
// to the desktop. So the sign-in screen, which runs as SYSTEM and has just
// had the server's answer, leaves the time of that answer in
//
//   HKLM\SOFTWARE\DoubleCheck\2FA\Sessions\<SID>, SetupRequiredAt
//
// where the user can read but not write. It counts for the session that the
// sign-in started, not for later ones: a sign-in that does not go through
// DoubleCheck's sign-in screen does not renew or remove it.
//
// DoubleCheckLogon.exe uses this: no exceptions, no heap.

#include <windows.h>
#include <ntsecapi.h>
#include <sddl.h>
#include <stdio.h>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "secur32.lib")

namespace SetupRequired {

constexpr wchar_t kSessionsKey[] = L"SOFTWARE\\DoubleCheck\\2FA\\Sessions\\";
constexpr wchar_t kValue[] = L"SetupRequiredAt";

// The sign-in screen gets the server's answer, then Windows signs the user in.
constexpr ULONGLONG kLogonSlack = 5ULL * 60 * 10000000; // 5 minutes in 100 ns units

// Whether an answer from this time belongs to a session that began at logon.
constexpr bool BelongsToSession(ULONGLONG answer, ULONGLONG logon) {
    return answer != 0 && answer + kLogonSlack >= logon;
}

static_assert(BelongsToSession(1000 * kLogonSlack, 1000 * kLogonSlack + 10000000), "the sign-in of this session");
static_assert(!BelongsToSession(1000 * kLogonSlack, 1002 * kLogonSlack), "an earlier sign-in");
static_assert(!BelongsToSession(0, kLogonSlack), "never");

// When the logon of this process began, as a FILETIME value; now if Windows
// does not say.
inline ULONGLONG LogonTime(HANDLE token) {
    ULONGLONG logon = 0;
    TOKEN_STATISTICS statistics = {};
    DWORD size = 0;
    PSECURITY_LOGON_SESSION_DATA session = nullptr;
    if (GetTokenInformation(token, TokenStatistics, &statistics, sizeof(statistics), &size) &&
        LsaGetLogonSessionData(&statistics.AuthenticationId, &session) == 0 && session) {
        logon = static_cast<ULONGLONG>(session->LogonTime.QuadPart);
        LsaFreeReturnBuffer(session);
    }
    if (logon == 0) {
        FILETIME now;
        GetSystemTimeAsFileTime(&now);
        logon = (static_cast<ULONGLONG>(now.dwHighDateTime) << 32) | now.dwLowDateTime;
    }
    return logon;
}

// Whether the sign-in screen said so for the session this process runs in.
inline bool InThisSession() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;

    bool required = false;
    alignas(TOKEN_USER) BYTE user[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    DWORD size = 0;
    LPWSTR sid = nullptr;
    if (GetTokenInformation(token, TokenUser, user, sizeof(user), &size) &&
        ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(user)->User.Sid, &sid)) {
        wchar_t path[ARRAYSIZE(kSessionsKey) + 192];
        ULONGLONG answer = 0;
        DWORD bytes = sizeof(answer);
        if (_snwprintf_s(path, ARRAYSIZE(path), _TRUNCATE, L"%ls%ls", kSessionsKey, sid) > 0 &&
            RegGetValueW(HKEY_LOCAL_MACHINE, path, kValue, RRF_RT_REG_QWORD | RRF_SUBKEY_WOW6464KEY, nullptr, &answer, &bytes) == ERROR_SUCCESS) {
            required = BelongsToSession(answer, LogonTime(token));
        }
        LocalFree(sid);
    }
    CloseHandle(token);
    return required;
}

} // namespace SetupRequired
