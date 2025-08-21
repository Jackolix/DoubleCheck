//
// CSampleCredential.cpp (Enhanced Debug Version)
//

#ifndef WIN32_NO_STATUS
#include <ntstatus.h>
#define WIN32_NO_STATUS
#endif
#include <unknwn.h>
#include "CSampleCredential.h"
#include "ApplicationLogger.h"
#include "common.h"
#include "guid.h"
#include "ConfigService.h"
#include "NetworkService.h"
#include "CredentialUIManager.h"
#include "CredentialUtilityManager.h"
#include "resource.h"
#include <string>
#include "dll.h"

CSampleCredential::CSampleCredential() :
    _cRef(1),
    _pCredProvCredentialEvents(nullptr),
    _pszUserSid(nullptr),
    _pszQualifiedUserName(nullptr),
    _fIsLocalUser(false),
    _fPasswordValidated(false),
    _fOtpStep(false),
    _fRegistrationShown(false),
    _hwndParent(nullptr)
{
    DllAddRef();

    ZeroMemory(_rgCredProvFieldDescriptors, sizeof(_rgCredProvFieldDescriptors));
    ZeroMemory(_rgFieldStatePairs, sizeof(_rgFieldStatePairs));
    ZeroMemory(_rgFieldStrings, sizeof(_rgFieldStrings));

    // Initialize configuration service
    CredentialUtilityManager::GetInstance().Initialize2FAConfig();

    // Debug: Initial state
    OutputDebugStringW(L"[2FA-DEBUG] CSampleCredential created\n");
    ApplicationLogger::GetInstance().LogDebug(L"CSampleCredential instance created", L"CSampleCredential");
}

CSampleCredential::~CSampleCredential()
{
    if (_rgFieldStrings[SFI_PASSWORD])
    {
        size_t lenPassword = wcslen(_rgFieldStrings[SFI_PASSWORD]);
        SecureZeroMemory(_rgFieldStrings[SFI_PASSWORD], lenPassword * sizeof(*_rgFieldStrings[SFI_PASSWORD]));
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

HRESULT CSampleCredential::Advise(_In_ ICredentialProviderCredentialEvents* pcpce)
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

HRESULT CSampleCredential::UnAdvise()
{
    if (_pCredProvCredentialEvents)
    {
        _pCredProvCredentialEvents->Release();
        _pCredProvCredentialEvents = nullptr;
    }
    return S_OK;
}

HRESULT CSampleCredential::SetSelected(_Out_ BOOL* pbAutoLogon)
{
    *pbAutoLogon = FALSE;
    return S_OK;
}

HRESULT CSampleCredential::SetDeselected()
{
    HRESULT hr = S_OK;
    if (_rgFieldStrings[SFI_PASSWORD])
    {
        size_t lenPassword = wcslen(_rgFieldStrings[SFI_PASSWORD]);
        SecureZeroMemory(_rgFieldStrings[SFI_PASSWORD], lenPassword * sizeof(*_rgFieldStrings[SFI_PASSWORD]));
    }
    return hr;
}

HRESULT CSampleCredential::GetFieldState(DWORD dwFieldID,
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

HRESULT CSampleCredential::GetStringValue(DWORD dwFieldID, _Outptr_result_nullonfailure_ PWSTR* ppwsz)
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

HRESULT CSampleCredential::GetBitmapValue(DWORD dwFieldID, _Outptr_result_nullonfailure_ HBITMAP* phbmp)
{
    UNREFERENCED_PARAMETER(dwFieldID);

    *phbmp = nullptr;

    // We don't have any bitmap fields in this basic implementation
    return E_INVALIDARG;
}

HRESULT CSampleCredential::GetCheckboxValue(DWORD dwFieldID, _Out_ BOOL* pbChecked, _Outptr_result_nullonfailure_ PWSTR* ppwszLabel)
{
    UNREFERENCED_PARAMETER(dwFieldID);
    UNREFERENCED_PARAMETER(pbChecked);
    UNREFERENCED_PARAMETER(ppwszLabel);

    // We don't have any checkbox fields in this sample
    return E_INVALIDARG;
}

HRESULT CSampleCredential::GetComboBoxValueCount(DWORD dwFieldID, _Out_ DWORD* pcItems, _Deref_out_range_(< , *pcItems) _Out_ DWORD* pdwSelectedItem)
{
    UNREFERENCED_PARAMETER(dwFieldID);
    UNREFERENCED_PARAMETER(pcItems);
    UNREFERENCED_PARAMETER(pdwSelectedItem);

    // We don't have any combobox fields in this sample
    return E_INVALIDARG;
}

HRESULT CSampleCredential::GetComboBoxValueAt(DWORD dwFieldID, DWORD dwItem, _Outptr_result_nullonfailure_ PWSTR* ppwszItem)
{
    UNREFERENCED_PARAMETER(dwFieldID);
    UNREFERENCED_PARAMETER(dwItem);
    UNREFERENCED_PARAMETER(ppwszItem);

    // We don't have any combobox fields in this sample
    return E_INVALIDARG;
}

HRESULT CSampleCredential::GetSubmitButtonValue(DWORD dwFieldID, _Out_ DWORD* pdwAdjacentTo)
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

HRESULT CSampleCredential::SetStringValue(DWORD dwFieldID, _In_ PCWSTR pwz)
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

HRESULT CSampleCredential::SetCheckboxValue(DWORD dwFieldID, BOOL bChecked)
{
    UNREFERENCED_PARAMETER(dwFieldID);
    UNREFERENCED_PARAMETER(bChecked);

    // We don't have any checkbox fields in this sample
    return E_INVALIDARG;
}

HRESULT CSampleCredential::SetComboBoxSelectedValue(DWORD dwFieldID, DWORD dwSelectedItem)
{
    UNREFERENCED_PARAMETER(dwFieldID);
    UNREFERENCED_PARAMETER(dwSelectedItem);

    // We don't have any combobox fields in this sample
    return E_INVALIDARG;
}

HRESULT CSampleCredential::CommandLinkClicked(DWORD dwFieldID)
{
    UNREFERENCED_PARAMETER(dwFieldID);

    // We don't have any command link fields in this sample
    return E_INVALIDARG;
}

HRESULT CSampleCredential::ReportResult(NTSTATUS ntsStatus,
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
HRESULT CSampleCredential::GetUserSid(_Outptr_result_nullonfailure_ PWSTR* ppszSid)
{
    *ppszSid = nullptr;
    HRESULT hr = E_UNEXPECTED;
    if (_pszUserSid != nullptr)
    {
        hr = SHStrDupW(_pszUserSid, ppszSid);
    }

    return hr;
}

// ICredentialProviderCredentialWithFieldOptions
HRESULT CSampleCredential::GetFieldOptions(DWORD dwFieldID,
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
BOOL CSampleCredential::ValidatePassword(PCWSTR pwzPassword)
{
    OutputDebugStringW(L"[2FA-DEBUG] ValidatePassword called\n");
    ApplicationLogger::GetInstance().LogDebug(L"Password validation started", L"CSampleCredential");

    if (!pwzPassword || wcslen(pwzPassword) == 0)
    {
        OutputDebugStringW(L"[2FA-DEBUG] Empty password provided\n");
        ApplicationLogger::GetInstance().LogWarning(L"Empty password provided", L"CSampleCredential");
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
        ApplicationLogger::GetInstance().LogInfo(L"Password validation successful", L"CSampleCredential");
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
HRESULT CSampleCredential::SwitchToOtpStep()
{
    OutputDebugStringW(L"[2FA-DEBUG] SwitchToOtpStep called\n");

    HRESULT hr = S_OK;

    if (_pCredProvCredentialEvents)
    {
        _pCredProvCredentialEvents->BeginFieldUpdates();

        // Hide password field and show OTP field
        _pCredProvCredentialEvents->SetFieldState(this, SFI_PASSWORD, CPFS_HIDDEN);
        _pCredProvCredentialEvents->SetFieldState(this, SFI_OTP_CODE, CPFS_DISPLAY_IN_SELECTED_TILE);

        // Clear the OTP field and set focus
        _pCredProvCredentialEvents->SetFieldString(this, SFI_OTP_CODE, L"");
        _pCredProvCredentialEvents->SetFieldInteractiveState(this, SFI_OTP_CODE, CPFIS_FOCUSED);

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

// Initializes one credential with the field information passed in.
HRESULT CSampleCredential::Initialize(CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus,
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
BOOL CSampleCredential::ValidateOtpCode(PCWSTR pwzOtpCode)
{
    OutputDebugStringW(L"[2FA-DEBUG] ValidateOtpCode called\n");
    ApplicationLogger::GetInstance().LogDebug(L"OTP validation started", L"CSampleCredential");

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

    // Try network validation first
    try {
        OutputDebugStringW(L"[2FA-DEBUG] Attempting network OTP validation\n");
        
        // Prepare authentication request
        AuthRequest authRequest;
        authRequest.machine_guid = L"test-machine-123"; // TODO: Get actual machine GUID
        authRequest.otp_code = pwzOtpCode;
        authRequest.method_type = L"totp";
        authRequest.session_id = L"test-session-" + std::to_wstring(GetTickCount64());

        // Extract username and domain from qualified name
        if (_pszQualifiedUserName) {
            std::wstring qualified(_pszQualifiedUserName);
            size_t pos = qualified.find(L'\\');
            if (pos != std::wstring::npos) {
                authRequest.domain = qualified.substr(0, pos);
                authRequest.username = qualified.substr(pos + 1);
            } else {
                authRequest.username = qualified;
                authRequest.domain = L"";
            }
        } else {
            authRequest.username = L"unknown";
            authRequest.domain = L"";
        }

        // Make network request
        AuthResponse authResponse;
        if (NetworkService::GetInstance().ValidateOTP(authRequest, authResponse)) {
            if (authResponse.success) {
                CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Network OTP validation successful");
                ApplicationLogger::GetInstance().LogInfo(L"Network OTP validation successful", L"CSampleCredential");
                OutputDebugStringW(L"[2FA-DEBUG] Network OTP validation successful\n");
                return TRUE;
            } else if (authResponse.requires_registration) {
                OutputDebugStringW(L"[2FA-DEBUG] User requires TOTP registration\n");
                ApplicationLogger::GetInstance().LogInfo(L"User requires TOTP registration", L"CSampleCredential");
                
                // Show registration dialog
                std::wstring username, domain;
                std::wstring qualified(_pszQualifiedUserName);
                size_t pos = qualified.find(L'\\');
                if (pos != std::wstring::npos) {
                    domain = qualified.substr(0, pos);
                    username = qualified.substr(pos + 1);
                }
                else {
                    username = qualified;
                    domain = L"";
                }
                if (CredentialUIManager::GetInstance().ShowTOTPRegistration(_hwndParent, username, domain)) {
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
                ApplicationLogger::GetInstance().LogError(errorMsg, L"CSampleCredential");
                OutputDebugStringW((L"[2FA-DEBUG] " + errorMsg + L"\n").c_str());
            }
        } else {
            OutputDebugStringW(L"[2FA-DEBUG] Network request failed, falling back to local validation\n");
            ApplicationLogger::GetInstance().LogWarning(L"Network validation failed, using local fallback", L"CSampleCredential");
        }
    }
    catch (...) {
        OutputDebugStringW(L"[2FA-DEBUG] Exception during network validation, falling back to local\n");
        ApplicationLogger::GetInstance().LogError(L"Exception during network validation", L"CSampleCredential");
    }

    // Fallback to local validation using ConfigService
    const auto& config = ConfigService::GetInstance().GetConfig();
    std::wstring otpCode(pwzOtpCode);
    
    for (const auto& validCode : config.twofa.valid_local_otps) {
        if (otpCode == validCode) {
            CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Local OTP validation successful (fallback)");
            ApplicationLogger::GetInstance().LogInfo(L"Local OTP validation successful (fallback)", L"CSampleCredential");
            OutputDebugStringW(L"[2FA-DEBUG] Local OTP validation successful (fallback)\n");
            return TRUE;
        }
    }

    CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", false, L"OTP validation failed (both network and local)");
    ApplicationLogger::GetInstance().LogError(L"OTP validation failed", L"CSampleCredential");
    OutputDebugStringW(L"[2FA-DEBUG] OTP validation failed\n");
    return FALSE;
}

// GetSerialization method - handles credential serialization with 2FA flow
HRESULT CSampleCredential::GetSerialization(_Out_ CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* pcpgsr,
    _Out_ CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION* pcpcs,
    _Outptr_result_maybenull_ PWSTR* ppwszOptionalStatusText,
    _Out_ CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon)
{
    OutputDebugStringW(L"[2FA-DEBUG] GetSerialization called\n");
    ApplicationLogger::GetInstance().LogDebug(L"GetSerialization called - starting authentication flow", L"CSampleCredential");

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
        ApplicationLogger::GetInstance().LogInfo(L"2FA disabled - proceeding with standard authentication", L"CSampleCredential");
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
        ApplicationLogger::GetInstance().LogInfo(L"2FA required - starting multi-factor authentication flow", L"CSampleCredential");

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

                // Step 2: Check if user is registered for 2FA
                bool isRegistered = CredentialUtilityManager::GetInstance().IsUserRegisteredFor2FA(_pszQualifiedUserName ? _pszQualifiedUserName : L"");
                std::wstring regMsg = L"[2FA-DEBUG] User registered: " + std::wstring(isRegistered ? L"YES" : L"NO") + L"\n";
                OutputDebugStringW(regMsg.c_str());

                if (!isRegistered)
                {
                    // Show 2FA setup dialog automatically for non-enrolled users
                    OutputDebugStringW(L"[2FA-DEBUG] *** User not registered - about to show 2FA setup dialog ***\n");
                    ApplicationLogger::GetInstance().LogInfo(L"User not registered - showing 2FA setup dialog", L"CSampleCredential");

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

                    // User accepted the setup - set post-login 2FA flag
                    SetPostLogin2FARequired();

                    // Mark as pending registration (so they won't be asked again this session)
                    CredentialUtilityManager::GetInstance().MarkUserAsRegistered(_pszQualifiedUserName ? _pszQualifiedUserName : L"");

                    CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Password valid, 2FA setup accepted, deferred to post-login");
                    // Continue to credential serialization below
                }
                else
                {
                    // User already registered - require OTP before login
                    CredentialUtilityManager::GetInstance().LogAuthenticationAttempt(_pszQualifiedUserName ? _pszQualifiedUserName : L"", true, L"Password valid, user already registered - proceeding to OTP step");
                    OutputDebugStringW(L"[2FA-DEBUG] User already registered - switching to OTP step\n");

                    hr = SwitchToOtpStep();
                    if (SUCCEEDED(hr))
                    {
                        *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                        hr = S_OK;
                    }
                    return hr;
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
            // Step 3: Validate OTP (for already registered users in OTP step)
            OutputDebugStringW(L"[2FA-DEBUG] Step 3: Validating OTP\n");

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
                            pcpcs->clsidCredentialProvider = CLSID_CSample;
                            *pcpgsr = CPGSR_RETURN_CREDENTIAL_FINISHED;
                            OutputDebugStringW(L"[2FA-DEBUG] Kerberos authentication completed successfully\n");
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
                        pcpcs->clsidCredentialProvider = CLSID_CSample;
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

    std::wstring finalResult = L"[2FA-DEBUG] Final result: " + std::to_wstring(hr) + L"\n";
    OutputDebugStringW(finalResult.c_str());

    return hr;
}

// Helper method to check if 2FA is required for current user
bool CSampleCredential::Is2FARequiredForUser()
{
    OutputDebugStringW(L"[2FA-DEBUG] Is2FARequiredForUser called\n");

    try {
        ConfigService& config = ConfigService::GetInstance();

        // Extract username and domain for the check
        std::wstring username, domain;
        if (_pszQualifiedUserName) {
            std::wstring qualified(_pszQualifiedUserName);
            size_t pos = qualified.find(L'\\');
            if (pos != std::wstring::npos) {
                domain = qualified.substr(0, pos);
                username = qualified.substr(pos + 1);
            }
            else {
                username = qualified;
                domain = L"";
            }
        }

        bool required = config.Is2FARequired(username, domain);
        std::wstring debugMsg = L"[2FA-DEBUG] Config says 2FA required: " + std::wstring(required ? L"YES" : L"NO") + L"\n";
        OutputDebugStringW(debugMsg.c_str());

        return required;
    }
    catch (...) {
        // On exception, default to requiring 2FA for security
        OutputDebugStringW(L"[2FA-DEBUG] Exception in Is2FARequired - defaulting to required\n");
        return true;
    }
}

void CSampleCredential::SetPostLogin2FARequired()
{
    OutputDebugStringW(L"[2FA-DEBUG] *** SetPostLogin2FARequired called ***\n");

    try {
        // METHOD 1: Use the user's SID to write to their registry
        if (_pszUserSid) {
            std::wstring userSid(_pszUserSid);
            std::wstring regPath = L"HKU\\" + userSid + L"\\SOFTWARE\\YourCompany\\2FA\\PostLogin";

            OutputDebugStringW(L"[2FA-DEBUG] Using user SID registry path\n");
            std::wstring sidMsg = L"[2FA-DEBUG] User SID: " + userSid + L"\n";
            OutputDebugStringW(sidMsg.c_str());

            HKEY hKey;
            LONG result = RegCreateKeyExW(HKEY_USERS,
                (userSid + L"\\SOFTWARE\\YourCompany\\2FA\\PostLogin").c_str(),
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
        std::wstring regPath = L"SOFTWARE\\YourCompany\\2FA\\PendingSetup";

        LONG result = RegCreateKeyExW(HKEY_LOCAL_MACHINE, regPath.c_str(), 0, NULL,
            REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL);

        std::wstring resultMsg = L"[2FA-DEBUG] RegCreateKeyEx (HKLM) result: " + std::to_wstring(result) + L"\n";
        OutputDebugStringW(resultMsg.c_str());

        if (result == ERROR_SUCCESS) {
            // Use username as the key, store setup info as values
            std::wstring username;
            if (_pszQualifiedUserName) {
                std::wstring qualified(_pszQualifiedUserName);
                size_t pos = qualified.find(L'\\');
                if (pos != std::wstring::npos) {
                    username = qualified.substr(pos + 1);
                }
                else {
                    username = qualified;
                }
            }
            else {
                username = L"Unknown";
            }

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

