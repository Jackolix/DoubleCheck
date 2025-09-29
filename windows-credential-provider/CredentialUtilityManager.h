//
// CredentialUtilityManager.h - Handles utility operations for credential provider
//

#pragma once

#include <windows.h>
#include <string>

class CredentialUtilityManager
{
public:
    static CredentialUtilityManager& GetInstance();
    
    // Registry and user management
    bool IsUserRegisteredFor2FA(const std::wstring& qualifiedUsername);
    bool MarkUserAsRegistered(const std::wstring& qualifiedUsername);
    
    // TOTP/HOTP generation
    std::wstring GenerateTOTPSecret();
    std::wstring GenerateQRCodeData(const std::wstring& secret, const std::wstring& username);
    
    // Configuration
    bool Initialize2FAConfig();
    bool Is2FARequiredForUser(const std::wstring& qualifiedUsername);
    
    // Auto-registration
    bool TryAutoRegistration(const std::wstring& qualifiedUsername);
    
    // Logging helper
    void LogAuthenticationAttempt(const std::wstring& username, bool success, const std::wstring& reason = L"");

private:
    CredentialUtilityManager() = default;
    ~CredentialUtilityManager() = default;
    
    // Non-copyable
    CredentialUtilityManager(const CredentialUtilityManager&) = delete;
    CredentialUtilityManager& operator=(const CredentialUtilityManager&) = delete;
    
    // Helper methods
    void ExtractUsernameAndDomain(const std::wstring& qualifiedUsername, std::wstring& username, std::wstring& domain);
    std::wstring GetWindowsVersion();
};