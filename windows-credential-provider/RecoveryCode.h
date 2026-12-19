//
// RecoveryCode.h - the machine's one-time recovery code.
//
// The server makes a code for every machine and shows it to administrators in
// the console. It replaces the second factor for one sign-in, after the
// Windows password, and needs no connection to the server.
//
// This machine never sees the code, only its verifier: a SHA-256 with the
// code's ID as the salt (server/internal/app/recovery.go computes the same).
// The code is random and long enough (about 98 bits) that the verifier does
// not lead back to it, so it is no loss if someone reads it.
//
// HKLM\SOFTWARE\DoubleCheck\2FA\Recovery, for SYSTEM and administrators only:
//   Code  the unused code's ID and verifier
//   Used  the last used code, by whom and when: to report it to the server,
//         and to unlock the session it started (a PC without a network gets
//         no new code, and would lock its user out with the first screen lock)
//
// Needs nothing else of the client, so that it also works where the rest fails.
//

#pragma once

#include <windows.h>
#include <string>

#include "AccountIdentity.h"

namespace RecoveryCode {

// The unused code of this machine; empty without one.
struct Code {
    std::wstring id;       // UUID
    std::wstring verifier; // SHA-256, lower-case hex
};

// The last used code.
struct Use {
    Code code;
    ULONGLONG at = 0;      // FILETIME (UTC)
    bool reported = false; // the server knows
    AccountIdentity account;
};

// Whether the text has the form of a recovery code: 20 letters and digits,
// with or without dashes and in any case. No other code that is typed at the
// sign-in has it.
bool LooksLike(const std::wstring& typed);

enum class Result {
    Accepted,      // the unused code; it is used up now
    AcceptedAgain, // the code that started this account's session, to unlock it
    Refused
};

// Checks a typed code for a sign-in or unlock of the account, whose Windows
// password has been checked.
Result Check(const std::wstring& typed, const AccountIdentity& account);

bool Load(Code& code);
bool Load(Use& use);

// Stores a new code from the server in place of the old one. False if it is
// malformed or cannot be stored.
bool Store(const Code& code);

// The server has answered the report about this code.
void MarkReported(const std::wstring& id);

// Unix time of a FILETIME value.
constexpr long long UnixTime(ULONGLONG fileTime)
{
    return static_cast<long long>(fileTime / 10000000ULL) - 11644473600LL;
}

// Whether a session that was signed in to at logon was there when a code was
// used at used, or began with it: Windows signs the user in right after the
// check. A later session is another sign-in and needs another code.
constexpr bool SessionHadCode(ULONGLONG logon, ULONGLONG used)
{
    return logon <= used + 5ULL * 60 * 10000000;
}

} // namespace RecoveryCode
