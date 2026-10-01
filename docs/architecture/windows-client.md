# Windows client internals

## Components

| Component | Runs as | Source |
|---|---|---|
| Credential provider (`CredentialProvider.dll`) | LogonUI, SYSTEM | `windows-credential-provider/` |
| RegisterUI (`RegisterUI.exe`) | The signed-in user, instead of `userinit.exe` | `RegisterUI/` |

### Credential provider

A V2 credential provider (`ICredentialProvider` / `ICredentialProviderCredential2`),
CLSID `{5fd3d285-0dd9-4362-8855-e0abaacd4af6}`.

| File | Role |
|---|---|
| `CustomProvider.cpp` | Enumerates tiles; on first use registers the machine (`/client/register`) |
| `CustomCredential.cpp` | The sign-in steps: password → user status → code or YubiKey → serialization |
| `NetworkService.cpp` | WinHTTP client for the client API |
| `LocalSecretManager.cpp` | Offline secrets: TPM sealing, DPAPI fallback, expiry, replay protection |
| `TOTPGenerator.cpp` | RFC 6238 codes for offline checks |
| `YubiKeyOATH.cpp`, `YubiKeyOTP.cpp` | PC/SC access to YubiKey OATH and OTP slots |
| `ConfigService.cpp` | Settings in `HKLM\SOFTWARE\DoubleCheck\2FA` |
| `AccountIdentity.h` | Which account is signing in (shared with RegisterUI) |

Sign-in steps in `GetSerialization`:

1. Check the password with Windows.
2. `POST /client/users/status`: locked? needs enrollment? primary factor? seamless YubiKey? offline allowed?
3. Locked, or enrollment required but not allowed → refuse with a message.
4. No factor yet → let the sign-in continue; RegisterUI enrolls before the desktop.
5. YubiKey OATH primary → read the code from the key and verify without showing a field.
6. Otherwise show the code field; verify with `POST /client/auth/verify`.
7. Server unreachable → check the code against the offline secret, if any.

### Which account is signing in

Every request about a user carries `username`, `domain`, `account_type` and
`sid`. The credential provider (from the tile's SID and qualified name) and
RegisterUI (from its process token) resolve them with the same code,
`AccountIdentity.h`, so both name the same user:

| SID | `account_type` | `username` / `domain` |
|---|---|---|
| In the machine's own account database | `local` | SAM name / computer name |
| `S-1-12-1-...` | `entra` | UPN split at the `@` (`jdoe` / `contoso.com`) |
| Anything else | `domain` | name / NetBIOS domain, as in `CORP\jdoe` |

The server keys local accounts by machine and SID; see
[ADR 0002](../adr/0002-account-identity-and-policy-scope.md). YubiKey OATH
credentials are named `username@domain`.

### RegisterUI

The installer sets `Winlogon\Userinit` to `RegisterUI.exe,`. RegisterUI runs
after every sign-in, asks the server whether the user needs to enroll, and if
so shows the enrollment screens (Dear ImGui on Direct3D 11): QR code for an
authenticator app, or programming a YubiKey (OATH credential or Yubico OTP
slot). Afterwards, and immediately when nothing is to do, it starts
`userinit.exe`, which starts the desktop.

The MSI restores the standard `Userinit` value on uninstall.

## Registry

`HKLM\SOFTWARE\DoubleCheck\2FA`:

| Value | Written by | Meaning |
|---|---|---|
| `ServerEndpoint` | MSI | API base URL |
| `EnrollmentToken` | MSI | Deleted after registration |
| `MachineGuid` | Client | Random ID of this installation |
| `MachineClientSecret` | Client | Machine credential `dcm_...` |
| `TwoFAEnabled`, `TwoFARequireForRdp` | MSI | Local switches |
| `LoggingLevel`, `LoggingLocalFile`, `LoggingSendToServer` | MSI | Logging |

`HKLM\SOFTWARE\DoubleCheck\2FA\OfflineSecrets` (SYSTEM and Administrators only):
one binary value per `domain\user` with the sealed secret, expiry and last used
time step.

## Building

Visual Studio 2022 with the *Desktop development with C++* workload:

```powershell
git submodule update --init   # Dear ImGui for RegisterUI
msbuild windows-credential-provider\CredentialProvider.sln /p:Configuration=Release /p:Platform=x64
msbuild RegisterUI\RegisterUI.sln /p:Configuration=Release /p:Platform=x64
dotnet tool install --global wix --version 6.0.2
wix build installer\Product-configurable.wxs -arch x64 -o DoubleCheck.msi
```

## Testing

Test credential providers in a virtual machine with a snapshot: a broken
provider can prevent all interactive sign-ins. Keep an RDP session or a second
administrator account that uses the built-in password provider, and view debug
output with DebugView (`[2FA-DEBUG]` prefix).
