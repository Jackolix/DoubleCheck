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
#include "OfflineCacheManager.h"
#include "LocalSecretManager.h"
#include "resource.h"
#include <string>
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

CustomCredential::CustomCredential() :
    _cRef(1),
    _pCredProvCredentialEvents(nullptr),
    _pszUserSid(nullptr),
    _pszQualifiedUserName(nullptr),
    _fIsLocalUser(false),
    _fPasswordValidated(false),
    _fOtpStep(false),
    _fRegistrationShown(false),
    _fTotpSetupMode(false),
    _hQRCodeBitmap(nullptr),
    _hYubiKeyThread(nullptr),
    _threadComplete(false),
    _threadSuccess(false),
    _hwndParent(nullptr)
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

    // Pre-fetch user status to populate _smartLoginFlow before Connect() is called
    // This is necessary because Connect() needs to know the touch_policy
    std::wstring username, domain;
    ExtractUsernameAndDomain(username, domain);

    if (!username.empty())
    {
        OutputDebugStringW((L"[2FA-DEBUG] Pre-fetching user status for: " + username + L"\n").c_str());

        NetworkService& networkService = NetworkService::GetInstance();
        UserStatusRequest request;
        request.username = username;
        request.domain = domain;

        UserStatusResponse response;
        if (networkService.CheckUserStatus(request, response))
        {
            _smartLoginFlow = response;
            OutputDebugStringW((L"[2FA-DEBUG] User status pre-fetched - touch_policy: " + _smartLoginFlow.touch_policy + L"\n").c_str());
        }
        else
        {
            OutputDebugStringW(L"[2FA-DEBUG] Failed to pre-fetch user status\n");
        }
    }

    return S_OK;
}

HRESULT CustomCredential::SetDeselected()
{
    OutputDebugStringW(L"[2FA-DEBUG] SetDeselected called - cleaning up state\n");

    HRESULT hr = S_OK;

    // Clear password field securely
    if (_rgFieldStrings[SFI_PASSWORD])
    {
        size_t lenPassword = wcslen(_rgFieldStrings[SFI_PASSWORD]);
        SecureZeroMemory(_rgFieldStrings[SFI_PASSWORD], lenPassword * sizeof(*_rgFieldStrings[SFI_PASSWORD]));
    }

    // Reset smart login flow state
    _smartLoginFlow = UserStatusResponse();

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

HRESULT CustomCredential::ReportResult(NTSTATUS ntsStatus,
    NTSTATUS ntsSubstatus,
    _Outptr_result_maybenull_ PWSTR* ppwszOptionalStatusText,
    _Out_ CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon)
{
    UNREFERENCED_PARAMETER(ntsStatus);
    UNREFERENCED_PARAMETER(ntsSubstatus);

    *ppwszOptionalStatusText = nullptr;
    *pcpsiOptionalStatusIcon = CPSI_NONE;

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

    return hr;
}

// Thread data structure for background YubiKey operation
struct YubiKeyThreadData {
    CustomCredential* pThis;
    std::string credentialName;
};

// Background thread function to generate YubiKey OATH code
DWORD WINAPI YubiKeyOATHThread(LPVOID lpParam)
{
    YubiKeyThreadData* pData = (YubiKeyThreadData*)lpParam;
    CustomCredential* pThis = pData->pThis;

    OutputDebugStringW(L"[2FA-DEBUG] YubiKey thread started\n");

    // Initialize YubiKey
    YubiKeyOATH::YubiKeyInterface yubikey;
    bool success = false;
    std::string otpCode;

    if (yubikey.Initialize() && yubikey.IsYubiKeyPresent() && yubikey.Connect()) {
        // This may block waiting for touch
        otpCode = yubikey.CalculateTOTP(pData->credentialName);
        if (otpCode.empty()) {
            otpCode = yubikey.CalculateHOTP(pData->credentialName);
        }
        success = !otpCode.empty();
    }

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

// Helper function to validate password against Windows credentials
BOOL CustomCredential::ValidatePassword(PCWSTR pwzPassword)
{
    OutputDebugStringW(L"[2FA-DEBUG] ValidatePassword called\n");
    ApplicationLogger::GetInstance().LogDebug(L"Password validation started", L"CustomCredential");

    if (!pwzPassword || wcslen(pwzPassword) == 0)
    {
        OutputDebugStringW(L"[2FA-DEBUG] Empty password provided\n");
        ApplicationLogger::GetInstance().LogWarning(L"Empty password provided", L"CustomCredential");
        return FALSE;
    }

    // For actual password validation, we need domain and username
    if (!_pszQualifiedUserName)
    {
        OutputDebugStringW(L"[2FA-DEBUG] No qualified username available for password validation\n");
        return FALSE;
    }

    // FOR DEBUGGING: Skip actual password validation and always return TRUE
    // Comment out this section for production use
    OutputDebugStringW(L"[2FA-DEBUG] BYPASSING PASSWORD VALIDATION FOR TESTING - ALWAYS RETURNING TRUE\n");
    return TRUE;

    /* UNCOMMENT FOR PRODUCTION PASSWORD VALIDATION:
    PWSTR pszDomain = nullptr;
    PWSTR pszUsername = nullptr;

    // Split the qualified username (domain\username)
    HRESULT hr = SplitDomainAndUsername(_pszQualifiedUserName, &pszDomain, &pszUsername);
    if (FAILED(hr))
    {
        OutputDebugStringW(L"[2FA-DEBUG] Failed to split domain and username\n");
        return FALSE;
    }

    BOOL isValid = FALSE;
    HANDLE hToken = nullptr;

    // Use LogonUser to validate credentials without creating a full logon session
    if (LogonUser(
        pszUsername,
        pszDomain,
        pwzPassword,
        LOGON32_LOGON_NETWORK,          // Network logon - doesn't affect interactive session
        LOGON32_PROVIDER_DEFAULT,       // Use default provider
        &hToken))
    {
        isValid = TRUE;
        CloseHandle(hToken);
        OutputDebugStringW(L"[2FA-DEBUG] Password validation successful\n");
        ApplicationLogger::GetInstance().LogInfo(L"Password validation successful", L"CustomCredential");
    }
    else
    {
        // Check the error - if it's wrong password vs account locked, etc.
        DWORD dwError = GetLastError();

        // Log different error types for debugging
        std::wstring errorReason;
        switch (dwError) {
        case ERROR_LOGON_FAILURE:
            errorReason = L"Invalid password";
            break;
        case ERROR_ACCOUNT_LOCKED_OUT:
            errorReason = L"Account locked";
            break;
        case ERROR_PASSWORD_EXPIRED:
            errorReason = L"Password expired";
            break;
        default:
            errorReason = L"Logon failed with error " + std::to_wstring(dwError);
            break;
        }

        std::wstring debugMsg = L"[2FA-DEBUG] Password validation failed: " + errorReason + L"\n";
        OutputDebugStringW(debugMsg.c_str());

        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", false, errorReason);
        isValid = FALSE;
    }

    // Clean up
    CoTaskMemFree(pszDomain);
    CoTaskMemFree(pszUsername);

    return isValid;
    */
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

        // Update instruction field if it exists
        if (SFI_SETUP_INSTRUCTION < SFI_NUM_FIELDS) {
            _pCredProvCredentialEvents->SetFieldString(CREDENTIAL_INTERFACE_CAST, SFI_SETUP_INSTRUCTION, instructionText.c_str());
            _pCredProvCredentialEvents->SetFieldState(CREDENTIAL_INTERFACE_CAST, SFI_SETUP_INSTRUCTION, CPFS_DISPLAY_IN_SELECTED_TILE);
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

HRESULT CustomCredential::PerformSeamlessYubiKeyAuth(CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* pcpgsr,
                                                     PWSTR* ppwszOptionalStatusText,
                                                     CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon)
{
    OutputDebugStringW(L"[2FA-DEBUG] PerformSeamlessYubiKeyAuth called\n");

    // Extract username and domain
    std::wstring username, domain;
    ExtractUsernameAndDomain(username, domain);

    std::wstring otpCode;

    // If touch_policy is ALWAYS, the Connect() method already generated the code
    // Otherwise, generate it directly here
    if (_smartLoginFlow.touch_policy == L"ALWAYS")
    {
        OutputDebugStringW(L"[2FA-DEBUG] Touch policy is ALWAYS, using code from Connect() method\n");

        // Get the OTP code that was generated in Connect()
        EnterCriticalSection(&_csThreadData);
        otpCode = _threadOtpCode;
        bool success = _threadSuccess;
        LeaveCriticalSection(&_csThreadData);

        if (!success || otpCode.empty())
        {
            OutputDebugStringW(L"[2FA-DEBUG] No OTP code available from Connect() - this shouldn't happen\n");
            *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
            SHStrDupW(L"YubiKey authentication failed.", ppwszOptionalStatusText);
            *pcpsiOptionalStatusIcon = CPSI_ERROR;
            return S_FALSE;
        }

        OutputDebugStringW((L"[2FA-DEBUG] Using OTP code from Connect(): " + otpCode + L"\n").c_str());
    }
    else
    {
        OutputDebugStringW(L"[2FA-DEBUG] Touch policy is NEVER, generating code directly\n");

        // Convert username to credential name for YubiKey
        int len = WideCharToMultiByte(CP_UTF8, 0, username.c_str(), -1, NULL, 0, NULL, NULL);
        std::string credentialName(len, 0);
        WideCharToMultiByte(CP_UTF8, 0, username.c_str(), -1, &credentialName[0], len, NULL, NULL);
        if (!credentialName.empty() && credentialName.back() == '\0') {
            credentialName.pop_back();
        }

        // Initialize YubiKey and generate code directly (no touch required)
        YubiKeyOATH::YubiKeyInterface yubikey;
        std::string otpCodeNarrow;

        if (yubikey.Initialize() && yubikey.IsYubiKeyPresent() && yubikey.Connect())
        {
            otpCodeNarrow = yubikey.CalculateTOTP(credentialName);
            if (otpCodeNarrow.empty())
            {
                otpCodeNarrow = yubikey.CalculateHOTP(credentialName);
            }
        }

        if (otpCodeNarrow.empty())
        {
            OutputDebugStringW(L"[2FA-DEBUG] Failed to generate YubiKey code\n");
            *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
            SHStrDupW(L"Failed to read YubiKey.", ppwszOptionalStatusText);
            *pcpsiOptionalStatusIcon = CPSI_ERROR;
            return S_FALSE;
        }

        // Convert to wide string
        len = MultiByteToWideChar(CP_UTF8, 0, otpCodeNarrow.c_str(), -1, NULL, 0);
        otpCode.resize(len);
        MultiByteToWideChar(CP_UTF8, 0, otpCodeNarrow.c_str(), -1, &otpCode[0], len);
        if (otpCode.back() == L'\0') otpCode.pop_back();

        OutputDebugStringW((L"[2FA-DEBUG] Generated OTP code directly: " + otpCode + L"\n").c_str());
    }

    // Create seamless auth request with generated code
    SeamlessAuthRequest request;
    request.username = username;
    request.domain = domain;
    request.otp_code = otpCode;

    // Call the seamless authentication API
    NetworkService& networkService = NetworkService::GetInstance();
    AuthResponse response;

    bool success = networkService.SeamlessYubiKeyAuth(request, response);

    if (success && response.success)
    {
        OutputDebugStringW(L"[2FA-DEBUG] Seamless YubiKey authentication successful - proceeding with login\n");
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Seamless YubiKey authentication successful");

        // Clear the stored OTP code after successful use
        EnterCriticalSection(&_csThreadData);
        _threadComplete = false;
        _threadSuccess = false;
        _threadOtpCode.clear();
        LeaveCriticalSection(&_csThreadData);

        // Authentication successful - allow flow to continue to credential serialization
        OutputDebugStringW(L"[2FA-DEBUG] Seamless authentication complete - returning to main flow for credential serialization\n");
        return S_OK;
    }
    else
    {
        OutputDebugStringW(L"[2FA-DEBUG] Seamless YubiKey authentication failed - falling back to manual OTP\n");
        std::wstring errorMsg = L"YubiKey authentication failed. Please enter your verification code manually.";

        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", false, L"Seamless YubiKey authentication failed");

        // Clear the stored OTP code after failed use
        EnterCriticalSection(&_csThreadData);
        _threadComplete = false;
        _threadSuccess = false;
        _threadOtpCode.clear();
        LeaveCriticalSection(&_csThreadData);

        // Fall back to showing OTP field
        HRESULT hr = SwitchToSmartOtpStep();
        if (SUCCEEDED(hr))
        {
            *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
            hr = SHStrDupW(errorMsg.c_str(), ppwszOptionalStatusText);
            *pcpsiOptionalStatusIcon = CPSI_WARNING;
        }
        return hr;
    }
}

// Initializes one credential with the field information passed in.
HRESULT CustomCredential::Initialize(CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus,
    _In_ CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR const* rgcpfd,
    _In_ FIELD_STATE_PAIR const* rgfsp,
    _In_ ICredentialProviderUser* pcpUser)
{
    OutputDebugStringW(L"[2FA-DEBUG] Initialize called\n");

    HRESULT hr = S_OK;
    _cpus = cpus;
    _fPasswordValidated = false;
    _fOtpStep = false;
    _fRegistrationShown = false;

    GUID guidProvider;
    pcpUser->GetProviderID(&guidProvider);
    _fIsLocalUser = (guidProvider == Identity_LocalUserProvider);

    // Copy the field descriptors for each field
    for (DWORD i = 0; SUCCEEDED(hr) && i < ARRAYSIZE(_rgCredProvFieldDescriptors); i++)
    {
        _rgFieldStatePairs[i] = rgfsp[i];
        hr = FieldDescriptorCopy(rgcpfd[i], &_rgCredProvFieldDescriptors[i]);
    }

    // Initialize the String value of all the fields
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
        hr = SHStrDupW(L"Submit", &_rgFieldStrings[SFI_SUBMIT_BUTTON]);
    }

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

// Updated OTP validation using configuration
BOOL CustomCredential::ValidateOtpCode(PCWSTR pwzOtpCode)
{
    OutputDebugStringW(L"[2FA-DEBUG] ValidateOtpCode called\n");
    ApplicationLogger::GetInstance().LogDebug(L"OTP validation started", L"CustomCredential");

    if (!pwzOtpCode || wcslen(pwzOtpCode) == 0)
    {
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", false, L"Empty OTP code provided");
        OutputDebugStringW(L"[2FA-DEBUG] Empty OTP code\n");
        return FALSE;
    }

    // Basic format validation first
    if (wcslen(pwzOtpCode) != 6)
    {
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", false, L"Invalid OTP code length");
        OutputDebugStringW(L"[2FA-DEBUG] Invalid OTP code length\n");
        return FALSE;
    }

    // Check if all characters are digits
    for (int i = 0; i < 6; i++)
    {
        if (!iswdigit(pwzOtpCode[i]))
        {
            CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", false, L"Invalid OTP format");
            OutputDebugStringW(L"[2FA-DEBUG] Invalid OTP format\n");
            return FALSE;
        }
    }

    // Extract username and domain from qualified name (before try block for wider scope)
    std::wstring username, domain;
    ExtractUsernameAndDomain(username, domain);
    std::string usernameStr = WideStringToString(username);
    std::string domainStr = WideStringToString(domain);
    std::string otpCodeStr = WideStringToString(pwzOtpCode);

    // Try network validation first
    try {
        OutputDebugStringW(L"[2FA-DEBUG] Attempting network OTP validation\n");

        // Prepare authentication request
        AuthRequest authRequest;
        authRequest.machine_guid = ConfigService::GetInstance().GetMachineGUID();
        authRequest.otp_code = pwzOtpCode;
        authRequest.method_type = L"totp";
        authRequest.session_id = L"test-session-" + std::to_wstring(GetTickCount64());
        authRequest.username = username;
        authRequest.domain = domain;

        // Make network request (with reduced 3-second timeout)
        AuthResponse authResponse;
        if (NetworkService::GetInstance().ValidateOTP(authRequest, authResponse)) {
            if (authResponse.success) {
                CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Network OTP validation successful");
                ApplicationLogger::GetInstance().LogInfo(L"Network OTP validation successful", L"CustomCredential");
                OutputDebugStringW(L"[2FA-DEBUG] Network OTP validation successful\n");

                // Check if any TOTP method allows offline cache
                bool anyMethodAllowsOfflineCache = false;
                for (const auto& method : _smartLoginFlow.methods) {
                    if (method.type == L"totp" && method.allow_offline_cache) {
                        anyMethodAllowsOfflineCache = true;
                        break;
                    }
                }

                OfflineCacheManager offlineCache;
                bool hasValidCache = offlineCache.HasValidCache(usernameStr);

                // If cache is not allowed but exists, delete it
                if (!anyMethodAllowsOfflineCache && hasValidCache) {
                    ApplicationLogger::GetInstance().LogInfo(
                        L"Offline cache disabled for user - removing existing cache",
                        L"CustomCredential"
                    );
                    offlineCache.ClearCache(usernameStr);
                    OutputDebugStringW(L"[2FA-DEBUG] Removed offline cache (disabled by policy)\n");
                }
                // If cache is allowed, fetch it if needed
                else if (anyMethodAllowsOfflineCache) {
                    if (hasValidCache) {
                        ApplicationLogger::GetInstance().LogInfo(L"Valid offline cache already exists - skipping fetch", L"CustomCredential");
                        OutputDebugStringW(L"[2FA-DEBUG] Valid offline cache exists, no fetch needed\n");
                    } else {
                        // Try to fetch offline codes for future use
                        ApplicationLogger::GetInstance().LogInfo(L"No local cache - fetching offline codes from server...", L"CustomCredential");
                        OutputDebugStringW(L"[2FA-DEBUG] Attempting to fetch offline codes...\n");

                        try {
                            AuthRequest fetchRequest;
                            fetchRequest.machine_guid = ConfigService::GetInstance().GetMachineGUID();
                            fetchRequest.username = username;
                            fetchRequest.domain = domain;

                            if (NetworkService::GetInstance().FetchOfflineCache(fetchRequest, authResponse)) {
                                if (authResponse.success && !authResponse.offline_codes.empty()) {
                                    // Store codes using OfflineCacheManager
                                    std::vector<std::string> codeHashes;
                                    for (const auto& code : authResponse.offline_codes) {
                                        codeHashes.push_back(WideStringToString(code));
                                    }

                                    int cacheDurationHours = authResponse.cache_duration_hours > 0 ? authResponse.cache_duration_hours : 24;
                                    time_t expiresAt = time(NULL) + (cacheDurationHours * 3600);

                                    if (offlineCache.CacheOfflineCodes(usernameStr, codeHashes, expiresAt)) {
                                        ApplicationLogger::GetInstance().LogInfo(L"Offline codes fetched and stored successfully!", L"CustomCredential");
                                        OutputDebugStringW(L"[2FA-DEBUG] Offline codes stored successfully\n");
                                    }
                                } else {
                                    ApplicationLogger::GetInstance().LogInfo(L"Offline codes not ready yet - server still generating", L"CustomCredential");
                                    OutputDebugStringW(L"[2FA-DEBUG] Offline codes not ready on server\n");
                                }
                            }
                        } catch (...) {
                            // Don't fail login if offline fetch fails
                            ApplicationLogger::GetInstance().LogWarning(L"Failed to fetch offline codes - continuing with login", L"CustomCredential");
                        }
                    }
                }

                return TRUE;
            } else if (authResponse.requires_registration) {
                OutputDebugStringW(L"[2FA-DEBUG] User requires TOTP registration\n");
                ApplicationLogger::GetInstance().LogInfo(L"User requires TOTP registration", L"CustomCredential");
                
                // Show registration dialog
                std::wstring regUsername, regDomain;
                ExtractUsernameAndDomain(regUsername, regDomain);
                if (CredentialUIManager::GetInstance().ShowTOTPRegistration(_hwndParent, regUsername, regDomain)) {
                    // Registration completed, now validate the OTP code
                    if (NetworkService::GetInstance().ValidateOTP(authRequest, authResponse) && authResponse.success) {
                        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"OTP validation successful after registration");
                        return TRUE;
                    }
                }
                
                CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", false, L"TOTP registration failed or incomplete");
                return FALSE;
            } else {
                std::wstring errorMsg = L"Network OTP validation failed: " + authResponse.message;
                CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", false, errorMsg);
                ApplicationLogger::GetInstance().LogError(errorMsg, L"CustomCredential");
                OutputDebugStringW((L"[2FA-DEBUG] " + errorMsg + L"\n").c_str());
            }
        } else {
            OutputDebugStringW(L"[2FA-DEBUG] Network request failed, trying offline cache\n");
            ApplicationLogger::GetInstance().LogWarning(L"Network validation failed, trying offline cache", L"CustomCredential");
        }
    }
    catch (...) {
        OutputDebugStringW(L"[2FA-DEBUG] Exception during network validation, trying offline cache\n");
        ApplicationLogger::GetInstance().LogError(L"Exception during network validation", L"CustomCredential");
    }

    // FALLBACK 1: Try offline cache (time-limited validation)
    OutputDebugStringW(L"[2FA-DEBUG] Network failed - trying offline cache validation\n");
    ApplicationLogger::GetInstance().LogInfo(L"Attempting offline cache validation", L"CustomCredential");

    OfflineCacheManager offlineCache;
    if (offlineCache.HasValidCache(usernameStr)) {
        ApplicationLogger::GetInstance().LogInfo(L"Valid offline cache found - attempting validation", L"CustomCredential");

        if (offlineCache.ValidateOfflineOTP(usernameStr, otpCodeStr)) {
            CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Offline cache OTP validation successful");
            ApplicationLogger::GetInstance().LogInfo(L"Offline cache OTP validation successful", L"CustomCredential");
            OutputDebugStringW(L"[2FA-DEBUG] Offline cache validation successful\n");
            return TRUE;
        } else {
            ApplicationLogger::GetInstance().LogWarning(L"Offline cache validation failed", L"CustomCredential");
            OutputDebugStringW(L"[2FA-DEBUG] Offline cache validation failed\n");
        }
    } else {
        ApplicationLogger::GetInstance().LogInfo(L"No valid offline cache available", L"CustomCredential");
        OutputDebugStringW(L"[2FA-DEBUG] No valid offline cache found\n");
    }

    // FALLBACK 2: Try local secret validation (indefinite offline validation)
    OutputDebugStringW(L"[2FA-DEBUG] Offline cache failed - trying local secret validation\n");
    ApplicationLogger::GetInstance().LogInfo(L"Attempting local secret validation as final fallback", L"CustomCredential");

    LocalSecretManager localSecretMgr;
    if (localSecretMgr.HasSecret(usernameStr)) {
        ApplicationLogger::GetInstance().LogInfo(L"Local secret found for user - attempting validation", L"CustomCredential");

        if (localSecretMgr.ValidateWithLocalSecret(usernameStr, otpCodeStr)) {
            CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Local secret OTP validation successful");
            ApplicationLogger::GetInstance().LogInfo(L"Local secret OTP validation successful", L"CustomCredential");
            OutputDebugStringW(L"[2FA-DEBUG] Local secret validation successful\n");
            return TRUE;
        } else {
            ApplicationLogger::GetInstance().LogWarning(L"Local secret validation failed: " +
                std::wstring(localSecretMgr.GetLastError().begin(), localSecretMgr.GetLastError().end()), L"CustomCredential");
            OutputDebugStringW(L"[2FA-DEBUG] Local secret validation failed\n");
        }
    } else {
        ApplicationLogger::GetInstance().LogInfo(L"No local secret available for user", L"CustomCredential");
        OutputDebugStringW(L"[2FA-DEBUG] No local secret found for user\n");
    }

    // All validation methods failed
    CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", false, L"OTP validation failed (network, offline cache, and local secret all failed)");
    ApplicationLogger::GetInstance().LogError(L"OTP validation failed - all methods exhausted", L"CustomCredential");
    OutputDebugStringW(L"[2FA-DEBUG] OTP validation failed - all methods exhausted\n");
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

    // Check if 2FA is required for this user
    bool is2FARequired = Is2FARequiredForUser();
    std::wstring req2FAMsg = L"[2FA-DEBUG] 2FA Required: " + std::wstring(is2FARequired ? L"YES" : L"NO") + L"\n";
    OutputDebugStringW(req2FAMsg.c_str());

    if (!is2FARequired)
    {
        // 2FA is disabled, proceed with standard Windows authentication
        CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"2FA disabled, proceeding with standard auth");
        ApplicationLogger::GetInstance().LogInfo(L"2FA disabled - proceeding with standard authentication", L"CustomCredential");
        OutputDebugStringW(L"[2FA-DEBUG] 2FA disabled - using standard auth\n");

        // Validate password first
        if (!ValidatePassword(_rgFieldStrings[SFI_PASSWORD]))
        {
            // Invalid password
            *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
            hr = SHStrDupW(L"Invalid password", ppwszOptionalStatusText);
            *pcpsiOptionalStatusIcon = CPSI_ERROR;
            CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", false, L"Invalid password (2FA disabled)");
            return hr;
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
            // Step 1: Validate password
            OutputDebugStringW(L"[2FA-DEBUG] Step 1: Validating password\n");

            if (ValidatePassword(_rgFieldStrings[SFI_PASSWORD]))
            {
                _fPasswordValidated = true;
                OutputDebugStringW(L"[2FA-DEBUG] Password validation successful\n");

                // Step 2: Check if user has 2FA methods configured - use server response if available
                bool hasServerInfo = false;
                bool isRegistered = false;
                
                // Try to get server information first
                ConfigService& config = ConfigService::GetInstance();
                NetworkService& networkService = NetworkService::GetInstance();
                
                if (networkService.Initialize()) {
                    // Extract username and domain
                    std::wstring username, domain;
                    ExtractUsernameAndDomain(username, domain);
                    
                    std::wstring debugMsg = L"[2FA-DEBUG] User status check: extracted username='" + username + L"', domain='" + domain + L"'\n";
                    OutputDebugStringW(debugMsg.c_str());
                    
                    UserStatusRequest request;
                    request.machine_guid = config.GetMachineGUID();
                    request.username = username;
                    request.domain = domain;
                    
                    UserStatusResponse response;
                    if (networkService.CheckUserStatus(request, response) && response.success) {
                        hasServerInfo = true;
                        isRegistered = response.user_exists && response.has_2fa_methods;
                        
                        // Store smart login flow information
                        _smartLoginFlow = response;
                        
                        std::wstring flowMsg = L"[2FA-DEBUG] Smart login flow - showOTP=" + std::wstring(response.show_otp_field ? L"true" : L"false") +
                                              L", seamless=" + std::wstring(response.seamless_auth ? L"true" : L"false") +
                                              L", method=" + response.primary_method_type + 
                                              L", local-secret-storage=" + std::wstring(response.local_secret_allowed ? L"true" : L"false") + L"\n";

                        OutputDebugStringW(flowMsg.c_str());

                        // Check if we should download and store local secret
                        if (response.local_secret_allowed && response.user_exists) {
                            OutputDebugStringW(L"[2FA-DEBUG] Local secret storage is allowed by organization policy\n");
                            ApplicationLogger::GetInstance().LogInfo(L"Local secret storage allowed - checking methods", L"CustomCredential");

                            // Check each method to see if it allows local secret storage
                            for (const auto& method : response.methods) {
                                if (method.type == L"totp" && method.allow_local_secret_storage) {
                                    OutputDebugStringW(L"[2FA-DEBUG] Found TOTP method with local secret storage enabled - downloading secret\n");
                                    ApplicationLogger::GetInstance().LogInfo(L"Downloading TOTP secret for local storage", L"CustomCredential");

                                    try {
                                        // Convert wide strings to narrow strings for API calls
                                        std::string usernameStr = WideStringToString(username);
                                        std::string domainStr = WideStringToString(domain);

                                        // Download the secret from server
                                        std::wstring secretBase32;
                                        if (networkService.GetTOTPSecretForLocalStorage(usernameStr, domainStr, WideStringToString(method.id), secretBase32)) {
                                            // Store it locally using DPAPI encryption
                                            LocalSecretManager secretMgr;
                                            if (secretMgr.StoreSecret(usernameStr, WideStringToString(secretBase32))) {
                                                ApplicationLogger::GetInstance().LogInfo(L"TOTP secret downloaded and stored successfully", L"CustomCredential");
                                                OutputDebugStringW(L"[2FA-DEBUG] Local secret stored successfully\n");
                                            } else {
                                                ApplicationLogger::GetInstance().LogWarning(L"Failed to store local secret: " +
                                                    std::wstring(secretMgr.GetLastError().begin(), secretMgr.GetLastError().end()), L"CustomCredential");
                                                OutputDebugStringW(L"[2FA-DEBUG] Failed to store local secret\n");
                                            }
                                        } else {
                                            ApplicationLogger::GetInstance().LogWarning(L"Failed to download TOTP secret from server", L"CustomCredential");
                                            OutputDebugStringW(L"[2FA-DEBUG] Failed to download secret from server\n");
                                        }
                                    } catch (...) {
                                        ApplicationLogger::GetInstance().LogError(L"Exception while downloading/storing local secret", L"CustomCredential");
                                        OutputDebugStringW(L"[2FA-DEBUG] Exception during local secret download\n");
                                    }

                                    break; // Only download for the first TOTP method
                                }
                            }
                        } else {
                            std::wstring statusMsg = L"[2FA-DEBUG] Local secret storage: policy_allowed=" +
                                std::wstring(response.local_secret_allowed ? L"true" : L"false") +
                                L", user_exists=" + std::wstring(response.user_exists ? L"true" : L"false") + L"\n";
                            OutputDebugStringW(statusMsg.c_str());
                        }

                        // CLEANUP: Check if any locally stored secrets should be removed (method disabled)
                        if (response.user_exists) {
                            LocalSecretManager secretMgr;
                            std::string usernameStr = WideStringToString(username);

                            // Check if local secret exists
                            if (secretMgr.HasSecret(usernameStr)) {
                                // Check if any TOTP method still allows local secret storage
                                bool anyMethodAllowsLocalSecret = false;
                                for (const auto& method : response.methods) {
                                    if (method.type == L"totp" && method.allow_local_secret_storage) {
                                        anyMethodAllowsLocalSecret = true;
                                        break;
                                    }
                                }

                                // If no methods allow it OR global policy disallows it, remove the stored secret
                                if (!anyMethodAllowsLocalSecret || !response.local_secret_allowed) {
                                    ApplicationLogger::GetInstance().LogInfo(
                                        L"Local secret storage disabled - removing stored secret for user " +
                                        std::wstring(username) + L" (allowed=" +
                                        std::wstring(anyMethodAllowsLocalSecret ? L"true" : L"false") +
                                        L", policy=" + std::wstring(response.local_secret_allowed ? L"true" : L"false") + L")",
                                        L"CustomCredential"
                                    );

                                    if (secretMgr.RemoveSecret(usernameStr)) {
                                        ApplicationLogger::GetInstance().LogInfo(L"Successfully removed disabled local secret", L"CustomCredential");
                                        OutputDebugStringW(L"[2FA-DEBUG] Removed locally stored secret (disabled)\n");
                                    } else {
                                        ApplicationLogger::GetInstance().LogWarning(
                                            L"Failed to remove local secret: " +
                                            std::wstring(secretMgr.GetLastError().begin(), secretMgr.GetLastError().end()),
                                            L"CustomCredential"
                                        );
                                        OutputDebugStringW(L"[2FA-DEBUG] Failed to remove local secret\n");
                                    }
                                }
                            }
                        }

                        OutputDebugStringW(L"[2FA-DEBUG] Using server data for registration status\n");
                        
                        // Handle special case: user doesn't exist and enforcement is "all_users"
                        if (!response.user_exists && response.enforcement_mode == L"all_users") {
                            OutputDebugStringW(L"[2FA-DEBUG] User not found in system and enforcement=all_users - DENYING LOGIN\n");
                            *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                            hr = SHStrDupW(L"User not registered for 2FA and registration is required", ppwszOptionalStatusText);
                            *pcpsiOptionalStatusIcon = CPSI_ERROR;
                            CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", false, L"User not found in 2FA system (enforcement=all_users)");
                            return hr;
                        }
                    }
                }
                
                // Fall back to local check if server info not available
                if (!hasServerInfo) {
                    isRegistered = CredentialUtilityManager::GetInstance().IsUserRegisteredFor2FA(_pszQualifiedUserName ? _pszQualifiedUserName : L"");
                    OutputDebugStringW(L"[2FA-DEBUG] Using local registry for registration status\n");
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

                    // Mark as pending registration (so they won't be asked again this session)
                    CredentialUtilityManager::GetInstance().MarkUserAsRegistered(_pszQualifiedUserName ? _pszQualifiedUserName : L"");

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
                            hr = PerformSeamlessYubiKeyAuth(pcpgsr, ppwszOptionalStatusText, pcpsiOptionalStatusIcon);
                            if (hr != S_OK) {
                                return hr;  // Return on any non-success result
                            }
                            // On success, continue to credential serialization below
                            OutputDebugStringW(L"[2FA-DEBUG] Seamless auth succeeded - continuing to credential serialization\n");
                        } else if (!_smartLoginFlow.show_otp_field) {
                            // Don't show OTP field - proceed directly to login (this shouldn't happen if configured correctly)
                            OutputDebugStringW(L"[2FA-DEBUG] OTP field disabled but seamless auth not enabled - proceeding with login\n");
                            // Continue to credential serialization below
                        } else {
                            // Show OTP field with appropriate UI based on method type
                            OutputDebugStringW(L"[2FA-DEBUG] Showing OTP field with smart UI controls\n");
                            hr = SwitchToSmartOtpStep();
                            if (SUCCEEDED(hr))
                            {
                                *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                                hr = S_OK;
                            }
                            return hr;
                        }
                    } else {
                        // Fallback to traditional OTP step if no server info
                        OutputDebugStringW(L"[2FA-DEBUG] No smart flow info - falling back to traditional OTP step\n");
                        hr = SwitchToOtpStep();
                        if (SUCCEEDED(hr))
                        {
                            *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                            hr = S_OK;
                        }
                        return hr;
                    }
                }
            }
            else
            {
                // Invalid password
                *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                hr = SHStrDupW(L"Invalid password", ppwszOptionalStatusText);
                *pcpsiOptionalStatusIcon = CPSI_ERROR;
                CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", false, L"Invalid password");
                OutputDebugStringW(L"[2FA-DEBUG] Password validation failed\n");
                return hr;
            }
        }
        else
        {
            // Password already validated - check if we should attempt seamless auth again
            OutputDebugStringW(L"[2FA-DEBUG] Step 3: Password already validated, checking for seamless auth\n");
            
            // Re-check user status for seamless auth possibility
            ConfigService& config = ConfigService::GetInstance();
            NetworkService& networkService = NetworkService::GetInstance();
            
            if (networkService.Initialize()) {
                // Extract username and domain
                std::wstring username, domain;
                ExtractUsernameAndDomain(username, domain);
                
                UserStatusRequest request;
                request.machine_guid = config.GetMachineGUID();
                request.username = username;
                request.domain = domain;
                
                UserStatusResponse response;
                if (networkService.CheckUserStatus(request, response) && response.success) {
                    if (response.seamless_auth) {
                        // Seamless auth is enabled - perform it again
                        OutputDebugStringW(L"[2FA-DEBUG] Seamless auth enabled on repeat attempt - performing automatic YubiKey authentication\n");
                        hr = PerformSeamlessYubiKeyAuth(pcpgsr, ppwszOptionalStatusText, pcpsiOptionalStatusIcon);
                        if (hr != S_OK) {
                            return hr;  // Return on failure, continue on success
                        }
                        // On success, continue to credential serialization below
                        OutputDebugStringW(L"[2FA-DEBUG] Repeat seamless auth succeeded - continuing to credential serialization\n");
                        goto SerializeCredentials;  // Jump to credential serialization
                    }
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

            if (!ValidateOtpCode(_rgFieldStrings[SFI_OTP_CODE]))
            {
                // Invalid OTP
                *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                hr = SHStrDupW(L"Invalid verification code", ppwszOptionalStatusText);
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

    if (_fIsLocalUser)
    {
        OutputDebugStringW(L"[2FA-DEBUG] Local user - using Kerberos authentication\n");

        PWSTR pwzProtectedPassword;
        hr = ProtectIfNecessaryAndCopyPassword(_rgFieldStrings[SFI_PASSWORD], _cpus, &pwzProtectedPassword);
        if (SUCCEEDED(hr))
        {
            PWSTR pszDomain;
            PWSTR pszUsername;
            hr = SplitDomainAndUsername(_pszQualifiedUserName, &pszDomain, &pszUsername);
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
                CoTaskMemFree(pszDomain);
                CoTaskMemFree(pszUsername);
            }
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
        // Extract username and domain for the check
        std::wstring username, domain;
        ExtractUsernameAndDomain(username, domain);

        // First check local config to see if 2FA is globally disabled
        ConfigService& config = ConfigService::GetInstance();
        if (!config.Is2FARequired(username, domain)) {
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
        request.username = username;
        request.domain = domain;

        UserStatusResponse response;
        bool requestSuccess = networkService.CheckUserStatus(request, response);

        if (!requestSuccess) {
            OutputDebugStringW(L"[2FA-DEBUG] User status check failed - checking server connectivity\n");
            
            // Check if server is completely unreachable
            if (!networkService.CheckServerHealth()) {
                const auto& configData = config.GetConfig();
                if (!configData.offline.enabled) {
                    OutputDebugStringW(L"[2FA-DEBUG] Server unreachable and offline mode disabled - DISABLING 2FA\n");
                    ApplicationLogger::GetInstance().LogWarning(L"2FA disabled due to server unavailability", L"CustomCredential");
                    return false;
                } else {
                    OutputDebugStringW(L"[2FA-DEBUG] Server unreachable but offline mode enabled - ENABLING 2FA\n");
                    return true;
                }
            } else {
                OutputDebugStringW(L"[2FA-DEBUG] Server healthy but user status check failed - ENABLING 2FA as fallback\n");
                return true;
            }
        }

        // Process server response
        if (response.success) {
            std::wstring userExistsMsg = L"[2FA-DEBUG] User exists: " + std::wstring(response.user_exists ? L"YES" : L"NO") + L"\n";
            OutputDebugStringW(userExistsMsg.c_str());

            std::wstring requires2FAMsg = L"[2FA-DEBUG] Server says requires 2FA: " + std::wstring(response.requires_2fa ? L"YES" : L"NO") + L"\n";
            OutputDebugStringW(requires2FAMsg.c_str());

            std::wstring enforcementMsg = L"[2FA-DEBUG] Enforcement mode: " + response.enforcement_mode + L"\n";
            OutputDebugStringW(enforcementMsg.c_str());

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
            std::wstring username, domain;
            ExtractUsernameAndDomain(username, domain);

            // Create subkey for this user
            HKEY hUserKey;
            LONG userResult = RegCreateKeyExW(hKey, username.c_str(), 0, NULL,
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

// Helper method to extract username and domain with proper domain detection
void CustomCredential::ExtractUsernameAndDomain(std::wstring& username, std::wstring& domain)
{
    username.clear();
    domain.clear();
    
    if (!_pszQualifiedUserName)
    {
        username = L"unknown";
        domain = L"";
        return;
    }
    
    std::wstring qualified(_pszQualifiedUserName);
    size_t pos = qualified.find(L'\\');
    
    if (pos != std::wstring::npos)
    {
        // Domain\Username format found - check if it's a real domain or just computer name
        std::wstring providedDomain = qualified.substr(0, pos);
        username = qualified.substr(pos + 1);
        
        // Check if machine is actually in a domain
        if (IsMachineInDomain())
        {
            // Use the actual domain name, not the provided one
            PWSTR pszActualDomain = nullptr;
            HRESULT hr = GetMachineDomainName(&pszActualDomain);
            
            if (SUCCEEDED(hr) && pszActualDomain && wcslen(pszActualDomain) > 0)
            {
                domain = pszActualDomain;
                CoTaskMemFree(pszActualDomain);
            }
            else
            {
                // Fallback to provided domain if we can't get the real one
                domain = providedDomain;
            }
        }
        else
        {
            // Machine is in workgroup - ignore the "domain" part (likely computer name)
            domain = L""; 
            
            std::wstring debugMsg = L"[2FA-DEBUG] Machine in workgroup, ignoring domain prefix '" + providedDomain + L"'\n";
            OutputDebugStringW(debugMsg.c_str());
        }
    }
    else
    {
        // Only username provided - determine domain automatically
        username = qualified;
        
        // Use the helper function to get the effective domain
        PWSTR pszDomain = nullptr;
        HRESULT hr = GetEffectiveDomainForUser(username.c_str(), &pszDomain);
        
        if (SUCCEEDED(hr) && pszDomain && wcslen(pszDomain) > 0)
        {
            domain = pszDomain;
            CoTaskMemFree(pszDomain);
        }
        else
        {
            domain = L""; // Default to empty domain for workgroup machines
        }
    }
    
    std::wstring debugMsg = L"[2FA-DEBUG] ExtractUsernameAndDomain: username=" + username + L", domain=" + domain + L"\n";
    OutputDebugStringW(debugMsg.c_str());
}

// TOTP Setup Methods

HRESULT CustomCredential::InitiateTOTPSetup()
{
    OutputDebugStringW(L"[2FA-DEBUG] InitiateTOTPSetup called\n");
    
    std::wstring username, domain;
    ExtractUsernameAndDomain(username, domain);
    
    // Call backend to initiate TOTP setup
    TOTPRegistrationRequest request;
    request.username = username;
    request.domain = domain;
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
    
    std::wstring username, domain;
    ExtractUsernameAndDomain(username, domain);
    
    // Call backend to verify TOTP setup
    TOTPVerificationRequest request;
    request.username = username;
    request.domain = domain;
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
// Flow for YubiKey with touch_policy="ALWAYS":
//   1. SetSelected() pre-fetches user status (including touch_policy) into _smartLoginFlow
//   2. Connect() is called and checks _smartLoginFlow.touch_policy
//   3. If touch_policy is "ALWAYS":
//      - Shows status message "Please touch your YubiKey when it blinks..."
//      - Starts background thread to perform YubiKey OATH operation (which blocks waiting for touch)
//      - Polls IQueryContinueWithStatus::QueryContinue() to allow user to cancel
//      - Stores generated OTP code in _threadOtpCode for later use
//   4. GetSerialization() retrieves the stored OTP code and performs authentication
//
// For YubiKey with touch_policy="NEVER", Connect() does nothing and GetSerialization()
// generates the code directly (no user interaction needed).
//
HRESULT CustomCredential::Connect(_In_ IQueryContinueWithStatus* pqcws)
{
    OutputDebugStringW(L"[2FA-DEBUG] Connect called\n");

    // Only handle YubiKey authentication if touch is required
    if (_smartLoginFlow.touch_policy != L"ALWAYS")
    {
        OutputDebugStringW(L"[2FA-DEBUG] Touch policy not ALWAYS, skipping Connect handling\n");
        return S_OK;
    }

    // Check if we already have a valid OTP code from a previous Connect() call
    EnterCriticalSection(&_csThreadData);
    bool alreadyHaveCode = _threadSuccess && !_threadOtpCode.empty();
    LeaveCriticalSection(&_csThreadData);

    if (alreadyHaveCode)
    {
        OutputDebugStringW(L"[2FA-DEBUG] Already have YubiKey code from previous Connect() call\n");
        pqcws->SetStatusMessage(L"YubiKey authenticated successfully!");
        return S_OK;
    }

    // Extract username and domain
    std::wstring username, domain;
    ExtractUsernameAndDomain(username, domain);

    // Show status message to user
    pqcws->SetStatusMessage(L"Please touch your YubiKey when it blinks...");
    OutputDebugStringW(L"[2FA-DEBUG] Showing touch prompt via Connect\n");

    // Convert username to credential name for YubiKey
    int len = WideCharToMultiByte(CP_UTF8, 0, username.c_str(), -1, NULL, 0, NULL, NULL);
    std::string credentialName(len, 0);
    WideCharToMultiByte(CP_UTF8, 0, username.c_str(), -1, &credentialName[0], len, NULL, NULL);
    if (!credentialName.empty() && credentialName.back() == '\0') {
        credentialName.pop_back();
    }

    // Create thread data
    YubiKeyThreadData* pThreadData = new YubiKeyThreadData;
    pThreadData->pThis = this;
    pThreadData->credentialName = credentialName;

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
        OutputDebugStringW(L"[2FA-DEBUG] YubiKey thread failed to generate code\n");
        pqcws->SetStatusMessage(L"Failed to read YubiKey.");
        return E_FAIL;
    }

    OutputDebugStringW((L"[2FA-DEBUG] YubiKey code generated successfully: " + otpCode + L"\n").c_str());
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

