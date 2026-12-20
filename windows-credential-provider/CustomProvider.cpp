//
// Based on the Microsoft Windows credential provider sample
// (SampleV2CredentialProvider), modified for DoubleCheck.
// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT License; see THIRD_PARTY_NOTICES.txt.
//
// CustomProvider implements ICredentialProvider, which is the main
// interface that logonUI uses to decide which tiles to display.

#include <initguid.h>
#include "CustomProvider.h"
#include "CustomCredential.h"
#include "ApplicationLogger.h"
#include "NetworkService.h"
#include "LocalSecretManager.h"
#include "ConfigService.h"
#include "common.h"
#include "guid.h"
#include "version.h"
#include <vector>

CustomProvider::CustomProvider() :
    _cRef(1),
    _fRecreateEnumeratedCredentials(false),
    _cpus(CPUS_INVALID),
    _pCredProviderUserArray(nullptr),
    _fServerConnected(false),
    _pEvents(nullptr),
    _upAdviseContext(0),
    _pSubmitCredential(nullptr),
    _fHasRemoteLogon(false),
    _fAutoLogonRemote(false),
    _dwRemoteCredential(CREDENTIAL_PROVIDER_NO_DEFAULT)
{
    DllAddRef();
    ApplicationLogger::GetInstance().LogDebug(L"CustomProvider instance created", L"CustomProvider");
}

CustomProvider::~CustomProvider()
{
    UnAdvise();
    _ReleaseEnumeratedCredentials();
    _remoteLogon.Clear();

    if (_pCredProviderUserArray != nullptr)
    {
        _pCredProviderUserArray->Release();
        _pCredProviderUserArray = nullptr;
    }

    DllRelease();
}

// SetUsageScenario is the provider's cue that it's going to be asked for tiles
// in a subsequent call.
HRESULT CustomProvider::SetUsageScenario(
    CREDENTIAL_PROVIDER_USAGE_SCENARIO cpus,
    DWORD /*dwFlags*/)
{
    ApplicationLogger::GetInstance().LogDebug(L"SetUsageScenario called", L"CustomProvider");
    HRESULT hr;

    // Decide which scenarios to support here. Returning E_NOTIMPL simply tells the caller
    // that we're not designed for that scenario.
    switch (cpus)
    {
    case CPUS_LOGON:
    case CPUS_UNLOCK_WORKSTATION:
        {
            ApplicationLogger::GetInstance().LogInfo(L"Provider activated for logon/unlock scenario", L"CustomProvider");
            
            // Check server connectivity and fetch configuration
            OutputDebugStringW(L"[2FA-DEBUG] Checking server connectivity on provider activation\n");
            _fServerConnected = _CheckServerConnectivity();
            
            std::wstring connectivityMsg = L"[2FA-DEBUG] Server connectivity status: " + std::wstring(_fServerConnected ? L"CONNECTED" : L"DISCONNECTED") + L"\n";
            OutputDebugStringW(connectivityMsg.c_str());
            
            // The reason why we need _fRecreateEnumeratedCredentials is because ICredentialProviderSetUserArray::SetUserArray() is called after ICredentialProvider::SetUsageScenario(),
            // while we need the ICredentialProviderUserArray during enumeration in ICredentialProvider::GetCredentialCount()
            _cpus = cpus;
            _fRecreateEnumeratedCredentials = true;
            hr = S_OK;
            break;
        }

    case CPUS_CHANGE_PASSWORD:
    case CPUS_CREDUI:
        ApplicationLogger::GetInstance().LogWarning(L"Provider called for unsupported scenario (CHANGE_PASSWORD/CREDUI)", L"CustomProvider");
        hr = E_NOTIMPL;
        break;

    default:
        hr = E_INVALIDARG;
        break;
    }

    return hr;
}

// LogonUI passes the credential a Remote Desktop client sent, once
// CustomFilter::UpdateRemoteCredential has addressed it to this provider.
HRESULT CustomProvider::SetSerialization(
    _In_ CREDENTIAL_PROVIDER_CREDENTIAL_SERIALIZATION const* pcpcs)
{
    if (pcpcs == nullptr ||
        (_cpus != CPUS_LOGON && _cpus != CPUS_UNLOCK_WORKSTATION) ||
        !IsEqualCLSID(pcpcs->clsidCredentialProvider, CLSID_Custom))
    {
        return E_NOTIMPL;
    }

    _remoteLogon.Clear();
    HRESULT hr = KerbInteractiveUnlockLogonReadPacked(*pcpcs, _remoteLogon.domain, _remoteLogon.username, _remoteLogon.password);
    if (FAILED(hr))
    {
        _remoteLogon.Clear();
        return hr;
    }

    ApplicationLogger::GetInstance().LogInfo(L"Remote Desktop credential received for " +
        (_remoteLogon.domain.empty() ? _remoteLogon.username : _remoteLogon.domain + L"\\" + _remoteLogon.username), L"CustomProvider");
    _fHasRemoteLogon = true;
    _fAutoLogonRemote = !_remoteLogon.password.empty();
    _fRecreateEnumeratedCredentials = true;
    return S_OK;
}

HRESULT CustomProvider::Advise(
    _In_ ICredentialProviderEvents* pcpe,
    _In_ UINT_PTR upAdviseContext)
{
    UnAdvise();
    if (pcpe == nullptr)
    {
        return E_INVALIDARG;
    }
    _pEvents = pcpe;
    _pEvents->AddRef();
    _upAdviseContext = upAdviseContext;
    return S_OK;
}

HRESULT CustomProvider::UnAdvise()
{
    if (_pEvents != nullptr)
    {
        _pEvents->Release();
        _pEvents = nullptr;
    }
    _pSubmitCredential = nullptr;
    return S_OK;
}

// LogonUI has no call to submit a tile. It lists the tiles anew, and
// GetCredentialCount names this one as the default to sign in with.
HRESULT CustomProvider::SubmitCredential(_In_ const CustomCredential* pCredential)
{
    if (_pEvents == nullptr)
    {
        return E_UNEXPECTED;
    }
    _pSubmitCredential = pCredential;
    const HRESULT hr = _pEvents->CredentialsChanged(_upAdviseContext);
    if (FAILED(hr))
    {
        _pSubmitCredential = nullptr;
    }
    return hr;
}

HRESULT CustomProvider::GetFieldDescriptorCount(
    _Out_ DWORD* pdwCount)
{
    *pdwCount = SFI_NUM_FIELDS;
    return S_OK;
}

HRESULT CustomProvider::GetFieldDescriptorAt(
    DWORD dwIndex,
    _Outptr_result_nullonfailure_ CREDENTIAL_PROVIDER_FIELD_DESCRIPTOR** ppcpfd)
{
    HRESULT hr;
    *ppcpfd = nullptr;

    // Verify dwIndex is a valid field.
    if ((dwIndex < SFI_NUM_FIELDS) && ppcpfd)
    {
        hr = FieldDescriptorCoAllocCopy(s_rgCredProvFieldDescriptors[dwIndex], ppcpfd);
    }
    else
    {
        hr = E_INVALIDARG;
    }

    return hr;
}

// Modified to support multiple users
HRESULT CustomProvider::GetCredentialCount(
    _Out_ DWORD* pdwCount,
    _Out_ DWORD* pdwDefault,
    _Out_ BOOL* pbAutoLogonWithDefault)
{
    *pdwDefault = CREDENTIAL_PROVIDER_NO_DEFAULT;
    *pbAutoLogonWithDefault = FALSE;

    if (_fRecreateEnumeratedCredentials)
    {
        _fRecreateEnumeratedCredentials = false;
        _ReleaseEnumeratedCredentials();
        _CreateEnumeratedCredentials();
    }

    // Return the number of credentials we created (one per user, plus "Other user")
    *pdwCount = static_cast<DWORD>(_credentials.size());

    // A Remote Desktop client sent the password: select that tile and submit
    // it once, so the user is only asked for the second factor.
    if (_dwRemoteCredential < *pdwCount)
    {
        *pdwDefault = _dwRemoteCredential;
        *pbAutoLogonWithDefault = _fAutoLogonRemote ? TRUE : FALSE;
        _fAutoLogonRemote = false;
    }

    // The boxes for the code accepted one (SubmitCredential)
    for (DWORD i = 0; _pSubmitCredential != nullptr && i < *pdwCount; i++)
    {
        if (_credentials[i] == _pSubmitCredential)
        {
            *pdwDefault = i;
            *pbAutoLogonWithDefault = TRUE;
            break;
        }
    }
    _pSubmitCredential = nullptr;

    return S_OK;
}

// Modified to return the correct credential for each user
HRESULT CustomProvider::GetCredentialAt(
    DWORD dwIndex,
    _Outptr_result_nullonfailure_ ICredentialProviderCredential** ppcpc)
{
    HRESULT hr = E_INVALIDARG;
    *ppcpc = nullptr;

    if (dwIndex < _credentials.size() && ppcpc)
    {
        hr = _credentials[dwIndex]->QueryInterface(IID_PPV_ARGS(ppcpc));
    }
    return hr;
}

HRESULT CustomProvider::SetUserArray(_In_ ICredentialProviderUserArray* users)
{
    if (_pCredProviderUserArray)
    {
        _pCredProviderUserArray->Release();
    }
    _pCredProviderUserArray = users;
    _pCredProviderUserArray->AddRef();
    return S_OK;
}

void CustomProvider::_CreateEnumeratedCredentials()
{
    switch (_cpus)
    {
    case CPUS_LOGON:
    case CPUS_UNLOCK_WORKSTATION:
    {
        _EnumerateCredentials();
        break;
    }
    default:
        break;
    }
}

void CustomProvider::_ReleaseEnumeratedCredentials()
{
    // Release all credentials
    for (auto& credential : _credentials)
    {
        if (credential != nullptr)
        {
            credential->SetProvider(nullptr); // LogonUI may keep the tile longer
            credential->Release();
        }
    }
    _credentials.clear();
    _dwRemoteCredential = CREDENTIAL_PROVIDER_NO_DEFAULT;
}

// Modified to enumerate ALL users
HRESULT CustomProvider::_EnumerateCredentials()
{
    HRESULT hr = _EnumerateUserCredentials();

    // "Other user": LogonUI asks for it (domain-joined machines, "Don't
    // display last signed-in"), nobody is listed, or a Remote Desktop client
    // named the account. While CustomFilter hides the Windows password tile,
    // these users have no other way to sign in.
    CREDENTIAL_PROVIDER_ACCOUNT_OPTIONS cpao = CPAO_NONE;
    if (_pCredProviderUserArray == nullptr || FAILED(_pCredProviderUserArray->GetAccountOptions(&cpao)))
    {
        cpao = CPAO_NONE;
    }
    if (_fHasRemoteLogon || _credentials.empty() || (cpao & (CPAO_EMPTY_LOCAL | CPAO_EMPTY_CONNECTED)) != 0)
    {
        CustomCredential* pCredential = new(std::nothrow) CustomCredential();
        if (pCredential != nullptr)
        {
            HRESULT hrOther = pCredential->InitializeOtherUser(_cpus, s_rgCredProvFieldDescriptors, s_rgFieldStatePairs,
                _fHasRemoteLogon ? &_remoteLogon : nullptr);
            if (SUCCEEDED(hrOther))
            {
                if (_fHasRemoteLogon)
                {
                    _dwRemoteCredential = static_cast<DWORD>(_credentials.size());
                }
                pCredential->SetProvider(this);
                _credentials.push_back(pCredential);
                hr = S_OK;
            }
            else
            {
                pCredential->Release();
            }
        }
    }
    return hr;
}

HRESULT CustomProvider::_EnumerateUserCredentials()
{
    HRESULT hr = E_UNEXPECTED;
    if (_pCredProviderUserArray != nullptr)
    {
        DWORD dwUserCount;
        _pCredProviderUserArray->GetCount(&dwUserCount);

        // Create a credential for EACH user
        for (DWORD i = 0; i < dwUserCount; i++)
        {
            ICredentialProviderUser* pCredUser;
            hr = _pCredProviderUserArray->GetAt(i, &pCredUser);  // Get user at index i
            if (SUCCEEDED(hr))
            {
                CustomCredential* pCredential = new(std::nothrow) CustomCredential();
                if (pCredential != nullptr)
                {
                    hr = pCredential->Initialize(_cpus, s_rgCredProvFieldDescriptors, s_rgFieldStatePairs, pCredUser);
                    if (SUCCEEDED(hr))
                    {
                        pCredential->SetProvider(this);
                        _credentials.push_back(pCredential);
                    }
                    else
                    {
                        pCredential->Release();
                    }
                }
                else
                {
                    hr = E_OUTOFMEMORY;
                }
                pCredUser->Release();
            }

            // Continue with other users even if one fails
            if (FAILED(hr))
            {
                hr = S_OK;  // Don't fail the entire enumeration for one user
            }
        }

        // If we have at least one credential, consider it a success
        if (!_credentials.empty())
        {
            hr = S_OK;
        }
    }
    return hr;
}

bool CustomProvider::_CheckServerConnectivity()
{
    OutputDebugStringW(L"[2FA-DEBUG] _CheckServerConnectivity called\n");
    
    try {
        // Initialize NetworkService if needed
        NetworkService& networkService = NetworkService::GetInstance();
        if (!networkService.Initialize()) {
            OutputDebugStringW(L"[2FA-DEBUG] Failed to initialize NetworkService\n");
            ApplicationLogger::GetInstance().LogError(L"Failed to initialize NetworkService", L"CustomProvider");
            return false;
        }
        
        // Check server health
        bool isHealthy = networkService.CheckServerHealth();
        if (isHealthy) {
            OutputDebugStringW(L"[2FA-DEBUG] Server health check PASSED\n");
            ApplicationLogger::GetInstance().LogInfo(L"Server health check passed", L"CustomProvider");
            
            // Check if machine has a client secret
            ConfigService& configService = ConfigService::GetInstance();
            configService.Initialize(); // Ensure config is loaded from registry
            std::wstring clientSecret = configService.GetClientSecret();
            
            std::wstring secretDebugMsg = L"[2FA-DEBUG] Client secret check: " + std::wstring(clientSecret.empty() ? L"EMPTY" : L"EXISTS") + L" (length: " + std::to_wstring(clientSecret.length()) + L")\n";
            OutputDebugStringW(secretDebugMsg.c_str());
            
            std::wstring guidDebugMsg = L"[2FA-DEBUG] Machine GUID: " + configService.GetMachineGUID() + L"\n";
            OutputDebugStringW(guidDebugMsg.c_str());
            
            MachineRegistrationRequest machine;
            machine.tpm_available = LocalSecretManager::IsTpmAvailable();
            machine.machine_guid = configService.GetMachineGUID();
            machine.hostname = _GetHostname();
            machine.ip_address = networkService.GetLocalIPAddress();
            machine.os_version = _GetWindowsVersion();
            machine.credential_provider_version = CLIENT_VERSION;

            if (clientSecret.empty() && !_RegisterMachine(machine)) {
                return true; // Server reachable, but this machine is not registered
            }
            
            // Important: Refresh ConfigService to get the newly stored client secret
            configService.ReloadConfig();
            
            // Tell the server which client runs here (the console shows outdated
            // ones), and get its policy
            MachineRegistrationResponse config;
            bool reported = networkService.SendHeartbeat(machine, config);
            if (!reported && config.unknown_machine) {
                // Removed in the console. The credential stays in the registry
                // when the client is uninstalled, so after a new installation
                // the machine still has it, next to the new enrollment token.
                ApplicationLogger::GetInstance().LogWarning(L"The server does not know this machine (removed in the console?)", L"CustomProvider");
                const std::wstring rejectedSecret = configService.GetClientSecret();
                configService.ReloadConfig(); // another sign-in screen may have registered meanwhile
                if (configService.GetClientSecret() == rejectedSecret && !_RegisterMachine(machine)) {
                    return true; // the old credential stays until there is a new one
                }
                reported = networkService.SendHeartbeat(machine, config);
            }
            if (reported) {
                ApplicationLogger::GetInstance().LogInfo(L"Reported client " CLIENT_VERSION L" to the server", L"CustomProvider");
                
                // A token left from an upgrade of a registered machine: with it,
                // the machine would register again by itself after an
                // administrator removes it.
                if (!configService.GetEnrollmentToken().empty()) {
                    ApplicationLogger::GetInstance().LogInfo(L"This machine is registered: deleting the unused enrollment token", L"CustomProvider");
                    configService.ClearEnrollmentToken();
                }

                networkService.SyncRecoveryCode();

                // Update local configuration with server settings if needed
                return true;
            } else {
                ApplicationLogger::GetInstance().LogWarning(L"Could not report this machine to the server", L"CustomProvider");
                return true; // Server is reachable even if the report fails
            }
        } else {
            OutputDebugStringW(L"[2FA-DEBUG] Server health check FAILED\n");
            ApplicationLogger::GetInstance().LogError(L"Server health check failed", L"CustomProvider");
            
            // Check if offline mode is enabled
            const auto& config = ConfigService::GetInstance().GetConfig();
            if (config.offline.enabled) {
                OutputDebugStringW(L"[2FA-DEBUG] Offline mode enabled - continuing with local validation\n");
                ApplicationLogger::GetInstance().LogInfo(L"Using offline mode due to server unavailability", L"CustomProvider");
                return false; // Server not connected but offline mode available
            } else {
                OutputDebugStringW(L"[2FA-DEBUG] Offline mode disabled - codes cannot be checked until the server is back\n");
                ApplicationLogger::GetInstance().LogWarning(L"Server unreachable and offline sign-in disabled - sign-ins need the server", L"CustomProvider");
                return false;
            }
        }
    }
    catch (...) {
        OutputDebugStringW(L"[2FA-DEBUG] Exception during server connectivity check\n");
        ApplicationLogger::GetInstance().LogError(L"Exception during server connectivity check", L"CustomProvider");
        return false;
    }
}

// Registers this machine with the enrollment token from the installer and stores
// its credential. Returns false, and changes nothing, when that is not possible.
bool CustomProvider::_RegisterMachine(MachineRegistrationRequest& machine)
{
    ConfigService& configService = ConfigService::GetInstance();

    // The server only registers machines that present an enrollment token.
    machine.enrollment_token = configService.GetEnrollmentToken();
    if (machine.enrollment_token.empty()) {
        OutputDebugStringW(L"[2FA-DEBUG] Machine not registered and no enrollment token - skipping registration\n");
        ApplicationLogger::GetInstance().LogError(
            L"Machine is not registered and has no enrollment token. Reinstall with ENROLLMENT_TOKEN from the console (Enrollment tokens).",
            L"CustomProvider");
        return false;
    }

    OutputDebugStringW(L"[2FA-DEBUG] Attempting machine registration\n");
    ApplicationLogger::GetInstance().LogInfo(L"Attempting machine registration", L"CustomProvider");

    MachineRegistrationResponse response;
    if (!NetworkService::GetInstance().RegisterMachine(machine, response) || response.client_secret.empty()) {
        OutputDebugStringW(L"[2FA-DEBUG] Machine registration failed\n");
        ApplicationLogger::GetInstance().LogError(L"Machine registration failed: " + response.message, L"CustomProvider");
        return false;
    }

    OutputDebugStringW(L"[2FA-DEBUG] Machine registration successful\n");
    ApplicationLogger::GetInstance().LogInfo(L"Machine registration successful", L"CustomProvider");

    // The rules of an earlier registration do not count any more
    configService.SetAskedPlaces(response.server_config.computer_sign_in, response.server_config.rdp_sign_in);

    // Store the client secret; the enrollment token is no longer needed
    if (configService.SetClientSecret(response.client_secret)) {
        configService.ClearEnrollmentToken();
    }

    // The server has no record of offline secrets from an earlier registration
    // and could not revoke them. Users get a new one when they next sign in.
    LocalSecretManager::RemoveAll();
    return true;
}

std::wstring CustomProvider::_GetWindowsVersion()
{
    std::wstring version = L"Windows (Unknown)";
    
    // Get version info using RtlGetVersion
    typedef NTSTATUS(WINAPI* RtlGetVersionPtr)(PRTL_OSVERSIONINFOW);
    HMODULE hMod = ::GetModuleHandleW(L"ntdll.dll");
    if (hMod) {
        RtlGetVersionPtr fxPtr = (RtlGetVersionPtr)::GetProcAddress(hMod, "RtlGetVersion");
        if (fxPtr) {
            RTL_OSVERSIONINFOW rovi = { 0 };
            rovi.dwOSVersionInfoSize = sizeof(rovi);
            if (fxPtr(&rovi) == 0) { // STATUS_SUCCESS
                // Windows 11 is version 10.0 build 22000+
                if (rovi.dwMajorVersion == 10 && rovi.dwMinorVersion == 0) {
                    if (rovi.dwBuildNumber >= 22000) {
                        version = L"Windows 11 (Build " + std::to_wstring(rovi.dwBuildNumber) + L")";
                    } else {
                        version = L"Windows 10 (Build " + std::to_wstring(rovi.dwBuildNumber) + L")";
                    }
                } else {
                    version = L"Windows " + std::to_wstring(rovi.dwMajorVersion) + L"." + 
                             std::to_wstring(rovi.dwMinorVersion) + L" (Build " + 
                             std::to_wstring(rovi.dwBuildNumber) + L")";
                }
            }
        }
    }
    
    return version;
}

std::wstring CustomProvider::_GetHostname()
{
    DWORD size = MAX_COMPUTERNAME_LENGTH + 1;
    wchar_t hostname[MAX_COMPUTERNAME_LENGTH + 1];
    
    if (GetComputerNameW(hostname, &size)) {
        return std::wstring(hostname);
    }
    
    return L"Unknown";
}

// Boilerplate code to create our provider.
HRESULT Custom_CreateInstance(_In_ REFIID riid, _Outptr_ void** ppv)
{
    HRESULT hr;
    CustomProvider* pProvider = new(std::nothrow) CustomProvider();
    if (pProvider)
    {
        hr = pProvider->QueryInterface(riid, ppv);
        pProvider->Release();
    }
    else
    {
        hr = E_OUTOFMEMORY;
    }
    return hr;
}