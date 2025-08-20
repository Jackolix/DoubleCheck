//
// CSampleCredential.h (Cleaned up and Fixed)
//

#pragma once

#include "common.h"
#include "ConfigService.h"
#include "NetworkService.h"
#include "WebSocketService.h"
#include <windows.h>
#include <strsafe.h>
#include <shlguid.h>
#include <propkey.h>
#include <string>
#include <commctrl.h>
#include "dll.h"
#include "resource.h"

class CSampleCredential : public ICredentialProviderCredential2, ICredentialProviderCredentialWithFieldOptions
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
        static const QITAB qit[] =
        {
            QITABENT(CSampleCredential, ICredentialProviderCredential), // IID_ICredentialProviderCredential
            QITABENT(CSampleCredential, ICredentialProviderCredential2), // IID_ICredentialProviderCredential2
            QITABENT(CSampleCredential, ICredentialProviderCredentialWithFieldOptions), //IID_ICredentialProviderCredentialWithFieldOptions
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

public:
    HRESULT Initialize(CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus,
        _In_ CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR const* rgcpfd,
        _In_ FIELD_STATE_PAIR const* rgfsp,
        _In_ ICredentialProviderUser* pcpUser);
    CSampleCredential();

private:
    virtual ~CSampleCredential();

    // Core authentication methods
    BOOL ValidatePassword(PCWSTR pwzPassword);
    BOOL ValidateOtpCode(PCWSTR pwzOtpCode);
    HRESULT SwitchToOtpStep();

    // Simplified 2FA Registration methods
    bool IsUserRegisteredFor2FA();
    bool MarkUserAsRegistered();
    BOOL ShowRegistrationWindow();           // Simplified version
    BOOL ShowRegistrationFallback();        // Keep for testing
    BOOL ShowTOTPRegistration();             // Network-based TOTP registration

    // Post-login helper
    void SetPostLogin2FARequired();         // NEW METHOD

    // TOTP helper methods
    std::wstring GenerateTOTPSecret();
    std::wstring GenerateQRCodeData(const std::wstring& secret, const std::wstring& username);

    // Configuration and logging methods
    bool Initialize2FAConfig();
    bool InitializeWebSocketService();
    bool Is2FARequiredForUser();
    void LogAuthenticationAttempt(bool success, const std::wstring& reason = L"");
    
    // WebSocket message handlers
    void OnPolicyUpdate(const PolicyUpdate& policy);
    void OnAccountLock(const AccountLock& lock);
    void OnConfigUpdate(const ConfigUpdate& config);
    void OnSecurityEvent(const SecurityEvent& event);

    // Member variables
    long                                    _cRef;
    CREDENTIAL_PROVIDER_USAGE_SCENARIO      _cpus;
    CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR    _rgCredProvFieldDescriptors[SFI_NUM_FIELDS];
    FIELD_STATE_PAIR                        _rgFieldStatePairs[SFI_NUM_FIELDS];
    PWSTR                                   _rgFieldStrings[SFI_NUM_FIELDS];
    PWSTR                                   _pszUserSid;
    PWSTR                                   _pszQualifiedUserName;
    ICredentialProviderCredentialEvents2* _pCredProvCredentialEvents;
    bool                                    _fIsLocalUser;

    // Multi-factor authentication state
    bool                                    _fPasswordValidated;
    bool                                    _fOtpStep;

    // Registration state
    bool                                    _fRegistrationShown;
    std::wstring                            _currentSecret;

    // Configuration state
    bool                                    _fConfigInitialized;
    
    // Parent window handle for dialogs
    HWND                                    _hwndParent;
};