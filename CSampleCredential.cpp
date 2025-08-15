//
// THIS CODE AND INFORMATION IS PROVIDED "AS IS" WITHOUT WARRANTY OF
// ANY KIND, EITHER EXPRESSED OR IMPLIED, INCLUDING BUT NOT LIMITED TO
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND/OR FITNESS FOR A
// PARTICULAR PURPOSE.
//
// Copyright (c) Microsoft Corporation. All rights reserved.
//
//

#ifndef WIN32_NO_STATUS
#include <ntstatus.h>
#define WIN32_NO_STATUS
#endif
#include <unknwn.h>
#include "CSampleCredential.h"
#include "common.h"
#include "guid.h"

CSampleCredential::CSampleCredential() :
    _cRef(1),
    _pCredProvCredentialEvents(nullptr),
    _pszUserSid(nullptr),
    _pszQualifiedUserName(nullptr),
    _fIsLocalUser(false),
    _fPasswordValidated(false),
    _fOtpStep(false)
{
    DllAddRef();

    ZeroMemory(_rgCredProvFieldDescriptors, sizeof(_rgCredProvFieldDescriptors));
    ZeroMemory(_rgFieldStatePairs, sizeof(_rgFieldStatePairs));
    ZeroMemory(_rgFieldStrings, sizeof(_rgFieldStrings));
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

// LogonUI calls this in order to give us a callback in case we need to notify it of anything.
HRESULT CSampleCredential::Advise(_In_ ICredentialProviderCredentialEvents* pcpce)
{
    if (_pCredProvCredentialEvents != nullptr)
    {
        _pCredProvCredentialEvents->Release();
    }
    return pcpce->QueryInterface(IID_PPV_ARGS(&_pCredProvCredentialEvents));
}

// LogonUI calls this to tell us to release the callback.
HRESULT CSampleCredential::UnAdvise()
{
    if (_pCredProvCredentialEvents)
    {
        _pCredProvCredentialEvents->Release();
    }
    _pCredProvCredentialEvents = nullptr;
    return S_OK;
}

// LogonUI calls this function when our tile is selected (zoomed)
HRESULT CSampleCredential::SetSelected(_Out_ BOOL* pbAutoLogon)
{
    *pbAutoLogon = FALSE;
    return S_OK;
}

// Similarly to SetSelected, LogonUI calls this when your tile was selected
// and now no longer is. The most common thing to do here (which we do below)
// is to clear out the password field and reset to initial state.
HRESULT CSampleCredential::SetDeselected()
{
    HRESULT hr = S_OK;

    // Reset to initial state
    _fPasswordValidated = false;
    _fOtpStep = false;

    if (_rgFieldStrings[SFI_PASSWORD])
    {
        size_t lenPassword = wcslen(_rgFieldStrings[SFI_PASSWORD]);
        SecureZeroMemory(_rgFieldStrings[SFI_PASSWORD], lenPassword * sizeof(*_rgFieldStrings[SFI_PASSWORD]));

        CoTaskMemFree(_rgFieldStrings[SFI_PASSWORD]);
        hr = SHStrDupW(L"", &_rgFieldStrings[SFI_PASSWORD]);

        if (SUCCEEDED(hr) && _pCredProvCredentialEvents)
        {
            _pCredProvCredentialEvents->SetFieldString(this, SFI_PASSWORD, _rgFieldStrings[SFI_PASSWORD]);
        }
    }

    if (_rgFieldStrings[SFI_OTP_CODE])
    {
        CoTaskMemFree(_rgFieldStrings[SFI_OTP_CODE]);
        hr = SHStrDupW(L"", &_rgFieldStrings[SFI_OTP_CODE]);

        if (SUCCEEDED(hr) && _pCredProvCredentialEvents)
        {
            _pCredProvCredentialEvents->SetFieldString(this, SFI_OTP_CODE, _rgFieldStrings[SFI_OTP_CODE]);
        }
    }

    return hr;
}

// Get info for a particular field of a tile. Called by logonUI to get information
// to display the tile.
HRESULT CSampleCredential::GetFieldState(DWORD dwFieldID,
    _Out_ CREDENTIAL_PROVIDER_FIELD_STATE* pcpfs,
    _Out_ CREDENTIAL_PROVIDER_FIELD_INTERACTIVE_STATE* pcpfis)
{
    HRESULT hr;

    // Validate our parameters.
    if ((dwFieldID < ARRAYSIZE(_rgFieldStatePairs)))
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

// Sets ppwsz to the string value of the field at the index dwFieldID
HRESULT CSampleCredential::GetStringValue(DWORD dwFieldID, _Outptr_result_nullonfailure_ PWSTR* ppwsz)
{
    HRESULT hr;
    *ppwsz = nullptr;

    // Check to make sure dwFieldID is a legitimate index
    if (dwFieldID < ARRAYSIZE(_rgCredProvFieldDescriptors))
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

// Get the image to show in the user tile - not used in this version
HRESULT CSampleCredential::GetBitmapValue(DWORD dwFieldID, _Outptr_result_nullonfailure_ HBITMAP* phbmp)
{
    HRESULT hr = E_INVALIDARG;
    *phbmp = nullptr;
    // No bitmap fields in this version
    return hr;
}

// Sets pdwAdjacentTo to the index of the field the submit button should be
// adjacent to.
HRESULT CSampleCredential::GetSubmitButtonValue(DWORD dwFieldID, _Out_ DWORD* pdwAdjacentTo)
{
    HRESULT hr;

    if (SFI_SUBMIT_BUTTON == dwFieldID)
    {
        // Position submit button next to the currently active input field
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

// Sets the value of a field which can accept a string as a value.
// This is called on each keystroke when a user types into an edit field
HRESULT CSampleCredential::SetStringValue(DWORD dwFieldID, _In_ PCWSTR pwz)
{
    HRESULT hr;

    // Validate parameters.
    if (dwFieldID < ARRAYSIZE(_rgCredProvFieldDescriptors) &&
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

// Not used in this version
HRESULT CSampleCredential::GetCheckboxValue(DWORD dwFieldID, _Out_ BOOL* pbChecked, _Outptr_result_nullonfailure_ PWSTR* ppwszLabel)
{
    *ppwszLabel = nullptr;
    *pbChecked = FALSE;
    return E_INVALIDARG;
}

HRESULT CSampleCredential::SetCheckboxValue(DWORD dwFieldID, BOOL bChecked)
{
    return E_INVALIDARG;
}

HRESULT CSampleCredential::GetComboBoxValueCount(DWORD dwFieldID, _Out_ DWORD* pcItems, _Deref_out_range_(< , *pcItems) _Out_ DWORD* pdwSelectedItem)
{
    *pcItems = 0;
    *pdwSelectedItem = 0;
    return E_INVALIDARG;
}

HRESULT CSampleCredential::GetComboBoxValueAt(DWORD dwFieldID, DWORD dwItem, _Outptr_result_nullonfailure_ PWSTR* ppwszItem)
{
    *ppwszItem = nullptr;
    return E_INVALIDARG;
}

HRESULT CSampleCredential::SetComboBoxSelectedValue(DWORD dwFieldID, DWORD dwSelectedItem)
{
    return E_INVALIDARG;
}

HRESULT CSampleCredential::CommandLinkClicked(DWORD dwFieldID)
{
    return E_INVALIDARG;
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
        // You could log different error types here for debugging
        // ERROR_LOGON_FAILURE = wrong password
        // ERROR_ACCOUNT_LOCKED_OUT = account locked
        // ERROR_PASSWORD_EXPIRED = password expired
        isValid = FALSE;
    }

    // Clean up
    CoTaskMemFree(pszDomain);
    CoTaskMemFree(pszUsername);

    return isValid;
}

// Helper function to validate OTP code - implement your OTP validation logic here
BOOL CSampleCredential::ValidateOtpCode(PCWSTR pwzOtpCode)
{
    // For demo purposes, accept "123456" as valid OTP
    // In real implementation, validate against your OTP service/algorithm
    return (pwzOtpCode && wcscmp(pwzOtpCode, L"123456") == 0);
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

// Multi-factor authentication logic in GetSerialization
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

    if (!_fPasswordValidated)
    {
        // Step 1: Validate password
        if (ValidatePassword(_rgFieldStrings[SFI_PASSWORD]))
        {
            _fPasswordValidated = true;

            // Switch to OTP step
            hr = SwitchToOtpStep();
            if (SUCCEEDED(hr))
            {
                // Return "not finished" to continue authentication process
                *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                hr = SHStrDupW(L"Please enter your verification code", ppwszOptionalStatusText);
                *pcpsiOptionalStatusIcon = CPSI_SUCCESS;
            }
        }
        else
        {
            // Invalid password
            *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
            hr = SHStrDupW(L"Invalid password", ppwszOptionalStatusText);
            *pcpsiOptionalStatusIcon = CPSI_ERROR;
        }
        return hr;
    }
    else
    {
        // Step 2: Validate OTP and complete authentication
        if (ValidateOtpCode(_rgFieldStrings[SFI_OTP_CODE]))
        {
            // OTP is valid, proceed with actual credential serialization
            // This is the same logic as the original implementation for actual login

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

struct REPORT_RESULT_STATUS_INFO
{
    NTSTATUS ntsStatus;
    NTSTATUS ntsSubstatus;
    PWSTR     pwzMessage;
    CREDENTIAL_PROVIDER_STATUS_ICON cpsi;
};

static const REPORT_RESULT_STATUS_INFO s_rgLogonStatusInfo[] =
{
    { STATUS_LOGON_FAILURE, STATUS_SUCCESS, L"Incorrect password or username.", CPSI_ERROR, },
    { STATUS_ACCOUNT_RESTRICTION, STATUS_ACCOUNT_DISABLED, L"The account is disabled.", CPSI_WARNING },
};

HRESULT CSampleCredential::ReportResult(NTSTATUS ntsStatus,
    NTSTATUS ntsSubstatus,
    _Outptr_result_maybenull_ PWSTR* ppwszOptionalStatusText,
    _Out_ CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon)
{
    *ppwszOptionalStatusText = nullptr;
    *pcpsiOptionalStatusIcon = CPSI_NONE;

    DWORD dwStatusInfo = (DWORD)-1;

    // Look for a match on status and substatus.
    for (DWORD i = 0; i < ARRAYSIZE(s_rgLogonStatusInfo); i++)
    {
        if (s_rgLogonStatusInfo[i].ntsStatus == ntsStatus && s_rgLogonStatusInfo[i].ntsSubstatus == ntsSubstatus)
        {
            dwStatusInfo = i;
            break;
        }
    }

    if ((DWORD)-1 != dwStatusInfo)
    {
        if (SUCCEEDED(SHStrDupW(s_rgLogonStatusInfo[dwStatusInfo].pwzMessage, ppwszOptionalStatusText)))
        {
            *pcpsiOptionalStatusIcon = s_rgLogonStatusInfo[dwStatusInfo].cpsi;
        }
    }

    // If we failed the logon, try to erase the password field and reset state.
    if (FAILED(HRESULT_FROM_NT(ntsStatus)))
    {
        if (_pCredProvCredentialEvents)
        {
            _pCredProvCredentialEvents->SetFieldString(this, SFI_PASSWORD, L"");
            _pCredProvCredentialEvents->SetFieldString(this, SFI_OTP_CODE, L"");
        }

        // Reset authentication state
        _fPasswordValidated = false;
        _fOtpStep = false;
    }

    return S_OK;
}

// Gets the SID of the user corresponding to the credential.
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

// GetFieldOptions to enable the password reveal button in the password field.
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