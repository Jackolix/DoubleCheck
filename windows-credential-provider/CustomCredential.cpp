//
// Based on the Microsoft Windows credential provider sample
// (SampleV2CredentialProvider), modified for DoubleCheck.
// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT License; see THIRD_PARTY_NOTICES.txt.
//
//
// CustomCredential.cpp (Enhanced Debug Version)
//

#ifndef WIN32_NO_STATUS
#include <ntstatus.h>
#define WIN32_NO_STATUS
#endif
#include <unknwn.h>
#include "CustomCredential.h"
#include "ApplicationLogger.h"
#include "common.h"
#include "guid.h"
#include "helpers.h"
#include "ConfigService.h"
#include "NetworkService.h"
#include "CredentialUIManager.h"
#include "CredentialUtilityManager.h"
#include "YubiKeyOATH.h"
#include "LocalSecretManager.h"
#include "RecoveryCode.h"
#include "CustomProvider.h"
#include "SecondFactorSession.h"
#include "resource.h"
#include <string>
#include <ctime>
#include "dll.h"

// Helper macro to cast this pointer to ICredentialProviderCredential* for methods that require it
// This is needed because of diamond inheritance (both ICredentialProviderCredential2 and
// IConnectableCredentialProviderCredential inherit from ICredentialProviderCredential)
#define CREDENTIAL_INTERFACE_CAST static_cast<ICredentialProviderCredential*>(static_cast<ICredentialProviderCredential2*>(this))

// Helper function to convert wstring to string
static std::string WideStringToString(const std::wstring& wstr) {
    if (wstr.empty()) return std::string();
    int size = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), (int)wstr.length(), nullptr, 0, nullptr, nullptr);
    std::string result(size, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), (int)wstr.length(), &result[0], size, nullptr, nullptr);
    return result;
}

// Windows' own message for an error code, e.g. "The user name or password is incorrect."
static std::wstring WindowsErrorMessage(DWORD dwError) {
    std::wstring message;
    PWSTR pwzMessage = nullptr;
    DWORD cch = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, dwError, 0, reinterpret_cast<PWSTR>(&pwzMessage), 0, nullptr);
    if (pwzMessage) {
        message.assign(pwzMessage, cch);
        LocalFree(pwzMessage);
    }
    message.erase(message.find_last_not_of(L" \r\n") + 1);
    if (message.empty()) {
        message = L"Windows could not check the password (error " + std::to_wstring(dwError) + L").";
    }
    return message;
}

CustomCredential::CustomCredential() :
    _cRef(1),
    _pCredProvCredentialEvents(nullptr),
    _pszUserSid(nullptr),
    _pszQualifiedUserName(nullptr),
    _fIsLocalUser(false),
    _fOtherUser(false),
    _fUserNameFromField(false),
    _fPasswordValidated(false),
    _fOtpStep(false),
    _fPasswordChecked(false),
    _fPasswordAccepted(false),
    _fRegistrationShown(false),
    _fTotpSetupMode(false),
    _hQRCodeBitmap(nullptr),
    _hYubiKeyThread(nullptr),
    _threadComplete(false),
    _threadSuccess(false),
    _fThreadCodeOffline(false),
    _fOfflineYubiKey(false),
    _fOfflineYubiKeyTouch(false),
    _fYubiKeyWaitCancelled(false),
    _hwndParent(nullptr),
    _pProvider(nullptr),
    _ullCodeAccepted(0),
    _fCodeWindowFailed(false),
    _fWindowKeyOffline(false)
{
    DllAddRef();

    ZeroMemory(_rgCredProvFieldDescriptors, sizeof(_rgCredProvFieldDescriptors));
    ZeroMemory(_rgFieldStatePairs, sizeof(_rgFieldStatePairs));
    ZeroMemory(_rgFieldStrings, sizeof(_rgFieldStrings));

    // Initialize critical section for thread synchronization
    InitializeCriticalSection(&_csThreadData);

    // Initialize configuration service
    CredentialUtilityManager::GetInstance().Initialize2FAConfig();

    // Debug: Initial state
    OutputDebugStringW(L"[2FA-DEBUG] CustomCredential created\n");
    ApplicationLogger::GetInstance().LogDebug(L"CustomCredential instance created", L"CustomCredential");
}

CustomCredential::~CustomCredential()
{
    CodePrompt::Close(this);
    // Wait for YubiKey thread to complete if running
    if (_hYubiKeyThread)
    {
        WaitForSingleObject(_hYubiKeyThread, 10000); // Wait up to 10 seconds
        CloseHandle(_hYubiKeyThread);
        _hYubiKeyThread = nullptr;
    }

    // Delete critical section
    DeleteCriticalSection(&_csThreadData);

    if (_rgFieldStrings[SFI_PASSWORD])
    {
        size_t lenPassword = wcslen(_rgFieldStrings[SFI_PASSWORD]);
        SecureZeroMemory(_rgFieldStrings[SFI_PASSWORD], lenPassword * sizeof(*_rgFieldStrings[SFI_PASSWORD]));
    }
    SecureZeroMemory(&_remotePassword[0], _remotePassword.size() * sizeof(wchar_t));

    // Clean up QR code bitmap if it exists
    if (_hQRCodeBitmap)
    {
        DeleteObject(_hQRCodeBitmap);
        _hQRCodeBitmap = nullptr;
    }
    for (int i = 0; i < ARRAYSIZE(_rgFieldStrings); i++)
    {
        CoTaskMemFree(_rgFieldStrings[i]);
        CoTaskMemFree(_rgCredProvFieldDescriptors[i].pszLabel);
    }
    CoTaskMemFree(_pszUserSid);
    CoTaskMemFree(_pszQualifiedUserName);
    DllRelease();
}




// ICredentialProviderCredential interface methods

HRESULT CustomCredential::Advise(_In_ ICredentialProviderCredentialEvents* pcpce)
{
    if (_pCredProvCredentialEvents)
    {
        _pCredProvCredentialEvents->Release();
        _pCredProvCredentialEvents = nullptr;
    }

    if (pcpce)
    {
        HRESULT hr = pcpce->QueryInterface(IID_ICredentialProviderCredentialEvents2,
            (void**)&_pCredProvCredentialEvents);
        if (FAILED(hr))
        {
            _pCredProvCredentialEvents = nullptr;
            return S_OK;
        }
        
        // Get the parent window handle for dialogs
        if (_pCredProvCredentialEvents)
        {
            HRESULT hrWindow = _pCredProvCredentialEvents->OnCreatingWindow(&_hwndParent);
            if (SUCCEEDED(hrWindow))
            {
                std::wstring parentMsg = L"[2FA-DEBUG] Got parent window handle: " + std::to_wstring((uintptr_t)_hwndParent) + L"\n";
                OutputDebugStringW(parentMsg.c_str());
            }
            else
            {
                OutputDebugStringW(L"[2FA-DEBUG] Failed to get parent window handle\n");
                _hwndParent = nullptr;
            }
        }
    }

    return S_OK;
}

HRESULT CustomCredential::UnAdvise()
{
    CodePrompt::Close(this);
    if (_pCredProvCredentialEvents)
    {
        _pCredProvCredentialEvents->Release();
        _pCredProvCredentialEvents = nullptr;
    }
    return S_OK;
}

//
// ICredentialProviderCredential::SetSelected
//
// Called when the user selects this credential tile in the LogonUI.
// We use this opportunity to pre-fetch the user's 2FA status from the backend server.
//
// This is CRITICAL because:
// - Connect() is called immediately after SetSelected() (before GetSerialization())
// - Connect() needs to know the touch_policy to decide whether to show the YubiKey touch prompt
// - If we don't fetch it here, Connect() would have to make a synchronous network call
//   or skip the prompt entirely
//
HRESULT CustomCredential::SetSelected(_Out_ BOOL* pbAutoLogon)
{
    OutputDebugStringW(L"[2FA-DEBUG] SetSelected called\n");

    *pbAutoLogon = FALSE;

    if (HasAcceptedCode())
    {
        return S_OK; // LogonUI submits the tile next
    }
    if (_fPasswordValidated)
    {
        // Deselected with an accepted code (SetDeselected), but never submitted
        ResetToPasswordStep(false);
    }

    // Pre-fetch user status to populate _smartLoginFlow before Connect() is called
    // This is necessary because Connect() needs to know the touch_policy.
    // The "Other user" tile does not know the user yet; Connect() fetches it then.
    if (_pszQualifiedUserName)
    {
        PrefetchUserStatus();
    }

    return S_OK;
}

void CustomCredential::PrefetchUserStatus()
{
    const AccountIdentity& account = Account();

    if (!account.username.empty())
    {
        OutputDebugStringW((L"[2FA-DEBUG] Pre-fetching user status for: " + account.Display() + L"\n").c_str());

        NetworkService& networkService = NetworkService::GetInstance();
        UserStatusRequest request;
        request.account = account;

        UserStatusResponse response;
        if (networkService.CheckUserStatus(request, response))
        {
            _smartLoginFlow = response;
            OutputDebugStringW((L"[2FA-DEBUG] User status pre-fetched - touch_policy: " + _smartLoginFlow.touch_policy + L"\n").c_str());
        }
        else
        {
            // Connect() needs to know whether the server answered at all (see CanSkipSecondFactor)
            _smartLoginFlow = UserStatusResponse();
            _smartLoginFlow.reached_server = response.reached_server;
            OutputDebugStringW(L"[2FA-DEBUG] Failed to pre-fetch user status\n");
        }
        UpdateOfflineYubiKey(_smartLoginFlow);
    }
}

HRESULT CustomCredential::SetDeselected()
{
    OutputDebugStringW(L"[2FA-DEBUG] SetDeselected called - cleaning up state\n");

    CodePrompt::Close(this);

    HRESULT hr = S_OK;

    if (HasAcceptedCode())
    {
        // LogonUI lists the tiles anew to submit this one
        return hr;
    }

    // Clear the password and code securely. Whoever selects the tile next
    // starts with the password again, not in the middle of the second factor.
    ResetToPasswordStep(false);

    // Reset smart login flow state
    _smartLoginFlow = UserStatusResponse();
    _fOfflineYubiKey = false;

    // Reset thread state if any operation was in progress
    EnterCriticalSection(&_csThreadData);
    _threadComplete = false;
    _threadSuccess = false;
    _threadOtpCode.clear();
    LeaveCriticalSection(&_csThreadData);

    // Clean up thread handle if it exists
    if (_hYubiKeyThread)
    {
        // Don't wait long - if thread is still running, it will be cleaned up in destructor
        WaitForSingleObject(_hYubiKeyThread, 1000);
        CloseHandle(_hYubiKeyThread);
        _hYubiKeyThread = nullptr;
    }

    OutputDebugStringW(L"[2FA-DEBUG] SetDeselected cleanup complete\n");

    return hr;
}

HRESULT CustomCredential::GetFieldState(DWORD dwFieldID,
    _Out_ CREDENTIAL_PROVIDER_FIELD_STATE* pcpfs,
    _Out_ CREDENTIAL_PROVIDER_FIELD_INTERACTIVE_STATE* pcpfis)
{
    HRESULT hr;
    if ((dwFieldID < SFI_NUM_FIELDS) && pcpfs && pcpfis)
    {
        *pcpfs = _rgFieldStatePairs[dwFieldID].cpfs;
        *pcpfis = _rgFieldStatePairs[dwFieldID].cpfis;
        hr = S_OK;
    }
    else
    {
        hr = E_INVALIDARG;
    }
    return hr;
}

HRESULT CustomCredential::GetStringValue(DWORD dwFieldID, _Outptr_result_nullonfailure_ PWSTR* ppwsz)
{
    HRESULT hr;
    *ppwsz = nullptr;

    // Check that dwFieldID is a legitimate index
    if (dwFieldID < SFI_NUM_FIELDS && ppwsz)
    {
        // Make a copy of the string and return that. The caller
        // is responsible for freeing it.
        hr = SHStrDupW(_rgFieldStrings[dwFieldID], ppwsz);
    }
    else
    {
        hr = E_INVALIDARG;
    }

    return hr;
}

HRESULT CustomCredential::GetBitmapValue(DWORD dwFieldID, _Outptr_result_nullonfailure_ HBITMAP* phbmp)
{
    HRESULT hr = E_INVALIDARG;
    *phbmp = nullptr;

    if (dwFieldID == SFI_QR_CODE_IMAGE && _hQRCodeBitmap)
    {
        // Create a copy of the QR code bitmap
        HDC hdc = GetDC(nullptr);
        if (hdc)
        {
            HDC hdcMem = CreateCompatibleDC(hdc);
            if (hdcMem)
            {
                BITMAP bm;
                if (GetObject(_hQRCodeBitmap, sizeof(bm), &bm))
                {
                    HBITMAP hBitmapCopy = CreateCompatibleBitmap(hdc, bm.bmWidth, bm.bmHeight);
                    if (hBitmapCopy)
                    {
                        HBITMAP hOldBitmap = (HBITMAP)SelectObject(hdcMem, _hQRCodeBitmap);
                        HDC hdcDest = CreateCompatibleDC(hdc);
                        if (hdcDest)
                        {
                            HBITMAP hOldDestBitmap = (HBITMAP)SelectObject(hdcDest, hBitmapCopy);
                            BitBlt(hdcDest, 0, 0, bm.bmWidth, bm.bmHeight, hdcMem, 0, 0, SRCCOPY);
                            SelectObject(hdcDest, hOldDestBitmap);
                            DeleteDC(hdcDest);
                            *phbmp = hBitmapCopy;
                            hr = S_OK;
                        }
                        SelectObject(hdcMem, hOldBitmap);
                    }
                }
                DeleteDC(hdcMem);
            }
            ReleaseDC(nullptr, hdc);
        }
    }
    else if (dwFieldID == SFI_TILEIMAGE)
    {
        // Handle regular tile image if needed
        hr = E_INVALIDARG;
    }

    return hr;
}

HRESULT CustomCredential::GetCheckboxValue(DWORD dwFieldID, _Out_ BOOL* pbChecked, _Outptr_result_nullonfailure_ PWSTR* ppwszLabel)
{
    UNREFERENCED_PARAMETER(dwFieldID);
    UNREFERENCED_PARAMETER(pbChecked);
    UNREFERENCED_PARAMETER(ppwszLabel);

    // We don't have any checkbox fields in this sample
    return E_INVALIDARG;
}

HRESULT CustomCredential::GetComboBoxValueCount(DWORD dwFieldID, _Out_ DWORD* pcItems, _Deref_out_range_(< , *pcItems) _Out_ DWORD* pdwSelectedItem)
{
    UNREFERENCED_PARAMETER(dwFieldID);
    UNREFERENCED_PARAMETER(pcItems);
    UNREFERENCED_PARAMETER(pdwSelectedItem);

    // We don't have any combobox fields in this sample
    return E_INVALIDARG;
}

HRESULT CustomCredential::GetComboBoxValueAt(DWORD dwFieldID, DWORD dwItem, _Outptr_result_nullonfailure_ PWSTR* ppwszItem)
{
    UNREFERENCED_PARAMETER(dwFieldID);
    UNREFERENCED_PARAMETER(dwItem);
    UNREFERENCED_PARAMETER(ppwszItem);

    // We don't have any combobox fields in this sample
    return E_INVALIDARG;
}

HRESULT CustomCredential::GetSubmitButtonValue(DWORD dwFieldID, _Out_ DWORD* pdwAdjacentTo)
{
    HRESULT hr;

    if (SFI_SUBMIT_BUTTON == dwFieldID && pdwAdjacentTo)
    {
        // pdwAdjacentTo is a pointer to the fieldID you want the submit button to 
        // appear next to.
        if (_fOtpStep)
        {
            *pdwAdjacentTo = SFI_OTP_CODE;
        }
        else if (_rgFieldStatePairs[SFI_PASSWORD].cpfs == CPFS_HIDDEN)
        {
            // Remote Desktop tile: the client already sent the password
            *pdwAdjacentTo = SFI_USERNAME;
        }
        else
        {
            *pdwAdjacentTo = SFI_PASSWORD;
        }
        hr = S_OK;
    }
    else
    {
        hr = E_INVALIDARG;
    }
    return hr;
}

HRESULT CustomCredential::SetStringValue(DWORD dwFieldID, _In_ PCWSTR pwz)
{
    HRESULT hr;

    // Validate parameters.
    if (dwFieldID < SFI_NUM_FIELDS &&
        (CPFT_EDIT_TEXT == _rgCredProvFieldDescriptors[dwFieldID].cpft ||
            CPFT_PASSWORD_TEXT == _rgCredProvFieldDescriptors[dwFieldID].cpft))
    {
        // Another user name or password needs its own check (see CheckPassword)
        if (dwFieldID == SFI_USERNAME || dwFieldID == SFI_PASSWORD)
        {
            _fPasswordChecked = false;
            if (wcscmp(pwz ? pwz : L"", _rgFieldStrings[dwFieldID] ? _rgFieldStrings[dwFieldID] : L"") != 0)
            {
                _ullCodeAccepted = 0;
            }
        }

        PWSTR* ppwszStored = &_rgFieldStrings[dwFieldID];
        CoTaskMemFree(*ppwszStored);
        hr = SHStrDupW(pwz, ppwszStored);
    }
    else
    {
        hr = E_INVALIDARG;
    }

    return hr;
}

HRESULT CustomCredential::SetCheckboxValue(DWORD dwFieldID, BOOL bChecked)
{
    UNREFERENCED_PARAMETER(dwFieldID);
    UNREFERENCED_PARAMETER(bChecked);

    // We don't have any checkbox fields in this sample
    return E_INVALIDARG;
}

HRESULT CustomCredential::SetComboBoxSelectedValue(DWORD dwFieldID, DWORD dwSelectedItem)
{
    UNREFERENCED_PARAMETER(dwFieldID);
    UNREFERENCED_PARAMETER(dwSelectedItem);

    // We don't have any combobox fields in this sample
    return E_INVALIDARG;
}

HRESULT CustomCredential::CommandLinkClicked(DWORD dwFieldID)
{
    HRESULT hr = E_INVALIDARG;

    if (dwFieldID == SFI_SETUP_BUTTON && _fTotpSetupMode)
    {
        // Get the TOTP code from the input field
        PWSTR pwzTotpCode = nullptr;
        if (_rgFieldStrings[SFI_TOTP_INPUT])
        {
            pwzTotpCode = _rgFieldStrings[SFI_TOTP_INPUT];
        }

        // Complete TOTP setup
        hr = CompleteTOTPSetup(pwzTotpCode);

        OutputDebugStringW(L"[2FA-DEBUG] TOTP setup completion attempted\n");
    }

    return hr;
}

//
// ICredentialProviderCredential::ReportResult
//
// LogonUI reports what Windows (LSA) made of the credential GetSerialization
// returned. After a failure the tile goes back to the password step: the
// second factor was for a sign-in that did not happen, and the user has to be
// able to enter the password again (a new one after "password expired").
//
HRESULT CustomCredential::ReportResult(NTSTATUS ntsStatus,
    NTSTATUS ntsSubstatus,
    _Outptr_result_maybenull_ PWSTR* ppwszOptionalStatusText,
    _Out_ CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon)
{
    // No text of our own: LogonUI shows Windows' message for the status.
    *ppwszOptionalStatusText = nullptr;
    *pcpsiOptionalStatusIcon = CPSI_NONE;

    if (ntsStatus != STATUS_SUCCESS)
    {
        WCHAR szStatus[64];
        swprintf_s(szStatus, L"0x%08X, substatus 0x%08X", static_cast<unsigned int>(ntsStatus), static_cast<unsigned int>(ntsSubstatus));
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", false,
            std::wstring(L"Windows refused the sign-in: status ") + szStatus);

        ResetToPasswordStep(true);
    }

    return S_OK;
}

// ICredentialProviderCredential2
HRESULT CustomCredential::GetUserSid(_Outptr_result_nullonfailure_ PWSTR* ppszSid)
{
    *ppszSid = nullptr;
    HRESULT hr = E_UNEXPECTED;
    if (_pszUserSid != nullptr)
    {
        hr = SHStrDupW(_pszUserSid, ppszSid);
    }
    else if (_fOtherUser)
    {
        // S_FALSE with no SID puts the credential on the "Other user" tile.
        hr = S_FALSE;
    }

    return hr;
}

// Reads the code of an OATH credential from the connected YubiKey; empty if
// the key gave none. This may block waiting for a touch.
//
// A YubiKey has no clock. For the server it gets the server's time (see
// ServerClock.h). fOffline: this machine checks the code itself
// (LocalSecretManager, against the PC's clock), so the key gets the PC's time:
// a PC with a wrong clock still agrees with itself. Offline is for time-based
// credentials only; a counter-based one is not asked, its counter would run
// ahead of the server's.
static std::string ReadYubiKeyCode(const std::string& credentialName, bool fOffline)
{
    YubiKeyOATH::YubiKeyInterface yubikey;
    if (!yubikey.Initialize() || !yubikey.IsYubiKeyPresent() || !yubikey.Connect())
    {
        return std::string();
    }
    if (fOffline)
    {
        return yubikey.CalculateTOTPWithTime(credentialName, time(nullptr));
    }
    std::string otpCode = yubikey.CalculateTOTP(credentialName);
    if (otpCode.empty())
    {
        otpCode = yubikey.CalculateHOTP(credentialName);
    }
    return otpCode;
}

// Thread data structure for background YubiKey operation
struct YubiKeyThreadData {
    CustomCredential* pThis;
    std::string credentialName;
    bool offline; // see ReadYubiKeyCode
};

// Background thread function to generate YubiKey OATH code
DWORD WINAPI YubiKeyOATHThread(LPVOID lpParam)
{
    YubiKeyThreadData* pData = (YubiKeyThreadData*)lpParam;
    CustomCredential* pThis = pData->pThis;

    OutputDebugStringW(L"[2FA-DEBUG] YubiKey thread started\n");

    // This may block waiting for touch
    std::string otpCode = ReadYubiKeyCode(pData->credentialName, pData->offline);
    bool success = !otpCode.empty();

    // Store result in credential object (thread-safe)
    EnterCriticalSection(&pThis->_csThreadData);
    if (success) {
        // Convert to wstring
        int len = MultiByteToWideChar(CP_UTF8, 0, otpCode.c_str(), -1, NULL, 0);
        pThis->_threadOtpCode.resize(len);
        MultiByteToWideChar(CP_UTF8, 0, otpCode.c_str(), -1, &pThis->_threadOtpCode[0], len);
        if (pThis->_threadOtpCode.back() == L'\0') pThis->_threadOtpCode.pop_back();
    }
    pThis->_threadSuccess = success;
    pThis->_fThreadCodeOffline = pData->offline;
    pThis->_threadComplete = true;
    LeaveCriticalSection(&pThis->_csThreadData);

    OutputDebugStringW(success ? L"[2FA-DEBUG] YubiKey thread completed successfully\n" : L"[2FA-DEBUG] YubiKey thread failed\n");

    delete pData;
    return 0;
}

// ICredentialProviderCredentialWithFieldOptions
HRESULT CustomCredential::GetFieldOptions(DWORD dwFieldID,
    _Out_ CREDENTIAL_PROVIDER_CREDENTIAL_FIELD_OPTIONS* pcpcfo)
{
    *pcpcfo = CPCFO_NONE;

    if (dwFieldID == SFI_PASSWORD)
    {
        *pcpcfo = CPCFO_ENABLE_PASSWORD_REVEAL;
    }

    return S_OK;
}

// Step 1 of a sign-in: asks Windows whether the password is right, so that
// nobody without it reaches the second factor (and its lockout on the server).
// On refusal, error is the message for the user. Never logs the password.
//
// One interactive logon with LSA (LogonPackedCredential), with the password
// logon that GetSerialization packs for local users and "Other user" tiles.
// LSA decrypts a CredProtect-ed password from a Remote Desktop client itself.
// Interactive like LogonUser(LOGON32_LOGON_INTERACTIVE), and not a network
// logon (LOGON32_LOGON_NETWORK), because a network logon
// - has no cached credentials: domain users could not sign in without a
//   domain controller in reach,
// - is refused to accounts under "Deny access to this computer from the
//   network" (local accounts, with the Microsoft security baselines).
// A wrong password counts once towards the account lockout threshold, as on
// the Windows password tile: Winlogon gets the credential only after this
// check passed, and nothing here tries a second logon type or name.
//
// LSA returns these only after the password matched. The password step is
// done, and Windows answers them itself after the second factor:
// - STATUS_PASSWORD_EXPIRED, STATUS_PASSWORD_MUST_CHANGE: Winlogon has to get
//   the credential so that Windows shows its change-password screen.
// - STATUS_LOGON_TYPE_NOT_GRANTED: no "Allow log on locally", which a Remote
//   Desktop sign-in does not need.
BOOL CustomCredential::ValidatePassword(PCWSTR pwzPassword, std::wstring& error)
{
    OutputDebugStringW(L"[2FA-DEBUG] ValidatePassword called\n");
    ApplicationLogger::GetInstance().LogDebug(L"Password validation started", L"CustomCredential");
    CredentialUtilityManager& attempts = CredentialUtilityManager::GetInstance();
    const std::wstring who = _pszQualifiedUserName ? _pszQualifiedUserName : L"";
    error.clear();

    if (!pwzPassword || wcslen(pwzPassword) == 0)
    {
        OutputDebugStringW(L"[2FA-DEBUG] Empty password provided\n");
        ApplicationLogger::GetInstance().LogWarning(L"Empty password provided", L"CustomCredential");
        error = L"Enter your password.";
        return FALSE;
    }

    // The account as the sign-in will use it. "Other user" and Remote Desktop
    // tiles have it in _logonDomain/_logonUsername (a UPN has no domain). The
    // other tiles have DOMAIN\name: MACHINE\name, CORP\name, MicrosoftAccount\email.
    std::wstring domain = _logonDomain;
    std::wstring username = _logonUsername;
    if (username.empty())
    {
        const size_t slash = who.find(L'\\');
        domain = slash == std::wstring::npos ? L"" : who.substr(0, slash);
        username = slash == std::wstring::npos ? who : who.substr(slash + 1);
    }
    if (username.empty())
    {
        OutputDebugStringW(L"[2FA-DEBUG] No user name available for password validation\n");
        attempts.LogAuthenticationAttempt(who, false, L"No account name to check the password with");
        error = L"Windows did not say which account this is. Choose the account again.";
        return FALSE;
    }

    // Pack the logon as for CPUS_LOGON, also at unlock: an unlock message
    // belongs to the session that Winlogon unlocks.
    CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION cpcs = {};
    PWSTR pwzProtectedPassword = nullptr;
    HRESULT hr = ProtectIfNecessaryAndCopyPassword(pwzPassword, CPUS_LOGON, &pwzProtectedPassword);
    if (SUCCEEDED(hr))
    {
        KERB_INTERACTIVE_UNLOCK_LOGON kiul;
        hr = KerbInteractiveUnlockLogonInit(&domain[0], &username[0], pwzProtectedPassword, CPUS_LOGON, &kiul);
        if (SUCCEEDED(hr))
        {
            hr = KerbInteractiveUnlockLogonPack(kiul, &cpcs.rgbSerialization, &cpcs.cbSerialization);
        }
        if (SUCCEEDED(hr))
        {
            hr = RetrieveNegotiateAuthPackage(&cpcs.ulAuthenticationPackage);
        }
    }

    NTSTATUS status = STATUS_UNSUCCESSFUL;
    NTSTATUS subStatus = STATUS_SUCCESS;
    if (SUCCEEDED(hr))
    {
        status = LogonPackedCredential(cpcs, &subStatus);
        if (status == STATUS_ACCOUNT_RESTRICTION && subStatus != STATUS_SUCCESS)
        {
            status = subStatus; // the restriction itself, as LogonUser reports it
        }
    }

    if (cpcs.rgbSerialization)
    {
        SecureZeroMemory(cpcs.rgbSerialization, cpcs.cbSerialization);
        CoTaskMemFree(cpcs.rgbSerialization);
    }
    if (pwzProtectedPassword)
    {
        SecureZeroMemory(pwzProtectedPassword, wcslen(pwzProtectedPassword) * sizeof(*pwzProtectedPassword));
        CoTaskMemFree(pwzProtectedPassword);
    }

    if (FAILED(hr))
    {
        WCHAR szError[64];
        swprintf_s(szError, L"Windows could not check the password (error 0x%08X).", static_cast<unsigned int>(hr));
        error = szError;
        attempts.LogAuthenticationAttempt(who, false, std::wstring(L"Could not pack the credential for the password check: ") + szError);
        return FALSE;
    }

    WCHAR szStatus[32];
    swprintf_s(szStatus, L" (status 0x%08X)", static_cast<unsigned int>(status));

    switch (status)
    {
    case STATUS_SUCCESS:
        attempts.LogAuthenticationAttempt(who, true, L"Windows accepted the password");
        return TRUE;

    case STATUS_PASSWORD_EXPIRED:
    case STATUS_PASSWORD_MUST_CHANGE:
    case STATUS_LOGON_TYPE_NOT_GRANTED:
        attempts.LogAuthenticationAttempt(who, true, L"Windows accepted the password; the sign-in itself will answer: " +
            WindowsErrorMessage(LsaNtStatusToWinError(status)) + szStatus);
        return TRUE;

    default:
        // Wrong password, account locked out or disabled, no domain controller
        // and no cached credentials, ...: the sign-in would fail the same way.
        error = WindowsErrorMessage(LsaNtStatusToWinError(status));
        attempts.LogAuthenticationAttempt(who, false, L"Windows refused the password: " + error + szStatus);
        return FALSE;
    }
}

// Windows' verdict on the password of the current submit, asked once.
// Connect() asks first (LogonUI calls it before GetSerialization() and shows
// its status message), so that a YubiKey touch is only asked for with the
// right password. GetSerialization() takes that verdict, or asks itself when
// LogonUI did not call Connect(). Either way one submit is one logon attempt.
// The verdict is dropped when Connect() starts the next submit, when the user
// name or password field changes, and by ResetToPasswordStep().
bool CustomCredential::CheckPassword()
{
    if (!_fPasswordChecked)
    {
        _fPasswordAccepted = ValidatePassword(GetPassword(), _passwordError) != FALSE;
        _fPasswordChecked = true;
    }
    return _fPasswordAccepted;
}

// GetSerialization: Windows refused the password. Shows Windows' message and
// asks for the password again.
HRESULT CustomCredential::ReportPasswordRefused(CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* pcpgsr,
                                                PWSTR* ppwszOptionalStatusText,
                                                CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon)
{
    OutputDebugStringW(L"[2FA-DEBUG] Password validation failed\n");

    *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
    *pcpsiOptionalStatusIcon = CPSI_ERROR;
    HRESULT hr = SHStrDupW(_passwordError.c_str(), ppwszOptionalStatusText);

    ResetToPasswordStep(true);
    return hr;
}

// Back to the password step, as after Initialize(): empty password and code,
// password field shown, and the next submit starts with the password check.
//
// fForgetRemotePassword: Windows refused the sign-in, so a password that a
// Remote Desktop client sent is of no use any more. The tile shows its
// password field instead. Deselecting the tile keeps that password.
void CustomCredential::ResetToPasswordStep(bool fForgetRemotePassword)
{
    OutputDebugStringW(L"[2FA-DEBUG] ResetToPasswordStep called\n");

    _fPasswordValidated = false;
    _ullCodeAccepted = 0;
    _fOtpStep = false;
    _fPasswordChecked = false;
    _fPasswordAccepted = false;
    _fYubiKeyWaitCancelled = false;

    for (DWORD dwFieldID : { SFI_PASSWORD, SFI_TECHNICIAN, SFI_OTP_CODE })
    {
        if (_rgFieldStrings[dwFieldID])
        {
            SecureZeroMemory(_rgFieldStrings[dwFieldID], wcslen(_rgFieldStrings[dwFieldID]) * sizeof(*_rgFieldStrings[dwFieldID]));
        }
    }

    // Remote Desktop tile: from now on like an "Other user" tile with a fixed user name
    bool fPasswordFieldAdded = false;
    if (fForgetRemotePassword && !_remotePassword.empty())
    {
        SecureZeroMemory(&_remotePassword[0], _remotePassword.size() * sizeof(wchar_t));
        _remotePassword.clear();
        _rgFieldStatePairs[SFI_PASSWORD] = { CPFS_DISPLAY_IN_SELECTED_TILE, CPFIS_FOCUSED };
        fPasswordFieldAdded = true;
    }

    if (_pCredProvCredentialEvents)
    {
        _pCredProvCredentialEvents->BeginFieldUpdates();

        // Undo SwitchToOtpStep / SwitchToSmartOtpStep / OpenCodeWindow
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_SUBMIT_BUTTON, CPFS_DISPLAY_IN_SELECTED_TILE);
        _pCredProvCredentialEvents->SetFieldString(CREDENTIAL_INTERFACE_CAST, SFI_OTP_CODE, L"");
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_OTP_CODE, CPFS_HIDDEN);
        _pCredProvCredentialEvents->SetFieldString(CREDENTIAL_INTERFACE_CAST, SFI_TECHNICIAN, L"");
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_TECHNICIAN, CPFS_HIDDEN);
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_SETUP_INSTRUCTION, CPFS_HIDDEN);
        if (_fUserNameFromField)
        {
            _pCredProvCredentialEvents->SetFieldInteractiveState(CREDENTIAL_INTERFACE_CAST, SFI_USERNAME, CPFIS_NONE);
        }

        _pCredProvCredentialEvents->SetFieldString(CREDENTIAL_INTERFACE_CAST, SFI_PASSWORD, L"");
        if (_remotePassword.empty())
        {
            _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_PASSWORD, CPFS_DISPLAY_IN_SELECTED_TILE);
            _pCredProvCredentialEvents->SetFieldInteractiveState(CREDENTIAL_INTERFACE_CAST, SFI_PASSWORD, CPFIS_FOCUSED);
            if (fPasswordFieldAdded)
            {
                // The submit button was next to the user name (see GetSubmitButtonValue)
                _pCredProvCredentialEvents->SetFieldSubmitButton(CREDENTIAL_INTERFACE_CAST, SFI_SUBMIT_BUTTON, SFI_PASSWORD);
            }
        }

        _pCredProvCredentialEvents->EndFieldUpdates();
    }
}

// Switch from password step to OTP step
HRESULT CustomCredential::SwitchToOtpStep()
{
    OutputDebugStringW(L"[2FA-DEBUG] SwitchToOtpStep called\n");

    HRESULT hr = S_OK;

    if (_pCredProvCredentialEvents)
    {
        _pCredProvCredentialEvents->BeginFieldUpdates();

        // Hide password field and show OTP field
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_PASSWORD, CPFS_HIDDEN);
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_OTP_CODE, CPFS_DISPLAY_IN_SELECTED_TILE);

        // Clear the OTP field and set focus
        _pCredProvCredentialEvents->SetFieldString(CREDENTIAL_INTERFACE_CAST, SFI_OTP_CODE, L"");
        _pCredProvCredentialEvents->SetFieldInteractiveState(CREDENTIAL_INTERFACE_CAST, SFI_OTP_CODE, CPFIS_FOCUSED);

        // "Other user" tile: the code is for this account now
        if (_fUserNameFromField)
        {
            _pCredProvCredentialEvents->SetFieldInteractiveState(CREDENTIAL_INTERFACE_CAST, SFI_USERNAME, CPFIS_READONLY);
        }

        _pCredProvCredentialEvents->EndFieldUpdates();

        _fOtpStep = true;
        OutputDebugStringW(L"[2FA-DEBUG] Successfully switched to OTP step\n");
    }
    else
    {
        OutputDebugStringW(L"[2FA-DEBUG] No credential events interface available\n");
    }

    return hr;
}

HRESULT CustomCredential::SwitchToSmartOtpStep()
{
    OutputDebugStringW(L"[2FA-DEBUG] SwitchToSmartOtpStep called\n");

    HRESULT hr = S_OK;

    if (_pCredProvCredentialEvents)
    {
        _pCredProvCredentialEvents->BeginFieldUpdates();

        // Hide password field and show OTP field
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_PASSWORD, CPFS_HIDDEN);
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_OTP_CODE, CPFS_DISPLAY_IN_SELECTED_TILE);

        // Always hide the Generate Code button (YubiKey OATH methods now auto-validate)
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_GENERATE_CODE_BUTTON, CPFS_HIDDEN);

        // Clear the OTP field and set focus
        _pCredProvCredentialEvents->SetFieldString(CREDENTIAL_INTERFACE_CAST, SFI_OTP_CODE, L"");
        _pCredProvCredentialEvents->SetFieldInteractiveState(CREDENTIAL_INTERFACE_CAST, SFI_OTP_CODE, CPFIS_FOCUSED);

        // Set appropriate instruction text based on method type
        std::wstring instructionText = L"Enter your authentication code";
        if (_smartLoginFlow.primary_method_type == L"yubikey_otp") {
            instructionText = L"Press your YubiKey button to auto-type the code";
        }
        if (_smartLoginFlow.seamless_auth) {
            // The client reads the key itself; this step is shown when it could not
            instructionText = L"Connect your YubiKey and press Enter. If you have another second factor, enter its code instead.";
        }
        if (_fOfflineYubiKey) {
            // This machine holds the secret of the YubiKey only
            instructionText = L"The DoubleCheck server cannot be reached. Connect your YubiKey and press Enter, or enter a recovery code from your administrator.";
        }

        if (_smartLoginFlow.microsoft_mfa && !_smartLoginFlow.has_2fa_methods) {
            // Only the window can wait for the phone (OpenCodeWindow)
            instructionText = L"Microsoft MFA cannot be shown on this PC right now. Restart the PC, or enter a recovery code from your administrator.";
        }

        // LAPS-managed account: the account is shared, so the person signing in
        // names themselves and enters a code of their own second factor.
        if (_smartLoginFlow.technician_required) {
            instructionText = L"This account is managed by LAPS. Enter your own user name and a code from your own second factor.";
            _pCredProvCredentialEvents->SetFieldString(CREDENTIAL_INTERFACE_CAST, SFI_TECHNICIAN, L"");
            _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_TECHNICIAN, CPFS_DISPLAY_IN_SELECTED_TILE);
            _pCredProvCredentialEvents->SetFieldInteractiveState(CREDENTIAL_INTERFACE_CAST, SFI_TECHNICIAN, CPFIS_FOCUSED);
            _pCredProvCredentialEvents->SetFieldInteractiveState(CREDENTIAL_INTERFACE_CAST, SFI_OTP_CODE, CPFIS_NONE);
        }

        // Update instruction field if it exists
        if (SFI_SETUP_INSTRUCTION < SFI_NUM_FIELDS) {
            _pCredProvCredentialEvents->SetFieldString(CREDENTIAL_INTERFACE_CAST, SFI_SETUP_INSTRUCTION, instructionText.c_str());
            _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_SETUP_INSTRUCTION, CPFS_DISPLAY_IN_SELECTED_TILE);
        }

        // "Other user" tile: the code is for this account now
        if (_fUserNameFromField) {
            _pCredProvCredentialEvents->SetFieldInteractiveState(CREDENTIAL_INTERFACE_CAST, SFI_USERNAME, CPFIS_READONLY);
        }

        _pCredProvCredentialEvents->EndFieldUpdates();

        _fOtpStep = true;
        OutputDebugStringW(L"[2FA-DEBUG] Successfully switched to smart OTP step\n");
    }
    else
    {
        OutputDebugStringW(L"[2FA-DEBUG] No credential events interface available\n");
    }

    return hr;
}

// Whether a YubiKey is connected (its smart card reader is there).
static bool IsYubiKeyConnected()
{
    YubiKeyOATH::YubiKeyInterface yubikey;
    return yubikey.Initialize() && yubikey.IsYubiKeyPresent();
}

// Asks for the second factor in a window over the tile (see CodePrompt.h), in
// the place of the password field: for the YubiKey that the client reads, the
// 6-digit code or the recovery code. The window stays until the user is done;
// this returns at once, and the sign-in is not finished. False if there is no
// window: the caller asks on the tile.
//
// The code is checked while the window is open. LogonUI hears of an accepted
// code only: it submits the tile again (CustomProvider::SubmitCredential), and
// GetSerialization() takes the accepted code (TakeAcceptedCode).
bool CustomCredential::OpenCodeWindow(bool fYubiKey)
{
    _ullCodeAccepted = 0;
    if (_fCodeWindowFailed || !_pCredProvCredentialEvents || !_pProvider)
    {
        _fCodeWindowFailed = true; // for good: Connect() asks for the YubiKey from now on
        return false;
    }

    CodePrompt::Request request;
    // Not for an account whose only second factor is Microsoft's MFA
    const bool fMicrosoft = _smartLoginFlow.success && _smartLoginFlow.microsoft_mfa && !_smartLoginFlow.technician_required;
    if (!fMicrosoft || _smartLoginFlow.has_2fa_methods)
    {
        request.checkCode = [this](const std::wstring& code, std::wstring& error)
        {
            if (_fPasswordValidated && ValidateOtpCode(code.c_str()))
            {
                return true;
            }
            error = L"Invalid verification code";
            return false;
        };
    }
    if (fMicrosoft)
    {
        request.microsoft.start = [this]()
        {
            _microsoftTransaction.clear();
            return AskMicrosoftMfa(std::wstring());
        };
        request.microsoft.next = [this](const std::wstring& code) { return AskMicrosoftMfa(code); };
    }
    request.checkRecovery = [this](const std::wstring& code, std::wstring& error)
    {
        if (_fPasswordValidated && SignInWithRecoveryCode(code))
        {
            return true;
        }
        error = L"This code is not valid for this PC, or it was used already";
        return false;
    };
    if (fYubiKey)
    {
        request.key = [this]()
        {
            // For every try: the server can be lost or come back in between
            const bool fOffline = _fWindowKeyOffline = _fOfflineYubiKey;
            const std::string credentialName = WideStringToString(Account().OathCredentialName());
            CodePrompt::KeyReader reader;
            reader.touch = fOffline ? _fOfflineYubiKeyTouch : _smartLoginFlow.touch_policy == L"ALWAYS";
            reader.isConnected = IsYubiKeyConnected;
            reader.read = [credentialName, fOffline]()
            {
                const std::string code = ReadYubiKeyCode(credentialName, fOffline);
                return std::wstring(code.begin(), code.end()); // digits
            };
            return reader;
        };
        request.checkKey = [this](const std::wstring& code, std::wstring& error)
        {
            return _fPasswordValidated && CheckYubiKeyCode(code, _fWindowKeyOffline, error);
        };
    }

    // The password field is the second one where the tile has a user name
    const bool fUserNameShown = _rgFieldStatePairs[SFI_USERNAME].cpfs != CPFS_HIDDEN;
    if (!CodePrompt::Open(this, _hwndParent, fUserNameShown ? 1 : 0, std::move(request),
                          [this](CodePrompt::Result result) { CodeWindowFinished(result); }))
    {
        _fCodeWindowFailed = true;
        return false;
    }

    _pCredProvCredentialEvents->BeginFieldUpdates();
    _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_PASSWORD, CPFS_HIDDEN);
    _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_SUBMIT_BUTTON, CPFS_HIDDEN);
    if (_fUserNameFromField)
    {
        _pCredProvCredentialEvents->SetFieldInteractiveState(CREDENTIAL_INTERFACE_CAST, SFI_USERNAME, CPFIS_READONLY);
    }
    _pCredProvCredentialEvents->EndFieldUpdates();
    return true;
}

// Starts the sign-in with Microsoft's MFA, or continues it once the server has
// given it a number. Only the server's "accepted" is a second factor.
CodePrompt::MicrosoftState CustomCredential::AskMicrosoftMfa(const std::wstring& code)
{
    using Step = CodePrompt::MicrosoftState::Step;
    CodePrompt::MicrosoftState state;
    if (!_fPasswordValidated)
    {
        return state;
    }
    NetworkService& network = NetworkService::GetInstance();
    const MicrosoftMfaResponse response = _microsoftTransaction.empty() ? network.StartMicrosoftMfa(Account())
                                                                         : network.ContinueMicrosoftMfa(_microsoftTransaction, code);
    if (_microsoftTransaction.empty())
    {
        _microsoftTransaction = response.transaction_id;
    }
    if (response.status == L"waiting" && !_microsoftTransaction.empty())
    {
        state.step = Step::Waiting;
        state.qr = response.qr;
        return state;
    }
    if (response.status == L"code" && !_microsoftTransaction.empty())
    {
        state.step = Step::Code;
        state.error = response.message;
        return state;
    }

    const std::wstring who = _pszQualifiedUserName ? _pszQualifiedUserName : L"";
    if (response.status == L"accepted" && response.error.empty())
    {
        RecordSecondFactor();
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, true, L"Microsoft MFA accepted by the server");
        state.step = Step::Accepted;
        return state;
    }
    _microsoftTransaction.clear();
    state.error = !response.message.empty() ? response.message
                : response.reached_server   ? L"Microsoft MFA is not available right now. Try again."
                                            : L"The DoubleCheck server cannot be reached. Microsoft MFA needs it.";
    CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, false,
        L"Microsoft MFA failed - " + (response.error.empty() ? state.error : response.error));
    return state;
}

void CustomCredential::CodeWindowFinished(CodePrompt::Result result)
{
    // LogonUI may drop this tile while it handles one of the calls below
    AddRef();

    if (!_fPasswordValidated || result == CodePrompt::Result::Cancelled)
    {
        ResetToPasswordStep(false);
    }
    else
    {
        _ullCodeAccepted = GetTickCount64();
        if (!_pProvider || FAILED(_pProvider->SubmitCredential(this)))
        {
            ApplicationLogger::GetInstance().LogError(L"LogonUI could not be told to continue the sign-in", L"CustomCredential");
            ResetToPasswordStep(false);
        }
    }

    Release();
}

// Whether the boxes have accepted a code, and LogonUI is about to submit the
// tile for it. That takes LogonUI a moment only: a code from earlier is void.
bool CustomCredential::HasAcceptedCode() const
{
    return _fPasswordValidated && _ullCodeAccepted != 0 && GetTickCount64() - _ullCodeAccepted < 10000;
}

// The same for GetSerialization(), once per accepted code.
bool CustomCredential::TakeAcceptedCode()
{
    const bool fAccepted = HasAcceptedCode();
    _ullCodeAccepted = 0;
    return fAccepted;
}

// Whether the user typed a code in the code step.
bool CustomCredential::HasTypedCode() const
{
    return _fOtpStep && _rgFieldStrings[SFI_OTP_CODE] && _rgFieldStrings[SFI_OTP_CODE][0] != L'\0';
}

// Whether it has the form of the machine's recovery code (see RecoveryCode.h).
bool CustomCredential::HasTypedRecoveryCode() const
{
    return HasTypedCode() && RecoveryCode::LooksLike(_rgFieldStrings[SFI_OTP_CODE]);
}

// Checks a typed recovery code, on this machine and whatever the server says
// about the account: an administrator gave it out for this sign-in. Call it
// only after Windows accepted the password.
bool CustomCredential::SignInWithRecoveryCode(const std::wstring& code)
{
    const std::wstring who = _pszQualifiedUserName ? _pszQualifiedUserName : L"";
    const RecoveryCode::Result result = RecoveryCode::Check(code, Account());
    if (result == RecoveryCode::Result::Refused)
    {
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, false, L"Recovery code refused");
        ApplicationLogger::GetInstance().LogWarning(L"A recovery code was refused: wrong, used already, or this machine has none", L"CustomCredential");
        return false;
    }

    RecordSecondFactor();
    CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, true, result == RecoveryCode::Result::Accepted
        ? L"Recovery code accepted" : L"Recovery code accepted again, for the session it started");
    ApplicationLogger::GetInstance().LogWarning(L"Sign-in with the machine's recovery code", L"CustomCredential");

    // Report it and get a new code now, if the server answered the status
    // check of this submit (Is2FARequiredForUser); else the next sign-in screen
    // that reaches the server does. The sign-in does not wait for a server
    // that is not there.
    if (result == RecoveryCode::Result::Accepted && NetworkService::GetInstance().ServerAnswered())
    {
        NetworkService::GetInstance().SyncRecoveryCode();
    }
    return true;
}

// Seamless sign-in needs the YubiKey. While it is not connected, asks for it
// and waits like Windows waits for a smart card: until the key is there, the
// user cancels, or two minutes have passed. Returns whether the key is there.
bool CustomCredential::WaitForYubiKey(IQueryContinueWithStatus* pqcws)
{
    if (IsYubiKeyConnected())
    {
        return true;
    }

    ApplicationLogger::GetInstance().LogInfo(L"YubiKey not connected - waiting for it", L"CustomCredential");
    pqcws->SetStatusMessage(L"Connect your YubiKey to sign in.");

    const ULONGLONG deadline = GetTickCount64() + 2 * 60 * 1000;
    while (GetTickCount64() < deadline)
    {
        if (pqcws->QueryContinue() != S_OK)
        {
            ApplicationLogger::GetInstance().LogInfo(L"Waiting for the YubiKey was cancelled", L"CustomCredential");
            return false;
        }
        Sleep(250);
        if (IsYubiKeyConnected())
        {
            pqcws->SetStatusMessage(L"Reading your YubiKey...");
            return true;
        }
    }

    ApplicationLogger::GetInstance().LogInfo(L"No YubiKey was connected within two minutes", L"CustomCredential");
    return false;
}

// The YubiKey could not be used for this sign-in. Shows the code step, where
// the user connects the key and submits again, or types a code of another
// second factor (GetSerialization checks a typed code with ValidateOtpCode).
// pszStatus is shown as a message first; without it, the text on the tile
// says what to do. The sign-in is not finished: the result is never S_OK.
HRESULT CustomCredential::AskForCodeInstead(PCWSTR pszStatus,
                                            CREDENTIAL_PROVIDER_STATUS_ICON icon,
                                            CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* pcpgsr,
                                            PWSTR* ppwszOptionalStatusText,
                                            CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon)
{
    *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;

    HRESULT hr = SwitchToSmartOtpStep();
    if (SUCCEEDED(hr) && pszStatus)
    {
        hr = SHStrDupW(pszStatus, ppwszOptionalStatusText);
        *pcpsiOptionalStatusIcon = icon;
    }
    return SUCCEEDED(hr) ? S_FALSE : hr;
}

// After a status check: whether the server cannot be reached and this machine
// can check the code of the account's YubiKey itself. That takes the offline
// secret, which a sign-in with the key left here while the policy allowed it
// (VerifyCodeWithServer), and the server's last word that the account signs in
// with a time-based YubiKey (SecondFactorSession.h). Connect() and
// GetSerialization() read the key then as they do for the server.
void CustomCredential::UpdateOfflineYubiKey(const UserStatusResponse& status)
{
    _fOfflineYubiKey = false;
    if (status.reached_server)
    {
        return;
    }

    const AccountIdentity& account = Account();
    SecondFactorSession::PrimaryMethod primary;
    if (account.laps_managed || !SecondFactorSession::CachedPrimaryMethod(account.sid, primary) || primary.type != L"yubikey_totp")
    {
        return;
    }

    LocalSecretManager secretStore;
    if (!secretStore.HasSecret(LocalSecretManager::UserKey(WideStringToString(account.username), WideStringToString(account.domain))))
    {
        return;
    }

    _fOfflineYubiKey = true;
    _fOfflineYubiKeyTouch = primary.touch_policy == L"ALWAYS";
    ApplicationLogger::GetInstance().LogInfo(L"Server unreachable - the YubiKey's code is checked on this machine", L"CustomCredential");
}

// The code of the account's YubiKey for this submit: the one Connect() read
// after the touch, or read here when the key needs no touch. fOffline: for
// the PC's time (see ReadYubiKeyCode).
//
// S_OK with the code. Without one, the code step is shown and the sign-in is
// not finished (see AskForCodeInstead).
HRESULT CustomCredential::ReadYubiKeyForSubmit(bool fTouch, bool fOffline, std::wstring& otpCode,
                                               CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* pcpgsr,
                                               PWSTR* ppwszOptionalStatusText,
                                               CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon)
{
    const std::wstring who = _pszQualifiedUserName ? _pszQualifiedUserName : L"";
    const AccountIdentity& account = Account();

    // The code step offers the key again, with its wait (see Connect)
    _fYubiKeyWaitCancelled = false;

    otpCode.clear();
    bool fOtherClock = false;
    if (fTouch)
    {
        // Connect() asked for the touch and read the code. A code is used once.
        EnterCriticalSection(&_csThreadData);
        if (_threadSuccess)
        {
            // The server was lost or came back between Connect() and now: the
            // code is for the other clock
            fOtherClock = _fThreadCodeOffline != fOffline;
            if (!fOtherClock)
            {
                otpCode = _threadOtpCode;
            }
        }
        _threadComplete = false;
        _threadSuccess = false;
        _threadOtpCode.clear();
        LeaveCriticalSection(&_csThreadData);
    }
    else
    {
        // No touch needed: read the code here. The YubiKey OATH credential is
        // named username@domain (see AccountIdentity.h).
        const std::string otpCodeNarrow = ReadYubiKeyCode(WideStringToString(account.OathCredentialName()), fOffline);
        otpCode.assign(otpCodeNarrow.begin(), otpCodeNarrow.end()); // digits
    }

    if (!otpCode.empty())
    {
        return S_OK;
    }

    if (fOtherClock)
    {
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, false, L"The connection to the server changed while the YubiKey was read");
        return AskForCodeInstead(L"The connection to the DoubleCheck server changed. Press Enter and touch your YubiKey again.",
            CPSI_WARNING, pcpgsr, ppwszOptionalStatusText, pcpsiOptionalStatusIcon);
    }

    if (!IsYubiKeyConnected())
    {
        // The user cancelled waiting for the key, or pulled it out
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, false, L"YubiKey not connected");
        return AskForCodeInstead(nullptr, CPSI_NONE, pcpgsr, ppwszOptionalStatusText, pcpsiOptionalStatusIcon);
    }

    CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, false, L"The YubiKey gave no code");
    ApplicationLogger::GetInstance().LogWarning(L"The YubiKey gave no code for " + account.OathCredentialName(), L"CustomCredential");
    std::wstring status = fTouch ? L"The YubiKey gave no code. Touch it when it blinks. " : L"The YubiKey gave no code. ";
    status += fOffline ? L"If this is not the key registered for your account, use that one."
                       : L"If this is not the key registered for your account, use that one or enter a code from another second factor.";
    return AskForCodeInstead(status.c_str(), CPSI_WARNING, pcpgsr, ppwszOptionalStatusText, pcpsiOptionalStatusIcon);
}

// Checks the code that the client read from the user's YubiKey: with the
// server, or while that cannot be reached against the offline secret (see
// UpdateOfflineYubiKey), at the PC's time. True only when it was accepted; else
// status says why not.
bool CustomCredential::CheckYubiKeyCode(const std::wstring& otpCode, bool fOffline, std::wstring& status)
{
    const std::wstring who = _pszQualifiedUserName ? _pszQualifiedUserName : L"";

    if (fOffline)
    {
        const AccountIdentity& account = Account();
        LocalSecretManager secretStore;
        const std::string userKey = LocalSecretManager::UserKey(WideStringToString(account.username), WideStringToString(account.domain));
        const bool fHadSecret = secretStore.HasSecret(userKey);
        if (secretStore.ValidateWithLocalSecret(userKey, WideStringToString(otpCode)))
        {
            CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, true, L"Offline sign-in with the YubiKey accepted");
            RecordSecondFactor();
            return true;
        }

        const std::string error = secretStore.GetLastError();
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, false,
            L"Offline sign-in with the YubiKey rejected: " + std::wstring(error.begin(), error.end()));

        if (!fHadSecret)
        {
            // Expired since the status check
            _fOfflineYubiKey = false;
            status = L"Offline sign-in has expired on this PC. Connect to the network to sign in.";
            return false;
        }
        // A code works once, so a second sign-in within the same 30 seconds is refused too
        status = L"The code from your YubiKey was not accepted. Wait half a minute and press Enter to try again. "
                 L"If this is not the key registered for your account, use that one.";
        return false;
    }

    // The key is the primary second factor: its secret is the one for offline sign-in
    AuthResponse response;
    VerifyCodeWithServer(otpCode, _smartLoginFlow.primary_method_type, true, response);
    if (response.success)
    {
        OutputDebugStringW(L"[2FA-DEBUG] Seamless YubiKey authentication successful\n");
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, true, L"Seamless YubiKey authentication successful");
        return true;
    }

    // The server refused the code or did not answer: no sign-in without a second factor
    const std::wstring reason = !response.reached_server ? L"the server cannot be reached"
        : response.error.empty() ? response.message : response.error + L": " + response.message;
    CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, false, L"Seamless YubiKey authentication failed - " + reason);
    ApplicationLogger::GetInstance().LogWarning(L"The YubiKey's code was not accepted: " + reason, L"CustomCredential");

    if (!response.reached_server)
    {
        // The next submit checks the key's code on this machine, if it can
        UpdateOfflineYubiKey(UserStatusResponse());
        status = _fOfflineYubiKey ? L"The DoubleCheck server cannot be reached. Press Enter to sign in with your YubiKey without it."
                                  : L"The DoubleCheck server cannot be reached. Enter a code from your second factor, or a recovery code from your administrator.";
    }
    else if (response.error == L"INVALID_CODE" || response.message.empty())
    {
        status = L"The code from your YubiKey was not accepted. If this is not the key registered for your account, "
                 L"use that one or enter a code from another second factor.";
    }
    else
    {
        status = response.message;
    }
    return false;
}

// Signs in with a code that the client reads from the user's YubiKey.
//
// S_OK only when the server accepted the code. In every other case the
// sign-in is not finished (see AskForCodeInstead): GetSerialization must
// return without a credential, or the user would be signed in without a
// second factor.
HRESULT CustomCredential::PerformSeamlessYubiKeyAuth(CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* pcpgsr,
                                                     PWSTR* ppwszOptionalStatusText,
                                                     CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon)
{
    OutputDebugStringW(L"[2FA-DEBUG] PerformSeamlessYubiKeyAuth called\n");

    std::wstring otpCode;
    HRESULT hr = ReadYubiKeyForSubmit(_smartLoginFlow.touch_policy == L"ALWAYS", false, otpCode,
                                      pcpgsr, ppwszOptionalStatusText, pcpsiOptionalStatusIcon);
    if (hr != S_OK)
    {
        return hr;
    }

    std::wstring status;
    if (CheckYubiKeyCode(otpCode, false, status))
    {
        return S_OK;
    }
    return AskForCodeInstead(status.c_str(), CPSI_ERROR, pcpgsr, ppwszOptionalStatusText, pcpsiOptionalStatusIcon);
}

// Signs in with the YubiKey while the server cannot be reached (see
// UpdateOfflineYubiKey): the client reads the code from the key and checks it
// against the offline secret, both at the PC's time.
//
// S_OK only when the code matched. In every other case the sign-in is not
// finished, as in PerformSeamlessYubiKeyAuth.
HRESULT CustomCredential::PerformOfflineYubiKeyAuth(CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* pcpgsr,
                                                    PWSTR* ppwszOptionalStatusText,
                                                    CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon)
{
    OutputDebugStringW(L"[2FA-DEBUG] PerformOfflineYubiKeyAuth called\n");

    std::wstring otpCode;
    HRESULT hr = ReadYubiKeyForSubmit(_fOfflineYubiKeyTouch, true, otpCode, pcpgsr, ppwszOptionalStatusText, pcpsiOptionalStatusIcon);
    if (hr != S_OK)
    {
        return hr;
    }

    std::wstring status;
    if (CheckYubiKeyCode(otpCode, true, status))
    {
        return S_OK;
    }
    return AskForCodeInstead(status.c_str(), CPSI_ERROR, pcpgsr, ppwszOptionalStatusText, pcpsiOptionalStatusIcon);
}

// Initializes one credential with the field information passed in.
HRESULT CustomCredential::Initialize(CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus,
    _In_ CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR const* rgcpfd,
    _In_ FIELD_STATE_PAIR const* rgfsp,
    _In_ ICredentialProviderUser* pcpUser)
{
    OutputDebugStringW(L"[2FA-DEBUG] Initialize called\n");

    GUID guidProvider;
    pcpUser->GetProviderID(&guidProvider);
    _fIsLocalUser = (guidProvider == Identity_LocalUserProvider);

    HRESULT hr = InitializeFields(cpus, rgcpfd, rgfsp);

    if (SUCCEEDED(hr))
    {
        hr = pcpUser->GetStringValue(PKEY_Identity_QualifiedUserName, &_pszQualifiedUserName);
        if (SUCCEEDED(hr) && _pszQualifiedUserName)
        {
            std::wstring debugMsg = L"[2FA-DEBUG] User: " + std::wstring(_pszQualifiedUserName) + L"\n";
            OutputDebugStringW(debugMsg.c_str());
        }
    }

    if (SUCCEEDED(hr))
    {
        hr = pcpUser->GetSid(&_pszUserSid);
    }

    OutputDebugStringW(L"[2FA-DEBUG] Initialize completed\n");
    return hr;
}

// "Other user" tile. LogonUI shows it where it lists no user to pick
// (domain-joined machines, "Don't display last signed-in"), and a Remote
// Desktop connection uses it. Without it these users could not sign in at all
// while CustomFilter hides the other credential providers.
HRESULT CustomCredential::InitializeOtherUser(CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus,
    _In_ CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR const* rgcpfd,
    _In_ FIELD_STATE_PAIR const* rgfsp,
    _In_opt_ const RemoteLogon* pRemoteLogon)
{
    OutputDebugStringW(L"[2FA-DEBUG] InitializeOtherUser called\n");

    HRESULT hr = InitializeFields(cpus, rgcpfd, rgfsp);
    _fOtherUser = true;
    _rgFieldStatePairs[SFI_USERNAME] = { CPFS_DISPLAY_IN_SELECTED_TILE, CPFIS_FOCUSED };
    _rgFieldStatePairs[SFI_PASSWORD].cpfis = CPFIS_NONE;

    if (SUCCEEDED(hr) && pRemoteLogon)
    {
        // The Remote Desktop client chose the account. With its password the
        // tile signs in right away and only asks for the second factor.
        _logonDomain = pRemoteLogon->domain;
        _logonUsername = pRemoteLogon->username;
        _remotePassword = pRemoteLogon->password;

        std::wstring qualified = _logonDomain.empty() ? _logonUsername : _logonDomain + L"\\" + _logonUsername;
        CoTaskMemFree(_rgFieldStrings[SFI_USERNAME]);
        _rgFieldStrings[SFI_USERNAME] = nullptr;
        hr = SHStrDupW(qualified.c_str(), &_rgFieldStrings[SFI_USERNAME]);
        if (SUCCEEDED(hr))
        {
            hr = SHStrDupW(qualified.c_str(), &_pszQualifiedUserName);
        }

        _rgFieldStatePairs[SFI_USERNAME].cpfis = CPFIS_READONLY;
        if (_remotePassword.empty())
        {
            _rgFieldStatePairs[SFI_PASSWORD].cpfis = CPFIS_FOCUSED;
        }
        else
        {
            _rgFieldStatePairs[SFI_PASSWORD] = { CPFS_HIDDEN, CPFIS_NONE };
        }
    }
    else
    {
        _fUserNameFromField = true;
    }

    return hr;
}

HRESULT CustomCredential::InitializeFields(CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus,
    _In_ CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR const* rgcpfd,
    _In_ FIELD_STATE_PAIR const* rgfsp)
{
    HRESULT hr = S_OK;
    _cpus = cpus;
    _fPasswordValidated = false;
    _ullCodeAccepted = 0;
    _fOtpStep = false;
    _fPasswordChecked = false;
    _fPasswordAccepted = false;
    _fRegistrationShown = false;

    // Copy the field descriptors for each field
    for (DWORD i = 0; SUCCEEDED(hr) && i < ARRAYSIZE(_rgCredProvFieldDescriptors); i++)
    {
        _rgFieldStatePairs[i] = rgfsp[i];
        hr = FieldDescriptorCopy(rgcpfd[i], &_rgCredProvFieldDescriptors[i]);
    }

    // Initialize the String value of all the fields
    if (SUCCEEDED(hr))
    {
        hr = SHStrDupW(L"", &_rgFieldStrings[SFI_USERNAME]);
    }
    if (SUCCEEDED(hr))
    {
        hr = SHStrDupW(L"", &_rgFieldStrings[SFI_PASSWORD]);
    }
    if (SUCCEEDED(hr))
    {
        hr = SHStrDupW(L"", &_rgFieldStrings[SFI_OTP_CODE]);
    }
    if (SUCCEEDED(hr))
    {
        hr = SHStrDupW(L"", &_rgFieldStrings[SFI_TECHNICIAN]);
    }
    if (SUCCEEDED(hr))
    {
        hr = SHStrDupW(L"Submit", &_rgFieldStrings[SFI_SUBMIT_BUTTON]);
    }

    return hr;
}

// "Other user" tile: turns the typed user name into the account to sign in
// with, as the Windows password tile does: DOMAIN\user, user@domain (UPN),
// .\user or COMPUTER\user for a local account, and a bare name for the
// machine's domain (the local machine in a workgroup).
HRESULT CustomCredential::ResolveTypedUserName()
{
    std::wstring typed = _rgFieldStrings[SFI_USERNAME] ? _rgFieldStrings[SFI_USERNAME] : L"";
    typed.erase(0, typed.find_first_not_of(L' '));
    typed.erase(typed.find_last_not_of(L' ') + 1);
    if (typed.empty())
    {
        return E_INVALIDARG;
    }

    WCHAR szComputer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD cchComputer = ARRAYSIZE(szComputer);
    std::wstring computer = GetComputerNameW(szComputer, &cchComputer) ? szComputer : L".";

    std::wstring domain, username;
    size_t pos = typed.find(L'\\');
    if (pos != std::wstring::npos)
    {
        domain = typed.substr(0, pos);
        username = typed.substr(pos + 1);
        if (domain == L".")
        {
            domain = computer;
        }
    }
    else if (typed.find(L'@') != std::wstring::npos)
    {
        // A UPN carries its domain. For domain accounts use DOMAIN\user, the
        // name the server knows the user by.
        username = typed;
        WCHAR szSamName[256];
        ULONG cchSamName = ARRAYSIZE(szSamName);
        if (IsMachineInDomain() && TranslateNameW(typed.c_str(), NameUserPrincipal, NameSamCompatible, szSamName, &cchSamName))
        {
            std::wstring samName(szSamName);
            size_t samPos = samName.find(L'\\');
            if (samPos != std::wstring::npos)
            {
                domain = samName.substr(0, samPos);
                username = samName.substr(samPos + 1);
            }
        }
    }
    else
    {
        username = typed;
        domain = GetJoinedDomainNetbiosName();
        if (domain.empty())
        {
            domain = computer;
        }
    }

    if (username.empty())
    {
        return E_INVALIDARG;
    }

    _logonDomain = domain;
    _logonUsername = username;
    std::wstring qualified = domain.empty() ? username : domain + L"\\" + username;
    if (!_pszQualifiedUserName || qualified != _pszQualifiedUserName)
    {
        _account = AccountIdentity(); // another name is another account (see Account)
    }
    CoTaskMemFree(_pszQualifiedUserName);
    _pszQualifiedUserName = nullptr;
    return SHStrDupW(qualified.c_str(), &_pszQualifiedUserName);
}

PCWSTR CustomCredential::GetPassword() const
{
    return _remotePassword.empty() ? _rgFieldStrings[SFI_PASSWORD] : _remotePassword.c_str();
}

// Checks a code with the server; authResponse is its answer. When the server
// accepts the code, the second factor is recorded and the offline secret on
// this machine follows: stored when the server sent it, kept valid otherwise.
//
// fRequestOfflineSecret: the code is of the account's primary second factor,
// the one whose secret a machine may keep. The secret is asked for only when
// the policy allows offline sign-in here and the machine does not hold it yet.
void CustomCredential::VerifyCodeWithServer(const std::wstring& otpCode, const std::wstring& methodType,
                                            bool fRequestOfflineSecret, AuthResponse& authResponse)
{
    const AccountIdentity& account = Account();
    const std::string userKey = LocalSecretManager::UserKey(WideStringToString(account.username), WideStringToString(account.domain));
    LocalSecretManager secretStore;

    AuthRequest authRequest;
    authRequest.machine_guid = ConfigService::GetInstance().GetMachineGUID();
    authRequest.otp_code = otpCode;
    authRequest.method_type = methodType;
    authRequest.session_id = L"logon-" + std::to_wstring(GetTickCount64());
    authRequest.account = account;
    authRequest.tpm_available = LocalSecretManager::IsTpmAvailable();
    authRequest.request_offline_secret = fRequestOfflineSecret && _smartLoginFlow.local_secret_allowed && !secretStore.HasSecret(userKey);
    if (_smartLoginFlow.technician_required && _rgFieldStrings[SFI_TECHNICIAN])
    {
        // LAPS-managed account: the code belongs to the person signing in
        authRequest.technician = _rgFieldStrings[SFI_TECHNICIAN];
        authRequest.request_offline_secret = false;
    }

    try
    {
        NetworkService::GetInstance().ValidateOTP(authRequest, authResponse);
    }
    catch (...)
    {
        ApplicationLogger::GetInstance().LogError(L"Exception during network validation", L"CustomCredential");
    }

    if (!authResponse.success)
    {
        return;
    }

    RecordSecondFactor();

    // The server is there: a machine whose sign-in screen came up before its
    // network gets its recovery code now (see CustomProvider).
    static bool fRecoveryCodeSynced = false;
    if (!fRecoveryCodeSynced)
    {
        fRecoveryCodeSynced = NetworkService::GetInstance().SyncRecoveryCode();
    }

    if (!authResponse.offline_secret.empty())
    {
        if (secretStore.StoreSecret(userKey, WideStringToString(authResponse.offline_secret), authResponse.offline_max_days))
            ApplicationLogger::GetInstance().LogInfo(L"Offline sign-in enabled on this machine", L"CustomCredential");
        else
            ApplicationLogger::GetInstance().LogWarning(L"Could not store the offline secret: " +
                std::wstring(secretStore.GetLastError().begin(), secretStore.GetLastError().end()), L"CustomCredential");
        SecureZeroMemory(&authResponse.offline_secret[0], authResponse.offline_secret.size() * sizeof(wchar_t));
    }
    else if (secretStore.HasSecret(userKey))
    {
        secretStore.Touch(userKey); // online sign-in extends offline validity
    }
}

// Verifies the one-time code: online first; offline (with the locally sealed
// secret) only when the server cannot be reached at all. A server rejection
// (wrong code, locked account, disabled machine) is final.
BOOL CustomCredential::ValidateOtpCode(PCWSTR pwzOtpCode)
{
    OutputDebugStringW(L"[2FA-DEBUG] ValidateOtpCode called\n");
    ApplicationLogger::GetInstance().LogDebug(L"OTP validation started", L"CustomCredential");
    const std::wstring who = _pszQualifiedUserName ? _pszQualifiedUserName : L"";

    if (!pwzOtpCode || wcslen(pwzOtpCode) != 6)
    {
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, false, L"OTP code must have 6 digits");
        return FALSE;
    }
    for (int i = 0; i < 6; i++)
    {
        if (!iswdigit(pwzOtpCode[i]))
        {
            CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, false, L"Invalid OTP format");
            return FALSE;
        }
    }

    const AccountIdentity& account = Account();
    const std::string userKey = LocalSecretManager::UserKey(WideStringToString(account.username), WideStringToString(account.domain));
    const std::string otpCodeStr = WideStringToString(pwzOtpCode);
    LocalSecretManager secretStore;

    // The machine keeps the secret of the primary second factor. Where that is
    // a YubiKey the client reads, a typed code is of another one: its secret
    // is not asked for.
    AuthResponse authResponse;
    VerifyCodeWithServer(pwzOtpCode, L"totp", !_smartLoginFlow.seamless_auth, authResponse);
    if (authResponse.success)
    {
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, true, L"Second factor accepted by the server");
        return TRUE;
    }

    if (authResponse.reached_server)
    {
        std::wstring reason = authResponse.error.empty() ? authResponse.message : authResponse.error + L": " + authResponse.message;
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, false, L"Server rejected the code - " + reason);
        ApplicationLogger::GetInstance().LogWarning(L"Server rejected the code: " + reason, L"CustomCredential");
        return FALSE;
    }

    // The LAPS-managed account is the way in when DoubleCheck cannot be reached: its password is enough then.
    if (account.laps_managed)
    {
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, true, L"Server unreachable - LAPS-managed account signs in with its password");
        return TRUE;
    }

    // The server is unreachable: offline sign-in with the sealed secret, if this machine has one.
    ApplicationLogger::GetInstance().LogInfo(L"Server unreachable - trying offline sign-in", L"CustomCredential");
    if (!secretStore.HasSecret(userKey))
    {
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, false, L"Server unreachable and no offline sign-in on this machine");
        return FALSE;
    }
    if (secretStore.ValidateWithLocalSecret(userKey, otpCodeStr))
    {
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, true, L"Offline sign-in accepted");
        RecordSecondFactor();
        return TRUE;
    }
    CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(who, false,
        L"Offline sign-in rejected: " + std::wstring(secretStore.GetLastError().begin(), secretStore.GetLastError().end()));
    return FALSE;
}

// GetSerialization method - handles credential serialization with 2FA flow
HRESULT CustomCredential::GetSerialization(_Out_ CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* pcpgsr,
    _Out_ CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION* pcpcs,
    _Outptr_result_maybenull_ PWSTR* ppwszOptionalStatusText,
    _Out_ CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon)
{
    OutputDebugStringW(L"[2FA-DEBUG] GetSerialization called\n");
    ApplicationLogger::GetInstance().LogDebug(L"GetSerialization called - starting authentication flow", L"CustomCredential");

    HRESULT hr = E_UNEXPECTED;
    *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
    *ppwszOptionalStatusText = nullptr;
    *pcpsiOptionalStatusIcon = CPSI_NONE;
    ZeroMemory(pcpcs, sizeof(*pcpcs));

    // "Other user" tile: the account is whatever was typed, until the password step is done
    if (_fUserNameFromField && !_fPasswordValidated && FAILED(ResolveTypedUserName()))
    {
        *pcpsiOptionalStatusIcon = CPSI_ERROR;
        return SHStrDupW(L"Enter your user name.", ppwszOptionalStatusText);
    }

    // Password and code were checked already, the code in the boxes (OpenCodeWindow)
    const bool fCodeAccepted = TakeAcceptedCode();

    // Check if 2FA is required for this user
    bool is2FARequired = fCodeAccepted || Is2FARequiredForUser();
    std::wstring req2FAMsg = L"[2FA-DEBUG] 2FA Required: " + std::wstring(is2FARequired ? L"YES" : L"NO") + L"\n";
    OutputDebugStringW(req2FAMsg.c_str());

    if (fCodeAccepted)
    {
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Password and second factor validated, completing login");
    }
    else if (!is2FARequired)
    {
        // 2FA is disabled, proceed with standard Windows authentication
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"2FA disabled, proceeding with standard auth");
        ApplicationLogger::GetInstance().LogInfo(L"2FA disabled - proceeding with standard authentication", L"CustomCredential");
        OutputDebugStringW(L"[2FA-DEBUG] 2FA disabled - using standard auth\n");

        // Validate password first
        if (!CheckPassword())
        {
            return ReportPasswordRefused(pcpgsr, ppwszOptionalStatusText, pcpsiOptionalStatusIcon);
        }

        // Password is valid, complete authentication without OTP
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Password validated, completing login (2FA disabled)");
    }
    else
    {
        // 2FA is required, follow the multi-factor flow
        OutputDebugStringW(L"[2FA-DEBUG] 2FA required - starting multi-factor flow\n");
        ApplicationLogger::GetInstance().LogInfo(L"2FA required - starting multi-factor authentication flow", L"CustomCredential");

        std::wstring pwdValidatedMsg = L"[2FA-DEBUG] Password already validated: " + std::wstring(_fPasswordValidated ? L"YES" : L"NO") + L"\n";
        OutputDebugStringW(pwdValidatedMsg.c_str());

        if (!_fPasswordValidated)
        {
            // Step 1: Windows' verdict on the password. Connect() has usually
            // asked already; nothing of the second factor happens without it.
            OutputDebugStringW(L"[2FA-DEBUG] Step 1: Validating password\n");

            if (CheckPassword())
            {
                _fPasswordValidated = true;
                OutputDebugStringW(L"[2FA-DEBUG] Password validation successful\n");

                // Step 2: Check if user has 2FA methods configured - use server response if available
                bool hasServerInfo = false;
                bool isRegistered = false;
                UserStatusResponse status; // the server's answer about the account, or a failed request
                
                // Try to get server information first
                ConfigService& config = ConfigService::GetInstance();
                NetworkService& networkService = NetworkService::GetInstance();
                
                if (networkService.Initialize()) {
                    // The account signing in
                    const AccountIdentity& account = Account();
                    
                    std::wstring debugMsg = L"[2FA-DEBUG] User status check: " + account.Display() + L" (" + account.type + L")\n";
                    OutputDebugStringW(debugMsg.c_str());
                    
                    UserStatusRequest request;
                    request.machine_guid = config.GetMachineGUID();
                    request.account = account;
                    
                    UserStatusResponse response;
                    const bool statusOk = networkService.CheckUserStatus(request, response) && response.success;
                    status = response;
                    UpdateOfflineYubiKey(status);
                    if (statusOk) {
                        hasServerInfo = true;
                        isRegistered = response.user_exists && response.has_2fa_methods;

                        // When the policy asks, for when the server cannot be reached
                        SecondFactorSession::RememberPolicy(account.sid, response.policy);

                        // ... and what the account signs in with (see UpdateOfflineYubiKey)
                        SecondFactorSession::PrimaryMethod primary;
                        primary.type = response.primary_method_type;
                        primary.touch_policy = response.touch_policy;
                        SecondFactorSession::RememberPrimaryMethod(account.sid, primary);
                        
                        // Store smart login flow information
                        _smartLoginFlow = response;
                        
                        std::wstring flowMsg = L"[2FA-DEBUG] Smart login flow - showOTP=" + std::wstring(response.show_otp_field ? L"true" : L"false") +
                                              L", seamless=" + std::wstring(response.seamless_auth ? L"true" : L"false") +
                                              L", method=" + response.primary_method_type + 
                                              L", local-secret-storage=" + std::wstring(response.local_secret_allowed ? L"true" : L"false") + L"\n";

                        OutputDebugStringW(flowMsg.c_str());

                        // Offline sign-in: the secret arrives with a successful code check
                        // (VerifyCodeWithServer). Delete it when the server no longer allows it here.
                        {
                            LocalSecretManager secretStore;
                            std::string userKey = LocalSecretManager::UserKey(WideStringToString(account.username), WideStringToString(account.domain));
                            if (!response.local_secret_allowed && secretStore.HasSecret(userKey)) {
                                if (secretStore.RemoveSecret(userKey)) {
                                    ApplicationLogger::GetInstance().LogInfo(L"Offline sign-in no longer allowed - removed the local secret", L"CustomCredential");
                                }
                            }
                        }

                        OutputDebugStringW(L"[2FA-DEBUG] Using server data for registration status\n");
                        
                        // Locked or disabled accounts cannot pass the second factor.
                        if (response.is_locked) {
                            *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                            hr = SHStrDupW(response.message.empty() ? L"This account is locked. Try again later or contact your administrator."
                                                                    : response.message.c_str(), ppwszOptionalStatusText);
                            *pcpsiOptionalStatusIcon = CPSI_ERROR;
                            CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", false, L"Account locked or disabled");
                            return hr;
                        }

                        // A second factor is required, the user has none, and enrolling
                        // at this workstation is not allowed: refuse the sign-in.
                        if (response.require_setup && !response.can_enroll) {
                            *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                            hr = SHStrDupW(L"A second factor is required for this account. Contact your administrator to set one up.", ppwszOptionalStatusText);
                            *pcpsiOptionalStatusIcon = CPSI_ERROR;
                            CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", false, L"Second factor required but enrollment not allowed");
                            return hr;
                        }

                        // Users without a second factor enroll in RegisterUI right after sign-in.
                        if (response.require_setup) {
                            isRegistered = false;
                        } else if (!response.requires_2fa) {
                            // Exempt, not enforced, not asked at this place, or an account that signs in with the
                            // password only. An earlier sign-in, at the other place, may have needed the setup.
                            SecondFactorSession::RememberSetupRequired(account.sid, false);
                            CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Password valid, no second factor required for this account");
                            goto SerializeCredentials;
                        } else if (CanSkipSecondFactor(response)) {
                            CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Password valid, the policy does not ask for the second factor at this unlock");
                            goto SerializeCredentials;
                        } else if (response.technician_required) {
                            isRegistered = true; // LAPS-managed account: the technician's code is asked below
                        } else if (response.microsoft_mfa) {
                            isRegistered = true; // Microsoft has the account's second factor
                        }
                    }
                } else {
                    UpdateOfflineYubiKey(status);
                }

                // RegisterUI gives no desktop before the setup when the time to put
                // it off is over. Without the server's answer the sign-in needs a
                // code, and whoever has one (a recovery code too) gets in.
                SecondFactorSession::RememberSetupRequired(Account().sid,
                    hasServerInfo && status.require_setup && status.can_enroll && !status.can_skip_setup);

                // The server cannot be reached
                if (!hasServerInfo && !status.reached_server) {
                    if (Account().laps_managed) {
                        // The LAPS-managed account is the way in when DoubleCheck is broken
                        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Server unreachable - LAPS-managed account signs in with its password");
                        goto SerializeCredentials;
                    }
                    if (CanSkipSecondFactor(status)) {
                        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Server unreachable - the last known policy does not ask for the second factor here");
                        goto SerializeCredentials;
                    }
                }
                
                // Without the server's answer about the account (no connection,
                // an HTTP error, a blocked machine, a rate limit, an answer that
                // does not parse) the sign-in never continues without a code:
                // the code step checks it with the server, or offline against
                // this machine's secret, or refuses (ValidateOtpCode). Enrolling
                // a first factor needs the server, so it cannot happen here.
                if (!hasServerInfo) {
                    isRegistered = true;
                    ApplicationLogger::GetInstance().LogWarning(status.reached_server
                        ? L"The server did not answer the account status check - asking for a code"
                        : L"Server unreachable - asking for a code to check offline", L"CustomCredential");
                }
                
                std::wstring regMsg = L"[2FA-DEBUG] User registered: " + std::wstring(isRegistered ? L"YES" : L"NO") + L"\n";
                OutputDebugStringW(regMsg.c_str());

                if (!isRegistered)
                {
                    // CREDENTIAL PROVIDER UI DISABLED - RegisterUI now handles registration
                    OutputDebugStringW(L"[2FA-DEBUG] *** User not registered - credential provider UI DISABLED ***\n");
                    ApplicationLogger::GetInstance().LogInfo(L"User not registered - skipping credential provider dialog (handled by RegisterUI)", L"CustomCredential");

                    // Skip the credential provider registration dialog
                    // The RegisterUI application will handle registration after login

                    /* CREDENTIAL PROVIDER UI DISABLED - Uncomment to re-enable
                    OutputDebugStringW(L"[2FA-DEBUG] *** Calling ShowRegistrationFallback now ***\n");
                    BOOL dialogResult = CredentialUIManager::GetInstance().ShowRegistrationFallback(_hwndParent, _pszQualifiedUserName ? _pszQualifiedUserName : L"");
                    std::wstring dialogResultMsg = L"[2FA-DEBUG] *** ShowRegistrationFallback returned: " + std::wstring(dialogResult ? L"TRUE" : L"FALSE") + L" ***\n";
                    OutputDebugStringW(dialogResultMsg.c_str());

                    if (!dialogResult) {
                        // User cancelled the setup dialog - deny login
                        *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                        hr = SHStrDupW(L"2FA setup cancelled", ppwszOptionalStatusText);
                        *pcpsiOptionalStatusIcon = CPSI_ERROR;
                        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", false, L"User cancelled 2FA setup dialog");
                        return hr;
                    }
                    */

                    // Set post-login 2FA flag (RegisterUI will handle this)
                    SetPostLogin2FARequired();

                    CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Password valid, 2FA setup deferred to RegisterUI");
                    // Continue to credential serialization below
                }
                else
                {
                    // User already registered - apply smart login flow logic
                    CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Password valid, user already registered - applying smart login flow");
                    OutputDebugStringW(L"[2FA-DEBUG] User already registered - applying smart login flow\n");

                    // Check if we have smart login flow information from server
                    if (hasServerInfo && _smartLoginFlow.success) {
                        if (_smartLoginFlow.seamless_auth) {
                            // Seamless authentication - skip OTP field entirely
                            OutputDebugStringW(L"[2FA-DEBUG] Seamless auth enabled - performing automatic YubiKey authentication\n");
                            if (OpenCodeWindow(true)) {
                                return S_OK; // not finished: the window asks for the key
                            }
                            hr = PerformSeamlessYubiKeyAuth(pcpgsr, ppwszOptionalStatusText, pcpsiOptionalStatusIcon);
                            if (hr != S_OK) {
                                // Not finished: the tile asks for the key or a code
                                return SUCCEEDED(hr) ? S_OK : hr;
                            }
                            // On success, continue to credential serialization below
                            OutputDebugStringW(L"[2FA-DEBUG] Seamless auth succeeded - continuing to credential serialization\n");
                        } else {
                            // A code is needed whenever the client does not read it
                            // from the key itself, whatever show_otp_field says.
                            // Show OTP field with appropriate UI based on method type
                            OutputDebugStringW(L"[2FA-DEBUG] Showing OTP field with smart UI controls\n");
                            // A technician's code needs a user name too, and a
                            // YubiKey types more than six digits: on the tile
                            const bool fWindow = !_smartLoginFlow.technician_required && _smartLoginFlow.primary_method_type != L"yubikey_otp";
                            hr = fWindow && OpenCodeWindow(false) ? S_OK : SwitchToSmartOtpStep();
                            if (SUCCEEDED(hr))
                            {
                                *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                                hr = S_OK;
                            }
                            return hr;
                        }
                    } else if (_fOfflineYubiKey) {
                        // Server unreachable: read the YubiKey and check its code on this machine
                        if (OpenCodeWindow(true)) {
                            return S_OK; // not finished: the window asks for the key
                        }
                        hr = PerformOfflineYubiKeyAuth(pcpgsr, ppwszOptionalStatusText, pcpsiOptionalStatusIcon);
                        if (hr != S_OK) {
                            // Not finished: the tile asks for the key
                            return SUCCEEDED(hr) ? S_OK : hr;
                        }
                        // On success, continue to credential serialization below
                    } else {
                        // No answer from the server about the account: ask for a code
                        OutputDebugStringW(L"[2FA-DEBUG] No smart flow info - falling back to traditional OTP step\n");
                        hr = SwitchToOtpStep();
                        if (SUCCEEDED(hr))
                        {
                            *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                            hr = SHStrDupW(status.reached_server
                                ? L"The DoubleCheck server could not check this account. Enter a code from your second factor."
                                : L"The DoubleCheck server cannot be reached. Enter a code from your second factor, or a recovery code from your administrator.",
                                ppwszOptionalStatusText);
                            *pcpsiOptionalStatusIcon = CPSI_WARNING;
                        }
                        return hr;
                    }
                }
            }
            else
            {
                return ReportPasswordRefused(pcpgsr, ppwszOptionalStatusText, pcpsiOptionalStatusIcon);
            }
        }
        else
        {
            // Password already validated - check if we should attempt seamless auth again
            OutputDebugStringW(L"[2FA-DEBUG] Step 3: Password already validated, checking for seamless auth\n");
            
            // Re-check user status for seamless auth possibility. A code typed in
            // the code step is of another second factor and is checked below.
            ConfigService& config = ConfigService::GetInstance();
            NetworkService& networkService = NetworkService::GetInstance();
            
            if (!HasTypedCode()) {
                UserStatusResponse response;
                if (networkService.Initialize()) {
                    UserStatusRequest request;
                    request.machine_guid = config.GetMachineGUID();
                    request.account = Account();
                    networkService.CheckUserStatus(request, response);
                }
                UpdateOfflineYubiKey(response);

                if (response.success && response.seamless_auth) {
                    // Seamless auth is enabled - perform it again
                    OutputDebugStringW(L"[2FA-DEBUG] Seamless auth enabled on repeat attempt - performing automatic YubiKey authentication\n");
                    _smartLoginFlow = response;
                    if (OpenCodeWindow(true)) {
                        return S_OK; // not finished: the window asks for the key
                    }
                    hr = PerformSeamlessYubiKeyAuth(pcpgsr, ppwszOptionalStatusText, pcpsiOptionalStatusIcon);
                    if (hr != S_OK) {
                        // Not finished: the tile asks for the key or a code
                        return SUCCEEDED(hr) ? S_OK : hr;
                    }
                    // On success, continue to credential serialization below
                    OutputDebugStringW(L"[2FA-DEBUG] Repeat seamless auth succeeded - continuing to credential serialization\n");
                    goto SerializeCredentials;  // Jump to credential serialization
                }
                if (_fOfflineYubiKey) {
                    // Server unreachable: read the YubiKey and check its code on this machine
                    if (OpenCodeWindow(true)) {
                        return S_OK; // not finished: the window asks for the key
                    }
                    hr = PerformOfflineYubiKeyAuth(pcpgsr, ppwszOptionalStatusText, pcpsiOptionalStatusIcon);
                    if (hr != S_OK) {
                        // Not finished: the tile asks for the key
                        return SUCCEEDED(hr) ? S_OK : hr;
                    }
                    goto SerializeCredentials;
                }
            }

            // No seamless auth - proceed with manual OTP validation
            OutputDebugStringW(L"[2FA-DEBUG] Step 3: Validating OTP\n");

            // Check if OTP field is empty - if so, wait for user input
            // This handles the case where GetSerialization is called multiple times by Windows
            if (!_rgFieldStrings[SFI_OTP_CODE] || wcslen(_rgFieldStrings[SFI_OTP_CODE]) == 0)
            {
                OutputDebugStringW(L"[2FA-DEBUG] OTP field is empty, waiting for user input\n");
                *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                return S_OK;
            }

            if (HasTypedRecoveryCode())
            {
                if (SignInWithRecoveryCode(_rgFieldStrings[SFI_OTP_CODE]))
                {
                    goto SerializeCredentials;
                }
                *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                hr = SHStrDupW(L"This recovery code is not valid for this PC, or it was used already. Ask your administrator for the current one.", ppwszOptionalStatusText);
                *pcpsiOptionalStatusIcon = CPSI_ERROR;
                return hr;
            }

            if (_smartLoginFlow.technician_required && (!_rgFieldStrings[SFI_TECHNICIAN] || wcslen(_rgFieldStrings[SFI_TECHNICIAN]) == 0))
            {
                *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                hr = SHStrDupW(L"Enter your own user name, for example CORP\\jsmith.", ppwszOptionalStatusText);
                *pcpsiOptionalStatusIcon = CPSI_ERROR;
                return hr;
            }

            if (!ValidateOtpCode(_rgFieldStrings[SFI_OTP_CODE]))
            {
                // Invalid OTP
                *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                hr = SHStrDupW(_smartLoginFlow.technician_required ? L"User name or verification code not accepted" : L"Invalid verification code", ppwszOptionalStatusText);
                *pcpsiOptionalStatusIcon = CPSI_ERROR;
                OutputDebugStringW(L"[2FA-DEBUG] OTP validation failed\n");
                return hr;
            }

            // OTP is valid, proceed with actual credential serialization
            CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Both password and OTP validated, completing login");
            OutputDebugStringW(L"[2FA-DEBUG] Both password and OTP validated - completing login\n");
        }
    }

    // Complete credential serialization for all paths
SerializeCredentials:
    OutputDebugStringW(L"[2FA-DEBUG] Proceeding with credential serialization\n");

    // Local users, and "Other user" tiles with their explicit domain and user name
    if (_fIsLocalUser || !_logonUsername.empty())
    {
        OutputDebugStringW(L"[2FA-DEBUG] Local user or Other user tile - using Kerberos authentication\n");

        PWSTR pwzProtectedPassword;
        hr = ProtectIfNecessaryAndCopyPassword(GetPassword(), _cpus, &pwzProtectedPassword);
        if (SUCCEEDED(hr))
        {
            PWSTR pszDomain = nullptr;
            PWSTR pszUsername = nullptr;
            if (_logonUsername.empty())
            {
                hr = SplitDomainAndUsername(_pszQualifiedUserName, &pszDomain, &pszUsername);
            }
            else
            {
                hr = SHStrDupW(_logonDomain.c_str(), &pszDomain);
                if (SUCCEEDED(hr))
                {
                    hr = SHStrDupW(_logonUsername.c_str(), &pszUsername);
                }
            }
            if (SUCCEEDED(hr))
            {
                KERB_INTERACTIVE_UNLOCK_LOGON kiul;
                hr = KerbInteractiveUnlockLogonInit(pszDomain, pszUsername, pwzProtectedPassword, _cpus, &kiul);
                if (SUCCEEDED(hr))
                {
                    hr = KerbInteractiveUnlockLogonPack(kiul, &pcpcs->rgbSerialization, &pcpcs->cbSerialization);
                    if (SUCCEEDED(hr))
                    {
                        ULONG ulAuthPackage;
                        hr = RetrieveNegotiateAuthPackage(&ulAuthPackage);
                        if (SUCCEEDED(hr))
                        {
                            pcpcs->ulAuthenticationPackage = ulAuthPackage;
                            pcpcs->clsidCredentialProvider = CLSID_Custom;
                            *pcpgsr = CPGSR_RETURN_CREDENTIAL_FINISHED;
                            OutputDebugStringW(L"[2FA-DEBUG] Kerberos authentication completed successfully\n");
                            std::wstring debugMsg = L"[2FA-DEBUG] Credential serialization: ulAuthPackage=" + std::to_wstring(ulAuthPackage) + 
                                                   L", cbSerialization=" + std::to_wstring(pcpcs->cbSerialization) + L"\n";
                            OutputDebugStringW(debugMsg.c_str());
                        }
                    }
                }
            }
            CoTaskMemFree(pszDomain);
            CoTaskMemFree(pszUsername);
            CoTaskMemFree(pwzProtectedPassword);
        }
    }
    else
    {
        OutputDebugStringW(L"[2FA-DEBUG] Domain user - using credential packing\n");

        DWORD dwAuthFlags = CRED_PACK_PROTECTED_CREDENTIALS | CRED_PACK_ID_PROVIDER_CREDENTIALS;

        if (!CredPackAuthenticationBuffer(dwAuthFlags, _pszQualifiedUserName, const_cast<PWSTR>(_rgFieldStrings[SFI_PASSWORD]), nullptr, &pcpcs->cbSerialization) &&
            (GetLastError() == ERROR_INSUFFICIENT_BUFFER))
        {
            pcpcs->rgbSerialization = static_cast<byte*>(CoTaskMemAlloc(pcpcs->cbSerialization));
            if (pcpcs->rgbSerialization != nullptr)
            {
                hr = S_OK;

                if (CredPackAuthenticationBuffer(dwAuthFlags, _pszQualifiedUserName, const_cast<PWSTR>(_rgFieldStrings[SFI_PASSWORD]), pcpcs->rgbSerialization, &pcpcs->cbSerialization))
                {
                    ULONG ulAuthPackage;
                    hr = RetrieveNegotiateAuthPackage(&ulAuthPackage);
                    if (SUCCEEDED(hr))
                    {
                        pcpcs->ulAuthenticationPackage = ulAuthPackage;
                        pcpcs->clsidCredentialProvider = CLSID_Custom;
                        *pcpgsr = CPGSR_RETURN_CREDENTIAL_FINISHED;
                        OutputDebugStringW(L"[2FA-DEBUG] Credential packing completed successfully\n");
                    }
                }
                else
                {
                    hr = HRESULT_FROM_WIN32(GetLastError());
                    if (SUCCEEDED(hr))
                    {
                        hr = E_FAIL;
                    }
                }

                if (FAILED(hr))
                {
                    CoTaskMemFree(pcpcs->rgbSerialization);
                }
            }
            else
            {
                hr = E_OUTOFMEMORY;
            }
        }
    }

    std::wstring finalResult = L"[2FA-DEBUG] Final result: " + std::to_wstring(hr) + L", pcpgsr: " + std::to_wstring(*pcpgsr) + L"\n";
    OutputDebugStringW(finalResult.c_str());
    
    if (SUCCEEDED(hr) && *pcpgsr == CPGSR_RETURN_CREDENTIAL_FINISHED) {
        std::wstring credInfo = L"[2FA-DEBUG] Returning credentials: cbSerialization=" + std::to_wstring(pcpcs->cbSerialization) + 
                               L", ulAuthPackage=" + std::to_wstring(pcpcs->ulAuthenticationPackage) + L"\n";
        OutputDebugStringW(credInfo.c_str());
    }

    return hr;
}

// Helper method to check if 2FA is required for current user
bool CustomCredential::Is2FARequiredForUser()
{
    OutputDebugStringW(L"[2FA-DEBUG] Is2FARequiredForUser called - checking with backend server\n");

    try {
        // The account signing in
        const AccountIdentity& account = Account();

        // First check local config to see if 2FA is globally disabled
        ConfigService& config = ConfigService::GetInstance();
        if (!config.Is2FARequired(account.username, account.domain)) {
            OutputDebugStringW(L"[2FA-DEBUG] 2FA globally disabled in local config\n");
            return false;
        }

        // Check with server for user-specific 2FA status
        NetworkService& networkService = NetworkService::GetInstance();
        if (!networkService.Initialize()) {
            OutputDebugStringW(L"[2FA-DEBUG] Failed to initialize network service - falling back to local config\n");
            ApplicationLogger::GetInstance().LogWarning(L"Network service failed - using local config", L"CustomCredential");
            return true; // Default to requiring 2FA if we can't check
        }

        // Prepare user status request
        UserStatusRequest request;
        request.machine_guid = config.GetMachineGUID();
        request.account = account;

        UserStatusResponse response;
        bool requestSuccess = networkService.CheckUserStatus(request, response);

        if (!requestSuccess) {
            // No answer (or an error answer): the second factor is still required.
            // GetSerialization asks for a code and checks it with the server or
            // offline; with offline sign-in off, only the LAPS-managed account
            // gets in while the server cannot be reached.
            OutputDebugStringW(L"[2FA-DEBUG] User status check failed - 2FA stays required\n");
            return true;
        }

        // Process server response
        if (response.success) {
            std::wstring userExistsMsg = L"[2FA-DEBUG] User exists: " + std::wstring(response.user_exists ? L"YES" : L"NO") + L"\n";
            OutputDebugStringW(userExistsMsg.c_str());

            std::wstring requires2FAMsg = L"[2FA-DEBUG] Server says requires 2FA: " + std::wstring(response.requires_2fa ? L"YES" : L"NO") + L"\n";
            OutputDebugStringW(requires2FAMsg.c_str());

            std::wstring enforcementMsg = L"[2FA-DEBUG] Enforcement mode: " + response.enforcement_mode + L"\n";
            OutputDebugStringW(enforcementMsg.c_str());

            // The server decides, also for accounts it does not know yet: local
            // and LAPS-managed accounts can be password only under any enforcement.
            if (!response.requires_2fa) {
                return false;
            }

            // Handle different scenarios based on server response
            if (!response.user_exists) {
                // User doesn't exist in the 2FA system
                OutputDebugStringW(L"[2FA-DEBUG] User not found in 2FA system\n");
                
                if (response.enforcement_mode == L"all_users") {
                    OutputDebugStringW(L"[2FA-DEBUG] Enforcement=all_users, user not found - DENYING LOGIN\n");
                    ApplicationLogger::GetInstance().LogWarning(L"Login denied: user not found and enforcement=all_users", L"CustomCredential");
                    // We'll handle this denial in the calling function by returning true and letting validation fail
                    return true;
                } else if (response.enforcement_mode == L"registered_only") {
                    OutputDebugStringW(L"[2FA-DEBUG] Enforcement=registered_only, user not found - ALLOWING LOGIN WITHOUT 2FA\n");
                    ApplicationLogger::GetInstance().LogInfo(L"Login allowed without 2FA: user not registered and enforcement=registered_only", L"CustomCredential");
                    return false;
                } else {
                    // Disabled or unknown mode
                    OutputDebugStringW(L"[2FA-DEBUG] Enforcement=disabled/unknown, user not found - ALLOWING LOGIN WITHOUT 2FA\n");
                    return false;
                }
            } else {
                // User exists - return server's decision
                ApplicationLogger::GetInstance().LogInfo(L"2FA requirement determined by server", L"CustomCredential");
                return response.requires_2fa;
            }
        } else {
            OutputDebugStringW((L"[2FA-DEBUG] Server returned error: " + response.error + L"\n").c_str());
            ApplicationLogger::GetInstance().LogError(L"Server error during user status check: " + response.error, L"CustomCredential");
            
            // Default to requiring 2FA on server errors to be safe
            return true;
        }
    }
    catch (...) {
        // On exception, default to requiring 2FA for security
        OutputDebugStringW(L"[2FA-DEBUG] Exception in Is2FARequired - defaulting to required\n");
        ApplicationLogger::GetInstance().LogError(L"Exception in Is2FARequiredForUser", L"CustomCredential");
        return true;
    }
}

void CustomCredential::SetPostLogin2FARequired()
{
    OutputDebugStringW(L"[2FA-DEBUG] *** SetPostLogin2FARequired called ***\n");

    try {
        // METHOD 1: Use the user's SID to write to their registry
        if (_pszUserSid) {
            std::wstring userSid(_pszUserSid);
            std::wstring regPath = L"HKU\\" + userSid + L"\\SOFTWARE\\DoubleCheck\\2FA\\PostLogin";

            OutputDebugStringW(L"[2FA-DEBUG] Using user SID registry path\n");
            std::wstring sidMsg = L"[2FA-DEBUG] User SID: " + userSid + L"\n";
            OutputDebugStringW(sidMsg.c_str());

            HKEY hKey;
            LONG result = RegCreateKeyExW(HKEY_USERS,
                (userSid + L"\\SOFTWARE\\DoubleCheck\\2FA\\PostLogin").c_str(),
                0, NULL, REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL);

            std::wstring resultMsg = L"[2FA-DEBUG] RegCreateKeyEx (user SID) result: " + std::to_wstring(result) + L"\n";
            OutputDebugStringW(resultMsg.c_str());

            if (result == ERROR_SUCCESS) {
                // Set the values
                DWORD dwValue = 1;
                RegSetValueExW(hKey, L"SetupRequired", 0, REG_DWORD, (BYTE*)&dwValue, sizeof(DWORD));

                if (_pszQualifiedUserName) {
                    RegSetValueExW(hKey, L"Username", 0, REG_SZ,
                        (BYTE*)_pszQualifiedUserName,
                        (DWORD)((wcslen(_pszQualifiedUserName) + 1) * sizeof(WCHAR)));
                }

                std::wstring secret = CredentialUtilityManager::GetInstance().GenerateTOTPSecret();
                RegSetValueExW(hKey, L"TempSecret", 0, REG_SZ,
                    (BYTE*)secret.c_str(),
                    (DWORD)((secret.length() + 1) * sizeof(WCHAR)));

                SYSTEMTIME st;
                GetLocalTime(&st);
                WCHAR timestamp[64];
                swprintf_s(timestamp, 64, L"%04d-%02d-%02d %02d:%02d:%02d",
                    st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
                RegSetValueExW(hKey, L"SetupTime", 0, REG_SZ,
                    (BYTE*)timestamp, (DWORD)((wcslen(timestamp) + 1) * sizeof(WCHAR)));

                RegCloseKey(hKey);
                OutputDebugStringW(L"[2FA-DEBUG] *** SUCCESS: Used user SID registry path ***\n");
                return;
            }
        }

        // METHOD 2: Fallback to shared location that both contexts can access
        OutputDebugStringW(L"[2FA-DEBUG] Fallback: Using HKEY_LOCAL_MACHINE shared location\n");

        HKEY hKey;
        std::wstring regPath = L"SOFTWARE\\DoubleCheck\\2FA\\PendingSetup";

        LONG result = RegCreateKeyExW(HKEY_LOCAL_MACHINE, regPath.c_str(), 0, NULL,
            REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL);

        std::wstring resultMsg = L"[2FA-DEBUG] RegCreateKeyEx (HKLM) result: " + std::to_wstring(result) + L"\n";
        OutputDebugStringW(resultMsg.c_str());

        if (result == ERROR_SUCCESS) {
            // Use username as the key, store setup info as values
            const AccountIdentity& account = Account();

            // Create subkey for this user
            HKEY hUserKey;
            LONG userResult = RegCreateKeyExW(hKey, account.username.c_str(), 0, NULL,
                REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hUserKey, NULL);

            if (userResult == ERROR_SUCCESS) {
                DWORD dwValue = 1;
                RegSetValueExW(hUserKey, L"SetupRequired", 0, REG_DWORD, (BYTE*)&dwValue, sizeof(DWORD));

                if (_pszQualifiedUserName) {
                    RegSetValueExW(hUserKey, L"Username", 0, REG_SZ,
                        (BYTE*)_pszQualifiedUserName,
                        (DWORD)((wcslen(_pszQualifiedUserName) + 1) * sizeof(WCHAR)));
                }

                std::wstring secret = CredentialUtilityManager::GetInstance().GenerateTOTPSecret();
                RegSetValueExW(hUserKey, L"TempSecret", 0, REG_SZ,
                    (BYTE*)secret.c_str(),
                    (DWORD)((secret.length() + 1) * sizeof(WCHAR)));

                SYSTEMTIME st;
                GetLocalTime(&st);
                WCHAR timestamp[64];
                swprintf_s(timestamp, 64, L"%04d-%02d-%02d %02d:%02d:%02d",
                    st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
                RegSetValueExW(hUserKey, L"SetupTime", 0, REG_SZ,
                    (BYTE*)timestamp, (DWORD)((wcslen(timestamp) + 1) * sizeof(WCHAR)));

                RegCloseKey(hUserKey);
                OutputDebugStringW(L"[2FA-DEBUG] *** SUCCESS: Used HKLM shared location ***\n");
            }
            else {
                std::wstring userErrorMsg = L"[2FA-DEBUG] Failed to create user subkey: " + std::to_wstring(userResult) + L"\n";
                OutputDebugStringW(userErrorMsg.c_str());
            }

            RegCloseKey(hKey);
        }
        else {
            std::wstring errorMsg = L"[2FA-DEBUG] *** FAILED both methods, final error: " + std::to_wstring(result) + L" ***\n";
            OutputDebugStringW(errorMsg.c_str());
        }

    }
    catch (...) {
        OutputDebugStringW(L"[2FA-DEBUG] *** EXCEPTION in SetPostLogin2FARequired ***\n");
    }
}

// Whether the policy does not ask for the second factor now.
//
// With an answer from the server, this is about unlocking: the answer already
// says whether signing in at this place asks (requires_2fa). While the server
// cannot be reached, its last answers decide both: the one about this machine,
// for accounts that never signed in here, and the one about the account.
bool CustomCredential::CanSkipSecondFactor(const UserStatusResponse& status)
{
    const AccountIdentity& account = Account();
    if (status.success)
    {
        return SecondFactorSession::CanSkipAtUnlock(account.sid, status.policy);
    }
    if (status.reached_server)
    {
        return false;
    }

    const SignInPlace place = CurrentSignInPlace();
    SecondFactorSession::Policy anyAccount;
    anyAccount.computer.sign_in = ConfigService::GetInstance().GetConfig().twofa.asks_at_computer;
    anyAccount.remote_desktop.sign_in = ConfigService::GetInstance().GetConfig().twofa.asks_over_rdp;
    if (!anyAccount.AsksAt(place))
    {
        return true;
    }
    SecondFactorSession::Policy policy;
    return SecondFactorSession::CachedPolicy(account.sid, policy) &&
           (!policy.AsksAt(place) || SecondFactorSession::CanSkipAtUnlock(account.sid, policy));
}

void CustomCredential::RecordSecondFactor()
{
    SecondFactorSession::RecordSecondFactor(Account().sid);
}

// SID of the user account with this name (DOMAIN\name, a UPN or a bare name),
// or empty. Local accounts resolve on the machine; other names may ask a
// domain controller.
static std::wstring LookupUserSid(const std::wstring& name)
{
    BYTE sid[SECURITY_MAX_SID_SIZE] = {};
    DWORD cbSid = sizeof(sid);
    WCHAR szDomain[256] = {};
    DWORD cchDomain = ARRAYSIZE(szDomain);
    SID_NAME_USE use;
    std::wstring result;
    if (LookupAccountNameW(nullptr, name.c_str(), sid, &cbSid, szDomain, &cchDomain, &use) && use == SidTypeUser)
    {
        PWSTR pwzSid = nullptr;
        if (ConvertSidToStringSidW(sid, &pwzSid))
        {
            result = pwzSid;
            LocalFree(pwzSid);
        }
    }
    return result;
}

// The account signing in, as the server knows it (see AccountIdentity.h).
// Resolved once from the tile's SID. "Other user" and Remote Desktop tiles
// have a name instead: its SID is looked up, so that the server sees the same
// account as from the user's own tile and from RegisterUI.
// ResolveTypedUserName() forgets the account when the name changes.
const AccountIdentity& CustomCredential::Account()
{
    if (_account.username.empty())
    {
        std::wstring sid = _pszUserSid ? _pszUserSid : L"";
        const std::wstring qualified = _pszQualifiedUserName ? _pszQualifiedUserName : L"";
        if (sid.empty() && !qualified.empty())
        {
            sid = LookupUserSid(qualified);
        }
        const bool fUpn = qualified.find(L'\\') == std::wstring::npos && qualified.find(L'@') != std::wstring::npos;
        if (!ResolveAccountIdentity(sid, qualified, fUpn ? qualified : L"", _account))
        {
            // No SID: send the name as Windows shows it; the server treats it as a domain account.
            _account = AccountIdentity();
            const size_t slash = qualified.find(L'\\');
            _account.username = slash == std::wstring::npos ? qualified : qualified.substr(slash + 1);
            _account.domain = slash == std::wstring::npos ? L"" : qualified.substr(0, slash);
            if (_account.username.empty()) _account.username = L"unknown";
        }
        OutputDebugStringW((L"[2FA-DEBUG] Account: " + _account.Display() + L" type=" + _account.type +
                            L" sid=" + _account.sid + L"\n").c_str());
    }
    return _account;
}

// TOTP Setup Methods

HRESULT CustomCredential::InitiateTOTPSetup()
{
    OutputDebugStringW(L"[2FA-DEBUG] InitiateTOTPSetup called\n");
    
    const AccountIdentity& account = Account();
    
    // Call backend to initiate TOTP setup
    TOTPRegistrationRequest request;
    request.account = account;
    request.device_name = L"Windows Credential Provider";
    
    TOTPRegistrationResponse response;
    NetworkService& networkService = NetworkService::GetInstance();
    
    if (!networkService.RegisterTOTP(request, response))
    {
        OutputDebugStringW(L"[2FA-DEBUG] Failed to call backend for TOTP setup\n");
        return E_FAIL;
    }
    
    if (!response.success)
    {
        std::wstring errorMsg = L"[2FA-DEBUG] Backend rejected TOTP setup: " + response.message + L"\n";
        OutputDebugStringW(errorMsg.c_str());
        return E_FAIL;
    }
    
    // Store setup data
    std::string secret_utf8(response.secret.begin(), response.secret.end());
    std::string qr_data_utf8(response.qr_code_data.begin(), response.qr_code_data.end());
    
    // Store setup token and method ID for verification
    _setupToken = std::string(response.setup_token.begin(), response.setup_token.end());
    _methodID = std::string(response.method_id.begin(), response.method_id.end());
    
    // Convert base64 QR code to bitmap
    HRESULT hr = ConvertBase64ToBitmap(qr_data_utf8, &_hQRCodeBitmap);
    if (FAILED(hr))
    {
        OutputDebugStringW(L"[2FA-DEBUG] Failed to convert QR code to bitmap\n");
        return hr;
    }
    
    // Switch to setup mode
    return SwitchToTOTPSetup();
}

HRESULT CustomCredential::SwitchToTOTPSetup()
{
    OutputDebugStringW(L"[2FA-DEBUG] Switching to TOTP setup mode\n");
    
    _fTotpSetupMode = true;
    
    // Hide password field and show TOTP setup fields
    if (_pCredProvCredentialEvents)
    {
        // Hide password field
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_PASSWORD, CPFS_HIDDEN);

        // Show QR code image
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_QR_CODE_IMAGE, CPFS_DISPLAY_IN_SELECTED_TILE);

        // Show instruction text
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_SETUP_INSTRUCTION, CPFS_DISPLAY_IN_SELECTED_TILE);

        // Show TOTP input field
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_TOTP_INPUT, CPFS_DISPLAY_IN_SELECTED_TILE);

        // Show setup button
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_SETUP_BUTTON, CPFS_DISPLAY_IN_SELECTED_TILE);
    }
    
    return S_OK;
}

HRESULT CustomCredential::CompleteTOTPSetup(PCWSTR pwzTotpCode)
{
    OutputDebugStringW(L"[2FA-DEBUG] CompleteTOTPSetup called\n");
    
    const AccountIdentity& account = Account();
    
    // Call backend to verify TOTP setup
    TOTPVerificationRequest request;
    request.account = account;
    request.otp_code = pwzTotpCode ? pwzTotpCode : L"";
    
    // Convert stored tokens to wide string
    int setupTokenLen = MultiByteToWideChar(CP_UTF8, 0, _setupToken.c_str(), -1, nullptr, 0);
    if (setupTokenLen > 0) {
        std::wstring wideSetupToken(setupTokenLen, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, _setupToken.c_str(), -1, &wideSetupToken[0], setupTokenLen);
        wideSetupToken.resize(setupTokenLen - 1);
        request.setup_token = wideSetupToken;
    }
    
    int methodIdLen = MultiByteToWideChar(CP_UTF8, 0, _methodID.c_str(), -1, nullptr, 0);
    if (methodIdLen > 0) {
        std::wstring wideMethodID(methodIdLen, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, _methodID.c_str(), -1, &wideMethodID[0], methodIdLen);
        wideMethodID.resize(methodIdLen - 1);
        request.method_id = wideMethodID;
    }
    
    TOTPRegistrationResponse response;
    NetworkService& networkService = NetworkService::GetInstance();
    
    if (!networkService.VerifyTOTP(request, response))
    {
        OutputDebugStringW(L"[2FA-DEBUG] Failed to verify TOTP setup\n");
        return E_FAIL;
    }
    
    if (!response.success)
    {
        std::wstring errorMsg = L"[2FA-DEBUG] TOTP verification failed: " + response.message + L"\n";
        OutputDebugStringW(errorMsg.c_str());
        return E_FAIL;
    }
    
    OutputDebugStringW(L"[2FA-DEBUG] TOTP setup completed successfully\n");
    
    // Switch back to normal authentication mode
    _fTotpSetupMode = false;
    
    if (_pCredProvCredentialEvents)
    {
        // Show success message
        _pCredProvCredentialEvents->SetFieldString(CREDENTIAL_INTERFACE_CAST, SFI_FAILURE_TEXT, L"TOTP setup completed successfully!");
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_FAILURE_TEXT, CPFS_DISPLAY_IN_SELECTED_TILE);

        // Hide setup fields
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_QR_CODE_IMAGE, CPFS_HIDDEN);
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_SETUP_INSTRUCTION, CPFS_HIDDEN);
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_TOTP_INPUT, CPFS_HIDDEN);
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_SETUP_BUTTON, CPFS_HIDDEN);

        // Show password field again
        _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_PASSWORD, CPFS_DISPLAY_IN_SELECTED_TILE);
    }
    
    return S_OK;
}

HRESULT CustomCredential::ConvertBase64ToBitmap(const std::string& base64Data, HBITMAP* phBitmap)
{
    if (!phBitmap) return E_POINTER;

    *phBitmap = nullptr;

    // Convert to wide string for NetworkService
    int len = MultiByteToWideChar(CP_UTF8, 0, base64Data.c_str(), -1, nullptr, 0);
    if (len == 0) return E_FAIL;

    std::wstring wideBase64(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, base64Data.c_str(), -1, &wideBase64[0], len);
    wideBase64.resize(len - 1); // Remove null terminator

    // Use NetworkService to create QR code bitmap
    NetworkService& networkService = NetworkService::GetInstance();
    *phBitmap = networkService.CreateQRCodeBitmap(wideBase64);

    if (*phBitmap)
    {
        OutputDebugStringW(L"[2FA-DEBUG] Successfully created QR code bitmap\n");
        return S_OK;
    }
    else
    {
        OutputDebugStringW(L"[2FA-DEBUG] Failed to create QR code bitmap, creating placeholder\n");

        // Create a placeholder bitmap if QR code creation fails
        HDC hdc = GetDC(nullptr);
        if (!hdc) return E_FAIL;

        // Create a 192x192 placeholder bitmap (standard credential provider image size)
        *phBitmap = CreateCompatibleBitmap(hdc, 192, 192);
        ReleaseDC(nullptr, hdc);

        return *phBitmap ? S_OK : E_FAIL;
    }
}

//
// IConnectableCredentialProviderCredential::Connect
//
// Called by Windows LogonUI AFTER SetSelected() and BEFORE GetSerialization().
// This is the officially supported location for long-running authentication operations.
//
// On a submit in the password step, Connect() first has Windows check the
// password (CheckPassword). Without the right password it does nothing else,
// and GetSerialization() reports the refusal.
//
// A user whose second factor is a YubiKey that the client reads (seamless
// sign-in) needs the key now. If it is not connected, Connect() asks for it
// and waits (WaitForYubiKey), like Windows waits for a smart card. Cancelling
// leads to the code step, where the user can type a code of another second
// factor instead.
//
// Flow for YubiKey with touch_policy="ALWAYS":
//   1. SetSelected() pre-fetches user status (including touch_policy) into _smartLoginFlow
//   2. Connect() is called, checks the password and then _smartLoginFlow.touch_policy
//   3. If touch_policy is "ALWAYS":
//      - Shows status message "Please touch your YubiKey when it blinks..."
//      - Starts background thread to perform YubiKey OATH operation (which blocks waiting for touch)
//      - Polls IQueryContinueWithStatus::QueryContinue() to allow user to cancel
//      - Stores generated OTP code in _threadOtpCode for later use
//   4. GetSerialization() retrieves the stored OTP code and performs authentication
//
// For YubiKey with touch_policy="NEVER", Connect() only checks the password and
// GetSerialization() generates the code directly (no user interaction needed).
//
HRESULT CustomCredential::Connect(_In_ IQueryContinueWithStatus* pqcws)
{
    OutputDebugStringW(L"[2FA-DEBUG] Connect called\n");

    if (HasAcceptedCode())
    {
        return S_OK; // password and code are checked
    }

    // Password step: Windows checks the password before anything of the second
    // factor happens. GetSerialization() reports a refusal.
    if (!_fPasswordValidated)
    {
        _fPasswordChecked = false; // a new submit gets a new verdict

        // "Other user" tile: the account is known only now
        if (_fUserNameFromField && FAILED(ResolveTypedUserName()))
        {
            return S_OK;
        }

        pqcws->SetStatusMessage(L"Checking your password...");
        if (!CheckPassword())
        {
            OutputDebugStringW(L"[2FA-DEBUG] Windows refused the password - skipping Connect handling\n");
            return S_OK;
        }

        // "Other user" tile: SetSelected could not pre-fetch
        if (_fUserNameFromField)
        {
            PrefetchUserStatus();
        }
    }

    // A sign-in or unlock that does not ask for the second factor needs no YubiKey touch
    if (!_fPasswordValidated && CanSkipSecondFactor(_smartLoginFlow))
    {
        OutputDebugStringW(L"[2FA-DEBUG] The policy does not ask for the second factor now, skipping Connect handling\n");
        return S_OK;
    }

    // Only a sign-in with a YubiKey that the client reads itself needs anything
    // here: for the server, or for this machine while the server cannot be
    // reached (the newer finding, see UpdateOfflineYubiKey)
    const bool fOffline = _fOfflineYubiKey;
    if (!fOffline && (!_smartLoginFlow.success || !_smartLoginFlow.seamless_auth || !_smartLoginFlow.requires_2fa || _smartLoginFlow.is_locked))
    {
        return S_OK;
    }
    const bool fTouch = fOffline ? _fOfflineYubiKeyTouch : _smartLoginFlow.touch_policy == L"ALWAYS";

    // Code step with a code typed in: the user signs in with another second factor
    if (HasTypedCode())
    {
        return S_OK;
    }

    // The window asks for the key (OpenCodeWindow). Without it, this does.
    if (CodePrompt::IsEnabled() && !_fCodeWindowFailed)
    {
        return S_OK;
    }

    // The key is not connected: ask for it and wait. When the user cancels,
    // GetSerialization shows the code step; a submit that follows a cancel does
    // not wait again, so that the code step is reached in any case.
    if (!IsYubiKeyConnected() && (_fYubiKeyWaitCancelled || !WaitForYubiKey(pqcws)))
    {
        _fYubiKeyWaitCancelled = true;
        return S_OK;
    }

    // Without touch, GetSerialization reads the code
    if (!fTouch)
    {
        OutputDebugStringW(L"[2FA-DEBUG] Touch policy not ALWAYS, skipping Connect handling\n");
        return S_OK;
    }

    // Check if we already have a valid OTP code from a previous Connect() call
    EnterCriticalSection(&_csThreadData);
    bool alreadyHaveCode = _threadSuccess && !_threadOtpCode.empty() && _fThreadCodeOffline == fOffline;
    LeaveCriticalSection(&_csThreadData);

    if (alreadyHaveCode)
    {
        OutputDebugStringW(L"[2FA-DEBUG] Already have YubiKey code from previous Connect() call\n");
        pqcws->SetStatusMessage(L"YubiKey authenticated successfully!");
        return S_OK;
    }

    // The account signing in
    const AccountIdentity& account = Account();

    // Show status message to user
    pqcws->SetStatusMessage(L"Please touch your YubiKey when it blinks...");
    OutputDebugStringW(L"[2FA-DEBUG] Showing touch prompt via Connect\n");

    // The YubiKey OATH credential is named username@domain (see AccountIdentity.h)
    const std::wstring oathName = account.OathCredentialName();
    int len = WideCharToMultiByte(CP_UTF8, 0, oathName.c_str(), -1, NULL, 0, NULL, NULL);
    std::string credentialName(len, 0);
    WideCharToMultiByte(CP_UTF8, 0, oathName.c_str(), -1, &credentialName[0], len, NULL, NULL);
    if (!credentialName.empty() && credentialName.back() == '\0') {
        credentialName.pop_back();
    }

    // Create thread data
    YubiKeyThreadData* pThreadData = new YubiKeyThreadData;
    pThreadData->pThis = this;
    pThreadData->credentialName = credentialName;
    pThreadData->offline = fOffline;

    // Reset thread state
    EnterCriticalSection(&_csThreadData);
    _threadComplete = false;
    _threadSuccess = false;
    _threadOtpCode.clear();
    LeaveCriticalSection(&_csThreadData);

    // Start the YubiKey thread
    _hYubiKeyThread = CreateThread(NULL, 0, YubiKeyOATHThread, pThreadData, 0, NULL);
    if (!_hYubiKeyThread)
    {
        OutputDebugStringW(L"[2FA-DEBUG] Failed to create YubiKey thread\n");
        delete pThreadData;
        pqcws->SetStatusMessage(L"Failed to start YubiKey authentication.");
        return E_FAIL;
    }

    // Poll for completion while checking if user wants to cancel
    OutputDebugStringW(L"[2FA-DEBUG] Polling for YubiKey thread completion\n");
    HRESULT hrContinue = S_OK;
    bool threadFinished = false;

    while (!threadFinished && hrContinue == S_OK)
    {
        // Check if thread completed
        EnterCriticalSection(&_csThreadData);
        threadFinished = _threadComplete;
        LeaveCriticalSection(&_csThreadData);

        if (!threadFinished)
        {
            // Check if user wants to cancel
            hrContinue = pqcws->QueryContinue();

            if (hrContinue != S_OK)
            {
                OutputDebugStringW(L"[2FA-DEBUG] User cancelled or system requested stop\n");
                // User clicked Cancel or system wants us to stop
                break;
            }

            // Sleep briefly to avoid busy-waiting
            Sleep(100);
        }
    }

    // Wait for thread to finish (with timeout)
    DWORD waitResult = WaitForSingleObject(_hYubiKeyThread, 5000);

    if (waitResult == WAIT_TIMEOUT)
    {
        OutputDebugStringW(L"[2FA-DEBUG] YubiKey thread timed out in Connect\n");
        CloseHandle(_hYubiKeyThread);
        _hYubiKeyThread = nullptr;

        pqcws->SetStatusMessage(L"YubiKey authentication timed out.");
        return E_FAIL;
    }

    CloseHandle(_hYubiKeyThread);
    _hYubiKeyThread = nullptr;

    // Check if user cancelled
    if (hrContinue != S_OK)
    {
        OutputDebugStringW(L"[2FA-DEBUG] Operation was cancelled by user\n");
        return E_ABORT;
    }

    // Check thread result
    EnterCriticalSection(&_csThreadData);
    bool success = _threadSuccess;
    std::wstring otpCode = _threadOtpCode;
    LeaveCriticalSection(&_csThreadData);

    if (!success || otpCode.empty())
    {
        // GetSerialization says why and shows the code step (ReadYubiKeyForSubmit)
        OutputDebugStringW(L"[2FA-DEBUG] YubiKey thread failed to generate code\n");
        return S_OK;
    }

    OutputDebugStringW(L"[2FA-DEBUG] YubiKey code generated successfully\n");
    pqcws->SetStatusMessage(L"YubiKey authenticated successfully!");

    return S_OK;
}

//
// IConnectableCredentialProviderCredential::Disconnect
//
// Called to clean up connection resources
//
HRESULT CustomCredential::Disconnect()
{
    OutputDebugStringW(L"[2FA-DEBUG] Disconnect called\n");

    // Clean up any YubiKey thread resources
    if (_hYubiKeyThread)
    {
        WaitForSingleObject(_hYubiKeyThread, 5000);
        CloseHandle(_hYubiKeyThread);
        _hYubiKeyThread = nullptr;
    }

    // Reset thread state
    EnterCriticalSection(&_csThreadData);
    _threadComplete = false;
    _threadSuccess = false;
    _threadOtpCode.clear();
    LeaveCriticalSection(&_csThreadData);

    return S_OK;
}

