//
// AccountIdentity.h - which Windows account is signing in, as the server knows it.
//
// The credential provider (at the sign-in screen) and RegisterUI (after sign-in)
// must report the same account, or a user enrolled by one is unknown to the
// other. Both resolve the account here, from its SID:
//
//   domain  Active Directory account: CORP\jdoe. One user on every machine.
//   entra   Microsoft Entra ID account (SID S-1-12-1-...): the UPN, split into
//           username and domain like directory sync does. One user everywhere.
//   local   An account of this machine's own account database, including
//           Microsoft accounts. The server keys it by machine and SID, so the
//           same name on another machine, or a domain account of the same
//           name, is a different user.
//
// Shared by windows-credential-provider and RegisterUI; header-only.
//

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <sddl.h>
#include <string>
#include <cwctype>

#pragma comment(lib, "advapi32.lib")

struct AccountIdentity {
    std::wstring type;      // L"domain", L"entra" or L"local"; empty if unresolved
    std::wstring username;
    std::wstring domain;    // NetBIOS domain; UPN suffix (Entra ID); computer name (local)
    std::wstring sid;       // e.g. S-1-5-21-...-1001

    bool IsLocal() const { return type == L"local"; }

    // DOMAIN\username, for logs and messages.
    std::wstring Display() const { return domain.empty() ? username : domain + L"\\" + username; }

    // Name of the account's YubiKey OATH credential: username@domain.
    std::wstring OathCredentialName() const { return domain.empty() ? username : username + L"@" + domain; }
};

namespace AccountIdentityDetail {

inline std::wstring Upper(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(std::towupper(c));
    return s;
}

inline std::wstring ComputerName() {
    wchar_t name[MAX_COMPUTERNAME_LENGTH + 1] = {};
    DWORD size = ARRAYSIZE(name);
    return GetComputerNameW(name, &size) ? std::wstring(name) : std::wstring();
}

// SID of this machine's own account database (S-1-5-21-a-b-c), or empty. The
// computer name resolves to it locally, without asking a domain controller.
inline std::wstring MachineAccountDomainSid() {
    const std::wstring computer = ComputerName();
    if (computer.empty()) return L"";
    BYTE sid[SECURITY_MAX_SID_SIZE] = {};
    DWORD sidSize = sizeof(sid);
    wchar_t domain[256] = {};
    DWORD domainSize = ARRAYSIZE(domain);
    SID_NAME_USE use;
    if (!LookupAccountNameW(nullptr, computer.c_str(), sid, &sidSize, domain, &domainSize, &use) || use != SidTypeDomain) {
        return L"";
    }
    std::wstring result;
    LPWSTR s = nullptr;
    if (ConvertSidToStringSidW(sid, &s)) {
        result = s;
        LocalFree(s);
    }
    return result;
}

// Account name and domain from the local security authority. May contact a
// domain controller for domain SIDs; local SIDs resolve on the machine.
inline bool LookupSid(const std::wstring& sid, std::wstring& name, std::wstring& domain) {
    PSID psid = nullptr;
    if (!ConvertStringSidToSidW(sid.c_str(), &psid)) return false;
    wchar_t n[256] = {}, d[256] = {};
    DWORD nlen = ARRAYSIZE(n), dlen = ARRAYSIZE(d);
    SID_NAME_USE use;
    const bool ok = LookupAccountSidW(nullptr, psid, n, &nlen, d, &dlen, &use) != FALSE;
    LocalFree(psid);
    if (ok) {
        name = n;
        domain = d;
    }
    return ok;
}

// Whether sid is an account of this machine's own account database.
inline bool IsMachineAccount(const std::wstring& sid) {
    const std::wstring machine = MachineAccountDomainSid();
    if (!machine.empty()) {
        // S-1-5-21-a-b-c-RID: the machine's domain SID plus exactly one RID.
        return sid.size() > machine.size() + 1 && _wcsnicmp(sid.c_str(), machine.c_str(), machine.size()) == 0 &&
               sid[machine.size()] == L'-' && sid.find(L'-', machine.size() + 1) == std::wstring::npos;
    }
    // Could not read the machine SID: local accounts resolve to the computer name.
    std::wstring name, domain;
    return LookupSid(sid, name, domain) && _wcsicmp(domain.c_str(), ComputerName().c_str()) == 0;
}

} // namespace AccountIdentityDetail

// Resolves the account with the given SID. qualifiedName is the name Windows
// shows for it (DOMAIN\name: PKEY_Identity_QualifiedUserName at the sign-in
// screen, GetUserNameExW(NameSamCompatible) in the user's session); upn is its
// user principal name if known (may be empty).
inline bool ResolveAccountIdentity(const std::wstring& sid, const std::wstring& qualifiedName, const std::wstring& upn,
                                   AccountIdentity& out) {
    using namespace AccountIdentityDetail;
    out = AccountIdentity();
    if (sid.empty()) return false;
    out.sid = Upper(sid);

    std::wstring prefix, name = qualifiedName;
    const size_t slash = qualifiedName.find(L'\\');
    if (slash != std::wstring::npos) {
        prefix = qualifiedName.substr(0, slash);
        name = qualifiedName.substr(slash + 1);
    }

    if (_wcsnicmp(out.sid.c_str(), L"S-1-12-1-", 9) == 0) {
        out.type = L"entra";
        const std::wstring principal = upn.find(L'@') != std::wstring::npos ? upn
                                     : name.find(L'@') != std::wstring::npos ? name : std::wstring();
        if (!principal.empty()) {
            const size_t at = principal.find(L'@');
            out.username = principal.substr(0, at);
            out.domain = principal.substr(at + 1);
        } else {
            out.username = name;
            out.domain = prefix;
        }
        return !out.username.empty();
    }

    if (IsMachineAccount(out.sid)) {
        // Names from the account database, so the sign-in screen (which shows
        // Microsoft accounts as MicrosoftAccount\email) and the user's session
        // agree. The server names local accounts after the machine anyway.
        out.type = L"local";
        if (!LookupSid(out.sid, out.username, out.domain)) {
            out.username = name;
            out.domain = ComputerName();
        }
        return !out.username.empty();
    }

    out.type = L"domain";
    if (!prefix.empty()) {
        out.username = name;
        out.domain = prefix; // NetBIOS name, as directory sync stores it
    } else if (!LookupSid(out.sid, out.username, out.domain)) {
        out.username = name;
    }
    return !out.username.empty();
}
