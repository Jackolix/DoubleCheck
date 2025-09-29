//
// CredentialUIManager.h - Handles UI operations for credential provider
//

#pragma once

#include <windows.h>
#include <string>
#include "NetworkService.h"
#include "YubiKeyOATH.h"

// Structure to pass data to dialog procedures
struct DialogData {
    std::wstring secret;
    std::wstring qrCodeData;
    std::wstring username;
    std::wstring otpCode;
    std::wstring setupToken;
    std::wstring methodID;
    HBITMAP hQRBitmap;
    bool isHOTP; // Flag to indicate HOTP vs TOTP
    
    DialogData() : hQRBitmap(nullptr), isHOTP(false) {}
    
    ~DialogData() {
        if (hQRBitmap) {
            DeleteObject(hQRBitmap);
        }
    }
};

class CredentialUIManager
{
public:
    static CredentialUIManager& GetInstance();
    
    // UI Methods
    BOOL ShowRegistrationWindow(HWND hwndParent, const std::wstring& username);
    BOOL ShowRegistrationFallback(HWND hwndParent, const std::wstring& username);
    BOOL ShowTOTPRegistration(HWND hwndParent, const std::wstring& username, const std::wstring& domain);
    BOOL ShowQRRegistrationDialog(HWND hwndParent, const std::wstring& username);
    BOOL ShowYubiKeyOptionsDialog(HWND hwndParent, const std::wstring& username, const std::wstring& domain);
    BOOL ShowYubiKeyOATHSetup(HWND hwndParent, const std::wstring& username, const std::wstring& domain);
    BOOL ShowYubiKeyOTPSetup(HWND hwndParent, const std::wstring& username, const std::wstring& domain);
    
    // Dialog procedures (static for use as callbacks)
    static INT_PTR CALLBACK Setup2FADialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);
    static INT_PTR CALLBACK OTPSetupDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);
    static INT_PTR CALLBACK QRRegistrationDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);
    
    // YubiKey OATH dialog procedures
    static INT_PTR CALLBACK YubiKeySetupDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);
    static INT_PTR CALLBACK YubiKeyVerifyDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);
    
    // YubiKey options dialog procedure
    static INT_PTR CALLBACK YubiKeyOptionsDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);
    
    // YubiKey OTP dialog procedure (separate from OATH)
    static INT_PTR CALLBACK YubiKeyOTPSetupDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam);
    
    // Helper methods for simplified YubiKey setup
    static BOOL ProgramAndTestYubiKeyTOTP(HWND hDlg, const std::wstring& username, const std::wstring& domain, int slot, const std::wstring& deviceName);
    static BOOL ProgramAndTestYubiKeyOTP(HWND hDlg, const std::wstring& username, const std::wstring& domain, int slot, const std::wstring& deviceName);

private:
    CredentialUIManager() = default;
    ~CredentialUIManager() = default;
    
    // Non-copyable
    CredentialUIManager(const CredentialUIManager&) = delete;
    CredentialUIManager& operator=(const CredentialUIManager&) = delete;
};