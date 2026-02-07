# CustomCredential.cpp Architecture Documentation

This document provides comprehensive Mermaid diagrams documenting the architecture and authentication flow of the CustomCredential.cpp component in the Windows Credential Provider.

## Table of Contents
1. [Authentication Flow Diagram](#authentication-flow-diagram)
2. [Class Structure Diagram](#class-structure-diagram)
3. [Sequence Diagram](#sequence-diagram)

---

## Authentication Flow Diagram

This diagram shows the complete authentication flow including all decision points, from credential selection through login completion.

```mermaid
flowchart TD
    Start([User Selects Credential]) --> SetSelected[SetSelected: Pre-fetch User Status]
    SetSelected --> |Network Call| FetchStatus[NetworkService::CheckUserStatus]
    FetchStatus --> StoreFlow[Store _smartLoginFlow]

    StoreFlow --> GetSerialization[GetSerialization: Main Auth Flow]

    GetSerialization --> Check2FA{Is 2FA Required?}

    Check2FA -->|No| ValidatePwdOnly[ValidatePassword Only]
    ValidatePwdOnly --> |Success| SerializeCreds[Serialize Credentials for Windows]
    ValidatePwdOnly --> |Fail| ShowError1[Show Error & Retry]

    Check2FA -->|Yes| CheckPwdValidated{Password Already Validated?}

    CheckPwdValidated -->|No| ValidatePwd[ValidatePassword]
    ValidatePwd -->|Fail| ShowError2[Show Error & Retry]
    ValidatePwd -->|Success| CheckUserStatus[Check User 2FA Status]

    CheckUserStatus --> HasServerInfo{Server Info Available?}
    HasServerInfo -->|Yes| UseServerInfo[Use _smartLoginFlow]
    HasServerInfo -->|No| LocalCheck[Check Local Registry]

    UseServerInfo --> CheckEnforcement{Enforcement Mode Check}
    CheckEnforcement -->|all_users & !user_exists| DenyLogin[Deny Login]
    CheckEnforcement -->|OK| CheckLocalSecret{Local Secret Allowed?}

    CheckLocalSecret -->|Yes| DownloadSecret[Download TOTP Secret<br/>via LocalSecretManager]
    CheckLocalSecret -->|No| CheckRegistered
    DownloadSecret --> CheckRegistered

    LocalCheck --> CheckRegistered{User Registered?}

    CheckRegistered -->|No| SetPostLoginFlag[SetPostLogin2FARequired<br/>Mark as Registered]
    SetPostLoginFlag --> SerializeCreds

    CheckRegistered -->|Yes| SmartFlow{Smart Login Flow Type?}

    SmartFlow -->|seamless_auth=true| CheckTouch{Touch Policy?}
    CheckTouch -->|ALWAYS| UseConnectCode[Use OTP from Connect]
    CheckTouch -->|NEVER| GenCodeDirectly[Generate Code Directly]

    UseConnectCode --> SeamlessAuth[PerformSeamlessYubiKeyAuth]
    GenCodeDirectly --> SeamlessAuth

    SeamlessAuth --> NetworkValidate[NetworkService::SeamlessYubiKeyAuth]
    NetworkValidate -->|Success| SerializeCreds
    NetworkValidate -->|Fail| FallbackOTP[SwitchToSmartOtpStep]

    SmartFlow -->|show_otp_field=true| FallbackOTP
    SmartFlow -->|show_otp_field=false| SerializeCreds

    FallbackOTP --> WaitOTP[Wait for User OTP Input]

    CheckPwdValidated -->|Yes| OTPStep[Validate OTP Code]
    WaitOTP --> OTPStep

    OTPStep --> ValidateOTP[ValidateOtpCode]
    ValidateOTP --> TryNetwork{Network Available?}

    TryNetwork -->|Yes| NetworkOTP[NetworkService::ValidateOTP]
    NetworkOTP -->|Success| FetchOffline[Fetch Offline Codes]
    FetchOffline --> StoreOffline[OfflineCacheManager::CacheOfflineCodes]
    StoreOffline --> SerializeCreds

    NetworkOTP -->|Fail & Requires Registration| ShowRegDialog[Show Registration Dialog]
    NetworkOTP -->|Fail| TryOffline

    TryNetwork -->|No| TryOffline[Try Offline Cache]
    TryOffline --> CheckCache[OfflineCacheManager::ValidateOfflineCode]
    CheckCache -->|Valid| SerializeCreds
    CheckCache -->|Invalid| TryLocalSecret[Try Local Secret]

    TryLocalSecret --> LocalSecretCheck{Has Local Secret?}
    LocalSecretCheck -->|Yes| GenTOTP[TOTPGenerator::GenerateTOTP]
    GenTOTP -->|Valid| SerializeCreds
    GenTOTP -->|Invalid| ShowError3[Show Error & Retry]
    LocalSecretCheck -->|No| ShowError3

    SerializeCreds --> End([Login Successful])
    ShowError1 --> GetSerialization
    ShowError2 --> GetSerialization
    ShowError3 --> GetSerialization
    DenyLogin --> End2([Login Denied])

    %% Connect Method Flow
    ConnectStart([Connect Called]) --> CheckTouchPolicy{Touch Policy = ALWAYS?}
    CheckTouchPolicy -->|No| ConnectSkip[Return S_OK]
    CheckTouchPolicy -->|Yes| HasCode{Already Have Code?}
    HasCode -->|Yes| ConnectSuccess[Show Success Message]
    HasCode -->|No| ShowTouchPrompt[Show 'Touch YubiKey' Message]
    ShowTouchPrompt --> StartThread[Start YubiKeyOATHThread]
    StartThread --> PollThread{Thread Complete?}
    PollThread -->|No, Continue| CheckCancel{User Cancelled?}
    CheckCancel -->|Yes| AbortConnect[Return E_ABORT]
    CheckCancel -->|No| Sleep[Sleep 100ms]
    Sleep --> PollThread
    PollThread -->|Yes| StoreResult[Store OTP in _threadOtpCode]
    StoreResult --> ConnectSuccess

    %% Helper Methods
    style SetSelected fill:#e1f5ff
    style GetSerialization fill:#ffe1e1
    style SerializeCreds fill:#e1ffe1
    style ValidateOTP fill:#fff5e1
    style SeamlessAuth fill:#f5e1ff
    style ConnectStart fill:#e1f5ff
```

---

## Class Structure Diagram

This diagram shows the CustomCredential class structure and its relationships with external services and managers.

```mermaid
classDiagram
    class CustomCredential {
        -_cRef: LONG
        -_pCredProvCredentialEvents: ICredentialProviderCredentialEvents2*
        -_fPasswordValidated: BOOL
        -_fOtpStep: BOOL
        -_fRegistrationShown: BOOL
        -_fTotpSetupMode: BOOL
        -_smartLoginFlow: UserStatusResponse
        -_threadOtpCode: wstring
        -_threadSuccess: bool
        -_hYubiKeyThread: HANDLE
        -_csThreadData: CRITICAL_SECTION

        +Initialize() HRESULT
        +SetSelected() HRESULT
        +SetDeselected() HRESULT
        +GetSerialization() HRESULT
        +Connect() HRESULT
        +Disconnect() HRESULT

        +ValidatePassword() BOOL
        +ValidateOtpCode() BOOL
        +SwitchToOtpStep() HRESULT
        +SwitchToSmartOtpStep() HRESULT
        +PerformSeamlessYubiKeyAuth() HRESULT

        +InitiateTOTPSetup() HRESULT
        +CompleteTOTPSetup() HRESULT
        +CommandLinkClicked() HRESULT

        +GetFieldState() HRESULT
        +SetStringValue() HRESULT
        +GetStringValue() HRESULT
    }

    class NetworkService {
        +CheckUserStatus() bool
        +ValidateOTP() bool
        +SeamlessYubiKeyAuth() bool
        +FetchOfflineCache() bool
        +GetTOTPSecretForLocalStorage() bool
    }

    class OfflineCacheManager {
        +ValidateOfflineCode() bool
        +CacheOfflineCodes() bool
        +HasValidCache() bool
    }

    class LocalSecretManager {
        +StoreSecret() bool
        +RetrieveSecret() bool
        +HasSecret() bool
        +RemoveSecret() bool
    }

    class TOTPGenerator {
        +GenerateTOTP() string
        +ValidateTOTP() bool
    }

    class YubiKeyOATH {
        +Initialize() bool
        +Connect() bool
        +CalculateTOTP() string
        +CalculateHOTP() string
    }

    class CredentialUIManager {
        +ShowRegistrationFallback() BOOL
    }

    class CredentialUtilityManager {
        +IsUserRegisteredFor2FA() bool
        +MarkUserAsRegistered() void
        +LogAuthenticationAttempt() void
    }

    class ConfigService {
        +GetMachineGUID() wstring
        +Initialize2FAConfig() void
    }

    CustomCredential --> NetworkService : uses
    CustomCredential --> OfflineCacheManager : uses
    CustomCredential --> LocalSecretManager : uses
    CustomCredential --> TOTPGenerator : uses
    CustomCredential --> YubiKeyOATH : uses
    CustomCredential --> CredentialUIManager : uses
    CustomCredential --> CredentialUtilityManager : uses
    CustomCredential --> ConfigService : uses
```

---

## Sequence Diagram

This diagram shows the interaction between components during the authentication process.

```mermaid
sequenceDiagram
    participant User
    participant CustomCredential
    participant NetworkService
    participant YubiKey
    participant OfflineCache
    participant LocalSecret
    participant Windows

    User->>CustomCredential: SetSelected()
    CustomCredential->>NetworkService: CheckUserStatus()
    NetworkService-->>CustomCredential: UserStatusResponse

    User->>CustomCredential: Enter Password
    User->>CustomCredential: Click Submit

    CustomCredential->>CustomCredential: GetSerialization()
    CustomCredential->>CustomCredential: ValidatePassword()

    alt 2FA Not Required
        CustomCredential->>Windows: Serialize Credentials
        Windows-->>User: Login Success
    else 2FA Required
        alt User Not Registered
            CustomCredential->>CustomCredential: SetPostLogin2FARequired()
            CustomCredential->>Windows: Serialize Credentials
            Windows-->>User: Login Success (2FA Setup Pending)
        else User Registered - Seamless Auth
            alt Touch Policy = ALWAYS
                CustomCredential->>CustomCredential: Connect()
                CustomCredential->>YubiKey: Start YubiKeyOATHThread
                YubiKey-->>User: Show "Touch YubiKey" Prompt
                User->>YubiKey: Touch Device
                YubiKey-->>CustomCredential: OTP Code
            else Touch Policy = NEVER
                CustomCredential->>YubiKey: Generate Code Directly
                YubiKey-->>CustomCredential: OTP Code
            end

            CustomCredential->>NetworkService: SeamlessYubiKeyAuth(OTP)
            alt Network Success
                NetworkService-->>CustomCredential: Success
                CustomCredential->>Windows: Serialize Credentials
                Windows-->>User: Login Success
            else Network Fail
                CustomCredential->>CustomCredential: SwitchToSmartOtpStep()
                CustomCredential-->>User: Show OTP Field
            end
        else User Registered - Manual OTP
            CustomCredential->>CustomCredential: SwitchToSmartOtpStep()
            CustomCredential-->>User: Show OTP Field
            User->>CustomCredential: Enter OTP

            alt Network Available
                CustomCredential->>NetworkService: ValidateOTP()
                NetworkService-->>CustomCredential: Success
                CustomCredential->>NetworkService: FetchOfflineCache()
                NetworkService-->>CustomCredential: Offline Codes
                CustomCredential->>OfflineCache: CacheOfflineCodes()
            else Network Unavailable
                CustomCredential->>OfflineCache: ValidateOfflineCode()
                alt Cache Valid
                    OfflineCache-->>CustomCredential: Success
                else Cache Invalid
                    CustomCredential->>LocalSecret: RetrieveSecret()
                    LocalSecret-->>CustomCredential: TOTP Secret
                    CustomCredential->>CustomCredential: GenerateTOTP()
                    CustomCredential->>CustomCredential: Compare OTP
                end
            end

            alt OTP Valid
                CustomCredential->>Windows: Serialize Credentials
                Windows-->>User: Login Success
            else OTP Invalid
                CustomCredential-->>User: Show Error
            end
        end
    end
```

---

## Key Features

### 1. Smart Login Flow
The credential provider supports intelligent authentication based on server-provided configuration:
- **Seamless Authentication**: Automatic YubiKey authentication without user OTP input
- **Touch Policy Handling**: Differentiates between `ALWAYS` (requires touch) and `NEVER` (no touch required)
- **Adaptive UI**: Shows/hides OTP fields based on authentication method

### 2. Offline Mode Support
Multiple fallback mechanisms ensure authentication works without network connectivity:
- **Offline Cache**: Pre-fetched one-time codes stored locally
- **Local TOTP Secrets**: DPAPI-encrypted TOTP secrets for local code generation
- **Graceful Degradation**: Automatic fallback through authentication layers

### 3. Multi-Step Authentication
- **Password Validation**: First factor authentication
- **2FA Validation**: Second factor with multiple method support (TOTP, YubiKey OATH, YubiKey OTP)
- **State Management**: Tracks authentication progress across UI interactions

### 4. YubiKey Integration
- **Background Threading**: Non-blocking YubiKey operations via `YubiKeyOATHThread`
- **Touch Prompt**: User-friendly prompts during touch-required operations
- **TOTP/HOTP Support**: Dual support for both time-based and counter-based codes

### 5. Security Features
- **Credential Protection**: SecureZeroMemory for password cleanup
- **DPAPI Encryption**: Local secret storage using Windows Data Protection API
- **Thread Synchronization**: Critical sections for thread-safe operations
- **Policy Enforcement**: Organization-level control over local secret storage

### 6. Registration Handling
- **Post-Login Registration**: Deferred 2FA setup handled by RegisterUI application
- **Enforcement Modes**: Support for `all_users` vs selective enforcement
- **Automatic Secret Management**: Downloads and stores TOTP secrets when allowed by policy

---

## File Location
`windows-credential-provider/CustomCredential.cpp`

## Related Components
- `NetworkService.cpp` - Backend API communication
- `OfflineCacheManager.cpp` - Offline code management
- `LocalSecretManager.cpp` - TOTP secret storage (DPAPI)
- `TOTPGenerator.cpp` - Local TOTP code generation
- `YubiKeyOATH.cpp` - YubiKey OATH interface
- `CredentialUtilityManager.cpp` - Utility functions and logging
- `ConfigService.cpp` - Configuration management
