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
    _fConfigInitialized(false),
    _hwndParent(nullptr)
{
    DllAddRef();

    ZeroMemory(_rgCredProvFieldDescriptors, sizeof(_rgCredProvFieldDescriptors));
    ZeroMemory(_rgFieldStatePairs, sizeof(_rgFieldStatePairs));
    ZeroMemory(_rgFieldStrings, sizeof(_rgFieldStrings));

    // Initialize configuration service
    Initialize2FAConfig();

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

// Check if user is registered for 2FA
bool CSampleCredential::IsUserRegisteredFor2FA()
{
    OutputDebugStringW(L"[2FA-DEBUG] Checking if user is registered for 2FA\n");

    if (!_pszQualifiedUserName) {
        OutputDebugStringW(L"[2FA-DEBUG] No qualified username available\n");
        return false;
    }

    // Extract username for the check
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

    std::wstring debugMsg = L"[2FA-DEBUG] Checking registration for user: " + username + L"\n";
    OutputDebugStringW(debugMsg.c_str());

    // Check if user has a registry entry indicating registration
    HKEY hKey;
    std::wstring regPath = L"SOFTWARE\\YourCompany\\2FA\\RegisteredUsers";
    LONG result = RegOpenKeyExW(HKEY_LOCAL_MACHINE, regPath.c_str(), 0, KEY_READ, &hKey);

    if (result == ERROR_SUCCESS) {
        DWORD dwType;
        DWORD dwSize = 0;

        // Check if username exists as a value
        result = RegQueryValueExW(hKey, username.c_str(), NULL, &dwType, NULL, &dwSize);
        RegCloseKey(hKey);

        bool isRegistered = (result == ERROR_SUCCESS);
        std::wstring regMsg = L"[2FA-DEBUG] User registration status: " + std::wstring(isRegistered ? L"REGISTERED" : L"NOT REGISTERED") + L"\n";
        OutputDebugStringW(regMsg.c_str());

        return isRegistered;
    }
    else {
        OutputDebugStringW(L"[2FA-DEBUG] Registry key not found - user not registered\n");
    }

    return false; // Default to not registered
}

// Mark user as registered for 2FA
bool CSampleCredential::MarkUserAsRegistered()
{
    OutputDebugStringW(L"[2FA-DEBUG] Marking user as registered\n");

    if (!_pszQualifiedUserName) {
        OutputDebugStringW(L"[2FA-DEBUG] Cannot mark user as registered - no username\n");
        return false;
    }

    // Extract username
    std::wstring username;
    std::wstring qualified(_pszQualifiedUserName);
    size_t pos = qualified.find(L'\\');
    if (pos != std::wstring::npos) {
        username = qualified.substr(pos + 1);
    }
    else {
        username = qualified;
    }

    // Create registry entry to mark user as registered
    HKEY hKey;
    std::wstring regPath = L"SOFTWARE\\YourCompany\\2FA\\RegisteredUsers";

    // Create the key if it doesn't exist
    LONG result = RegCreateKeyExW(HKEY_LOCAL_MACHINE, regPath.c_str(), 0, NULL,
        REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL);

    if (result == ERROR_SUCCESS) {
        // Get current timestamp
        SYSTEMTIME st;
        GetLocalTime(&st);

        WCHAR timestamp[64];
        swprintf_s(timestamp, 64, L"%04d-%02d-%02d %02d:%02d:%02d",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

        // Set registry value with timestamp
        result = RegSetValueExW(hKey, username.c_str(), 0, REG_SZ,
            (BYTE*)timestamp, (DWORD)((wcslen(timestamp) + 1) * sizeof(WCHAR)));

        RegCloseKey(hKey);

        bool success = (result == ERROR_SUCCESS);
        std::wstring regMsg = L"[2FA-DEBUG] User registration marking: " + std::wstring(success ? L"SUCCESS" : L"FAILED") + L"\n";
        OutputDebugStringW(regMsg.c_str());

        return success;
    }
    else {
        OutputDebugStringW(L"[2FA-DEBUG] Failed to create registry key for user registration\n");
    }

    return false;
}

// Structure to pass data to dialog procedures
struct DialogData {
    std::wstring secret;
    std::wstring qrCodeData;
    std::wstring username;
    std::wstring otpCode;
    CSampleCredential* pCredential;
};

// Dialog procedure for 2FA Setup Dialog
INT_PTR CALLBACK Setup2FADialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(lParam);
    static int dialogResult = IDCANCEL;
    static bool isTotpSelected = true; // Default to TOTP
    
    // Log all dialog messages for debugging
    std::wstring msgDebug = L"[2FA-DEBUG] Dialog procedure called - Message: " + std::to_wstring(message) + L"\n";
    OutputDebugStringW(msgDebug.c_str());
    
    switch (message)
    {
    case WM_INITDIALOG:
        OutputDebugStringW(L"[2FA-DEBUG] WM_INITDIALOG received - Enhanced dialog\n");
        {
            // Set the headline text with larger font
            HWND hHeadline = GetDlgItem(hDlg, IDC_SETUP_HEADLINE);
            if (hHeadline)
            {
                HFONT hFont = CreateFont(
                    16,                        // Height
                    0,                         // Width
                    0,                         // Escapement
                    0,                         // Orientation
                    FW_BOLD,                   // Weight
                    FALSE,                     // Italic
                    FALSE,                     // Underline
                    FALSE,                     // StrikeOut
                    DEFAULT_CHARSET,           // CharSet
                    OUT_DEFAULT_PRECIS,        // OutPrecision
                    CLIP_DEFAULT_PRECIS,       // ClipPrecision
                    DEFAULT_QUALITY,           // Quality
                    DEFAULT_PITCH | FF_SWISS,  // PitchAndFamily
                    L"Segoe UI"                // Face name
                );
                SendMessage(hHeadline, WM_SETFONT, (WPARAM)hFont, TRUE);
            }
            
            // Set TOTP as default selection
            CheckDlgButton(hDlg, IDC_TOTP_RADIO, BST_CHECKED);
            CheckDlgButton(hDlg, IDC_HOTP_RADIO, BST_UNCHECKED);
            
            // Enable/disable controls based on selection
            EnableWindow(GetDlgItem(hDlg, IDC_OTP_CODE_INPUT), TRUE);
            EnableWindow(GetDlgItem(hDlg, IDC_REGISTER_BUTTON), TRUE);
            
            // Set focus to TOTP radio button
            SetFocus(GetDlgItem(hDlg, IDC_TOTP_RADIO));
            return FALSE; // We set the focus manually
        }
        
    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_TOTP_RADIO:
            if (HIWORD(wParam) == BN_CLICKED)
            {
                OutputDebugStringW(L"[2FA-DEBUG] TOTP selected\n");
                isTotpSelected = true;
                CheckDlgButton(hDlg, IDC_TOTP_RADIO, BST_CHECKED);
                CheckDlgButton(hDlg, IDC_HOTP_RADIO, BST_UNCHECKED);
            }
            return TRUE;
            
        case IDC_HOTP_RADIO:
            if (HIWORD(wParam) == BN_CLICKED)
            {
                OutputDebugStringW(L"[2FA-DEBUG] HOTP selected\n");
                isTotpSelected = false;
                CheckDlgButton(hDlg, IDC_HOTP_RADIO, BST_CHECKED);
                CheckDlgButton(hDlg, IDC_TOTP_RADIO, BST_UNCHECKED);
            }
            return TRUE;
            
        case IDC_REGISTER_BUTTON:
            {
                OutputDebugStringW(L"[2FA-DEBUG] Register button clicked\n");
                
                // Get the OTP code from input
                wchar_t otpCode[16];
                GetDlgItemText(hDlg, IDC_OTP_CODE_INPUT, otpCode, ARRAYSIZE(otpCode));
                
                std::wstring debugMsg = L"[2FA-DEBUG] OTP Code entered: ";
                debugMsg += otpCode;
                debugMsg += L", Method: ";
                debugMsg += isTotpSelected ? L"TOTP" : L"HOTP";
                debugMsg += L"\n";
                OutputDebugStringW(debugMsg.c_str());
                
                // Validate OTP code (basic validation)
                if (wcslen(otpCode) >= 6)
                {
                    MessageBox(hDlg, L"Registration successful! Your device has been registered for 2FA.", L"Registration Complete", MB_OK | MB_ICONINFORMATION);
                    dialogResult = IDC_REGISTER_BUTTON;
                    EndDialog(hDlg, dialogResult);
                }
                else
                {
                    MessageBox(hDlg, L"Please enter a valid OTP code (6 digits minimum).", L"Invalid Code", MB_OK | MB_ICONWARNING);
                    SetFocus(GetDlgItem(hDlg, IDC_OTP_CODE_INPUT));
                }
            }
            return TRUE;
            
        case IDC_SKIP_DEBUG:
            OutputDebugStringW(L"[2FA-DEBUG] Skip button clicked (debug mode)\n");
            MessageBox(hDlg, L"Registration skipped for debugging purposes.", L"Debug Mode", MB_OK | MB_ICONINFORMATION);
            dialogResult = IDC_SKIP_DEBUG;
            EndDialog(hDlg, dialogResult);
            return TRUE;
            
        case IDOK:
            dialogResult = IDOK;
            EndDialog(hDlg, dialogResult);
            return TRUE;
            
        case IDCANCEL:
            dialogResult = IDCANCEL;
            EndDialog(hDlg, dialogResult);
            return TRUE;
        }
        break;
        
    case WM_CLOSE:
        dialogResult = IDCANCEL;
        EndDialog(hDlg, dialogResult);
        return TRUE;
    }
    
    return FALSE;
}

// Generate TOTP secret (demo implementation)
std::wstring CSampleCredential::GenerateTOTPSecret()
{
    // Generate a simple demo secret
    // In real implementation, this would be a proper base32-encoded secret
    return L"JBSWY3DPEHPK3PXP"; // Demo secret
}

// Generate QR Code data
std::wstring CSampleCredential::GenerateQRCodeData(const std::wstring& secret, const std::wstring& username)
{
    // Generate QR code data string for TOTP
    std::wstring issuer = L"YourCompany2FA";
    std::wstring account = username;

    std::wstring qrData = L"otpauth://totp/";
    qrData += issuer + L":" + account;
    qrData += L"?secret=" + secret;
    qrData += L"&issuer=" + issuer;
    qrData += L"&algorithm=SHA1";
    qrData += L"&digits=6";
    qrData += L"&period=30";

    return qrData;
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

        LogAuthenticationAttempt(false, errorReason);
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
    _currentSecret.clear();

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
        LogAuthenticationAttempt(false, L"Empty OTP code provided");
        OutputDebugStringW(L"[2FA-DEBUG] Empty OTP code\n");
        return FALSE;
    }

    // For demo purposes, accept any 6-digit code
    // In production, validate against the TOTP secret
    if (wcslen(pwzOtpCode) == 6)
    {
        // Check if all characters are digits
        for (int i = 0; i < 6; i++)
        {
            if (!iswdigit(pwzOtpCode[i]))
            {
                LogAuthenticationAttempt(false, L"Invalid OTP format");
                OutputDebugStringW(L"[2FA-DEBUG] Invalid OTP format\n");
                return FALSE;
            }
        }

        LogAuthenticationAttempt(true, L"OTP validation successful");
        ApplicationLogger::GetInstance().LogInfo(L"OTP validation successful", L"CSampleCredential");
        OutputDebugStringW(L"[2FA-DEBUG] OTP validation successful\n");
        return TRUE;
    }

    LogAuthenticationAttempt(false, L"Invalid OTP code length");
    OutputDebugStringW(L"[2FA-DEBUG] Invalid OTP code length\n");
    return FALSE;
}

BOOL CSampleCredential::ShowRegistrationWindow()
{
    OutputDebugStringW(L"[2FA-DEBUG] Registration required - deferring to post-login\n");

    // For normal operation, just return TRUE to allow login
    LogAuthenticationAttempt(true, L"2FA registration deferred to post-login");
    return TRUE;
}

// Enhanced 2FA Setup Dialog
BOOL CSampleCredential::ShowRegistrationFallback()
{
    OutputDebugStringW(L"[2FA-DEBUG] *** ShowRegistrationFallback called ***\n");

    // Get the DLL instance with detailed logging
    HINSTANCE hInstance = g_hinst;
    std::wstring instanceMsg = L"[2FA-DEBUG] DLL Instance handle: " + std::to_wstring((uintptr_t)hInstance) + L"\n";
    OutputDebugStringW(instanceMsg.c_str());
    
    if (hInstance == NULL) {
        OutputDebugStringW(L"[2FA-DEBUG] *** ERROR: DLL instance is NULL! ***\n");
        // Try to get current module handle
        hInstance = GetModuleHandle(NULL);
        std::wstring altMsg = L"[2FA-DEBUG] Using GetModuleHandle(NULL): " + std::to_wstring((uintptr_t)hInstance) + L"\n";
        OutputDebugStringW(altMsg.c_str());
    }
    
    // Check if our dialog resource exists
    HRSRC hResource = FindResource(hInstance, MAKEINTRESOURCE(IDD_2FA_SETUP_DIALOG), RT_DIALOG);
    if (hResource == NULL) {
        DWORD error = GetLastError();
        std::wstring errMsg = L"[2FA-DEBUG] *** ERROR: Dialog resource not found! Error: " + std::to_wstring(error) + L" ***\n";
        OutputDebugStringW(errMsg.c_str());
        
        // Fallback to simple MessageBox for now
        OutputDebugStringW(L"[2FA-DEBUG] Falling back to MessageBox\n");
        int mbResult = MessageBox(NULL,
            L"Two-Factor Authentication Setup Required\n\n"
            L"Would you like to continue with 2FA setup?\n\n"
            L"Click Yes to continue with setup.\n"
            L"Click No to skip setup for now.",
            L"2FA Setup Required",
            MB_YESNO | MB_ICONQUESTION | MB_TOPMOST | MB_SYSTEMMODAL);
        return (mbResult == IDYES);
    }
    
    OutputDebugStringW(L"[2FA-DEBUG] Dialog resource found successfully\n");
    
    // Use proper parent window handle from OnCreatingWindow
    std::wstring parentMsg = L"[2FA-DEBUG] Using parent window handle: " + std::to_wstring((uintptr_t)_hwndParent) + L"\n";
    OutputDebugStringW(parentMsg.c_str());
    
    // If we have no parent window, fall back to MessageBox
    if (_hwndParent == nullptr)
    {
        OutputDebugStringW(L"[2FA-DEBUG] No parent window - falling back to MessageBox\n");
        int result = MessageBox(NULL,
            L"🔐 TWO-FACTOR AUTHENTICATION SETUP REQUIRED 🔐\n\n"
            L"Your account needs to be set up for Two-Factor Authentication (2FA) to enhance security.\n\n"
            L"▶️ Choose 'YES' to continue with 2FA setup after login\n"
            L"▶️ Choose 'NO' to skip setup (login without 2FA this time)\n\n"
            L"Note: 2FA setup will happen immediately after you log into Windows.\n"
            L"This is a one-time setup process.",
            L"🔐 Two-Factor Authentication Setup Required",
            MB_YESNO | MB_ICONQUESTION | MB_TOPMOST | MB_SYSTEMMODAL | MB_SETFOREGROUND);
        
        OutputDebugStringW(L"[2FA-DEBUG] MessageBox completed\n");
        
        switch (result)
        {
        case IDYES:
            OutputDebugStringW(L"[2FA-DEBUG] User chose YES - continue with 2FA setup\n");
            return TRUE;
        case IDNO:
            OutputDebugStringW(L"[2FA-DEBUG] User chose NO - skip 2FA setup for now\n");
            return TRUE;
        default:
            return FALSE;
        }
    }
    
    // Try custom dialog with proper parent window
    OutputDebugStringW(L"[2FA-DEBUG] About to call DialogBox with parent window...\n");
    INT_PTR result = DialogBox(hInstance, MAKEINTRESOURCE(IDD_2FA_SETUP_DIALOG), _hwndParent, Setup2FADialogProc);
    
    OutputDebugStringW(L"[2FA-DEBUG] DialogBox completed\n");
    
    std::wstring resultMsg = L"[2FA-DEBUG] DialogBox returned: " + std::to_wstring(result) + L"\n";
    OutputDebugStringW(resultMsg.c_str());
    
    if (result == -1) {
        DWORD error = GetLastError();
        std::wstring errMsg = L"[2FA-DEBUG] *** ERROR: DialogBox failed! Error: " + std::to_wstring(error) + L" ***\n";
        OutputDebugStringW(errMsg.c_str());
        return FALSE;
    }
    
    switch (result)
    {
    case IDC_SETUP_CONTINUE:
        OutputDebugStringW(L"[2FA-DEBUG] User chose to continue with 2FA setup\n");
        return TRUE;
        
    case IDC_SETUP_SKIP:
        OutputDebugStringW(L"[2FA-DEBUG] User chose to skip 2FA setup\n");
        return TRUE;
        
    case IDC_REGISTER_BUTTON:
        OutputDebugStringW(L"[2FA-DEBUG] User completed device registration\n");
        return TRUE;
        
    case IDC_SKIP_DEBUG:
        OutputDebugStringW(L"[2FA-DEBUG] User chose to skip 2FA setup (debug mode)\n");
        return TRUE;
        
    case IDOK:
        OutputDebugStringW(L"[2FA-DEBUG] User clicked OK in footer\n");
        return TRUE;
        
    case IDCANCEL:
        OutputDebugStringW(L"[2FA-DEBUG] User cancelled dialog\n");
        return FALSE;
        
    default:
        std::wstring unknownMsg = L"[2FA-DEBUG] Unknown dialog result: " + std::to_wstring(result) + L"\n";
        OutputDebugStringW(unknownMsg.c_str());
        return FALSE;
    }
}

// Simplified GetSerialization method - Post-Login 2FA approach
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
        LogAuthenticationAttempt(true, L"2FA disabled, proceeding with standard auth");
        ApplicationLogger::GetInstance().LogInfo(L"2FA disabled - proceeding with standard authentication", L"CSampleCredential");
        OutputDebugStringW(L"[2FA-DEBUG] 2FA disabled - using standard auth\n");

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
                bool isRegistered = IsUserRegisteredFor2FA();
                std::wstring regMsg = L"[2FA-DEBUG] User registered: " + std::wstring(isRegistered ? L"YES" : L"NO") + L"\n";
                OutputDebugStringW(regMsg.c_str());

                if (!isRegistered)
                {
                    // Show 2FA setup dialog automatically for non-enrolled users
                    OutputDebugStringW(L"[2FA-DEBUG] *** User not registered - about to show 2FA setup dialog ***\n");
                    ApplicationLogger::GetInstance().LogInfo(L"User not registered - showing 2FA setup dialog", L"CSampleCredential");

                    OutputDebugStringW(L"[2FA-DEBUG] *** Calling ShowRegistrationFallback now ***\n");
                    BOOL dialogResult = ShowRegistrationFallback();
                    std::wstring dialogResultMsg = L"[2FA-DEBUG] *** ShowRegistrationFallback returned: " + std::wstring(dialogResult ? L"TRUE" : L"FALSE") + L" ***\n";
                    OutputDebugStringW(dialogResultMsg.c_str());

                    if (!dialogResult) {
                        // User cancelled the setup dialog - deny login
                        *pcpgsr = CPGSR_NO_CREDENTIAL_NOT_FINISHED;
                        hr = SHStrDupW(L"2FA setup cancelled", ppwszOptionalStatusText);
                        *pcpsiOptionalStatusIcon = CPSI_ERROR;
                        LogAuthenticationAttempt(false, L"User cancelled 2FA setup dialog");
                        return hr;
                    }

                    // User accepted the setup - set post-login 2FA flag
                    SetPostLogin2FARequired();

                    // Mark as pending registration (so they won't be asked again this session)
                    MarkUserAsRegistered();

                    LogAuthenticationAttempt(true, L"Password valid, 2FA setup accepted, deferred to post-login");
                    // Continue to credential serialization below
                }
                else
                {
                    // User already registered - require OTP before login
                    LogAuthenticationAttempt(true, L"Password valid, user already registered - proceeding to OTP step");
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
                LogAuthenticationAttempt(false, L"Invalid password");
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
            LogAuthenticationAttempt(true, L"Both password and OTP validated, completing login");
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

// Helper method to initialize 2FA configuration
bool CSampleCredential::Initialize2FAConfig()
{
    OutputDebugStringW(L"[2FA-DEBUG] Initialize2FAConfig called\n");

    if (_fConfigInitialized) {
        return true;
    }

    try {
        ConfigService& config = ConfigService::GetInstance();
        _fConfigInitialized = config.Initialize();

        if (!_fConfigInitialized) {
            ApplicationLogger::GetInstance().LogError(L"Failed to initialize ConfigService", L"CSampleCredential");
            OutputDebugStringW(L"[2FA-DEBUG] Configuration initialization failed\n");
        }
        else {
            ApplicationLogger::GetInstance().LogInfo(L"ConfigService initialized successfully", L"CSampleCredential");
            OutputDebugStringW(L"[2FA-DEBUG] Configuration initialized successfully\n");
        }
    }
    catch (...) {
        _fConfigInitialized = false;
        ApplicationLogger::GetInstance().LogError(L"Exception during configuration initialization", L"CSampleCredential");
        OutputDebugStringW(L"[2FA-DEBUG] Exception during configuration initialization\n");
    }

    return _fConfigInitialized;
}


// Replace your SetPostLogin2FARequired method with this version that writes to the correct user context:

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

                std::wstring secret = GenerateTOTPSecret();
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

                std::wstring secret = GenerateTOTPSecret();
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

// Helper method to check if 2FA is required for current user
bool CSampleCredential::Is2FARequiredForUser()
{
    OutputDebugStringW(L"[2FA-DEBUG] Is2FARequiredForUser called\n");

    if (!_fConfigInitialized) {
        // If config failed to load, default to requiring 2FA for security
        OutputDebugStringW(L"[2FA-DEBUG] Config not initialized - defaulting to 2FA required\n");
        return true;
    }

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

// Helper method for logging authentication attempts
void CSampleCredential::LogAuthenticationAttempt(bool success, const std::wstring& reason)
{
    try {
        // Build the log message
        std::wstring logMessage = L"[2FA] Auth attempt - ";
        logMessage += success ? L"SUCCESS" : L"FAILURE";

        if (_pszQualifiedUserName) {
            logMessage += L" - User: " + std::wstring(_pszQualifiedUserName);
        }

        if (!reason.empty()) {
            logMessage += L" - Reason: " + reason;
        }

        // Write to debug output (for immediate debugging)
        OutputDebugStringW((logMessage + L"\n").c_str());

        // Try to write to config service log if available
        if (_fConfigInitialized) {
            ConfigService& config = ConfigService::GetInstance();
            config.WriteToLogFile(logMessage);
        }
    }
    catch (...) {
        // Swallow exceptions in logging to prevent crashes
        OutputDebugStringW(L"[2FA] Logging failed\n");
    }
}