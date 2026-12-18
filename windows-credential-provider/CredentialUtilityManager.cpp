//
// CredentialUtilityManager.cpp - Handles utility operations for credential provider
//

#include "CredentialUtilityManager.h"
#include "ApplicationLogger.h"
#include "ConfigService.h"
#include "NetworkService.h"
#include <random>
#include <sstream>
#include <iomanip>
#include <winternl.h>

CredentialUtilityManager& CredentialUtilityManager::GetInstance()
{
    static CredentialUtilityManager instance;
    return instance;
}

void CredentialUtilityManager::ExtractUsernameAndDomain(const std::wstring& qualifiedUsername, std::wstring& username, std::wstring& domain)
{
    size_t pos = qualifiedUsername.find(L'\\');
    if (pos != std::wstring::npos) {
        domain = qualifiedUsername.substr(0, pos);
        username = qualifiedUsername.substr(pos + 1);
    }
    else {
        username = qualifiedUsername;
        domain = L"";
    }
}

// Generate TOTP secret (demo implementation)
std::wstring CredentialUtilityManager::GenerateTOTPSecret()
{
    // Generate a random base32-encoded secret (160 bits = 20 bytes)
    const std::wstring base32Chars = L"ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> dis(0, 31);
    
    std::wstring secret;
    for (int i = 0; i < 32; ++i) {
        secret += base32Chars[dis(gen)];
    }
    
    return secret;
}

// Generate QR Code data
std::wstring CredentialUtilityManager::GenerateQRCodeData(const std::wstring& secret, const std::wstring& username)
{
    // Generate QR code data string for TOTP
    // Format: otpauth://totp/Label?secret=SECRET&issuer=ISSUER
    std::wstring qrData = L"otpauth://totp/";
    qrData += L"DoubleCheck:";
    qrData += username;
    qrData += L"?secret=";
    qrData += secret;
    qrData += L"&issuer=DoubleCheck";
    qrData += L"&algorithm=SHA1";
    qrData += L"&digits=6";
    qrData += L"&period=30";
    
    return qrData;
}

bool CredentialUtilityManager::Initialize2FAConfig()
{
    OutputDebugStringW(L"[2FA-DEBUG] Initializing 2FA configuration\n");
    
    try {
        ConfigService& config = ConfigService::GetInstance();
        
        // Initialize and check configuration
        if (config.Initialize()) {
            OutputDebugStringW(L"[2FA-DEBUG] 2FA configuration loaded successfully\n");
        } else {
            OutputDebugStringW(L"[2FA-DEBUG] Warning: Failed to initialize config service\n");
        }
        
        OutputDebugStringW(L"[2FA-DEBUG] 2FA configuration initialized successfully\n");
        return true;
    }
    catch (...) {
        OutputDebugStringW(L"[2FA-DEBUG] Failed to initialize 2FA configuration\n");
        return false;
    }
}

bool CredentialUtilityManager::Is2FARequiredForUser(const std::wstring& qualifiedUsername)
{
    if (qualifiedUsername.empty()) {
        return false;
    }
    
    ConfigService& config = ConfigService::GetInstance();
    return config.Is2FARequired(qualifiedUsername, L"");
}

void CredentialUtilityManager::LogAuthenticationAttempt(const std::wstring& username, bool success, const std::wstring& reason)
{
    try {
        std::wstring logMessage = L"Authentication attempt for user '" + username + L"' - " + 
                                 (success ? L"SUCCESS" : L"FAILED");
        if (!reason.empty()) {
            logMessage += L" (" + reason + L")";
        }
        
        ApplicationLogger::GetInstance().LogInfo(logMessage, L"CredentialUtilityManager");
        
        std::wstring debugMsg = L"[2FA-DEBUG] " + logMessage + L"\n";
        OutputDebugStringW(debugMsg.c_str());
    }
    catch (...) {
        OutputDebugStringW(L"[2FA-DEBUG] Failed to log authentication attempt\n");
    }
}

// Get Windows version information
std::wstring CredentialUtilityManager::GetWindowsVersion()
{
    RTL_OSVERSIONINFOW versionInfo = { 0 };
    versionInfo.dwOSVersionInfoSize = sizeof(RTL_OSVERSIONINFOW);
    
    // Use RtlGetVersion for accurate version info (GetVersion* APIs can be affected by compatibility settings)
    typedef LONG(WINAPI* RtlGetVersionPtr)(RTL_OSVERSIONINFOW*);
    HMODULE hMod = GetModuleHandleW(L"ntdll.dll");
    if (hMod)
    {
        RtlGetVersionPtr rtlGetVersion = (RtlGetVersionPtr)GetProcAddress(hMod, "RtlGetVersion");
        if (rtlGetVersion && rtlGetVersion(&versionInfo) == 0)
        {
            std::wstring versionString = L"Windows " + std::to_wstring(versionInfo.dwMajorVersion) + 
                                        L"." + std::to_wstring(versionInfo.dwMinorVersion) + 
                                        L" Build " + std::to_wstring(versionInfo.dwBuildNumber);
            
            // Add friendly names for common versions
            if (versionInfo.dwMajorVersion == 10)
            {
                if (versionInfo.dwBuildNumber >= 22000)
                {
                    versionString = L"Windows 11 (Build " + std::to_wstring(versionInfo.dwBuildNumber) + L")";
                }
                else
                {
                    versionString = L"Windows 10 (Build " + std::to_wstring(versionInfo.dwBuildNumber) + L")";
                }
            }
            
            OutputDebugStringW((L"[2FA-DEBUG] Detected OS version: " + versionString + L"\n").c_str());
            return versionString;
        }
    }
    
    // Fallback
    OutputDebugStringW(L"[2FA-DEBUG] Failed to detect OS version, using fallback\n");
    return L"Windows (Unknown Version)";
}