//
// CredentialUIManager.cpp - Handles UI operations for credential provider
//

#include "CredentialUIManager.h"
#include "ApplicationLogger.h"
#include "resource.h"
#include "dll.h"
#include <commctrl.h>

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
    
    HINSTANCE hInstance = GetModuleHandle(NULL);
    if (!hInstance) {
        hInstance = g_hinst;
    }

    // Check if dialog resource exists
    HRSRC hRes = FindResource(hInstance, MAKEINTRESOURCE(IDD_2FA_SETUP_DIALOG), RT_DIALOG);
    if (!hRes) {
        DWORD error = GetLastError();
        std::wstring errMsg = L"[2FA-DEBUG] *** ERROR: Dialog resource not found! Error: " + std::to_wstring(error) + L" ***\n";
        OutputDebugStringW(errMsg.c_str());

        // Fallback to simple MessageBox for now
        OutputDebugStringW(L"[2FA-DEBUG] Falling back to MessageBox\n");
        int mbResult = MessageBox(NULL,
            L"Two-Factor Authentication (2FA) is required for your account.\n\n"
            L"You'll need to set up 2FA using an authenticator app after logging in.\n"
            L"This is a one-time setup process.\n\n"
            L"Click OK to continue with setup, or Cancel to skip for now.",
            L"2FA Setup Required",
            MB_OKCANCEL | MB_ICONINFORMATION);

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
            MB_OKCANCEL | MB_ICONINFORMATION | MB_SYSTEMMODAL);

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
        // Here you would show the QR code registration dialog for TOTP
        return TRUE;

    case IDC_HOTP_SETUP_BUTTON:
        OutputDebugStringW(L"[2FA-DEBUG] User chose HOTP setup - proceeding to QR code dialog\n");
        // Here you would show the QR code registration dialog for HOTP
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
    UNREFERENCED_PARAMETER(lParam);
    static int dialogResult = IDCANCEL;
    static bool isTotpSelected = true; // Default to TOTP
    static bool isInSetupMode = false; // Track if we're in setup content mode
    static DialogData setupData;
    
    // Log all dialog messages for debugging
    std::wstring msgDebug = L"[2FA-DEBUG] Dialog procedure called - Message: " + std::to_wstring(message) + L"\n";
    OutputDebugStringW(msgDebug.c_str());
    
    switch (message)
    {
    case WM_INITDIALOG:
        {
            OutputDebugStringW(L"[2FA-DEBUG] WM_INITDIALOG received\n");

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
                OutputDebugStringW(L"[2FA-DEBUG] TOTP Setup button clicked\n");
                isTotpSelected = true;
                isInSetupMode = true;
                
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

                // Setup dialog data for TOTP
                setupData.secret = L"JBSWY3DPEHPK3PXP"; // Demo secret
                setupData.username = L"testuser";
                setupData.isHOTP = false;

                // Update dialog content for TOTP
                SetDlgItemText(hDlg, IDC_OTP_TITLE, L"TOTP Setup");
                SetDlgItemText(hDlg, IDC_OTP_INSTRUCTIONS, L"1. Install Google Authenticator, Authy, or similar TOTP app\n2. Add account manually using the secret below\n3. Enter the 6-digit code from your app");
                SetDlgItemText(hDlg, IDC_OTP_SECRET_TEXT, setupData.secret.c_str());

                SetFocus(GetDlgItem(hDlg, IDC_OTP_CODE_INPUT));
            }
            break;

        case IDC_HOTP_SETUP_BUTTON:
            if (HIWORD(wParam) == BN_CLICKED)
            {
                OutputDebugStringW(L"[2FA-DEBUG] HOTP Setup button clicked\n");
                isTotpSelected = false;
                isInSetupMode = true;
                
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

                // Setup dialog data for HOTP
                setupData.secret = L"JBSWY3DPEHPK3PXP"; // Demo secret
                setupData.username = L"testuser";
                setupData.isHOTP = true;

                // Update dialog content for HOTP
                SetDlgItemText(hDlg, IDC_OTP_TITLE, L"HOTP Setup");
                SetDlgItemText(hDlg, IDC_OTP_INSTRUCTIONS, L"1. Install an authenticator app that supports HOTP\n2. Add account manually using the secret below\n3. Enter the 6-digit code from your app");
                SetDlgItemText(hDlg, IDC_OTP_SECRET_TEXT, setupData.secret.c_str());

                SetFocus(GetDlgItem(hDlg, IDC_OTP_CODE_INPUT));
            }
            break;

        case IDC_BACK_BUTTON:
            if (HIWORD(wParam) == BN_CLICKED)
            {
                OutputDebugStringW(L"[2FA-DEBUG] Back button clicked\n");
                isInSetupMode = false;
                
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
                
                // Set focus back to preferred button
                SetFocus(GetDlgItem(hDlg, isTotpSelected ? IDC_TOTP_SETUP_BUTTON : IDC_HOTP_SETUP_BUTTON));
            }
            break;

        case IDC_OTP_VERIFY_BUTTON:
            if (HIWORD(wParam) == BN_CLICKED)
            {
                WCHAR szCode[32];
                GetDlgItemText(hDlg, IDC_OTP_CODE_INPUT, szCode, ARRAYSIZE(szCode));
                
                if (wcslen(szCode) == 6) {
                    // Simulate verification (in real implementation, verify against server)
                    OutputDebugStringW(L"[2FA-DEBUG] Code entered for verification\n");
                    MessageBox(hDlg, isTotpSelected ? L"TOTP setup completed successfully!" : L"HOTP setup completed successfully!", 
                              L"Setup Complete", MB_OK | MB_ICONINFORMATION);
                    
                    dialogResult = isTotpSelected ? IDC_TOTP_SETUP_BUTTON : IDC_HOTP_SETUP_BUTTON;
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
                dialogResult = IDCANCEL;
            }
            EndDialog(hDlg, dialogResult);
            break;

        case IDOK:
            OutputDebugStringW(L"[2FA-DEBUG] IDOK received\n");
            dialogResult = IDOK;
            EndDialog(hDlg, dialogResult);
            break;

        case IDCANCEL:
            OutputDebugStringW(L"[2FA-DEBUG] IDCANCEL received\n");
            dialogResult = IDCANCEL;
            EndDialog(hDlg, dialogResult);
            break;
        }
        break;

    case WM_CLOSE:
        OutputDebugStringW(L"[2FA-DEBUG] WM_CLOSE received\n");
        dialogResult = IDCANCEL;
        EndDialog(hDlg, dialogResult);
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
            pDialogData->hQRBitmap = NetworkService::GetInstance().CreateQRCodeBitmap(pDialogData->response->qr_code_data);
            if (pDialogData->hQRBitmap) {
                HWND hQRImage = GetDlgItem(hDlg, IDC_QR_CODE_IMAGE);
                SendMessage(hQRImage, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)pDialogData->hQRBitmap);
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
                GetDlgItemTextW(hDlg, IDC_OTP_CODE_INPUT, szCode, ARRAYSIZE(szCode));
                
                if (wcslen(szCode) != 6) {
                    MessageBoxW(hDlg, L"Please enter a 6-digit code.", L"Invalid Code", MB_OK | MB_ICONWARNING);
                    return TRUE;
                }

                // Verify TOTP code with server
                TOTPVerificationRequest verifyRequest;
                verifyRequest.username = pDialogData->username;
                verifyRequest.domain = pDialogData->domain;
                verifyRequest.otp_code = szCode;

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