//
// Based on the Microsoft Windows credential provider sample
// (SampleV2CredentialProvider), modified for DoubleCheck.
// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT License; see THIRD_PARTY_NOTICES.txt.
//
#include <windows.h>
#include <unknwn.h>
#include "Dll.h"
#include "helpers.h"

static long g_cRef = 0;   // global dll reference count
HINSTANCE g_hinst = NULL; // global dll hinstance

extern HRESULT Custom_CreateInstance(__in REFIID riid, __deref_out void** ppv);
extern HRESULT CustomFilter_CreateInstance(__in REFIID riid, __deref_out void** ppv);
EXTERN_C GUID CLSID_Custom;
EXTERN_C GUID CLSID_CustomFilter;

typedef HRESULT (*PFNCREATEINSTANCE)(__in REFIID riid, __deref_out void** ppv);

class CClassFactory : public IClassFactory
{
public:
    CClassFactory(PFNCREATEINSTANCE pfnCreate) : _cRef(1), _pfnCreate(pfnCreate)
    {
    }

    // IUnknown
    IFACEMETHODIMP QueryInterface(__in REFIID riid, __deref_out void **ppv)
    {
        static const QITAB qit[] =
        {
            QITABENT(CClassFactory, IClassFactory),
            { 0 },
        };
        return QISearch(this, qit, riid, ppv);
    }

    IFACEMETHODIMP_(ULONG) AddRef()
    {
        return InterlockedIncrement(&_cRef);
    }

    IFACEMETHODIMP_(ULONG) Release()
    {
        long cRef = InterlockedDecrement(&_cRef);
        if (!cRef)
            delete this;
        return cRef;
    }

    // IClassFactory
    IFACEMETHODIMP CreateInstance(__in IUnknown* pUnkOuter, __in REFIID riid, __deref_out void **ppv)
    {
        HRESULT hr;
        if (!pUnkOuter)
        {
            hr = _pfnCreate(riid, ppv);
        }
        else
        {
            *ppv = NULL;
            hr = CLASS_E_NOAGGREGATION;
        }
        return hr;
    }

    IFACEMETHODIMP LockServer(__in BOOL bLock)
    {
        if (bLock)
        {
            DllAddRef();
        }
        else
        {
            DllRelease();
        }
        return S_OK;
    }

private:
    ~CClassFactory()
    {
    }
    long _cRef;
    PFNCREATEINSTANCE _pfnCreate;
};

HRESULT CClassFactory_CreateInstance(__in REFCLSID rclsid, __in REFIID riid, __deref_out void **ppv)
{
    *ppv = NULL;

    HRESULT hr;

    PFNCREATEINSTANCE pfnCreate = NULL;
    if (CLSID_Custom == rclsid)
    {
        pfnCreate = Custom_CreateInstance;
    }
    else if (CLSID_CustomFilter == rclsid)
    {
        pfnCreate = CustomFilter_CreateInstance;
    }

    if (pfnCreate)
    {
        CClassFactory* pcf = new CClassFactory(pfnCreate);
        if (pcf)
        {
            hr = pcf->QueryInterface(riid, ppv);
            pcf->Release();
        }
        else
        {
            hr = E_OUTOFMEMORY;
        }
    }
    else
    {
        hr = CLASS_E_CLASSNOTAVAILABLE;
    }
    return hr;
}

void DllAddRef()
{
    InterlockedIncrement(&g_cRef);
}

void DllRelease()
{
    InterlockedDecrement(&g_cRef);
}

STDAPI DllCanUnloadNow()
{
    return (g_cRef > 0) ? S_FALSE : S_OK;
}

STDAPI DllGetClassObject(__in REFCLSID rclsid, __in REFIID riid, __deref_out void** ppv)
{
    return CClassFactory_CreateInstance(rclsid, riid, ppv);
}

STDAPI_(BOOL) DllMain(__in HINSTANCE hinstDll, __in DWORD dwReason, __in void *)
{
    switch (dwReason)
    {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hinstDll);
        break;
    case DLL_PROCESS_DETACH:
    case DLL_THREAD_ATTACH:
    case DLL_THREAD_DETACH:
        break;
    }

    g_hinst = hinstDll;
    return TRUE;
}

static const WCHAR c_szProvidersKey[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Authentication\\Credential Providers";
static const WCHAR c_szFiltersKey[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Authentication\\Credential Provider Filters";

static HRESULT _SetStringValue(HKEY hKey, PCWSTR pszName, PCWSTR pszValue)
{
    LONG result = RegSetValueEx(hKey, pszName, 0, REG_SZ, (const BYTE*)pszValue, (DWORD)((wcslen(pszValue) + 1) * sizeof(WCHAR)));
    return HRESULT_FROM_WIN32(result);
}

static HRESULT _CreateKeyWithDefault(HKEY hRoot, PCWSTR pszSubkey, PCWSTR pszDefault, HKEY* phKey)
{
    *phKey = NULL;
    LONG result = RegCreateKeyEx(hRoot, pszSubkey, 0, NULL, 0, KEY_WRITE, NULL, phKey, NULL);
    if (result != ERROR_SUCCESS)
    {
        return HRESULT_FROM_WIN32(result);
    }
    return _SetStringValue(*phKey, NULL, pszDefault);
}

// Registers a COM class of this DLL and lists it under pszListKey
// (Credential Providers or Credential Provider Filters).
static HRESULT _RegisterClass(REFCLSID rclsid, PCWSTR pszName, PCWSTR pszListKey, PCWSTR pszModule)
{
    WCHAR szCLSID[39];
    StringFromGUID2(rclsid, szCLSID, ARRAYSIZE(szCLSID));

    WCHAR szSubkey[MAX_PATH];
    HKEY hKey;
    swprintf_s(szSubkey, ARRAYSIZE(szSubkey), L"CLSID\\%s", szCLSID);
    HRESULT hr = _CreateKeyWithDefault(HKEY_CLASSES_ROOT, szSubkey, pszName, &hKey);
    if (hKey)
    {
        RegCloseKey(hKey);
    }

    if (SUCCEEDED(hr))
    {
        swprintf_s(szSubkey, ARRAYSIZE(szSubkey), L"CLSID\\%s\\InprocServer32", szCLSID);
        hr = _CreateKeyWithDefault(HKEY_CLASSES_ROOT, szSubkey, pszModule, &hKey);
        if (SUCCEEDED(hr))
        {
            hr = _SetStringValue(hKey, L"ThreadingModel", L"Apartment");
        }
        if (hKey)
        {
            RegCloseKey(hKey);
        }
    }

    if (SUCCEEDED(hr))
    {
        swprintf_s(szSubkey, ARRAYSIZE(szSubkey), L"%s\\%s", pszListKey, szCLSID);
        hr = _CreateKeyWithDefault(HKEY_LOCAL_MACHINE, szSubkey, pszName, &hKey);
        if (hKey)
        {
            RegCloseKey(hKey);
        }
    }
    return hr;
}

static HRESULT _UnregisterClass(REFCLSID rclsid, PCWSTR pszListKey)
{
    HRESULT hr = S_OK;
    WCHAR szCLSID[39];
    StringFromGUID2(rclsid, szCLSID, ARRAYSIZE(szCLSID));

    WCHAR szSubkeys[3][MAX_PATH];
    swprintf_s(szSubkeys[0], MAX_PATH, L"%s\\%s", pszListKey, szCLSID);
    swprintf_s(szSubkeys[1], MAX_PATH, L"CLSID\\%s\\InprocServer32", szCLSID);
    swprintf_s(szSubkeys[2], MAX_PATH, L"CLSID\\%s", szCLSID);
    HKEY rghRoots[3] = { HKEY_LOCAL_MACHINE, HKEY_CLASSES_ROOT, HKEY_CLASSES_ROOT };

    for (int i = 0; i < 3; i++)
    {
        LONG result = RegDeleteKeyW(rghRoots[i], szSubkeys[i]);
        if (result != ERROR_SUCCESS && result != ERROR_FILE_NOT_FOUND)
        {
            hr = HRESULT_FROM_WIN32(result);
        }
    }
    return hr;
}

STDAPI DllRegisterServer()
{
    WCHAR szModule[MAX_PATH];
    if (!GetModuleFileName(g_hinst, szModule, ARRAYSIZE(szModule)))
    {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    HRESULT hr = _RegisterClass(CLSID_Custom, L"CredentialProvider", c_szProvidersKey, szModule);
    if (SUCCEEDED(hr))
    {
        // The filter hides the other sign-in options; register it only with the provider in place.
        hr = _RegisterClass(CLSID_CustomFilter, L"CredentialProviderFilter", c_szFiltersKey, szModule);
    }
    return hr;
}

STDAPI DllUnregisterServer()
{
    // Filter first, so it is never registered without the provider.
    HRESULT hrFilter = _UnregisterClass(CLSID_CustomFilter, c_szFiltersKey);
    HRESULT hrProvider = _UnregisterClass(CLSID_Custom, c_szProvidersKey);
    return FAILED(hrFilter) ? hrFilter : hrProvider;
}

