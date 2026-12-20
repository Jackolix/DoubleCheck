//
// SecondFactorSession.h - when a sign-in or an unlock may skip the second factor.
//
// The account's policy (from the server, see UserStatusResponse) says, for the
// computer and for Remote Desktop (SignInPlace.h), whether signing in asks for
// the second factor, and whether unlocking a session asks again: always, only
// when the last one is older than some minutes, or never.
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

#include "SignInPlace.h"

namespace SecondFactorSession {

// The rule for one place.
struct AskRule {
    bool sign_in = true;                   // false: the password is enough here, also to unlock
    std::wstring unlock_mode = L"always";  // "always", "after_minutes" or "never"
    int unlock_minutes = 0;
};

struct Policy {
    AskRule computer;
    AskRule remote_desktop;

    // Whether signing in at a place asks; at an unknown one, if either does.
    bool AsksAt(SignInPlace place) const
    {
        if (place == SignInPlace::Computer) return computer.sign_in;
        if (place == SignInPlace::RemoteDesktop) return remote_desktop.sign_in;
        return computer.sign_in || remote_desktop.sign_in;
    }
};

// The policy from servers up to 2.7.0 (and kept by clients up to 2.7.0): one
// unlock rule, and whether Remote Desktop follows it ("same") or always asks.
Policy PolicyFromOneRule(const std::wstring& unlock_mode, int unlock_minutes, const std::wstring& remote_desktop_mode);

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

// Whether the account may skip the second factor because it unlocks its
// session: the policy allows it, LogonUI runs in a session of the account that
// began with a second factor (or had one since), and that second factor is
// recent enough. Everything else is a sign-in (Policy::AsksAt): after a start
// of Windows, another user on the lock screen, a new Remote Desktop session.
//
// The usage scenario does not tell: since Windows 10 the lock screen usually
// has CPUS_LOGON too.
bool CanSkipAtUnlock(const std::wstring& sid, const Policy& policy);

// Tells the programs that run after the sign-in whether the account must set up
// a second factor before it gets a desktop (SetupRequired.h).
void RememberSetupRequired(const std::wstring& sid, bool required);

// When the account's session on this machine was signed in to (the newest, if
// it has several), as a FILETIME value. False if the account has no session.
bool SessionLogonTime(const std::wstring& sid, ULONGLONG& logon);

} // namespace SecondFactorSession
