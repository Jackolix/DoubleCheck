#pragma once

#include "helpers.h"
#include <windows.h>

// CustomFilter implements ICredentialProviderFilter. LogonUI asks it which
// credential providers to show and lets it redirect credentials sent by a
// Remote Desktop client.
class CustomFilter : public ICredentialProviderFilter
{
public:
    // IUnknown
    IFACEMETHODIMP_(ULONG) AddRef()
    {
        return InterlockedIncrement(&_cRef);
    }

    IFACEMETHODIMP_(ULONG) Release()
    {
        long cRef = InterlockedDecrement(&_cRef);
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
            QITABENT(CustomFilter, ICredentialProviderFilter), // IID_ICredentialProviderFilter
            {0},
        };
        return QISearch(this, qit, riid, ppv);
    }

public:
    // ICredentialProviderFilter
    IFACEMETHODIMP Filter(CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus,
        DWORD dwFlags,
        _In_reads_(cProviders) GUID* rgclsidProviders,
        _Inout_updates_(cProviders) BOOL* rgbAllow,
        DWORD cProviders);
    IFACEMETHODIMP UpdateRemoteCredential(
        _In_ const CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION* pcpcsIn,
        _Out_ CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION* pcpcsOut);

    friend HRESULT CustomFilter_CreateInstance(_In_ REFIID riid, _Outptr_ void** ppv);

protected:
    CustomFilter();
    ~CustomFilter();

private:
    long _cRef;
};
