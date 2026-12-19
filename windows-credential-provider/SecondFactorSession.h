//
// SecondFactorSession.h - when an unlock may skip the second factor.
//
// The account's policy (from the server, see UserStatusResponse) says whether
// unlocking a session asks for the second factor again: always, only when the
// last one is older than some minutes, or never. Signing in always asks.
//
// HKLM\SOFTWARE\DoubleCheck\2FA\Sessions\<SID> keeps, per account, when it
// last passed the second factor on this machine and its policy as of the last
// answer from the server (used while the server cannot be reached). Only
// SYSTEM and administrators can write there.
//
// The same key keeps what the account signs in with (PrimaryMethod), so that
// the client knows to read a YubiKey while the server cannot be reached.
//

#pragma once

#include <windows.h>
#include <string>

namespace SecondFactorSession {

struct Policy {
    std::wstring unlock_mode = L"always";        // "always", "after_minutes" or "never"
    int unlock_minutes = 0;
    std::wstring remote_desktop_mode = L"same";  // "same" or "always"
};

// Remembers the policy the server sent for the account.
void RememberPolicy(const std::wstring& sid, const Policy& policy);

// The policy as of the last answer from the server; false if there is none.
bool CachedPolicy(const std::wstring& sid, Policy& policy);

// The account's primary second factor, as the server names it.
struct PrimaryMethod {
    std::wstring type;                     // "totp", "yubikey_totp", ...; empty: none
    std::wstring touch_policy = L"NEVER";  // YubiKey: "NEVER" or "ALWAYS"
};

// Remembers the primary second factor the server sent for the account.
void RememberPrimaryMethod(const std::wstring& sid, const PrimaryMethod& method);

// The primary second factor as of the last answer from the server; false if
// there is none.
bool CachedPrimaryMethod(const std::wstring& sid, PrimaryMethod& method);

// The account passed the second factor now.
void RecordSecondFactor(const std::wstring& sid);

// Whether unlocking a session of the account may skip the second factor: the
// policy allows it, the account has a session on this machine that began with
// a second factor (or had one since), and that second factor is recent enough.
// Call for CPUS_UNLOCK_WORKSTATION only. Without a session of the account the
// "unlock" is a sign-in (another user on the lock screen) and always asks.
bool CanSkipAtUnlock(const std::wstring& sid, const Policy& policy);

// When the account's session on this machine was signed in to (the newest, if
// it has several), as a FILETIME value. False if the account has no session.
bool SessionLogonTime(const std::wstring& sid, ULONGLONG& logon);

} // namespace SecondFactorSession
