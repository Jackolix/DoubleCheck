//
// CredentialUIManager.h - Handles UI operations for credential provider
//

#pragma once

#include <windows.h>
#include <string>
#include "NetworkService.h"

// Structure to pass data to dialog procedures
struct DialogData {
    std::wstring secret;
    std::wstring qrCodeData;
    std::wstring username;
    std::wstring otpCode;
    bool isHOTP; // Flag to indicate HOTP vs TOTP
};

class CredentialUIManager
{
public:
    static CredentialUIManager& GetInstance();
    
    // UI Methods
    BOOL ShowRegistrationWindow(HWND hwndParent, const std::wstring& username);
    BOOL ShowRegistrationFallback(HWND hwndParent, const std::wstring& username);
    BOOL ShowTOTPRegistration(HWND hwndParent, const std::wstring& username, const std::wstring& domain);
    
    // Dialog procedures (static for use as callbacks)
    static INT_PTR CALLBACK Setup2FADialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);
    static INT_PTR CALLBACK OTPSetupDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);
    static INT_PTR CALLBACK QRRegistrationDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);

private:
    CredentialUIManager() = default;
    ~CredentialUIManager() = default;
    
    // Non-copyable
    CredentialUIManager(const CredentialUIManager&) = delete;
    CredentialUIManager& operator=(const CredentialUIManager&) = delete;
};