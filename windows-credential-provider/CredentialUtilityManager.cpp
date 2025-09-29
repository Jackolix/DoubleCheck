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

// Check if user is registered for 2FA
bool CredentialUtilityManager::IsUserRegisteredFor2FA(const std::wstring& qualifiedUsername)
{
    OutputDebugStringW(L"[2FA-DEBUG] Checking if user is registered for 2FA\n");

    if (qualifiedUsername.empty()) {
        OutputDebugStringW(L"[2FA-DEBUG] No qualified username available\n");
        return false;
    }

    // Extract username for the check
    std::wstring username, domain;
    ExtractUsernameAndDomain(qualifiedUsername, username, domain);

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
bool CredentialUtilityManager::MarkUserAsRegistered(const std::wstring& qualifiedUsername)
{
    OutputDebugStringW(L"[2FA-DEBUG] Marking user as registered\n");

    if (qualifiedUsername.empty()) {
        OutputDebugStringW(L"[2FA-DEBUG] Cannot mark user as registered - no username\n");
        return false;
    }

    // Extract username
    std::wstring username, domain;
    ExtractUsernameAndDomain(qualifiedUsername, username, domain);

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
    qrData += L"YourCompany:";
    qrData += username;
    qrData += L"?secret=";
    qrData += secret;
    qrData += L"&issuer=YourCompany";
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

bool CredentialUtilityManager::TryAutoRegistration(const std::wstring& qualifiedUsername)
{
    OutputDebugStringW(L"[2FA-DEBUG] Attempting auto-registration\n");
    
    if (qualifiedUsername.empty()) {
        OutputDebugStringW(L"[2FA-DEBUG] Cannot auto-register - no username\n");
        return false;
    }
    
    try {
        std::wstring username, domain;
        ExtractUsernameAndDomain(qualifiedUsername, username, domain);
        
        ConfigService& config = ConfigService::GetInstance();
        
        // Check if client secret is available
        if (config.GetClientSecret().empty()) {
            OutputDebugStringW(L"[2FA-DEBUG] No client secret - attempting auto-registration\n");
            
            MachineRegistrationRequest request;
            request.hostname = NetworkService::GetInstance().GetHostname();
            request.os_version = GetWindowsVersion();
            request.ip_address = NetworkService::GetInstance().GetLocalIPAddress();
            request.credential_provider_version = L"1.0.0";
            request.machine_guid = config.GetMachineGUID();
            
            // Log the registration request details
            OutputDebugStringW(L"[2FA-DEBUG] Machine registration request details:\n");
            OutputDebugStringW((L"[2FA-DEBUG]   Hostname: " + request.hostname + L"\n").c_str());
            OutputDebugStringW((L"[2FA-DEBUG]   OS Version: " + request.os_version + L"\n").c_str());
            OutputDebugStringW((L"[2FA-DEBUG]   IP Address: " + request.ip_address + L"\n").c_str());
            OutputDebugStringW((L"[2FA-DEBUG]   Version: " + request.credential_provider_version + L"\n").c_str());
            OutputDebugStringW((L"[2FA-DEBUG]   GUID: " + request.machine_guid + L"\n").c_str());
            
            MachineRegistrationResponse response;
            if (NetworkService::GetInstance().RegisterMachine(request, response) && response.success) {
                OutputDebugStringW(L"[2FA-DEBUG] Auto-registration successful\n");
                
                if (config.SetClientSecret(response.client_secret)) {
                    // Generate and store TOTP secret for the user
                    std::wstring secret = GenerateTOTPSecret();
                    HKEY hKey;
                    std::wstring regPath = L"SOFTWARE\\YourCompany\\2FA\\Users\\" + username;
                    
                    LONG result = RegCreateKeyExW(HKEY_LOCAL_MACHINE, regPath.c_str(), 0, NULL,
                        REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL);
                    
                    if (result == ERROR_SUCCESS) {
                        RegSetValueExW(hKey, L"TempSecret", 0, REG_SZ,
                            (BYTE*)secret.c_str(), (DWORD)((secret.length() + 1) * sizeof(WCHAR)));
                        RegCloseKey(hKey);
                        return true;
                    }
                }
            }
            else {
                OutputDebugStringW(L"[2FA-DEBUG] Auto-registration failed\n");
            }
        }
        else {
            OutputDebugStringW(L"[2FA-DEBUG] Client already registered\n");
            return true;
        }
    }
    catch (...) {
        OutputDebugStringW(L"[2FA-DEBUG] Exception during auto-registration\n");
    }
    
    return false;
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