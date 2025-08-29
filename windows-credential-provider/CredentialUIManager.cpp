//
// CredentialUIManager.cpp - Handles UI operations for credential provider
//

#include "CredentialUIManager.h"
#include "ApplicationLogger.h"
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
        hInstance = GetModuleHandle(L"SampleV2CredentialProvider.dll");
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

    case IDC_HOTP_SETUP_BUTTON:
        OutputDebugStringW(L"[2FA-DEBUG] User chose HOTP setup - proceeding to QR code dialog\n");
        // Here you would show the QR code registration dialog for HOTP
        return TRUE;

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

        case IDC_HOTP_SETUP_BUTTON:
            if (HIWORD(wParam) == BN_CLICKED)
            {
                OutputDebugStringW(L"[2FA-DEBUG] HOTP Setup button clicked\n");
                
                // Update dialog state
                SetProp(hDlg, PROP_TOTP_SELECTED, (HANDLE)FALSE);
                SetProp(hDlg, PROP_SETUP_MODE, (HANDLE)TRUE);
                SetProp(hDlg, PROP_SECRET, (HANDLE)L"JBSWY3DPEHPK3PXP"); // Demo secret
                
                // Hide initial buttons and show setup content
                ShowWindow(GetDlgItem(hDlg, IDC_SETUP_INSTRUCTIONS), SW_HIDE);
                ShowWindow(GetDlgItem(hDlg, IDC_TOTP_SETUP_BUTTON), SW_HIDE);
                ShowWindow(GetDlgItem(hDlg, IDC_HOTP_SETUP_BUTTON), SW_HIDE);

                // Show setup content
                ShowWindow(GetDlgItem(hDlg, IDC_SETUP_CONTENT_GROUP), SW_SHOW);
                ShowWindow(GetDlgItem(hDlg, IDC_OTP_TITLE), SW_SHOW);
                ShowWindow(GetDlgItem(hDlg, IDC_OTP_INSTRUCTIONS), SW_SHOW);
                ShowWindow(GetDlgItem(hDlg, IDC_SECRET_LABEL), SW_SHOW);
                ShowWindow(GetDlgItem(hDlg, IDC_OTP_SECRET_TEXT), SW_SHOW);
                ShowWindow(GetDlgItem(hDlg, IDC_CODE_LABEL), SW_SHOW);
                ShowWindow(GetDlgItem(hDlg, IDC_OTP_CODE_INPUT), SW_SHOW);
                ShowWindow(GetDlgItem(hDlg, IDC_OTP_VERIFY_BUTTON), SW_SHOW);
                ShowWindow(GetDlgItem(hDlg, IDC_BACK_BUTTON), SW_SHOW);

                // Update dialog content for HOTP
                SetDlgItemText(hDlg, IDC_OTP_TITLE, L"HOTP Setup");
                SetDlgItemText(hDlg, IDC_OTP_INSTRUCTIONS, L"1. Install an authenticator app that supports HOTP\n2. Add account manually using the secret below\n3. Enter the 6-digit code from your app");
                SetDlgItemText(hDlg, IDC_OTP_SECRET_TEXT, L"JBSWY3DPEHPK3PXP");

                SetFocus(GetDlgItem(hDlg, IDC_OTP_CODE_INPUT));
            }
            break;

        case IDC_BACK_BUTTON:
            if (HIWORD(wParam) == BN_CLICKED)
            {
                OutputDebugStringW(L"[2FA-DEBUG] Back button clicked\n");
                
                // Update dialog state
                SetProp(hDlg, PROP_SETUP_MODE, (HANDLE)FALSE);
                
                // Hide setup content
                ShowWindow(GetDlgItem(hDlg, IDC_SETUP_CONTENT_GROUP), SW_HIDE);
                ShowWindow(GetDlgItem(hDlg, IDC_OTP_TITLE), SW_HIDE);
                ShowWindow(GetDlgItem(hDlg, IDC_OTP_INSTRUCTIONS), SW_HIDE);
                ShowWindow(GetDlgItem(hDlg, IDC_SECRET_LABEL), SW_HIDE);
                ShowWindow(GetDlgItem(hDlg, IDC_OTP_SECRET_TEXT), SW_HIDE);
                ShowWindow(GetDlgItem(hDlg, IDC_CODE_LABEL), SW_HIDE);
                ShowWindow(GetDlgItem(hDlg, IDC_OTP_CODE_INPUT), SW_HIDE);
                ShowWindow(GetDlgItem(hDlg, IDC_OTP_VERIFY_BUTTON), SW_HIDE);
                ShowWindow(GetDlgItem(hDlg, IDC_BACK_BUTTON), SW_HIDE);

                // Show initial buttons
                ShowWindow(GetDlgItem(hDlg, IDC_SETUP_INSTRUCTIONS), SW_SHOW);
                ShowWindow(GetDlgItem(hDlg, IDC_TOTP_SETUP_BUTTON), SW_SHOW);
                ShowWindow(GetDlgItem(hDlg, IDC_HOTP_SETUP_BUTTON), SW_SHOW);

                // Clear input field
                SetDlgItemText(hDlg, IDC_OTP_CODE_INPUT, L"");
                
                // Get current state and set focus back to preferred button
                BOOL isTotpSelected = (BOOL)(uintptr_t)GetProp(hDlg, PROP_TOTP_SELECTED);
                SetFocus(GetDlgItem(hDlg, isTotpSelected ? IDC_TOTP_SETUP_BUTTON : IDC_HOTP_SETUP_BUTTON));
            }
            break;

        case IDC_OTP_VERIFY_BUTTON:
            if (HIWORD(wParam) == BN_CLICKED)
            {
                WCHAR szCode[32];
                GetDlgItemText(hDlg, IDC_OTP_CODE_INPUT, szCode, ARRAYSIZE(szCode));
                
                if (wcslen(szCode) == 6) {
                    // Get current state
                    BOOL isTotpSelected = (BOOL)(uintptr_t)GetProp(hDlg, PROP_TOTP_SELECTED);
                    
                    // Simulate verification (in real implementation, verify against server)
                    OutputDebugStringW(L"[2FA-DEBUG] Code entered for verification\n");
                    MessageBox(hDlg, isTotpSelected ? L"TOTP setup completed successfully!" : L"HOTP setup completed successfully!", 
                              L"Setup Complete", MB_OK | MB_ICONINFORMATION);
                    
                    int dialogResult = isTotpSelected ? IDC_TOTP_SETUP_BUTTON : IDC_HOTP_SETUP_BUTTON;
                    SetProp(hDlg, PROP_DIALOG_RESULT, (HANDLE)dialogResult);
                    EndDialog(hDlg, dialogResult);
                } else {
                    MessageBox(hDlg, L"Please enter a valid 6-digit code.", L"Invalid Code", MB_OK | MB_ICONWARNING);
                }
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
        hInstance = GetModuleHandle(L"SampleV2CredentialProvider.dll");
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