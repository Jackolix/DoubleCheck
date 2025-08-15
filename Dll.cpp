//
// THIS CODE AND INFORMATION IS PROVIDED "AS IS" WITHOUT WARRANTY OF
// ANY KIND, EITHER EXPRESSED OR IMPLIED, INCLUDING BUT NOT LIMITED TO
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND/OR FITNESS FOR A
// PARTICULAR PURPOSE.
//
// Copyright (c) Microsoft Corporation. All rights reserved.
//
// Standard dll required functions and class factory implementation.

#include <windows.h>
#include <unknwn.h>
#include "Dll.h"
#include "helpers.h"

static long g_cRef = 0;   // global dll reference count
HINSTANCE g_hinst = NULL; // global dll hinstance

extern HRESULT CSample_CreateInstance(__in REFIID riid, __deref_out void** ppv);
EXTERN_C GUID CLSID_CSample;

class CClassFactory : public IClassFactory
{
public:
    CClassFactory() : _cRef(1)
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
            hr = CSample_CreateInstance(riid, ppv);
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
};

HRESULT CClassFactory_CreateInstance(__in REFCLSID rclsid, __in REFIID riid, __deref_out void **ppv)
{
    *ppv = NULL;

    HRESULT hr;

    if (CLSID_CSample == rclsid)
    {
        CClassFactory* pcf = new CClassFactory();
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

STDAPI DllRegisterServer()
{
    HRESULT hr = E_FAIL;
    HKEY hKey = NULL;
    WCHAR szModule[MAX_PATH];
    
    if (GetModuleFileName(g_hinst, szModule, ARRAYSIZE(szModule)))
    {
        // Register CLSID
        WCHAR szCLSID[39];
        StringFromGUID2(CLSID_CSample, szCLSID, ARRAYSIZE(szCLSID));
        
        WCHAR szSubkey[MAX_PATH];
        swprintf_s(szSubkey, ARRAYSIZE(szSubkey), L"CLSID\\%s", szCLSID);
        
        LONG result = RegCreateKeyEx(HKEY_CLASSES_ROOT, szSubkey, 0, NULL, 0, KEY_WRITE, NULL, &hKey, NULL);
        if (result == ERROR_SUCCESS)
        {
            const WCHAR* pszProviderName = L"SampleV2CredentialProvider";
            RegSetValueEx(hKey, NULL, 0, REG_SZ, (const BYTE*)pszProviderName, (DWORD)((wcslen(pszProviderName) + 1) * sizeof(WCHAR)));
            RegCloseKey(hKey);
            hKey = NULL;
            
            // Register InprocServer32
            swprintf_s(szSubkey, ARRAYSIZE(szSubkey), L"CLSID\\%s\\InprocServer32", szCLSID);
            result = RegCreateKeyEx(HKEY_CLASSES_ROOT, szSubkey, 0, NULL, 0, KEY_WRITE, NULL, &hKey, NULL);
            if (result == ERROR_SUCCESS)
            {
                RegSetValueEx(hKey, NULL, 0, REG_SZ, (const BYTE*)szModule, (DWORD)((wcslen(szModule) + 1) * sizeof(WCHAR)));
                const WCHAR* pszThreadingModel = L"Apartment";
                RegSetValueEx(hKey, L"ThreadingModel", 0, REG_SZ, (const BYTE*)pszThreadingModel, (DWORD)((wcslen(pszThreadingModel) + 1) * sizeof(WCHAR)));
                RegCloseKey(hKey);
                hKey = NULL;
                
                // Register Credential Provider
                swprintf_s(szSubkey, ARRAYSIZE(szSubkey), L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Authentication\\Credential Providers\\%s", szCLSID);
                result = RegCreateKeyEx(HKEY_LOCAL_MACHINE, szSubkey, 0, NULL, 0, KEY_WRITE, NULL, &hKey, NULL);
                if (result == ERROR_SUCCESS)
                {
                    RegSetValueEx(hKey, NULL, 0, REG_SZ, (const BYTE*)pszProviderName, (DWORD)((wcslen(pszProviderName) + 1) * sizeof(WCHAR)));
                    RegCloseKey(hKey);
                    hKey = NULL;
                    hr = S_OK;
                }
                else
                {
                    hr = HRESULT_FROM_WIN32(result);
                }
            }
            else
            {
                hr = HRESULT_FROM_WIN32(result);
            }
        }
        else
        {
            hr = HRESULT_FROM_WIN32(result);
        }
    }
    else
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
    }
    
    if (hKey)
    {
        RegCloseKey(hKey);
    }
    
    return hr;
}

STDAPI DllUnregisterServer()
{
    HRESULT hr = S_OK;
    WCHAR szCLSID[39];
    StringFromGUID2(CLSID_CSample, szCLSID, ARRAYSIZE(szCLSID));
    
    WCHAR szSubkey[MAX_PATH];
    
    // Unregister Credential Provider
    swprintf_s(szSubkey, ARRAYSIZE(szSubkey), L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Authentication\\Credential Providers\\%s", szCLSID);
    LONG result = RegDeleteKeyW(HKEY_LOCAL_MACHINE, szSubkey);
    if (result != ERROR_SUCCESS && result != ERROR_FILE_NOT_FOUND)
    {
        hr = HRESULT_FROM_WIN32(result);
    }
    
    // Unregister CLSID
    swprintf_s(szSubkey, ARRAYSIZE(szSubkey), L"CLSID\\%s\\InprocServer32", szCLSID);
    result = RegDeleteKeyW(HKEY_CLASSES_ROOT, szSubkey);
    if (result != ERROR_SUCCESS && result != ERROR_FILE_NOT_FOUND)
    {
        hr = HRESULT_FROM_WIN32(result);
    }
    
    swprintf_s(szSubkey, ARRAYSIZE(szSubkey), L"CLSID\\%s", szCLSID);
    result = RegDeleteKeyW(HKEY_CLASSES_ROOT, szSubkey);
    if (result != ERROR_SUCCESS && result != ERROR_FILE_NOT_FOUND)
    {
        hr = HRESULT_FROM_WIN32(result);
    }
    
    return hr;
}

