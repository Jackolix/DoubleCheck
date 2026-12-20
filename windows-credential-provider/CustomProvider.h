//
// Based on the Microsoft Windows credential provider sample
// (SampleV2CredentialProvider), modified for DoubleCheck.
// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT License; see THIRD_PARTY_NOTICES.txt.
//
#include "common.h"
#include "helpers.h"
#include <windows.h>
#include <strsafe.h>
#include <new>
#include <vector>

#include "CustomCredential.h"

class CustomProvider : public ICredentialProvider,
    public ICredentialProviderSetUserArray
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
            QITABENT(CustomProvider, ICredentialProvider), // IID_ICredentialProvider
            QITABENT(CustomProvider, ICredentialProviderSetUserArray), // IID_ICredentialProviderSetUserArray
            {0},
        };
        return QISearch(this, qit, riid, ppv);
    }

public:
    IFACEMETHODIMP SetUsageScenario(CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus, DWORD dwFlags);
    IFACEMETHODIMP SetSerialization(_In_ CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION const* pcpcs);

    IFACEMETHODIMP Advise(_In_ ICredentialProviderEvents* pcpe, _In_ UINT_PTR upAdviseContext);
    IFACEMETHODIMP UnAdvise();

    IFACEMETHODIMP GetFieldDescriptorCount(_Out_ DWORD* pdwCount);
    IFACEMETHODIMP GetFieldDescriptorAt(DWORD dwIndex, _Outptr_result_nullonfailure_ CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR** ppcpfd);

    IFACEMETHODIMP GetCredentialCount(_Out_ DWORD* pdwCount,
        _Out_ DWORD* pdwDefault,
        _Out_ BOOL* pbAutoLogonWithDefault);
    IFACEMETHODIMP GetCredentialAt(DWORD dwIndex,
        _Outptr_result_nullonfailure_ ICredentialProviderCredential** ppcpc);

    IFACEMETHODIMP SetUserArray(_In_ ICredentialProviderUserArray* users);

    // Has LogonUI submit this tile now, as if the user had pressed Enter
    HRESULT SubmitCredential(_In_ const CustomCredential* pCredential);

    friend HRESULT Custom_CreateInstance(_In_ REFIID riid, _Outptr_ void** ppv);

protected:
    CustomProvider();
    __override ~CustomProvider();

private:
    void _ReleaseEnumeratedCredentials();
    void _CreateEnumeratedCredentials();
    HRESULT _EnumerateCredentials();
    HRESULT _EnumerateUserCredentials();
    bool _CheckServerConnectivity();
    bool _RegisterMachine(MachineRegistrationRequest& machine);
    std::wstring _GetWindowsVersion();
    std::wstring _GetHostname();

private:
    long                                    _cRef;            // Used for reference counting.
    std::vector<CustomCredential*>         _credentials;     // Vector to store credentials for all users
    bool                                    _fRecreateEnumeratedCredentials;
    CREDENTIAL_PROVIDER_USAGE_SCENARIO      _cpus;
    ICredentialProviderUserArray* _pCredProviderUserArray;
    bool                                    _fServerConnected;       // Server connectivity status

    // LogonUI, to have a tile submitted (SubmitCredential)
    ICredentialProviderEvents*              _pEvents;
    UINT_PTR                                _upAdviseContext;
    const CustomCredential*                 _pSubmitCredential; // at the next listing, once

    // Credential from a Remote Desktop client (SetSerialization)
    RemoteLogon                             _remoteLogon;
    bool                                    _fHasRemoteLogon;
    bool                                    _fAutoLogonRemote;       // sign in with it once, without a click
    DWORD                                   _dwRemoteCredential;     // its index in _credentials
};