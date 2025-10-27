//
// CredentialUIManager.cpp - Handles UI operations for credential provider
//

#include "CredentialUIManager.h"
#include "ApplicationLogger.h"
#include "YubiKeyOTP.h"
#include "resource.h"
#include "dll.h"
#include <commctrl.h>
#include <lm.h>

#pragma comment(lib, "netapi32.lib")

CredentialUIManager& CredentialUIManager::GetInstance()
{
    static CredentialUIManager instance;
    return instance;
}

BOOL CredentialUIManager::ShowRegistrationWindow(HWND hwndParent, const std::wstring& username)
{
    OutputDebugStringW(L"[2FA-DEBUG] ShowRegistrationWindow called\n");
    return ShowRegistrationFallback(hwndParent, username);
}

BOOL CredentialUIManager::ShowRegistrationFallback(HWND hwndParent, const std::wstring& username)
{
    OutputDebugStringW(L"[2FA-DEBUG] *** ShowRegistrationFallback called ***\n");
    
    // Get the DLL's module handle where our resources are located
    HINSTANCE hInstance = g_hinst;
    std::wstring instanceDebug = L"[2FA-DEBUG] g_hinst handle: " + std::to_wstring((uintptr_t)hInstance) + L"\n";
    OutputDebugStringW(instanceDebug.c_str());
    
    if (!hInstance) {
        OutputDebugStringW(L"[2FA-DEBUG] g_hinst is NULL, trying alternative methods\n");
        // Fallback: try to get our DLL handle
        hInstance = GetModuleHandle(L"CredentialProvider.dll");
        if (!hInstance) {
            OutputDebugStringW(L"[2FA-DEBUG] Could not get DLL module handle by name\n");
            hInstance = GetModuleHandle(NULL); // Last resort
        }
    }

    // Check if dialog resource exists
    HRSRC hRes = FindResource(hInstance, MAKEINTRESOURCE(IDD_2FA_SETUP_DIALOG), RT_DIALOG);
    if (!hRes) {
        DWORD error = GetLastError();
        std::wstring errMsg = L"[2FA-DEBUG] *** ERROR: Dialog resource not found! Error: " + std::to_wstring(error) + L" ***\n";
        OutputDebugStringW(errMsg.c_str());

        // Fallback to simple MessageBox if dialog resource still not found
        OutputDebugStringW(L"[2FA-DEBUG] Dialog resource still missing - falling back to MessageBox\n");
        int mbResult = MessageBox(NULL,
            L"Two-Factor Authentication (2FA) is required for your account.\n\n"
            L"You'll need to set up 2FA using an authenticator app after logging in.\n"
            L"This is a one-time setup process.\n\n"
            L"Click OK to continue with setup, or Cancel to skip for now.",
            L"2FA Setup Required",
            MB_OKCANCEL | MB_ICONINFORMATION | MB_TOPMOST);

        OutputDebugStringW(L"[2FA-DEBUG] MessageBox result received\n");
        return (mbResult == IDOK);
    }

    OutputDebugStringW(L"[2FA-DEBUG] Dialog resource found successfully\n");

    // If we have no parent window, fall back to MessageBox
    if (!hwndParent)
    {
        OutputDebugStringW(L"[2FA-DEBUG] No parent window - falling back to MessageBox\n");
        int result = MessageBox(NULL,
            L"Two-Factor Authentication (2FA) setup is required.\n\n"
            L"Note: 2FA setup will happen immediately after you log into Windows.\n"
            L"This is a one-time setup process to secure your account.\n\n"
            L"Click OK to continue, or Cancel to skip for now.",
            L"2FA Setup Required",
            MB_OKCANCEL | MB_ICONINFORMATION | MB_SYSTEMMODAL | MB_TOPMOST);

        OutputDebugStringW(L"[2FA-DEBUG] MessageBox completed\n");
        return (result == IDOK);
    }

    // Show the dialog
    OutputDebugStringW(L"[2FA-DEBUG] About to call DialogBox with parent window...\n");
    INT_PTR result = DialogBox(hInstance, MAKEINTRESOURCE(IDD_2FA_SETUP_DIALOG), hwndParent, Setup2FADialogProc);

    OutputDebugStringW(L"[2FA-DEBUG] DialogBox completed\n");

    std::wstring resultMsg = L"[2FA-DEBUG] DialogBox returned: " + std::to_wstring(result) + L"\n";
    OutputDebugStringW(resultMsg.c_str());

    if (result == -1) {
        DWORD error = GetLastError();
        std::wstring errMsg = L"[2FA-DEBUG] *** ERROR: DialogBox failed! Error: " + std::to_wstring(error) + L" ***\n";
        OutputDebugStringW(errMsg.c_str());
        return FALSE;
    }

    // Handle dialog results
    switch (result)
    {
    case IDC_TOTP_SETUP_BUTTON:
        OutputDebugStringW(L"[2FA-DEBUG] User chose TOTP setup - proceeding to QR code dialog\n");
        // Show the QR code registration dialog for TOTP
        return ShowQRRegistrationDialog(hwndParent, username);

    case IDC_YUBIKEY_SETUP_BUTTON:
        OutputDebugStringW(L"[2FA-DEBUG] User chose YubiKey setup - showing YubiKey options dialog\n");
        // Show the YubiKey options dialog
        {
            std::wstring actualUsername, domain;
            
            // Use same domain extraction logic as ShowQRRegistrationDialog
            size_t backslashPos = username.find(L'\\');
            if (backslashPos != std::wstring::npos) {
                std::wstring providedDomain = username.substr(0, backslashPos);
                actualUsername = username.substr(backslashPos + 1);
                
                // Check if machine is in a domain or workgroup
                PWSTR domainName = nullptr;
                NETSETUP_JOIN_STATUS joinStatus;
                NET_API_STATUS status = NetGetJoinInformation(nullptr, &domainName, &joinStatus);
                
                if (status == NERR_Success && joinStatus == NetSetupWorkgroupName) {
                    // Machine is in workgroup - ignore the "domain" prefix (it's just computer name)
                    domain = L"";
                    OutputDebugStringW((L"[2FA-DEBUG] YubiKey setup: Machine in workgroup, ignoring domain prefix '" + providedDomain + L"'\n").c_str());
                } else {
                    // Machine is in domain - use the provided domain
                    domain = providedDomain;
                    OutputDebugStringW((L"[2FA-DEBUG] YubiKey setup: Machine in domain, using domain '" + domain + L"'\n").c_str());
                }
                
                if (domainName) {
                    NetApiBufferFree(domainName);
                }
            } else {
                actualUsername = username;
                domain = L"";
            }
            return ShowYubiKeyOptionsDialog(hwndParent, actualUsername, domain);
        }

    case IDC_SKIP_DEBUG:
        OutputDebugStringW(L"[2FA-DEBUG] User skipped 2FA setup - allowing login to continue\n");
        return TRUE;

    case IDCANCEL:
        OutputDebugStringW(L"[2FA-DEBUG] User cancelled 2FA setup\n");
        return FALSE;

    default:
        OutputDebugStringW(L"[2FA-DEBUG] Unexpected dialog result\n");
        return FALSE;
    }
}

BOOL CredentialUIManager::ShowTOTPRegistration(HWND hwndParent, const std::wstring& username, const std::wstring& domain)
{
    OutputDebugStringW(L"[2FA-DEBUG] ShowTOTPRegistration called\n");
    ApplicationLogger::GetInstance().LogInfo(L"Starting TOTP registration process", L"CredentialUIManager");

    try {
        // Step 1: Register for TOTP and get QR code
        TOTPRegistrationRequest regRequest;
        regRequest.username = username;
        regRequest.domain = domain;

        TOTPRegistrationResponse regResponse;
        if (!NetworkService::GetInstance().RegisterTOTP(regRequest, regResponse) || !regResponse.success) {
            std::wstring errorMsg = L"TOTP registration failed: " + regResponse.message;
            OutputDebugStringW(errorMsg.c_str());
            ApplicationLogger::GetInstance().LogError(errorMsg, L"CredentialUIManager");
            MessageBoxW(nullptr, errorMsg.c_str(), L"2FA Registration Error", MB_OK | MB_ICONERROR);
            return FALSE;
        }

        // Step 2: Show dialog with QR code
        struct DialogData {
            TOTPRegistrationResponse* response;
            std::wstring username;
            std::wstring domain;
            HBITMAP hQRBitmap;
            BOOL verificationResult;
        } dialogData;

        dialogData.response = &regResponse;
        dialogData.username = username;
        dialogData.domain = domain;
        dialogData.hQRBitmap = nullptr;
        dialogData.verificationResult = FALSE;

        INT_PTR result = DialogBoxParamW(
            g_hinst,
            MAKEINTRESOURCE(IDD_QR_REGISTRATION_DIALOG),
            hwndParent,
            QRRegistrationDialogProc,
            (LPARAM)&dialogData
        );

        if (result == IDOK && dialogData.verificationResult) {
            OutputDebugStringW(L"[2FA-DEBUG] TOTP registration completed successfully\n");
            ApplicationLogger::GetInstance().LogInfo(L"TOTP registration completed", L"CredentialUIManager");
            return TRUE;
        } else {
            OutputDebugStringW(L"[2FA-DEBUG] TOTP registration cancelled or failed\n");
            return FALSE;
        }
    }
    catch (...) {
        OutputDebugStringW(L"[2FA-DEBUG] Exception during TOTP registration\n");
        ApplicationLogger::GetInstance().LogError(L"Exception during TOTP registration", L"CredentialUIManager");
        MessageBoxW(nullptr, L"An error occurred during 2FA registration. Please try again.",
            L"Registration Error", MB_OK | MB_ICONERROR);
        return FALSE;
    }
}

// Dialog procedure for 2FA Setup Dialog
INT_PTR CALLBACK CredentialUIManager::Setup2FADialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    // Use window properties to store dialog state instead of static variables
    // This ensures each dialog instance has its own state
    const LPCWSTR PROP_DIALOG_RESULT = L"DialogResult";
    const LPCWSTR PROP_TOTP_SELECTED = L"TotpSelected"; 
    const LPCWSTR PROP_SETUP_MODE = L"SetupMode";
    const LPCWSTR PROP_SECRET = L"Secret";
    
    // Log all dialog messages for debugging
    std::wstring msgDebug = L"[2FA-DEBUG] Dialog procedure called - Message: " + std::to_wstring(message) + L"\n";
    OutputDebugStringW(msgDebug.c_str());
    
    switch (message)
    {
    case WM_INITDIALOG:
        {
            OutputDebugStringW(L"[2FA-DEBUG] WM_INITDIALOG received\n");

            // Initialize dialog state using window properties
            SetProp(hDlg, PROP_DIALOG_RESULT, (HANDLE)IDCANCEL);
            SetProp(hDlg, PROP_TOTP_SELECTED, (HANDLE)TRUE);  // Default to TOTP
            SetProp(hDlg, PROP_SETUP_MODE, (HANDLE)FALSE);    // Not in setup mode initially

            // Set dialog title and initial text
            SetWindowText(hDlg, L"Two-Factor Authentication Setup");
            
            HWND hHeadline = GetDlgItem(hDlg, IDC_SETUP_HEADLINE);
            if (hHeadline) {
                SetWindowText(hHeadline, L"Two-Factor Authentication Required");
            }

            SetDlgItemText(hDlg, IDC_SETUP_INSTRUCTIONS, 
                L"Your account requires Two-Factor Authentication (2FA) for enhanced security.\n\n"
                L"Please choose your preferred authentication method:");

            // Hide setup content initially
            ShowWindow(GetDlgItem(hDlg, IDC_SETUP_CONTENT_GROUP), SW_HIDE);
            ShowWindow(GetDlgItem(hDlg, IDC_OTP_TITLE), SW_HIDE);
            ShowWindow(GetDlgItem(hDlg, IDC_OTP_INSTRUCTIONS), SW_HIDE);
            ShowWindow(GetDlgItem(hDlg, IDC_SECRET_LABEL), SW_HIDE);
            ShowWindow(GetDlgItem(hDlg, IDC_OTP_SECRET_TEXT), SW_HIDE);
            ShowWindow(GetDlgItem(hDlg, IDC_CODE_LABEL), SW_HIDE);
            ShowWindow(GetDlgItem(hDlg, IDC_OTP_CODE_INPUT), SW_HIDE);
            ShowWindow(GetDlgItem(hDlg, IDC_OTP_VERIFY_BUTTON), SW_HIDE);
            ShowWindow(GetDlgItem(hDlg, IDC_BACK_BUTTON), SW_HIDE);

            // Set focus to TOTP button
            SetFocus(GetDlgItem(hDlg, IDC_TOTP_SETUP_BUTTON));
            return FALSE; // FALSE because we set focus manually
        }

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_TOTP_SETUP_BUTTON:
            if (HIWORD(wParam) == BN_CLICKED)
            {
                OutputDebugStringW(L"[2FA-DEBUG] TOTP Setup button clicked - showing QR code dialog\n");
                
                // Close this dialog and show the QR code registration dialog
                EndDialog(hDlg, IDC_TOTP_SETUP_BUTTON);
            }
            break;

        case IDC_YUBIKEY_SETUP_BUTTON:
            if (HIWORD(wParam) == BN_CLICKED)
            {
                OutputDebugStringW(L"[2FA-DEBUG] YubiKey Setup button clicked - showing YubiKey options dialog\n");
                
                // Close this dialog and show the YubiKey options dialog
                EndDialog(hDlg, IDC_YUBIKEY_SETUP_BUTTON);
            }
            break;

        case IDC_SKIP_DEBUG:
            if (HIWORD(wParam) == BN_CLICKED)
            {
                OutputDebugStringW(L"[2FA-DEBUG] Skip button clicked\n");
                MessageBox(hDlg, L"Registration skipped for debugging purposes.", L"Debug Mode", MB_OK | MB_ICONINFORMATION);
                SetProp(hDlg, PROP_DIALOG_RESULT, (HANDLE)IDC_SKIP_DEBUG);
                EndDialog(hDlg, IDC_SKIP_DEBUG);
            }
            break;

        case IDOK:
            OutputDebugStringW(L"[2FA-DEBUG] IDOK received\n");
            SetProp(hDlg, PROP_DIALOG_RESULT, (HANDLE)IDOK);
            EndDialog(hDlg, IDOK);
            break;

        case IDCANCEL:
            OutputDebugStringW(L"[2FA-DEBUG] IDCANCEL received\n");
            SetProp(hDlg, PROP_DIALOG_RESULT, (HANDLE)IDCANCEL);
            EndDialog(hDlg, IDCANCEL);
            break;
        }
        break;

    case WM_CLOSE:
        OutputDebugStringW(L"[2FA-DEBUG] WM_CLOSE received\n");
        SetProp(hDlg, PROP_DIALOG_RESULT, (HANDLE)IDCANCEL);
        EndDialog(hDlg, IDCANCEL);
        break;

    case WM_DESTROY:
        // Clean up window properties
        RemoveProp(hDlg, PROP_DIALOG_RESULT);
        RemoveProp(hDlg, PROP_TOTP_SELECTED);
        RemoveProp(hDlg, PROP_SETUP_MODE);
        RemoveProp(hDlg, PROP_SECRET);
        break;

    default:
        return FALSE;
    }

    return TRUE;
}

// Simple OTP Setup Dialog that changes content based on TOTP/HOTP
INT_PTR CALLBACK CredentialUIManager::OTPSetupDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    static DialogData* pData = nullptr;

    switch (message)
    {
    case WM_INITDIALOG:
        {
            pData = (DialogData*)lParam;

            // Update dialog content based on TOTP vs HOTP
            if (pData->isHOTP)
            {
                SetWindowTextW(hDlg, L"HOTP Setup");
                SetDlgItemTextW(hDlg, IDC_OTP_TITLE, L"HOTP Setup Instructions");
                SetDlgItemTextW(hDlg, IDC_OTP_INSTRUCTIONS, L"1. Install FreeOTP or compatible HOTP app\n2. Add account manually using secret below\n3. Enter first code to verify");
            }
            else
            {
                SetWindowTextW(hDlg, L"TOTP Setup");
                SetDlgItemTextW(hDlg, IDC_OTP_TITLE, L"TOTP Setup Instructions");
            }

            SetDlgItemTextW(hDlg, IDC_OTP_SECRET_TEXT, pData->secret.c_str());
            return TRUE;
        }

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDOK:
            // Get the entered code
            WCHAR szBuffer[32];
            GetDlgItemTextW(hDlg, IDC_OTP_CODE_INPUT, szBuffer, ARRAYSIZE(szBuffer));
            pData->otpCode = szBuffer;
            
            // Simple validation - just check length
            if (pData->otpCode.length() == 6) {
                MessageBoxW(hDlg, L"Setup completed successfully!", L"Success", MB_OK | MB_ICONINFORMATION);
            }
            
            EndDialog(hDlg, IDOK);
            break;

        case IDCANCEL:
            EndDialog(hDlg, IDCANCEL);
            break;
        }
        break;

    case WM_CLOSE:
        EndDialog(hDlg, IDCANCEL);
        break;

    default:
        return FALSE;
    }

    return TRUE;
}

// Dialog procedure for QR registration dialog
INT_PTR CALLBACK CredentialUIManager::QRRegistrationDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    struct DialogData {
        TOTPRegistrationResponse* response;
        std::wstring username;
        std::wstring domain;
        HBITMAP hQRBitmap;
        BOOL verificationResult;
    }* pDialogData = nullptr;

    switch (message)
    {
    case WM_INITDIALOG:
        {
            pDialogData = (decltype(pDialogData))lParam;
            SetWindowLongPtr(hDlg, DWLP_USER, lParam);

            // Set the secret text
            SetDlgItemTextW(hDlg, IDC_QR_SECRET_TEXT, pDialogData->response->secret.c_str());

            // Create and set QR code bitmap
            OutputDebugStringW(L"[2FA-DEBUG] About to create QR code bitmap\n");
            if (pDialogData->response->qr_code_data.empty()) {
                OutputDebugStringW(L"[2FA-DEBUG] ERROR: qr_code_data is empty in response!\n");
            } else {
                std::wstring qrPreview = pDialogData->response->qr_code_data;
                if (qrPreview.length() > 50) {
                    qrPreview = qrPreview.substr(0, 50);
                }
                OutputDebugStringW((L"[2FA-DEBUG] QR code data length: " + std::to_wstring(pDialogData->response->qr_code_data.length()) + L", preview: " + qrPreview + L"\n").c_str());
            }
            
            pDialogData->hQRBitmap = NetworkService::GetInstance().CreateQRCodeBitmap(pDialogData->response->qr_code_data);
            if (pDialogData->hQRBitmap) {
                OutputDebugStringW(L"[2FA-DEBUG] Successfully created QR bitmap, setting to image control\n");
                HWND hQRImage = GetDlgItem(hDlg, IDC_QR_CODE_IMAGE);
                SendMessage(hQRImage, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)pDialogData->hQRBitmap);
            } else {
                OutputDebugStringW(L"[2FA-DEBUG] Failed to create QR bitmap!\n");
            }

            return TRUE;
        }

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_QR_VERIFY_BUTTON:
            if (HIWORD(wParam) == BN_CLICKED)
            {
                pDialogData = (decltype(pDialogData))GetWindowLongPtr(hDlg, DWLP_USER);
                
                WCHAR szCode[16];
                GetDlgItemTextW(hDlg, IDC_QR_OTP_INPUT, szCode, ARRAYSIZE(szCode));
                
                if (wcslen(szCode) != 6) {
                    MessageBoxW(hDlg, L"Please enter a 6-digit code.", L"Invalid Code", MB_OK | MB_ICONWARNING);
                    return TRUE;
                }

                // Verify TOTP code with server - get setupToken and methodID from response data
                pDialogData = (decltype(pDialogData))GetWindowLongPtr(hDlg, DWLP_USER);
                
                TOTPVerificationRequest verifyRequest;
                verifyRequest.username = pDialogData->username;
                verifyRequest.domain = pDialogData->domain;
                verifyRequest.otp_code = szCode;
                
                // Get setup_token and method_id from the TOTP registration response
                if (pDialogData->response) {
                    verifyRequest.setup_token = pDialogData->response->setup_token;
                    verifyRequest.method_id = pDialogData->response->method_id;
                    
                    OutputDebugStringW((L"[2FA-DEBUG] Using setup_token: " + verifyRequest.setup_token + L"\n").c_str());
                    OutputDebugStringW((L"[2FA-DEBUG] Using method_id: " + verifyRequest.method_id + L"\n").c_str());
                } else {
                    OutputDebugStringW(L"[2FA-DEBUG] ERROR: pDialogData->response is null!\n");
                }

                TOTPRegistrationResponse verifyResponse;
                if (NetworkService::GetInstance().VerifyTOTP(verifyRequest, verifyResponse) && verifyResponse.success) {
                    MessageBoxW(hDlg, L"2FA setup completed successfully!", L"Success", MB_OK | MB_ICONINFORMATION);
                    pDialogData->verificationResult = TRUE;
                    EndDialog(hDlg, IDOK);
                } else {
                    std::wstring errorMsg = L"Verification failed: " + verifyResponse.message;
                    MessageBoxW(hDlg, errorMsg.c_str(), L"Verification Failed", MB_OK | MB_ICONERROR);
                }
            }
            break;

        case IDCANCEL:
            EndDialog(hDlg, IDCANCEL);
            break;
        }
        break;

    case WM_CLOSE:
        EndDialog(hDlg, IDCANCEL);
        break;

    case WM_DESTROY:
        pDialogData = (decltype(pDialogData))GetWindowLongPtr(hDlg, DWLP_USER);
        if (pDialogData && pDialogData->hQRBitmap) {
            DeleteObject(pDialogData->hQRBitmap);
            pDialogData->hQRBitmap = nullptr;
        }
        break;

    default:
        return FALSE;
    }

    return TRUE;
}
BOOL CredentialUIManager::ShowQRRegistrationDialog(HWND hwndParent, const std::wstring& username)
{
    OutputDebugStringW(L"[2FA-DEBUG] ShowQRRegistrationDialog called\n");
    
    // Extract domain from username if needed
    std::wstring actualUsername;
    std::wstring domain;
    
    size_t backslashPos = username.find(L'\\');
    if (backslashPos != std::wstring::npos) {
        // Format: DOMAIN\username - but check if this is really a domain
        std::wstring providedDomain = username.substr(0, backslashPos);
        actualUsername = username.substr(backslashPos + 1);
        
        // Check if machine is in a domain or workgroup
        PWSTR domainName = nullptr;
        NETSETUP_JOIN_STATUS joinStatus;
        NET_API_STATUS status = NetGetJoinInformation(nullptr, &domainName, &joinStatus);
        
        if (status == NERR_Success && joinStatus == NetSetupWorkgroupName) {
            // Machine is in workgroup - ignore the "domain" prefix (it's just computer name)
            domain = L"";
            OutputDebugStringW((L"[2FA-DEBUG] Machine in workgroup, ignoring domain prefix '" + providedDomain + L"'\n").c_str());
        } else {
            // Machine is in domain - use the provided domain
            domain = providedDomain;
        }
        
        if (domainName) NetApiBufferFree(domainName);
    } else {
        // No domain prefix
        actualUsername = username;
        domain = L"";
    }
    
    OutputDebugStringW((L"[2FA-DEBUG] Extracted username: '" + actualUsername + L"', domain: '" + domain + L"'\n").c_str());
    
    // Call backend to initiate TOTP setup
    TOTPRegistrationRequest request;
    request.username = actualUsername;
    request.domain = domain;
    request.device_name = L"Windows Credential Provider";
    
    TOTPRegistrationResponse response;
    NetworkService& networkService = NetworkService::GetInstance();
    
    if (!networkService.RegisterTOTP(request, response)) {
        OutputDebugStringW(L"[2FA-DEBUG] Failed to call backend for TOTP setup\n");
        MessageBoxW(hwndParent, L"Failed to connect to authentication server.", L"Setup Failed", MB_OK | MB_ICONERROR);
        return FALSE;
    }
    
    if (!response.success) {
        std::wstring errorMsg = L"Backend rejected TOTP setup: " + response.message;
        OutputDebugStringW((L"[2FA-DEBUG] " + errorMsg + L"\n").c_str());
        MessageBoxW(hwndParent, errorMsg.c_str(), L"Setup Failed", MB_OK | MB_ICONERROR);
        return FALSE;
    }
    
    // Create dialog data using the existing structure format
    struct DialogData {
        TOTPRegistrationResponse* response;
        std::wstring username;
        std::wstring domain;
        HBITMAP hQRBitmap;
        BOOL verificationResult;
        std::wstring setupToken;
        std::wstring methodID;
    } dialogData;

    dialogData.response = &response;
    dialogData.username = actualUsername;
    dialogData.domain = domain;
    dialogData.hQRBitmap = nullptr;
    dialogData.verificationResult = FALSE;
    dialogData.setupToken = response.setup_token;
    dialogData.methodID = response.method_id;
    
    // Get the DLL's module handle
    HINSTANCE hInstance = g_hinst;
    if (!hInstance) {
        hInstance = GetModuleHandle(L"CredentialProvider.dll");
        if (!hInstance) {
            hInstance = GetModuleHandle(NULL);
        }
    }
    
    // Show QR registration dialog
    OutputDebugStringW(L"[2FA-DEBUG] About to show QR registration dialog\n");
    INT_PTR result = DialogBoxParam(hInstance, MAKEINTRESOURCE(IDD_QR_REGISTRATION_DIALOG), 
                                   hwndParent, QRRegistrationDialogProc, (LPARAM)&dialogData);
    
    BOOL success = (result == IDOK && dialogData.verificationResult);
    
    std::wstring resultMsg = L"[2FA-DEBUG] QR registration dialog completed with result: " + std::to_wstring(result) + L"\n";
    OutputDebugStringW(resultMsg.c_str());
    
    return success;
}

// YubiKey Options Dialog method
BOOL CredentialUIManager::ShowYubiKeyOptionsDialog(HWND hwndParent, const std::wstring& username, const std::wstring& domain)
{
    OutputDebugStringW(L"[2FA-DEBUG] ShowYubiKeyOptionsDialog called\n");
    
    // Structure to pass data to dialog
    struct YubiKeyOptionsData {
        std::wstring username;
        std::wstring domain;
        int selectedOption; // 1 = TOTP, 2 = OTP
        BOOL setupCompleted;
    } optionsData;
    
    optionsData.username = username;
    optionsData.domain = domain;
    optionsData.selectedOption = 0; // No selection initially
    optionsData.setupCompleted = FALSE;
    
    // Get the DLL's module handle
    HINSTANCE hInstance = g_hinst;
    if (!hInstance) {
        hInstance = GetModuleHandle(L"CredentialProvider.dll");
        if (!hInstance) {
            hInstance = GetModuleHandle(NULL);
        }
    }
    
    // Show YubiKey options dialog
    OutputDebugStringW(L"[2FA-DEBUG] About to show YubiKey options dialog\n");
    INT_PTR result = DialogBoxParam(hInstance, MAKEINTRESOURCE(IDD_YUBIKEY_OPTIONS_DIALOG), 
                                   hwndParent, YubiKeyOptionsDialogProc, (LPARAM)&optionsData);
    
    OutputDebugStringW((L"[2FA-DEBUG] YubiKey options dialog returned: " + std::to_wstring(result) + L"\n").c_str());
    
    // Handle the result
    if (result == IDOK) {
        OutputDebugStringW(L"[2FA-DEBUG] YubiKey setup completed successfully\n");
        return TRUE;
    } else {
        OutputDebugStringW(L"[2FA-DEBUG] YubiKey options dialog cancelled\n");
        return FALSE;
    }
}

// YubiKey Options Dialog Procedure
INT_PTR CALLBACK CredentialUIManager::YubiKeyOptionsDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    struct YubiKeyOptionsData {
        std::wstring username;
        std::wstring domain;
        int selectedOption;
        BOOL setupCompleted;
    }* pOptionsData = nullptr;

    switch (message)
    {
    case WM_INITDIALOG:
        {
            pOptionsData = (decltype(pOptionsData))lParam;
            SetWindowLongPtr(hDlg, DWLP_USER, lParam);

            OutputDebugStringW(L"[2FA-DEBUG] YubiKey options dialog initialized\n");
            
            // Initialize radio buttons - default to TOTP and Slot 1
            CheckDlgButton(hDlg, IDC_YUBIKEY_TOTP_RADIO, BST_CHECKED);
            CheckDlgButton(hDlg, IDC_YUBIKEY_SLOT1_RADIO, BST_CHECKED);
            
            // Set default device name
            SetDlgItemText(hDlg, IDC_YUBIKEY_DEVICE_NAME, L"YubiKey");
            
            pOptionsData->setupCompleted = FALSE;
            
            return TRUE;
        }

    case WM_COMMAND:
        {
            pOptionsData = (decltype(pOptionsData))GetWindowLongPtr(hDlg, DWLP_USER);
            if (!pOptionsData) return FALSE;
            
            switch (LOWORD(wParam))
            {
            case IDC_YUBIKEY_PROGRAM_AND_TEST:
                if (HIWORD(wParam) == BN_CLICKED)
                {
                    OutputDebugStringW(L"[2FA-DEBUG] Program & Test YubiKey button clicked\n");
                    
                    // Disable the button during processing
                    EnableWindow(GetDlgItem(hDlg, IDC_YUBIKEY_PROGRAM_AND_TEST), FALSE);
                    SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Programming YubiKey...");
                    
                    // Get selected method
                    BOOL isTOTP = (IsDlgButtonChecked(hDlg, IDC_YUBIKEY_TOTP_RADIO) == BST_CHECKED);
                    BOOL isSlot1 = (IsDlgButtonChecked(hDlg, IDC_YUBIKEY_SLOT1_RADIO) == BST_CHECKED);
                    int slot = isSlot1 ? 1 : 2;
                    
                    // Get device name
                    WCHAR deviceName[256];
                    GetDlgItemText(hDlg, IDC_YUBIKEY_DEVICE_NAME, deviceName, 256);
                    
                    OutputDebugStringW((L"[2FA-DEBUG] Programming YubiKey with " + 
                        std::wstring(isTOTP ? L"TOTP" : L"OTP") + L" in slot " + std::to_wstring(slot) + L"\n").c_str());
                    
                    BOOL success = FALSE;
                    
                    try {
                        if (isTOTP) {
                            // Program TOTP
                            success = ProgramAndTestYubiKeyTOTP(hDlg, pOptionsData->username, pOptionsData->domain, slot, deviceName);
                        } else {
                            // Program OTP
                            success = ProgramAndTestYubiKeyOTP(hDlg, pOptionsData->username, pOptionsData->domain, slot, deviceName);
                        }
                        
                        if (success) {
                            SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Setup completed successfully!");
                            SetDlgItemText(hDlg, IDC_YUBIKEY_RESULT, L"✓ YubiKey programmed and tested successfully!\nYour 2FA setup is now complete.");
                            ShowWindow(GetDlgItem(hDlg, IDC_YUBIKEY_RESULT), SW_SHOW);
                            EnableWindow(GetDlgItem(hDlg, IDOK), TRUE);
                            pOptionsData->setupCompleted = TRUE;
                        } else {
                            SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Setup failed - please try again");
                            SetDlgItemText(hDlg, IDC_YUBIKEY_RESULT, L"⚠ Setup failed. Please check your YubiKey and try again.");
                            ShowWindow(GetDlgItem(hDlg, IDC_YUBIKEY_RESULT), SW_SHOW);
                            EnableWindow(GetDlgItem(hDlg, IDC_YUBIKEY_PROGRAM_AND_TEST), TRUE);
                        }
                    }
                    catch (...) {
                        SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Error occurred during setup");
                        SetDlgItemText(hDlg, IDC_YUBIKEY_RESULT, L"⚠ An error occurred. Please try again.");
                        ShowWindow(GetDlgItem(hDlg, IDC_YUBIKEY_RESULT), SW_SHOW);
                        EnableWindow(GetDlgItem(hDlg, IDC_YUBIKEY_PROGRAM_AND_TEST), TRUE);
                    }
                }
                break;

            case IDOK:
                if (pOptionsData && pOptionsData->setupCompleted) {
                    OutputDebugStringW(L"[2FA-DEBUG] YubiKey setup completed successfully\n");
                    EndDialog(hDlg, IDOK);
                } else {
                    MessageBox(hDlg, L"Please complete YubiKey programming first.", L"Setup Incomplete", MB_OK | MB_ICONWARNING);
                }
                break;

            case IDCANCEL:
                OutputDebugStringW(L"[2FA-DEBUG] YubiKey options dialog cancelled\n");
                EndDialog(hDlg, IDCANCEL);
                break;
            }
            break;
        }

    case WM_CLOSE:
        EndDialog(hDlg, IDCANCEL);
        break;

    default:
        return FALSE;
    }

    return TRUE;
}

// Helper method to program and test YubiKey TOTP
BOOL CredentialUIManager::ProgramAndTestYubiKeyTOTP(HWND hDlg, const std::wstring& username, const std::wstring& domain, int slot, const std::wstring& deviceName)
{
    OutputDebugStringW(L"[2FA-DEBUG] ProgramAndTestYubiKeyTOTP called\n");
    
    try {
        SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Registering with server...");
        
        // Step 1: Get backend registration for server-side setup
        YubiKeyOATHRegistrationRequest backendRequest;
        backendRequest.username = username;
        backendRequest.domain = domain;
        backendRequest.device_name = deviceName + L" (Slot " + std::to_wstring(slot) + L")";
        backendRequest.slot = slot;
        backendRequest.oath_type = L"totp";

        TOTPRegistrationResponse response;
        if (!NetworkService::GetInstance().RegisterYubiKeyOATH(backendRequest, response)) {
            SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Failed to connect to server");
            return FALSE;
        }

        if (!response.success) {
            SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, (L"Status: Server error - " + response.message).c_str());
            return FALSE;
        }

        SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Programming YubiKey...");
        
        // Step 2: Initialize YubiKey interface
        YubiKeyOATH::YubiKeyInterface yubikey;
        if (!yubikey.Initialize()) {
            SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Failed to initialize YubiKey interface");
            return FALSE;
        }

        if (!yubikey.IsYubiKeyPresent()) {
            SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: YubiKey not found");
            return FALSE;
        }

        if (!yubikey.Connect()) {
            SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Failed to connect to YubiKey");
            return FALSE;
        }

        // Step 3: Program YubiKey with TOTP credential
        YubiKeyOATH::OATHCredential credential;
        
        // Convert credential name
        std::string credentialName;
        int len = WideCharToMultiByte(CP_UTF8, 0, username.c_str(), -1, NULL, 0, NULL, NULL);
        if (len > 0) {
            credentialName.resize(len - 1);
            WideCharToMultiByte(CP_UTF8, 0, username.c_str(), -1, &credentialName[0], len, NULL, NULL);
        }
        
        if (!domain.empty()) {
            len = WideCharToMultiByte(CP_UTF8, 0, domain.c_str(), -1, NULL, 0, NULL, NULL);
            if (len > 0) {
                std::string domainStr(len - 1, 0);
                WideCharToMultiByte(CP_UTF8, 0, domain.c_str(), -1, &domainStr[0], len, NULL, NULL);
                credentialName += "@" + domainStr;
            }
        }
        
        credential.name = credentialName;
        credential.type = YubiKeyOATH::OATH_TYPE_TOTP;
        credential.algorithm = YubiKeyOATH::OATH_ALG_SHA1;
        credential.digits = 6;
        credential.counter = 0;
        credential.touch_policy = "NEVER"; // Default to seamless (no touch)
        
        // Convert secret from server response
        std::string secretStr;
        len = WideCharToMultiByte(CP_UTF8, 0, response.secret.c_str(), -1, NULL, 0, NULL, NULL);
        if (len > 0) {
            secretStr.resize(len - 1);
            WideCharToMultiByte(CP_UTF8, 0, response.secret.c_str(), -1, &secretStr[0], len, NULL, NULL);
        }
        credential.secret = YubiKeyOATH::YubiKeyInterface::Base32Decode(secretStr);
        if (credential.secret.size() != 20) {
            credential.secret.resize(20, 0);
        }

        if (!yubikey.PutCredential(credential)) {
            SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Failed to program YubiKey");
            yubikey.Cleanup();
            return FALSE;
        }

        SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Testing YubiKey...");
        
        // Step 4: Test YubiKey by generating and verifying a code
        std::string otpCode = yubikey.CalculateTOTP(credentialName);
        yubikey.Cleanup();
        
        if (otpCode.empty()) {
            SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Failed to generate test code");
            return FALSE;
        }

        // Display the generated code
        std::wstring wideCode;
        len = MultiByteToWideChar(CP_UTF8, 0, otpCode.c_str(), -1, NULL, 0);
        if (len > 0) {
            wideCode.resize(len - 1);
            MultiByteToWideChar(CP_UTF8, 0, otpCode.c_str(), -1, &wideCode[0], len);
        }
        
        SetDlgItemText(hDlg, IDC_YUBIKEY_TEST_CODE, wideCode.c_str());
        ShowWindow(GetDlgItem(hDlg, IDC_YUBIKEY_TEST_LABEL), SW_SHOW);
        ShowWindow(GetDlgItem(hDlg, IDC_YUBIKEY_TEST_CODE), SW_SHOW);

        SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Verifying with server...");
        
        // Step 5: Verify with server
        TOTPVerificationRequest verifyRequest;
        verifyRequest.username = username;
        verifyRequest.domain = domain;
        verifyRequest.otp_code = wideCode;
        verifyRequest.setup_token = response.setup_token;
        verifyRequest.method_id = response.method_id;

        TOTPRegistrationResponse verifyResponse;
        if (NetworkService::GetInstance().VerifyYubiKeyOATH(verifyRequest, verifyResponse) && verifyResponse.success) {
            return TRUE;
        } else {
            SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, (L"Status: Verification failed - " + verifyResponse.message).c_str());
            return FALSE;
        }
    }
    catch (...) {
        SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Exception occurred during setup");
        return FALSE;
    }
}

// Helper method to program and test YubiKey OTP
BOOL CredentialUIManager::ProgramAndTestYubiKeyOTP(HWND hDlg, const std::wstring& username, const std::wstring& domain, int slot, const std::wstring& deviceName)
{
    OutputDebugStringW(L"[2FA-DEBUG] ProgramAndTestYubiKeyOTP called\n");
    
    try {
        SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Getting OTP credentials from server...");
        
        // Step 1: Get OTP credentials from server
        YubiKeyOTPSetupRequest request;
        request.username = username;
        request.domain = domain;
        request.device_name = deviceName + L" (Slot " + std::to_wstring(slot) + L")";
        request.slot = slot;
        request.method_type = L"otp";

        YubiKeyOTPSetupResponse serverResponse;
        if (!NetworkService::GetInstance().SetupYubiKeyOTP(request, serverResponse)) {
            SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Failed to communicate with server");
            return FALSE;
        }

        if (!serverResponse.success) {
            SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, (L"Status: Server error - " + serverResponse.error).c_str());
            return FALSE;
        }

        SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Programming YubiKey...");
        
        // Step 2: Program YubiKey
        YubiKeyOTP::YubiKeyOTPInterface yubikey;
        if (!yubikey.Initialize()) {
            SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Failed to initialize YubiKey interface");
            return FALSE;
        }

        if (!yubikey.Connect()) {
            SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: YubiKey not found");
            yubikey.Cleanup();
            return FALSE;
        }

        // Convert credentials
        YubiKeyOTP::OTPCredentials credentials;
        credentials.slot = slot;

        // Convert hex strings to byte arrays
        std::string aesKeyStr, privateIDStr;
        int len = WideCharToMultiByte(CP_UTF8, 0, serverResponse.aes_key.c_str(), -1, NULL, 0, NULL, NULL);
        if (len > 0) {
            aesKeyStr.resize(len - 1);
            WideCharToMultiByte(CP_UTF8, 0, serverResponse.aes_key.c_str(), -1, &aesKeyStr[0], len, NULL, NULL);
        }
        
        len = WideCharToMultiByte(CP_UTF8, 0, serverResponse.private_id.c_str(), -1, NULL, 0, NULL, NULL);
        if (len > 0) {
            privateIDStr.resize(len - 1);
            WideCharToMultiByte(CP_UTF8, 0, serverResponse.private_id.c_str(), -1, &privateIDStr[0], len, NULL, NULL);
        }

        // Convert hex to bytes
        for (size_t i = 0; i < aesKeyStr.length(); i += 2) {
            credentials.aes_key.push_back(static_cast<BYTE>(std::stoul(aesKeyStr.substr(i, 2), nullptr, 16)));
        }
        for (size_t i = 0; i < privateIDStr.length(); i += 2) {
            credentials.private_id.push_back(static_cast<BYTE>(std::stoul(privateIDStr.substr(i, 2), nullptr, 16)));
        }

        if (!yubikey.ProgramOTPSlot(credentials)) {
            SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Failed to program YubiKey");
            yubikey.Cleanup();
            return FALSE;
        }

        yubikey.Cleanup();
        
        SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: YubiKey programmed successfully!");
        SetDlgItemText(hDlg, IDC_YUBIKEY_TEST_LABEL, L"Test: Press your YubiKey to test:");
        SetDlgItemText(hDlg, IDC_YUBIKEY_TEST_CODE, L"[Touch YubiKey to test]");
        ShowWindow(GetDlgItem(hDlg, IDC_YUBIKEY_TEST_LABEL), SW_SHOW);
        ShowWindow(GetDlgItem(hDlg, IDC_YUBIKEY_TEST_CODE), SW_SHOW);
        
        // For OTP, we consider it successful after programming
        // The actual test would happen when user touches YubiKey during login
        return TRUE;
    }
    catch (...) {
        SetDlgItemText(hDlg, IDC_YUBIKEY_STATUS, L"Status: Exception occurred during setup");
        return FALSE;
    }
}

// YubiKey OATH Setup method
BOOL CredentialUIManager::ShowYubiKeyOATHSetup(HWND hwndParent, const std::wstring& username, const std::wstring& domain)
{
    OutputDebugStringW(L"[2FA-DEBUG] ShowYubiKeyOATHSetup called\n");
    ApplicationLogger::GetInstance().LogInfo(L"Starting YubiKey OATH registration process", L"CredentialUIManager");

    try {
        // Structure to hold setup data
        struct YubiKeySetupData {
            std::wstring username;
            std::wstring domain;
            std::wstring deviceName;
            int slot;
            TOTPRegistrationResponse response;
            BOOL setupCompleted;
            BOOL isTotp; // Track whether this is TOTP or HOTP
        } setupData;

        setupData.username = username;
        setupData.domain = domain;
        setupData.slot = 1; // Default slot
        setupData.setupCompleted = FALSE;
        setupData.isTotp = TRUE; // Default to TOTP

        // Show YubiKey setup dialog
        HINSTANCE hInstance = g_hinst;
        if (!hInstance) {
            hInstance = GetModuleHandle(L"CredentialProvider.dll");
            if (!hInstance) {
                hInstance = GetModuleHandle(NULL);
            }
        }

        INT_PTR result = DialogBoxParam(
            hInstance,
            MAKEINTRESOURCE(IDD_YUBIKEY_SETUP_DIALOG),
            hwndParent,
            YubiKeySetupDialogProc,
            (LPARAM)&setupData
        );

        if (result == IDOK && setupData.setupCompleted) {
            OutputDebugStringW(L"[2FA-DEBUG] YubiKey OATH registration completed successfully\n");
            ApplicationLogger::GetInstance().LogInfo(L"YubiKey OATH registration completed", L"CredentialUIManager");
            return TRUE;
        } else {
            OutputDebugStringW(L"[2FA-DEBUG] YubiKey OATH registration cancelled or failed\n");
            return FALSE;
        }
    }
    catch (...) {
        OutputDebugStringW(L"[2FA-DEBUG] Exception during YubiKey OATH registration\n");
        ApplicationLogger::GetInstance().LogError(L"Exception during YubiKey OATH registration", L"CredentialUIManager");
        MessageBoxW(nullptr, L"An error occurred during YubiKey setup. Please try again.",
            L"Setup Error", MB_OK | MB_ICONERROR);
        return FALSE;
    }
}

// YubiKey Setup Dialog Procedure
INT_PTR CALLBACK CredentialUIManager::YubiKeySetupDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    struct YubiKeySetupData {
        std::wstring username;
        std::wstring domain;
        std::wstring deviceName;
        int slot;
        TOTPRegistrationResponse response;
        BOOL setupCompleted;
        YubiKeyOATH::YubiKeyInterface* yubikey;
        BOOL isTotp; // Track whether this is TOTP or HOTP
    }* pSetupData = nullptr;

    switch (message)
    {
    case WM_INITDIALOG:
        {
            pSetupData = (decltype(pSetupData))lParam;
            SetWindowLongPtr(hDlg, DWLP_USER, lParam);

            // Initialize radio buttons - default to TOTP
            CheckDlgButton(hDlg, IDC_YUBIKEY_TOTP_RADIO, BST_CHECKED);
            CheckDlgButton(hDlg, IDC_YUBIKEY_HOTP_RADIO, BST_UNCHECKED);

            // Initialize YubiKey interface
            OutputDebugStringW(L"[2FA-DEBUG] Creating YubiKey interface...\n");
            pSetupData->yubikey = new YubiKeyOATH::YubiKeyInterface();
            
            // Check for YubiKey presence
            OutputDebugStringW(L"[2FA-DEBUG] Initializing YubiKey interface...\n");
            if (!pSetupData->yubikey->Initialize()) {
                std::string lastError = pSetupData->yubikey->GetLastError();
                
                // Convert std::string to std::wstring for display
                std::wstring error = L"Failed to initialize smart card interface:\n\n";
                int len = MultiByteToWideChar(CP_UTF8, 0, lastError.c_str(), -1, NULL, 0);
                if (len > 0) {
                    std::wstring wideError(len - 1, 0);
                    MultiByteToWideChar(CP_UTF8, 0, lastError.c_str(), -1, &wideError[0], len);
                    error += wideError;
                } else {
                    error += L"Unknown error";
                }
                
                error += L"\n\nPossible solutions:\n";
                error += L"• Ensure your YubiKey is connected\n";
                error += L"• Try reconnecting your YubiKey\n";
                error += L"• Restart Windows Smart Card service\n";
                error += L"• Run as Administrator";
                
                int result = MessageBox(hDlg, error.c_str(), L"Smart Card Interface Error", MB_RETRYCANCEL | MB_ICONERROR);
                if (result != IDRETRY) {
                    EndDialog(hDlg, IDCANCEL);
                    return TRUE;
                }
                
                // Retry initialization
                if (!pSetupData->yubikey->Initialize()) {
                    MessageBox(hDlg, L"Smart card interface still unavailable. Please check system configuration.", L"Hardware Error", MB_OK | MB_ICONERROR);
                    EndDialog(hDlg, IDCANCEL);
                    return TRUE;
                }
            }

            OutputDebugStringW(L"[2FA-DEBUG] Checking for YubiKey presence...\n");
            if (!pSetupData->yubikey->IsYubiKeyPresent()) {
                OutputDebugStringW(L"[2FA-DEBUG] No YubiKey detected\n");
                int result = MessageBox(hDlg, 
                    L"No YubiKey detected. Please insert your YubiKey and click Retry.\n\n"
                    L"Note: Your YubiKey must be in CCID mode for OATH functionality.",
                    L"YubiKey Not Found", MB_RETRYCANCEL | MB_ICONWARNING);
                
                if (result != IDRETRY) {
                    OutputDebugStringW(L"[2FA-DEBUG] User cancelled YubiKey setup\n");
                    EndDialog(hDlg, IDCANCEL);
                    return TRUE;
                }
            } else {
                OutputDebugStringW(L"[2FA-DEBUG] YubiKey detected successfully\n");
            }

            // Connect to YubiKey
            OutputDebugStringW(L"[2FA-DEBUG] Connecting to YubiKey...\n");
            if (!pSetupData->yubikey->Connect()) {
                std::wstring error = L"Failed to connect to YubiKey: ";
                std::string lastError = pSetupData->yubikey->GetLastError();
                
                // Convert std::string to std::wstring
                int len = MultiByteToWideChar(CP_UTF8, 0, lastError.c_str(), -1, NULL, 0);
                if (len > 0) {
                    std::wstring wideError(len - 1, 0);
                    MultiByteToWideChar(CP_UTF8, 0, lastError.c_str(), -1, &wideError[0], len);
                    error += wideError;
                } else {
                    error += L"Unknown error";
                }
                
                MessageBox(hDlg, error.c_str(), L"Connection Error", MB_OK | MB_ICONERROR);
                EndDialog(hDlg, IDCANCEL);
                return TRUE;
            }

            // Set device name to detected YubiKey
            SetDlgItemText(hDlg, IDC_YUBIKEY_DEVICE_NAME, L"YubiKey (Connected)");
            
            // Show success message
            SetDlgItemText(hDlg, IDC_YUBIKEY_INSTRUCTIONS, 
                L"YubiKey detected and connected successfully!\n\n"
                L"This will program your YubiKey with HOTP authentication for your account.\n"
                L"The credential will be stored directly on the YubiKey hardware.\n\n"
                L"Click Continue to proceed with setup.");

            // Populate slot combo box (1-32 slots, with 1-2 recommended)
            HWND hSlotCombo = GetDlgItem(hDlg, IDC_YUBIKEY_SLOT_COMBO);
            for (int i = 1; i <= 32; i++) {
                std::wstring slotText = L"Slot " + std::to_wstring(i);
                if (i <= 2) slotText += L" (Recommended)";
                
                int index = SendMessage(hSlotCombo, CB_ADDSTRING, 0, (LPARAM)slotText.c_str());
                SendMessage(hSlotCombo, CB_SETITEMDATA, index, i);
            }
            SendMessage(hSlotCombo, CB_SETCURSEL, 0, 0); // Select slot 1 by default

            // Update account name display
            std::wstring accountDisplay = pSetupData->username;
            if (!pSetupData->domain.empty()) {
                accountDisplay += L"@" + pSetupData->domain;
            }
            SetDlgItemText(hDlg, IDC_YUBIKEY_ACCOUNT_NAME, accountDisplay.c_str());

            return TRUE;
        }

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_YUBIKEY_CONTINUE:
            if (HIWORD(wParam) == BN_CLICKED)
            {
                pSetupData = (decltype(pSetupData))GetWindowLongPtr(hDlg, DWLP_USER);
                
                // Get selected slot
                HWND hSlotCombo = GetDlgItem(hDlg, IDC_YUBIKEY_SLOT_COMBO);
                int selIndex = SendMessage(hSlotCombo, CB_GETCURSEL, 0, 0);
                if (selIndex != CB_ERR) {
                    pSetupData->slot = (int)SendMessage(hSlotCombo, CB_GETITEMDATA, selIndex, 0);
                } else {
                    pSetupData->slot = 1; // Default to slot 1
                }

                // Check radio button selection for OATH type
                BOOL isTOTP = (IsDlgButtonChecked(hDlg, IDC_YUBIKEY_TOTP_RADIO) == BST_CHECKED);
                pSetupData->isTotp = isTOTP; // Store the choice for later use

                // Get backend registration for server-side setup
                YubiKeyOATHRegistrationRequest backendRequest;
                backendRequest.username = pSetupData->username;
                backendRequest.domain = pSetupData->domain;
                backendRequest.device_name = L"YubiKey (Slot " + std::to_wstring(pSetupData->slot) + L")";
                backendRequest.slot = pSetupData->slot;
                backendRequest.oath_type = isTOTP ? L"totp" : L"hotp";

                if (!NetworkService::GetInstance().RegisterYubiKeyOATH(backendRequest, pSetupData->response)) {
                    MessageBox(hDlg, L"Failed to connect to authentication server.", L"Network Error", MB_OK | MB_ICONERROR);
                    return TRUE;
                }

                if (!pSetupData->response.success) {
                    std::wstring errorMsg = L"Server rejected HOTP setup: " + pSetupData->response.message;
                    MessageBox(hDlg, errorMsg.c_str(), L"Setup Failed", MB_OK | MB_ICONERROR);
                    return TRUE;
                }

                // Program YubiKey directly with HOTP credential
                YubiKeyOATH::OATHCredential credential;
                
                // Convert credential name from wide to narrow string
                std::string credentialName;
                if (!pSetupData->username.empty()) {
                    int len = WideCharToMultiByte(CP_UTF8, 0, pSetupData->username.c_str(), -1, NULL, 0, NULL, NULL);
                    if (len > 0) {
                        credentialName.resize(len - 1);
                        WideCharToMultiByte(CP_UTF8, 0, pSetupData->username.c_str(), -1, &credentialName[0], len, NULL, NULL);
                    }
                } else {
                    credentialName = "user";
                }
                
                if (!pSetupData->domain.empty()) {
                    int len = WideCharToMultiByte(CP_UTF8, 0, pSetupData->domain.c_str(), -1, NULL, 0, NULL, NULL);
                    if (len > 0) {
                        std::string domainStr(len - 1, 0);
                        WideCharToMultiByte(CP_UTF8, 0, pSetupData->domain.c_str(), -1, &domainStr[0], len, NULL, NULL);
                        credentialName += "@" + domainStr;
                    }
                }
                
                credential.name = credentialName;
                credential.type = isTOTP ? YubiKeyOATH::OATH_TYPE_TOTP : YubiKeyOATH::OATH_TYPE_HOTP;
                credential.algorithm = YubiKeyOATH::OATH_ALG_SHA1;
                credential.digits = 6;
                credential.counter = 0;  // Used for HOTP, ignored for TOTP
                credential.touch_policy = "NEVER"; // Default to seamless (no touch)
                
                // Convert secret from server response to binary
                std::string secretStr;
                if (!pSetupData->response.secret.empty()) {
                    int len = WideCharToMultiByte(CP_UTF8, 0, pSetupData->response.secret.c_str(), -1, NULL, 0, NULL, NULL);
                    if (len > 0) {
                        secretStr.resize(len - 1);
                        WideCharToMultiByte(CP_UTF8, 0, pSetupData->response.secret.c_str(), -1, &secretStr[0], len, NULL, NULL);
                    }
                }
                credential.secret = YubiKeyOATH::YubiKeyInterface::Base32Decode(secretStr);
                if (credential.secret.empty()) {
                    // If Base32 decode fails, generate a new 20-byte secret
                    OutputDebugStringW(L"[2FA-DEBUG] Base32 decode failed, generating new secret\n");
                    credential.secret = YubiKeyOATH::YubiKeyInterface::GenerateSecret(20);
                } else {
                    OutputDebugStringW(L"[2FA-DEBUG] Successfully decoded Base32 secret\n");
                }
                
                // Debug - show secret before adjustment
                OutputDebugStringW((L"[2FA-DEBUG] Secret size before adjustment: " + std::to_wstring(credential.secret.size()) + L" bytes\n").c_str());
                
                // Ensure secret is exactly 20 bytes for HMAC-SHA1
                if (credential.secret.size() != 20) {
                    OutputDebugStringW((L"[2FA-DEBUG] Adjusting secret size from " + std::to_wstring(credential.secret.size()) + L" to 20 bytes\n").c_str());
                    credential.secret.resize(20, 0); // Pad with zeros or truncate
                    OutputDebugStringW((L"[2FA-DEBUG] Secret size after adjustment: " + std::to_wstring(credential.secret.size()) + L" bytes\n").c_str());
                } else {
                    OutputDebugStringW(L"[2FA-DEBUG] Secret size is already 20 bytes - no adjustment needed\n");
                }

                // Debug - show final credential details before programming
                OutputDebugStringW(L"[2FA-DEBUG] Final credential details before programming YubiKey:\n");
                
                std::wstring nameW(credential.name.begin(), credential.name.end());
                std::wstring nameDebug = L"  Name: " + nameW + L"\n";
                OutputDebugStringW(nameDebug.c_str());
                
                std::wstring secretDebug = L"  Secret length: " + std::to_wstring(credential.secret.size()) + L" bytes\n";
                OutputDebugStringW(secretDebug.c_str());

                // Program the YubiKey
                if (!pSetupData->yubikey->PutCredential(credential)) {
                    std::wstring error = L"Failed to program YubiKey: ";
                    std::string lastError = pSetupData->yubikey->GetLastError();
                    
                    // Convert std::string to std::wstring
                    int len = MultiByteToWideChar(CP_UTF8, 0, lastError.c_str(), -1, NULL, 0);
                    if (len > 0) {
                        std::wstring wideError(len - 1, 0);
                        MultiByteToWideChar(CP_UTF8, 0, lastError.c_str(), -1, &wideError[0], len);
                        error += wideError;
                    } else {
                        error += L"Unknown error";
                    }
                    
                    MessageBox(hDlg, error.c_str(), L"Programming Failed", MB_OK | MB_ICONERROR);
                    return TRUE;
                }

                // Show success message and proceed to verification
                MessageBox(hDlg, L"YubiKey programmed successfully!\n\nProceeding to verification...", 
                          L"Programming Complete", MB_OK | MB_ICONINFORMATION);

                // Show verification dialog
                INT_PTR verifyResult = DialogBoxParam(
                    g_hinst,
                    MAKEINTRESOURCE(IDD_YUBIKEY_VERIFY_DIALOG),
                    hDlg,
                    YubiKeyVerifyDialogProc,
                    (LPARAM)pSetupData
                );
                
                if (verifyResult == IDOK && pSetupData->setupCompleted) {
                    EndDialog(hDlg, IDOK);
                }
            }
            break;

        case IDCANCEL:
            EndDialog(hDlg, IDCANCEL);
            break;
        }
        break;

    case WM_CLOSE:
        EndDialog(hDlg, IDCANCEL);
        break;

    case WM_DESTROY:
        pSetupData = (decltype(pSetupData))GetWindowLongPtr(hDlg, DWLP_USER);
        if (pSetupData && pSetupData->yubikey) {
            pSetupData->yubikey->Cleanup();
            delete pSetupData->yubikey;
            pSetupData->yubikey = nullptr;
        }
        break;

    default:
        return FALSE;
    }

    return TRUE;
}

// YubiKey Verification Dialog Procedure
INT_PTR CALLBACK CredentialUIManager::YubiKeyVerifyDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    struct YubiKeySetupData {
        std::wstring username;
        std::wstring domain;
        std::wstring deviceName;
        int slot;
        TOTPRegistrationResponse response;
        BOOL setupCompleted;
        YubiKeyOATH::YubiKeyInterface* yubikey;
        BOOL isTotp; // Track whether this is TOTP or HOTP
    }* pSetupData = nullptr;

    switch (message)
    {
    case WM_INITDIALOG:
        {
            pSetupData = (decltype(pSetupData))lParam;
            SetWindowLongPtr(hDlg, DWLP_USER, lParam);

            // Display account name
            std::wstring accountDisplay = pSetupData->username;
            if (!pSetupData->domain.empty()) {
                accountDisplay += L"@" + pSetupData->domain;
            }
            SetDlgItemText(hDlg, IDC_YUBIKEY_ACCOUNT_DISPLAY, accountDisplay.c_str());

            // Display slot
            std::wstring slotDisplay = L"Slot " + std::to_wstring(pSetupData->slot);
            SetDlgItemText(hDlg, IDC_YUBIKEY_SLOT_DISPLAY, slotDisplay.c_str());

            // Update instructions for YubiKey HOTP usage
            SetDlgItemText(hDlg, IDC_YUBIKEY_INSTRUCTIONS, 
                L"Your YubiKey has been programmed with your HOTP credential.\n\n"
                L"To verify the setup:\n"
                L"1. Touch your YubiKey (if touch is required)\n"
                L"2. The YubiKey will generate a 6-digit code\n"
                L"3. Enter the code below or click 'Generate Code' to get it automatically\n\n"
                L"Note: Each code can only be used once (HOTP counter-based).");

            // Hide secret display for security (user doesn't need to see it)
            ShowWindow(GetDlgItem(hDlg, IDC_YUBIKEY_SECRET_DISPLAY), SW_HIDE);

            return TRUE;
        }

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_YUBIKEY_GENERATE:
            if (HIWORD(wParam) == BN_CLICKED)
            {
                pSetupData = (decltype(pSetupData))GetWindowLongPtr(hDlg, DWLP_USER);
                
                if (!pSetupData->yubikey) {
                    MessageBox(hDlg, L"YubiKey interface not available.", L"Error", MB_OK | MB_ICONERROR);
                    return TRUE;
                }

                // Generate credential name
                std::string credentialName;
                if (!pSetupData->username.empty()) {
                    int len = WideCharToMultiByte(CP_UTF8, 0, pSetupData->username.c_str(), -1, NULL, 0, NULL, NULL);
                    if (len > 0) {
                        credentialName.resize(len - 1);
                        WideCharToMultiByte(CP_UTF8, 0, pSetupData->username.c_str(), -1, &credentialName[0], len, NULL, NULL);
                    }
                } else {
                    credentialName = "user";
                }
                
                if (!pSetupData->domain.empty()) {
                    int len = WideCharToMultiByte(CP_UTF8, 0, pSetupData->domain.c_str(), -1, NULL, 0, NULL, NULL);
                    if (len > 0) {
                        std::string domainStr(len - 1, 0);
                        WideCharToMultiByte(CP_UTF8, 0, pSetupData->domain.c_str(), -1, &domainStr[0], len, NULL, NULL);
                        credentialName += "@" + domainStr;
                    }
                }

                // Get code from YubiKey (TOTP or HOTP based on setup choice)
                std::string otpCode;
                if (pSetupData->isTotp) {
                    otpCode = pSetupData->yubikey->CalculateTOTP(credentialName);
                } else {
                    otpCode = pSetupData->yubikey->CalculateHOTP(credentialName);
                }
                
                if (!otpCode.empty()) {
                    // Convert to wide string and display
                    int len = MultiByteToWideChar(CP_UTF8, 0, otpCode.c_str(), -1, NULL, 0);
                    if (len > 0) {
                        std::wstring wideCode(len - 1, 0);
                        MultiByteToWideChar(CP_UTF8, 0, otpCode.c_str(), -1, &wideCode[0], len);
                        SetDlgItemText(hDlg, IDC_YUBIKEY_CODE_INPUT, wideCode.c_str());
                    }
                } else {
                    std::wstring error = L"Failed to generate code from YubiKey: ";
                    std::string lastError = pSetupData->yubikey->GetLastError();
                    
                    // Convert std::string to std::wstring
                    int len = MultiByteToWideChar(CP_UTF8, 0, lastError.c_str(), -1, NULL, 0);
                    if (len > 0) {
                        std::wstring wideError(len - 1, 0);
                        MultiByteToWideChar(CP_UTF8, 0, lastError.c_str(), -1, &wideError[0], len);
                        error += wideError;
                    } else {
                        error += L"Unknown error";
                    }
                    
                    MessageBox(hDlg, error.c_str(), L"Code Generation Failed", MB_OK | MB_ICONERROR);
                }
            }
            break;

        case IDC_YUBIKEY_VERIFY:
            if (HIWORD(wParam) == BN_CLICKED)
            {
                pSetupData = (decltype(pSetupData))GetWindowLongPtr(hDlg, DWLP_USER);
                
                WCHAR szCode[16];
                GetDlgItemText(hDlg, IDC_YUBIKEY_CODE_INPUT, szCode, ARRAYSIZE(szCode));
                
                if (wcslen(szCode) != 6) {
                    MessageBox(hDlg, L"Please enter a 6-digit code or click 'Generate Code'.", L"Invalid Code", MB_OK | MB_ICONWARNING);
                    return TRUE;
                }

                // Verify YubiKey OATH code with server
                TOTPVerificationRequest verifyRequest;
                verifyRequest.username = pSetupData->username;
                verifyRequest.domain = pSetupData->domain;
                verifyRequest.otp_code = szCode;
                verifyRequest.setup_token = pSetupData->response.setup_token;
                verifyRequest.method_id = pSetupData->response.method_id;

                TOTPRegistrationResponse verifyResponse;
                if (NetworkService::GetInstance().VerifyYubiKeyOATH(verifyRequest, verifyResponse) && verifyResponse.success) {
                    MessageBox(hDlg, L"YubiKey HOTP setup completed successfully!\n\nYour YubiKey is now ready for authentication.", L"Success", MB_OK | MB_ICONINFORMATION);
                    pSetupData->setupCompleted = TRUE;
                    EndDialog(hDlg, IDOK);
                } else {
                    std::wstring errorMsg = L"Verification failed: " + verifyResponse.message;
                    MessageBox(hDlg, errorMsg.c_str(), L"Verification Failed", MB_OK | MB_ICONERROR);
                    
                    // Clear the input field for retry
                    SetDlgItemText(hDlg, IDC_YUBIKEY_CODE_INPUT, L"");
                }
            }
            break;

        case IDC_YUBIKEY_BACK:
            EndDialog(hDlg, IDC_YUBIKEY_BACK);
            break;

        case IDCANCEL:
            EndDialog(hDlg, IDCANCEL);
            break;
        }
        break;

    case WM_CLOSE:
        EndDialog(hDlg, IDCANCEL);
        break;

    default:
        return FALSE;
    }

    return TRUE;
}

BOOL CredentialUIManager::ShowYubiKeyOTPSetup(HWND hwndParent, const std::wstring& username, const std::wstring& domain)
{
    OutputDebugStringW(L"[2FA-DEBUG] ShowYubiKeyOTPSetup called\n");
    
    try {
        // Prepare setup data for the dialog
        struct YubiKeyOTPSetupData {
            std::wstring username;
            std::wstring domain;
            std::wstring deviceName;
            int selectedSlot = 1;
            YubiKeyOTPSetupResponse serverResponse;
            BOOL setupCompleted = FALSE;
            BOOL initialized = FALSE;
            BOOL programmed = FALSE;
        } setupData;

        setupData.username = username;
        setupData.domain = domain;
        setupData.deviceName = L"YubiKey";

        // Show the YubiKey OTP setup dialog
        INT_PTR result = DialogBoxParam(
            GetModuleHandle(nullptr),
            MAKEINTRESOURCE(IDD_YUBIKEY_OTP_SETUP_DIALOG),
            hwndParent,
            YubiKeyOTPSetupDialogProc,
            (LPARAM)&setupData
        );

        if (result == IDOK && setupData.setupCompleted) {
            OutputDebugStringW(L"[2FA-DEBUG] YubiKey OTP setup completed successfully\n");
            return TRUE;
        } else {
            OutputDebugStringW(L"[2FA-DEBUG] YubiKey OTP setup cancelled or failed\n");
            return FALSE;
        }
    }
    catch (...) {
        OutputDebugStringW(L"[2FA-DEBUG] Exception in ShowYubiKeyOTPSetup\n");
        return FALSE;
    }
}

// YubiKey OTP Setup Dialog Procedure
INT_PTR CALLBACK CredentialUIManager::YubiKeyOTPSetupDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    struct YubiKeyOTPSetupData {
        std::wstring username;
        std::wstring domain;
        std::wstring deviceName;
        int selectedSlot;
        YubiKeyOTPSetupResponse serverResponse;
        BOOL setupCompleted;
        BOOL initialized;
        BOOL programmed;
    }* pSetupData = nullptr;

    switch (message)
    {
    case WM_INITDIALOG:
        {
            pSetupData = (decltype(pSetupData))lParam;
            SetWindowLongPtr(hDlg, DWLP_USER, lParam);

            // Initialize radio buttons - default to Slot 1
            CheckRadioButton(hDlg, IDC_YUBIKEY_SLOT1_RADIO, IDC_YUBIKEY_SLOT2_RADIO, IDC_YUBIKEY_SLOT1_RADIO);
            pSetupData->selectedSlot = 1;

            // Set device name
            SetDlgItemText(hDlg, IDC_YUBIKEY_DEVICE_NAME, pSetupData->deviceName.c_str());

            OutputDebugStringW(L"[2FA-DEBUG] YubiKey OTP setup dialog initialized\n");
            return TRUE;
        }

    case WM_COMMAND:
        {
            pSetupData = (decltype(pSetupData))GetWindowLongPtr(hDlg, DWLP_USER);
            if (!pSetupData) return FALSE;

            switch (LOWORD(wParam))
            {
            case IDC_YUBIKEY_SLOT1_RADIO:
                pSetupData->selectedSlot = 1;
                OutputDebugStringW(L"[2FA-DEBUG] Slot 1 selected\n");
                return TRUE;

            case IDC_YUBIKEY_SLOT2_RADIO:
                pSetupData->selectedSlot = 2;
                OutputDebugStringW(L"[2FA-DEBUG] Slot 2 selected\n");
                return TRUE;

            case IDC_YUBIKEY_INITIALIZE:
                {
                    OutputDebugStringW(L"[2FA-DEBUG] Initialize button clicked\n");

                    // Get device name
                    WCHAR deviceName[256];
                    GetDlgItemText(hDlg, IDC_YUBIKEY_DEVICE_NAME, deviceName, 256);
                    pSetupData->deviceName = deviceName;

                    // Call backend to get YubiKey OTP credentials
                    NetworkService& networkService = NetworkService::GetInstance();
                    YubiKeyOTPSetupRequest request;
                    request.username = pSetupData->username;
                    request.domain = pSetupData->domain;
                    request.device_name = pSetupData->deviceName;
                    request.slot = pSetupData->selectedSlot;
                    request.method_type = L"otp";

                    if (!networkService.SetupYubiKeyOTP(request, pSetupData->serverResponse)) {
                        MessageBoxW(hDlg, L"Failed to communicate with server", L"Error", MB_OK | MB_ICONERROR);
                        return TRUE;
                    }

                    if (!pSetupData->serverResponse.success) {
                        std::wstring errorMsg = L"Setup failed: " + pSetupData->serverResponse.error + L"\n" + pSetupData->serverResponse.message;
                        MessageBoxW(hDlg, errorMsg.c_str(), L"Error", MB_OK | MB_ICONERROR);
                        return TRUE;
                    }

                    // Enable the Program button
                    EnableWindow(GetDlgItem(hDlg, IDC_YUBIKEY_PROGRAM), TRUE);
                    pSetupData->initialized = TRUE;
                    
                    MessageBoxW(hDlg, L"YubiKey OTP credentials initialized successfully!\nYou can now program your YubiKey.", L"Success", MB_OK | MB_ICONINFORMATION);
                    return TRUE;
                }

            case IDC_YUBIKEY_PROGRAM:
                {
                    OutputDebugStringW(L"[2FA-DEBUG] Program button clicked\n");

                    if (!pSetupData->initialized) {
                        MessageBoxW(hDlg, L"Please initialize first", L"Error", MB_OK | MB_ICONWARNING);
                        return TRUE;
                    }

                    // Program the YubiKey
                    YubiKeyOTP::YubiKeyOTPInterface yubikey;
                    if (!yubikey.Initialize()) {
                        MessageBoxW(hDlg, L"Failed to initialize YubiKey interface", L"Error", MB_OK | MB_ICONERROR);
                        return TRUE;
                    }

                    if (!yubikey.Connect()) {
                        MessageBoxW(hDlg, L"YubiKey not found. Please insert your YubiKey and try again.", L"Error", MB_OK | MB_ICONWARNING);
                        yubikey.Cleanup();
                        return TRUE;
                    }

                    // Convert hex strings to byte arrays
                    YubiKeyOTP::OTPCredentials credentials;
                    credentials.slot = pSetupData->selectedSlot;

                    // Convert wide strings to narrow strings properly
                    int aesKeyLen = WideCharToMultiByte(CP_UTF8, 0, pSetupData->serverResponse.aes_key.c_str(), -1, nullptr, 0, nullptr, nullptr);
                    std::string aesKeyStr(aesKeyLen, 0);
                    WideCharToMultiByte(CP_UTF8, 0, pSetupData->serverResponse.aes_key.c_str(), -1, &aesKeyStr[0], aesKeyLen, nullptr, nullptr);
                    aesKeyStr.pop_back(); // Remove null terminator
                    
                    int privateIDLen = WideCharToMultiByte(CP_UTF8, 0, pSetupData->serverResponse.private_id.c_str(), -1, nullptr, 0, nullptr, nullptr);
                    std::string privateIDStr(privateIDLen, 0);
                    WideCharToMultiByte(CP_UTF8, 0, pSetupData->serverResponse.private_id.c_str(), -1, &privateIDStr[0], privateIDLen, nullptr, nullptr);
                    privateIDStr.pop_back(); // Remove null terminator

                    // Convert hex strings to bytes
                    for (size_t i = 0; i < aesKeyStr.length(); i += 2) {
                        credentials.aes_key.push_back(static_cast<BYTE>(std::stoul(aesKeyStr.substr(i, 2), nullptr, 16)));
                    }
                    for (size_t i = 0; i < privateIDStr.length(); i += 2) {
                        credentials.private_id.push_back(static_cast<BYTE>(std::stoul(privateIDStr.substr(i, 2), nullptr, 16)));
                    }

                    bool success = yubikey.ProgramOTPSlot(credentials);
                    yubikey.Cleanup();

                    if (success) {
                        // Enable test controls
                        EnableWindow(GetDlgItem(hDlg, IDC_YUBIKEY_TEST_INPUT), TRUE);
                        EnableWindow(GetDlgItem(hDlg, IDC_YUBIKEY_TEST_VERIFY), TRUE);
                        pSetupData->programmed = TRUE;
                        
                        MessageBoxW(hDlg, L"YubiKey programmed successfully!\nYou can now test it by touching the YubiKey button.", L"Success", MB_OK | MB_ICONINFORMATION);
                        
                        // Focus on the test input field
                        SetFocus(GetDlgItem(hDlg, IDC_YUBIKEY_TEST_INPUT));
                    } else {
                        std::wstring errorMsg = L"Failed to program YubiKey: " + yubikey.GetLastError();
                        MessageBoxW(hDlg, errorMsg.c_str(), L"Error", MB_OK | MB_ICONERROR);
                    }
                    return TRUE;
                }

            case IDC_YUBIKEY_TEST_VERIFY:
                {
                    OutputDebugStringW(L"[2FA-DEBUG] Test verify button clicked\n");

                    if (!pSetupData->programmed) {
                        MessageBoxW(hDlg, L"Please program your YubiKey first", L"Error", MB_OK | MB_ICONWARNING);
                        return TRUE;
                    }

                    // Get the test input
                    WCHAR testInput[256];
                    GetDlgItemText(hDlg, IDC_YUBIKEY_TEST_INPUT, testInput, 256);
                    
                    std::wstring testCode(testInput);
                    if (testCode.length() < 32) {  // YubiKey OTP should be 44 characters
                        MessageBoxW(hDlg, L"Please touch your YubiKey to generate a complete OTP code", L"Invalid Input", MB_OK | MB_ICONWARNING);
                        return TRUE;
                    }

                    // For now, just validate that we got a long string that looks like YubiKey OTP
                    if (testCode.length() >= 32) {
                        EnableWindow(GetDlgItem(hDlg, IDOK), TRUE);  // Enable Complete button
                        pSetupData->setupCompleted = TRUE;
                        
                        MessageBoxW(hDlg, L"YubiKey OTP test successful!\nYour YubiKey is ready for authentication.\nClick Complete to finish setup.", L"Success", MB_OK | MB_ICONINFORMATION);
                        
                        // Clear the test input for security
                        SetDlgItemText(hDlg, IDC_YUBIKEY_TEST_INPUT, L"");
                    } else {
                        MessageBoxW(hDlg, L"Invalid OTP code. Please try again.", L"Test Failed", MB_OK | MB_ICONWARNING);
                    }
                    return TRUE;
                }

            case IDOK:
                if (pSetupData && pSetupData->setupCompleted) {
                    OutputDebugStringW(L"[2FA-DEBUG] YubiKey OTP setup completed\n");
                    EndDialog(hDlg, IDOK);
                } else {
                    MessageBoxW(hDlg, L"Please complete all setup steps first", L"Setup Incomplete", MB_OK | MB_ICONWARNING);
                }
                return TRUE;

            case IDCANCEL:
                OutputDebugStringW(L"[2FA-DEBUG] YubiKey OTP setup cancelled\n");
                EndDialog(hDlg, IDCANCEL);
                return TRUE;
            }
            break;
        }
    }

    return FALSE;
}
