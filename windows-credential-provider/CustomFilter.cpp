// CustomFilter decides which credential providers LogonUI shows at sign-in
// and unlock. Every other provider can sign in without DoubleCheck (the
// Windows password tile under "Sign-in options" first of all), so while the
// second factor is enforced only DoubleCheck and the providers in
// AllowedProviders stay available.
//
// Settings in HKLM\SOFTWARE\DoubleCheck\2FA:
//   TwoFAEnabled        0: DoubleCheck is off, show everything
//   TwoFARequireForRdp  0: show everything in Remote Desktop sessions
//   HideOtherProviders  0: show everything (exemption for this machine)
//   AllowedProviders    REG_MULTI_SZ of CLSIDs that stay available; replaces
//                       the default list (FIDO2 security keys)
//   SafeModeBreakGlass  1 (default): show everything in Safe Mode

#include "CustomFilter.h"
#include "ApplicationLogger.h"
#include "Dll.h"
#include "guid.h"
#include <algorithm>
#include <new>
#include <string>
#include <vector>

namespace
{
    const wchar_t c_szSettingsKey[] = L"SOFTWARE\\DoubleCheck\\2FA";
    const wchar_t c_szComponent[] = L"CustomFilter";

    // Used when AllowedProviders is not set. A FIDO2 security key is a second
    // factor of its own (the key plus its PIN) and never signs in with the
    // Windows password.
    //
    // The smart card providers are not in the list, although a smart card is
    // a second factor of its own too: a YubiKey is also a smart card reader,
    // so Windows switches to its smart card tile and tries to read
    // certificates from the key as soon as a user connects it for DoubleCheck.
    // Machines that sign in with smart cards name them in AllowedProviders:
    //   {8FD7E19C-3BF7-489B-A72C-846AB3678C96}  Smartcard Credential Provider
    //   {1b283861-754f-4022-ad47-a5eaaa618894}  Smartcard Reader Selection Provider
    //   {1ee7337f-85ac-45e2-a23c-37c753209769}  Smartcard WinRT Provider
    //   {94596c7e-3744-41ce-893e-bbf09122f76a}  Smartcard Pin Provider
    const PCWSTR c_rgszDefaultAllowedProviders[] =
    {
        L"{F8A1793B-7873-4046-B2A7-1F318747F427}", // FIDO Credential Provider
    };

    DWORD ReadSetting(PCWSTR pszName, DWORD dwDefault)
    {
        DWORD dwValue = 0;
        DWORD cbValue = sizeof(dwValue);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, c_szSettingsKey, pszName, RRF_RT_REG_DWORD, nullptr, &dwValue, &cbValue) != ERROR_SUCCESS)
        {
            return dwDefault;
        }
        return dwValue;
    }

    std::wstring GuidToString(REFGUID guid)
    {
        WCHAR sz[39] = {};
        StringFromGUID2(guid, sz, ARRAYSIZE(sz));
        return sz;
    }

    // AllowedProviders replaces the default list; an empty value leaves only DoubleCheck.
    std::vector<GUID> LoadAllowedProviders()
    {
        std::vector<std::wstring> entries;
        DWORD cb = 0;
        LSTATUS status = RegGetValueW(HKEY_LOCAL_MACHINE, c_szSettingsKey, L"AllowedProviders", RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &cb);
        if (status == ERROR_SUCCESS)
        {
            std::vector<wchar_t> buffer(cb / sizeof(wchar_t) + 2, L'\0');
            DWORD cbBuffer = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
            if (RegGetValueW(HKEY_LOCAL_MACHINE, c_szSettingsKey, L"AllowedProviders", RRF_RT_REG_MULTI_SZ, nullptr, buffer.data(), &cbBuffer) == ERROR_SUCCESS)
            {
                for (PCWSTR psz = buffer.data(); *psz; psz += wcslen(psz) + 1)
                {
                    entries.emplace_back(psz);
                }
            }
        }
        else
        {
            if (status != ERROR_FILE_NOT_FOUND)
            {
                ApplicationLogger::GetInstance().LogWarning(L"AllowedProviders must be REG_MULTI_SZ - using the default list", c_szComponent);
            }
            entries.assign(std::begin(c_rgszDefaultAllowedProviders), std::end(c_rgszDefaultAllowedProviders));
        }

        std::vector<GUID> allowed;
        for (std::wstring entry : entries)
        {
            entry.erase(0, entry.find_first_not_of(L" \t"));
            entry.erase(entry.find_last_not_of(L" \t") + 1);
            if (entry.empty())
            {
                continue;
            }
            if (entry.front() != L'{')
            {
                entry = L"{" + entry + L"}";
            }
            CLSID clsid;
            if (SUCCEEDED(CLSIDFromString(entry.c_str(), &clsid)))
            {
                allowed.push_back(clsid);
            }
            else
            {
                ApplicationLogger::GetInstance().LogWarning(L"Ignoring invalid CLSID in AllowedProviders: " + entry, c_szComponent);
            }
        }
        return allowed;
    }

    bool IsAllowed(const std::vector<GUID>& allowed, REFGUID clsid)
    {
        return std::any_of(allowed.begin(), allowed.end(), [&clsid](const GUID& g) { return IsEqualGUID(g, clsid) != FALSE; });
    }

    // False, with the reason, when the other providers stay available.
    bool ShouldHideOtherProviders(bool fRemoteSession, std::wstring& reason)
    {
        // Break-glass: Safe Mode shows every provider unless SafeModeBreakGlass is 0.
        if (GetSystemMetrics(SM_CLEANBOOT) != 0 && ReadSetting(L"SafeModeBreakGlass", 1) != 0)
        {
            reason = L"Safe Mode (SafeModeBreakGlass is on)";
            return false;
        }
        if (ReadSetting(L"TwoFAEnabled", 1) == 0)
        {
            reason = L"TwoFAEnabled is 0";
            return false;
        }
        if (fRemoteSession && ReadSetting(L"TwoFARequireForRdp", 1) == 0)
        {
            reason = L"Remote Desktop session and TwoFARequireForRdp is 0";
            return false;
        }
        if (ReadSetting(L"HideOtherProviders", 1) == 0)
        {
            reason = L"HideOtherProviders is 0";
            return false;
        }
        return true;
    }

    bool IsDoubleCheckProviderRegistered()
    {
        std::wstring key = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Authentication\\Credential Providers\\" + GuidToString(CLSID_Custom);
        HKEY hKey;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key.c_str(), 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        {
            return false;
        }
        DWORD dwDisabled = 0;
        DWORD cb = sizeof(dwDisabled);
        bool fDisabled = RegGetValueW(hKey, nullptr, L"Disabled", RRF_RT_REG_DWORD, nullptr, &dwDisabled, &cb) == ERROR_SUCCESS && dwDisabled != 0;
        RegCloseKey(hKey);
        return !fDisabled;
    }
}

CustomFilter::CustomFilter() :
    _cRef(1)
{
    DllAddRef();
}

CustomFilter::~CustomFilter()
{
    DllRelease();
}

HRESULT CustomFilter::Filter(CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus,
    DWORD /*dwFlags*/,
    _In_reads_(cProviders) GUID* rgclsidProviders,
    _Inout_updates_(cProviders) BOOL* rgbAllow,
    DWORD cProviders)
{
    // DoubleCheck only handles sign-in and unlock. Changing a password and
    // CredUI prompts keep every provider (DoubleCheck returns E_NOTIMPL there).
    if (cpus != CPUS_LOGON && cpus != CPUS_UNLOCK_WORKSTATION)
    {
        return S_OK;
    }

    ApplicationLogger& logger = ApplicationLogger::GetInstance();

    // Hiding the others without the DoubleCheck tile would leave no way to sign in.
    bool fDoubleCheckAvailable = false;
    for (DWORD i = 0; i < cProviders; i++)
    {
        if (IsEqualCLSID(rgclsidProviders[i], CLSID_Custom) && rgbAllow[i])
        {
            fDoubleCheckAvailable = true;
        }
    }
    if (!fDoubleCheckAvailable)
    {
        logger.LogWarning(L"DoubleCheck credential provider is not available - showing all sign-in options", c_szComponent);
        return S_OK;
    }

    std::wstring reason;
    if (!ShouldHideOtherProviders(GetSystemMetrics(SM_REMOTESESSION) != 0, reason))
    {
        logger.LogInfo(L"Showing all sign-in options: " + reason, c_szComponent);
        return S_OK;
    }

    const std::vector<GUID> allowed = LoadAllowedProviders();
    std::wstring hidden;
    for (DWORD i = 0; i < cProviders; i++)
    {
        if (rgbAllow[i] && !IsEqualCLSID(rgclsidProviders[i], CLSID_Custom) && !IsAllowed(allowed, rgclsidProviders[i]))
        {
            rgbAllow[i] = FALSE;
            hidden += L" " + GuidToString(rgclsidProviders[i]);
        }
    }
    logger.LogInfo(std::wstring(cpus == CPUS_LOGON ? L"Sign-in" : L"Unlock") + L": hid other credential providers:" + hidden, c_szComponent);
    OutputDebugStringW((L"[2FA-DEBUG] Filter hid:" + hidden + L"\n").c_str());
    return S_OK;
}

// Called with the credential a Remote Desktop client sent (Network Level
// Authentication). The Windows password tile would sign in with it right away;
// addressed to DoubleCheck instead, the session asks for the second factor.
HRESULT CustomFilter::UpdateRemoteCredential(
    _In_ const CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION* pcpcsIn,
    _Out_ CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION* pcpcsOut)
{
    if (pcpcsOut == nullptr)
    {
        return E_INVALIDARG;
    }
    ZeroMemory(pcpcsOut, sizeof(*pcpcsOut));

    // E_NOTIMPL leaves the credential with the provider it was meant for.
    std::wstring reason;
    if (pcpcsIn == nullptr || !IsPasswordSerialization(*pcpcsIn) || !IsDoubleCheckProviderRegistered() ||
        !ShouldHideOtherProviders(true, reason) || IsAllowed(LoadAllowedProviders(), pcpcsIn->clsidCredentialProvider))
    {
        return E_NOTIMPL;
    }

    BYTE* rgbSerialization = static_cast<BYTE*>(CoTaskMemAlloc(pcpcsIn->cbSerialization));
    if (rgbSerialization == nullptr)
    {
        return E_OUTOFMEMORY;
    }
    CopyMemory(rgbSerialization, pcpcsIn->rgbSerialization, pcpcsIn->cbSerialization);

    pcpcsOut->ulAuthenticationPackage = pcpcsIn->ulAuthenticationPackage;
    pcpcsOut->clsidCredentialProvider = CLSID_Custom;
    pcpcsOut->cbSerialization = pcpcsIn->cbSerialization;
    pcpcsOut->rgbSerialization = rgbSerialization;

    ApplicationLogger::GetInstance().LogInfo(L"Remote Desktop credential handed to DoubleCheck", c_szComponent);
    return S_OK;
}

HRESULT CustomFilter_CreateInstance(_In_ REFIID riid, _Outptr_ void** ppv)
{
    HRESULT hr;
    CustomFilter* pFilter = new(std::nothrow) CustomFilter();
    if (pFilter)
    {
        hr = pFilter->QueryInterface(riid, ppv);
        pFilter->Release();
    }
    else
    {
        *ppv = nullptr;
        hr = E_OUTOFMEMORY;
    }
    return hr;
}
