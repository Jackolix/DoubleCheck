#pragma once

// The signed-in Windows account, as RegisterUI sends it to the server.
// Resolved with the credential provider's rules (AccountIdentity.h), so the
// user enrolled here is the one the sign-in screen asks for a code.

#ifndef SECURITY_WIN32
#define SECURITY_WIN32
#endif
#include <windows.h>
#include <sddl.h>
#include <security.h>
#include <string>
#include <vector>

#include "../windows-credential-provider/AccountIdentity.h"

#pragma comment(lib, "secur32.lib")

// UTF-8 copy of an AccountIdentity.
struct AccountRef {
    std::string type;       // "domain", "entra" or "local"
    std::string username;
    std::string domain;
    std::string sid;
    bool laps_managed = false; // the local account whose password Windows LAPS manages

    // DOMAIN\username, for logs.
    std::string Display() const { return domain.empty() ? username : domain + "\\" + username; }

    // Name of the account's YubiKey OATH credential; the sign-in screen asks the key for this name.
    std::string OathCredentialName() const { return domain.empty() ? username : username + "@" + domain; }
};

namespace CurrentAccountDetail {

inline std::string Utf8(const std::wstring& w) {
    if (w.empty()) return std::string();
    const int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], len, nullptr, nullptr);
    return s;
}

inline std::wstring ProcessUserSid() {
    std::wstring sid;
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return sid;
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::vector<BYTE> buf(size);
    if (size && GetTokenInformation(token, TokenUser, buf.data(), size, &size)) {
        LPWSTR s = nullptr;
        if (ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buf.data())->User.Sid, &s)) {
            sid = s;
            LocalFree(s);
        }
    }
    CloseHandle(token);
    return sid;
}

inline std::wstring UserName(EXTENDED_NAME_FORMAT format) {
    wchar_t name[512] = {};
    ULONG len = ARRAYSIZE(name);
    return GetUserNameExW(format, name, &len) ? std::wstring(name) : std::wstring();
}

} // namespace CurrentAccountDetail

// Resolves the account this process runs as.
inline AccountRef CurrentAccount() {
    using namespace CurrentAccountDetail;
    const std::wstring sid = ProcessUserSid();
    const std::wstring qualified = UserName(NameSamCompatible); // DOMAIN\name, from the logon session
    // The UPN only matters for Entra ID accounts; for domain accounts it can
    // mean waiting for a domain controller.
    const std::wstring upn = _wcsnicmp(sid.c_str(), L"S-1-12-1-", 9) == 0 ? UserName(NameUserPrincipal) : std::wstring();

    AccountIdentity id;
    if (!ResolveAccountIdentity(sid, qualified, upn, id)) {
        wchar_t name[256] = {};
        DWORD len = ARRAYSIZE(name);
        id = AccountIdentity();
        if (GetUserNameW(name, &len)) id.username = name;
    }
    return AccountRef{Utf8(id.type), Utf8(id.username), Utf8(id.domain), Utf8(id.sid), id.laps_managed};
}
