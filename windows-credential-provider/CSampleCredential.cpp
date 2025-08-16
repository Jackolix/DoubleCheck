//
// CSampleCredential.cpp (Complete Implementation with Configuration Support)
// 

#ifndef WIN32_NO_STATUS
#include <ntstatus.h>
#define WIN32_NO_STATUS
#endif
#include <unknwn.h>
#include "CSampleCredential.h"
#include "common.h"
#include "guid.h"
#include "ConfigService.h"  // Add configuration support
#include <string>

CSampleCredential::CSampleCredential() :
    _cRef(1),
    _pCredProvCredentialEvents(nullptr),
    _pszUserSid(nullptr),
    _pszQualifiedUserName(nullptr),
    _fIsLocalUser(false),
    _fPasswordValidated(false),
    _fOtpStep(false),
    _fConfigInitialized(false)  // Initialize configuration state
{
    DllAddRef();

    ZeroMemory(_rgCredProvFieldDescriptors, sizeof(_rgCredProvFieldDescriptors));
    ZeroMemory(_rgFieldStatePairs, sizeof(_rgFieldStatePairs));
    ZeroMemory(_rgFieldStrings, sizeof(_rgFieldStrings));

    // Initialize configuration service
    Initialize2FAConfig();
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
    HRESULT hr;
    *phbmp = nullptr;

    if ((SFI_SUBMIT_BUTTON == dwFieldID))
    {
        HBITMAP hbmp = LoadBitmap(HINST_THISDLL, MAKEINTRESOURCE(IDB_TILE_IMAGE));
        if (hbmp != nullptr)
        {
            hr = S_OK;
            *phbmp = hbmp;
        }
        else
        {
            hr = HRESULT_FROM_WIN32(GetLastError());
        }
    }
    else
    {
        hr = E_INVALIDARG;
    }

    return hr;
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

    // Since we're not setting an optional status text or icon, we can just return S_OK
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
    // Return S_FALSE with a null SID in ppszSid for the
    // credential to be associated with an empty user tile.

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
    if (!pwzPassword || wcslen(pwzPassword) == 0)
    {
        return FALSE;
    }

    // For actual password validation, we need domain and username
    if (!_pszQualifiedUserName)
    {
        return FALSE;
    }

    PWSTR pszDomain = nullptr;
    PWSTR pszUsername = nullptr;

    // Split the qualified username (domain\username)
    HRESULT hr = SplitDomainAndUsername(_pszQualifiedUserName, &pszDomain, &pszUsername);
    if (FAILED(hr))
    {
        return FALSE;
    }

    BOOL isValid = FALSE;
    HANDLE hToken = nullptr;

    // Use LogonUser to validate credentials without creating a full logon session
    // LOGON32_LOGON_NETWORK doesn't affect interactive logon and is safer for validation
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

        LogAuthenticationAttempt(false, errorReason);
        isValid = FALSE;
    }

    // Clean up
    CoTaskMemFree(pszDomain);
    CoTaskMemFree(pszUsername);

    return isValid;
}

// Switch from password step to OTP step
HRESULT CSampleCredential::SwitchToOtpStep()
{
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
    }

    return hr;
}

// Initializes one credential with the field information passed in.
HRESULT CSampleCredential::Initialize(CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus,
    _In_ CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR const* rgcpfd,
    _In_ FIELD_STATE_PAIR const* rgfsp,
    _In_ ICredentialProviderUser* pcpUser)
{
    HRESULT hr = S_OK;
    _cpus = cpus;
    _fPasswordValidated = false;
    _fOtpStep = false;

    GUID guidProvider;
    pcpUser->GetProviderID(&guidProvider);
    _fIsLocalUser = (guidProvider == Identity_LocalUserProvider);

    // Copy the field descriptors for each field. This is useful if you want to vary the field
    // descriptors based on what Usage scenario the credential was created for.
    for (DWORD i = 0; SUCCEEDED(hr) && i < ARRAYSIZE(_rgCredProvFieldDescriptors); i++)
    {
        _rgFieldStatePairs[i] = rgfsp[i];
        hr = FieldDescriptorCopy(rgcpfd[i], &_rgCredProvFieldDescriptors[i]);
    }

    // Initialize the String value of all the fields.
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
    }

    if (SUCCEEDED(hr))
    {
        hr = pcpUser->GetSid(&_pszUserSid);
    }

    return hr;
}

// Updated OTP validation using configuration
BOOL CSampleCredential::ValidateOtpCode(PCWSTR pwzOtpCode)
{
    if (!pwzOtpCode || wcslen(pwzOtpCode) == 0)
    {
        LogAuthenticationAttempt(false, L"Empty OTP code provided");
        return FALSE;
    }

    // Use configuration service for local validation
    ConfigService& config = ConfigService::GetInstance();

    if (!_fConfigInitialized) {
        LogAuthenticationAttempt(false, L"Configuration not initialized");
        return FALSE;
    }

    // For local testing, validate against configured OTP codes
    bool isValid = config.ValidateLocalOTP(pwzOtpCode);

    if (isValid) {
        LogAuthenticationAttempt(true, L"OTP validation successful");
    }
    else {
        LogAuthenticationAttempt(false, L"Invalid OTP code");
    }

    return isValid ? TRUE : FALSE;
}

// Updated GetSerialization with configuration-based 2FA enforcement
HRESULT CSampleCredential::GetSerialization(_Out_ CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* pcpgsr,
    _Out_ CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION* pcpcs,
    _Outptr_result_maybenull_ PWSTR* ppwszOptionalStatusText,
    _Out_ CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon)
{
    HRESULT hr = E_UNEXPECTED;
    *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
    *ppwszOptionalStatusText = nullptr;
    *pcpsiOptionalStatusIcon = CPSI_NONE;
    ZeroMemory(pcpcs, sizeof(*pcpcs));

    // Check if 2FA is required for this user
    if (!Is2FARequiredForUser())
    {
        // 2FA is disabled, proceed with standard Windows authentication
        LogAuthenticationAttempt(true, L"2FA disabled, proceeding with standard auth");

        // Validate password first
        if (!ValidatePassword(_rgFieldStrings[SFI_PASSWORD]))
        {
            // Invalid password
            *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
            hr = SHStrDupW(L"Invalid password", ppwszOptionalStatusText);
            *pcpsiOptionalStatusIcon = CPSI_ERROR;
            LogAuthenticationAttempt(false, L"Invalid password (2FA disabled)");
            return hr;
        }

        // Password is valid, complete authentication without OTP
        LogAuthenticationAttempt(true, L"Password validated, completing login (2FA disabled)");

        // Standard credential serialization (same as after OTP validation)
        if (_fIsLocalUser)
        {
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

        return hr;
    }

    // 2FA is required, follow the multi-factor flow
    if (!_fPasswordValidated)
    {
        // Step 1: Validate password
        if (ValidatePassword(_rgFieldStrings[SFI_PASSWORD]))
        {
            _fPasswordValidated = true;

            // Switch to OTP step automatically without status message
            hr = SwitchToOtpStep();
            if (SUCCEEDED(hr))
            {
                // Return "not finished" to continue authentication process
                // No status message - user goes directly to OTP field
                *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                hr = S_OK;
            }
        }
        else
        {
            // Invalid password
            *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
            hr = SHStrDupW(L"Invalid password", ppwszOptionalStatusText);
            *pcpsiOptionalStatusIcon = CPSI_ERROR;
            LogAuthenticationAttempt(false, L"Invalid password");
        }
        return hr;
    }
    else
    {
        // Step 2: Validate OTP and complete authentication
        if (ValidateOtpCode(_rgFieldStrings[SFI_OTP_CODE]))
        {
            // OTP is valid, proceed with actual credential serialization
            LogAuthenticationAttempt(true, L"Both password and OTP validated, completing login");

            // For local user, the domain and user name can be split from _pszQualifiedUserName (domain\username).
            if (_fIsLocalUser)
            {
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
        }
        else
        {
            // Invalid OTP
            *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
            hr = SHStrDupW(L"Invalid verification code", ppwszOptionalStatusText);
            *pcpsiOptionalStatusIcon = CPSI_ERROR;
        }
    }

    return hr;
}

// Helper method to initialize 2FA configuration
bool CSampleCredential::Initialize2FAConfig()
{
    ConfigService& config = ConfigService::GetInstance();
    _fConfigInitialized = config.Initialize();

    if (!_fConfigInitialized) {
        LogAuthenticationAttempt(false, L"Failed to initialize configuration service");
    }
    else {
        // Test logging system
        config.TestLogging();
        LogAuthenticationAttempt(true, L"Configuration service initialized successfully");
    }

    return _fConfigInitialized;
}

// Helper method to check if 2FA is required for current user
bool CSampleCredential::Is2FARequiredForUser()
{
    if (!_fConfigInitialized) {
        // If config failed to load, default to requiring 2FA for security
        return true;
    }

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

    return config.Is2FARequired(username, domain);
}

// Helper method for logging authentication attempts
void CSampleCredential::LogAuthenticationAttempt(bool success, const std::wstring& reason)
{
    if (!_fConfigInitialized) return;

    ConfigService& config = ConfigService::GetInstance();
    const TwoFAConfig& cfg = config.GetConfig();

    // Build the log message
    std::wstring logMessage = L"[2FA] Auth attempt - ";
    logMessage += success ? L"SUCCESS" : L"FAILURE";

    if (_pszQualifiedUserName) {
        logMessage += L" - User: " + std::wstring(_pszQualifiedUserName);
    }

    if (!reason.empty()) {
        logMessage += L" - Reason: " + reason;
    }

    // Use the config to check logging level (this removes the unused variable warning)
    if (cfg.logging.level == L"debug") {
        // Add more detailed logging for debug level
        logMessage += L" [DEBUG_MODE]";
    }

    // Write to debug output (for immediate debugging)
    OutputDebugStringW((logMessage + L"\n").c_str());

    // Write to log file (for persistent logging)
    config.WriteToLogFile(logMessage);
}