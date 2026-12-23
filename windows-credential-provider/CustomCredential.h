//
// Based on the Microsoft Windows credential provider sample
// (SampleV2CredentialProvider), modified for DoubleCheck.
// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT License; see THIRD_PARTY_NOTICES.txt.
//
//
// CustomCredential.h (Cleaned up and Fixed)
//

#pragma once

#include "common.h"
#include "ConfigService.h"
#include "NetworkService.h"
#include "CredentialUIManager.h"
#include "CredentialUtilityManager.h"
#include "CodePrompt.h"
#include <windows.h>
#include <strsafe.h>
#include <shlguid.h>
#include <propkey.h>
#include <string>
#include <commctrl.h>
#include "dll.h"
#include "resource.h"

// User name and password a Remote Desktop client sent (see CustomFilter::UpdateRemoteCredential).
// The password may be CredProtect-ed.
struct RemoteLogon
{
    std::wstring domain;
    std::wstring username;
    std::wstring password;

    void Clear()
    {
        SecureZeroMemory(&password[0], password.size() * sizeof(wchar_t));
        domain.clear();
        username.clear();
        password.clear();
    }
};

class CustomProvider;

class CustomCredential : public ICredentialProviderCredential2,
                         public ICredentialProviderCredentialWithFieldOptions,
                         public IConnectableCredentialProviderCredential
{
public:
    // IUnknown
    IFACEMETHODIMP_(ULONG) AddRef()
    {
        return ++_cRef;
    }

    IFACEMETHODIMP_(ULONG) Release()
    {
        long cRef = --_cRef;
        if (!cRef)
        {
            delete this;
        }
        return cRef;
    }

    IFACEMETHODIMP QueryInterface(_In_ REFIID riid, _COM_Outptr_ void** ppv)
    {
        // Handle diamond inheritance explicitly for IUnknown and ICredentialProviderCredential
        // Both ICredentialProviderCredential2 and IConnectableCredentialProviderCredential
        // inherit from ICredentialProviderCredential, so we must explicitly cast to avoid ambiguity
        *ppv = nullptr;

        if (riid == IID_IUnknown || riid == IID_ICredentialProviderCredential)
        {
            // Always use ICredentialProviderCredential2 path for base interface
            *ppv = static_cast<ICredentialProviderCredential*>(
                static_cast<ICredentialProviderCredential2*>(this));
            AddRef();
            return S_OK;
        }

        static const QITAB qit[] =
        {
            QITABENT(CustomCredential, ICredentialProviderCredential2),
            QITABENT(CustomCredential, ICredentialProviderCredentialWithFieldOptions),
            QITABENT(CustomCredential, IConnectableCredentialProviderCredential),
            {0},
        };
        return QISearch(this, qit, riid, ppv);
    }

public:
    // ICredentialProviderCredential
    IFACEMETHODIMP Advise(_In_ ICredentialProviderCredentialEvents* pcpce);
    IFACEMETHODIMP UnAdvise();

    IFACEMETHODIMP SetSelected(_Out_ BOOL* pbAutoLogon);
    IFACEMETHODIMP SetDeselected();

    IFACEMETHODIMP GetFieldState(DWORD dwFieldID,
        _Out_ CREDENTIAL_PROVIDER_FIELD_STATE* pcpfs,
        _Out_ CREDENTIAL_PROVIDER_FIELD_INTERACTIVE_STATE* pcpfis);

    IFACEMETHODIMP GetStringValue(DWORD dwFieldID, _Outptr_result_nullonfailure_ PWSTR* ppwsz);
    IFACEMETHODIMP GetBitmapValue(DWORD dwFieldID, _Outptr_result_nullonfailure_ HBITMAP* phbmp);
    IFACEMETHODIMP GetCheckboxValue(DWORD dwFieldID, _Out_ BOOL* pbChecked, _Outptr_result_nullonfailure_ PWSTR* ppwszLabel);
    IFACEMETHODIMP GetComboBoxValueCount(DWORD dwFieldID, _Out_ DWORD* pcItems, _Deref_out_range_(< , *pcItems) _Out_ DWORD* pdwSelectedItem);
    IFACEMETHODIMP GetComboBoxValueAt(DWORD dwFieldID, DWORD dwItem, _Outptr_result_nullonfailure_ PWSTR* ppwszItem);
    IFACEMETHODIMP GetSubmitButtonValue(DWORD dwFieldID, _Out_ DWORD* pdwAdjacentTo);

    IFACEMETHODIMP SetStringValue(DWORD dwFieldID, _In_ PCWSTR pwz);
    IFACEMETHODIMP SetCheckboxValue(DWORD dwFieldID, BOOL bChecked);
    IFACEMETHODIMP SetComboBoxSelectedValue(DWORD dwFieldID, DWORD dwSelectedItem);
    IFACEMETHODIMP CommandLinkClicked(DWORD dwFieldID);

    IFACEMETHODIMP GetSerialization(_Out_ CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* pcpgsr,
        _Out_ CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION* pcpcs,
        _Outptr_result_maybenull_ PWSTR* ppwszOptionalStatusText,
        _Out_ CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon);
    IFACEMETHODIMP ReportResult(NTSTATUS ntsStatus,
        NTSTATUS ntsSubstatus,
        _Outptr_result_maybenull_ PWSTR* ppwszOptionalStatusText,
        _Out_ CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon);

    // ICredentialProviderCredential2
    IFACEMETHODIMP GetUserSid(_Outptr_result_nullonfailure_ PWSTR* ppszSid);

    // ICredentialProviderCredentialWithFieldOptions
    IFACEMETHODIMP GetFieldOptions(DWORD dwFieldID,
        _Out_ CREDENTIAL_PROVIDER_CREDENTIAL_FIELD_OPTIONS* pcpcfo);

    // IConnectableCredentialProviderCredential
    IFACEMETHODIMP Connect(_In_ IQueryContinueWithStatus* pqcws);
    IFACEMETHODIMP Disconnect();

public:
    HRESULT Initialize(CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus,
        _In_ CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR const* rgcpfd,
        _In_ FIELD_STATE_PAIR const* rgfsp,
        _In_ ICredentialProviderUser* pcpUser);
    // "Other user" tile: the user types a user name. With pRemoteLogon, user
    // name and password come from a Remote Desktop client instead.
    HRESULT InitializeOtherUser(CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus,
        _In_ CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR const* rgcpfd,
        _In_ FIELD_STATE_PAIR const* rgfsp,
        _In_opt_ const RemoteLogon* pRemoteLogon);
    CustomCredential();

    // The provider that lists this tile; it outlives the listing (nullptr after)
    void SetProvider(_In_opt_ CustomProvider* pProvider) { _pProvider = pProvider; }

    // Friend functions
    friend DWORD WINAPI YubiKeyOATHThread(LPVOID lpParam);

private:
    virtual ~CustomCredential();

    // Core authentication methods
    BOOL ValidatePassword(PCWSTR pwzPassword, std::wstring& error);
    bool CheckPassword();
    HRESULT ReportPasswordRefused(CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* pcpgsr,
                                  PWSTR* ppwszOptionalStatusText,
                                  CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon);
    BOOL ValidateOtpCode(PCWSTR pwzOtpCode);
    void VerifyCodeWithServer(const std::wstring& otpCode, const std::wstring& methodType,
                              bool fRequestOfflineSecret, AuthResponse& authResponse);
    HRESULT SwitchToOtpStep();
    HRESULT SwitchToSmartOtpStep();
    bool OpenCodeWindow(bool fYubiKey);
    CodePrompt::MicrosoftState AskMicrosoftMfa(const std::wstring& code);
    bool CheckYubiKeyCode(const std::wstring& code, bool fOffline, std::wstring& status);
    void CodeWindowFinished(CodePrompt::Result result);
    bool HasAcceptedCode() const;
    bool TakeAcceptedCode();
    void ResetToPasswordStep(bool fForgetRemotePassword);
    HRESULT PerformSeamlessYubiKeyAuth(CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* pcpgsr,
                                       PWSTR* ppwszOptionalStatusText,
                                       CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon);
    HRESULT PerformOfflineYubiKeyAuth(CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* pcpgsr,
                                      PWSTR* ppwszOptionalStatusText,
                                      CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon);
    HRESULT ReadYubiKeyForSubmit(bool fTouch, bool fOffline, std::wstring& otpCode,
                                 CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* pcpgsr,
                                 PWSTR* ppwszOptionalStatusText,
                                 CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon);
    HRESULT AskForCodeInstead(PCWSTR pszStatus,
                              CREDENTIAL_PROVIDER_STATUS_ICON icon,
                              CREDENTIAL_PROVIDER_GET_SERIALIZATION_RESPONSE* pcpgsr,
                              PWSTR* ppwszOptionalStatusText,
                              CREDENTIAL_PROVIDER_STATUS_ICON* pcpsiOptionalStatusIcon);
    bool WaitForYubiKey(IQueryContinueWithStatus* pqcws);
    bool HasTypedCode() const;
    bool HasTypedRecoveryCode() const;
    bool SignInWithRecoveryCode(const std::wstring& code);

    // Post-login helper
    void SetPostLogin2FARequired();
    
    // Helper method to check if 2FA is required for current user
    bool Is2FARequiredForUser();

    // Whether the policy does not ask for the second factor now: at this unlock, or at
    // this place while the server cannot be reached (see SecondFactorSession.h).
    // status is the server's answer about the account, or a failed request.
    bool CanSkipSecondFactor(const UserStatusResponse& status);

    // After a status check: whether the server cannot be reached and this
    // machine can check the code of the account's YubiKey itself
    void UpdateOfflineYubiKey(const UserStatusResponse& status);

    // Remembers that the account passed the second factor now
    void RecordSecondFactor();

    // The account signing in, as the server knows it
    const AccountIdentity& Account();

    // Field setup shared by Initialize and InitializeOtherUser
    HRESULT InitializeFields(CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus,
        _In_ CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR const* rgcpfd,
        _In_ FIELD_STATE_PAIR const* rgfsp);

    // "Other user" tile: sets the account to sign in with from the user name field
    HRESULT ResolveTypedUserName();

    // Fetches the user's status from the server into _smartLoginFlow
    void PrefetchUserStatus();

    // The password typed on the tile, or the one the Remote Desktop client sent
    PCWSTR GetPassword() const;

    // TOTP setup methods
    HRESULT InitiateTOTPSetup();
    HRESULT CompleteTOTPSetup(PCWSTR pwzTotpCode);
    HRESULT SwitchToTOTPSetup();
    HRESULT ConvertBase64ToBitmap(const std::string& base64Data, HBITMAP* phBitmap);

    // Member variables
    long                                    _cRef;
    CREDENTIAL_PROVIDER_USAGE_SCENARIO      _cpus;
    CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR    _rgCredProvFieldDescriptors[SFI_NUM_FIELDS];
    FIELD_STATE_PAIR                        _rgFieldStatePairs[SFI_NUM_FIELDS];
    PWSTR                                   _rgFieldStrings[SFI_NUM_FIELDS];
    PWSTR                                   _pszUserSid;
    PWSTR                                   _pszQualifiedUserName;
    AccountIdentity                         _account;
    ICredentialProviderCredentialEvents2* _pCredProvCredentialEvents;
    bool                                    _fIsLocalUser;

    // "Other user" tile (no SID). The account comes from the user name field
    // (_fUserNameFromField) or from a Remote Desktop client (_remotePassword).
    bool                                    _fOtherUser;
    bool                                    _fUserNameFromField;
    std::wstring                            _logonDomain;
    std::wstring                            _logonUsername;
    std::wstring                            _remotePassword;

    // Multi-factor authentication state
    bool                                    _fPasswordValidated;
    bool                                    _fOtpStep;

    // Windows' verdict on the password for the current submit (see CheckPassword)
    bool                                    _fPasswordChecked;
    bool                                    _fPasswordAccepted;
    std::wstring                            _passwordError;

    // Registration state
    bool                                    _fRegistrationShown;
    
    // TOTP setup state
    bool                                    _fTotpSetupMode;
    HBITMAP                                 _hQRCodeBitmap;
    std::string                             _setupToken;
    std::string                             _methodID;
    
    // Smart login flow state
    UserStatusResponse                      _smartLoginFlow;

    // Background thread state for YubiKey touch
    HANDLE                                  _hYubiKeyThread;
    CRITICAL_SECTION                        _csThreadData;
    std::wstring                            _threadOtpCode;
    bool                                    _threadComplete;
    bool                                    _threadSuccess;
    bool                                    _fThreadCodeOffline; // the code is for the PC's time (see ReadYubiKeyCode)

    // The server cannot be reached and the account signs in with its YubiKey
    // against the offline secret (see UpdateOfflineYubiKey)
    bool                                    _fOfflineYubiKey;
    bool                                    _fOfflineYubiKeyTouch;

    // The user cancelled waiting for the YubiKey (see Connect)
    bool                                    _fYubiKeyWaitCancelled;

    // Parent window handle for dialogs
    HWND                                    _hwndParent;

    // The boxes for the code (see OpenCodeWindow): whom to ask for the submit,
    // and when a code was accepted (GetTickCount64; 0 without one)
    CustomProvider*                         _pProvider;
    ULONGLONG                               _ullCodeAccepted;
    bool                                    _fCodeWindowFailed;      // ask for the YubiKey in Connect() instead
    std::wstring                            _microsoftTransaction;   // the server's number for the sign-in with Microsoft's MFA
    bool                                    _fWindowKeyOffline;      // the window reads the key for the PC's time
};