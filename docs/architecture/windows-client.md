# Windows client internals

## Components

| Component | Runs as | Source |
|---|---|---|
| Credential provider and filter (`CredentialProvider.dll`) | LogonUI, SYSTEM | `windows-credential-provider/` |
| RegisterUI (`RegisterUI.exe`) | The signed-in user, instead of `userinit.exe` | `RegisterUI/` |

### Credential provider

A V2 credential provider (`ICredentialProvider` / `ICredentialProviderCredential2`),
CLSID `{5fd3d285-0dd9-4362-8855-e0abaacd4af6}`.

| File | Role |
|---|---|
| `CustomProvider.cpp` | Enumerates tiles; on first use registers the machine (`/client/register`) |
| `CustomCredential.cpp` | The sign-in steps: password → user status → code or YubiKey → serialization |
| `CustomFilter.cpp` | Credential provider filter: hides the other sign-in options, redirects Remote Desktop credentials |
| `NetworkService.cpp` | WinHTTP client for the client API |
| `LocalSecretManager.cpp` | Offline secrets: TPM sealing, DPAPI fallback, expiry, replay protection |
| `TOTPGenerator.cpp` | RFC 6238 codes for offline checks |
| `YubiKeyOATH.cpp`, `YubiKeyOTP.cpp` | PC/SC access to YubiKey OATH and OTP slots |
| `ConfigService.cpp` | Settings in `HKLM\SOFTWARE\DoubleCheck\2FA` |

Sign-in steps in `GetSerialization`:

1. Check the password with Windows.
2. `POST /client/users/status`: locked? needs enrollment? primary factor? seamless YubiKey? offline allowed?
3. Locked, or enrollment required but not allowed → refuse with a message.
4. No factor yet → let the sign-in continue; RegisterUI enrolls before the desktop.
5. YubiKey OATH primary → read the code from the key and verify without showing a field.
6. Otherwise show the code field; verify with `POST /client/auth/verify`.
7. Server unreachable → check the code against the offline secret, if any.

Tiles:

- One tile per user that LogonUI lists.
- An **Other user** tile (user name + password) where Windows shows one:
  domain-joined machines, *Interactive logon: Don't display last signed-in*,
  or when LogonUI lists nobody. It accepts `DOMAIN\user`, `user@domain`,
  `.\user` or `COMPUTER\user` for local accounts, and a bare name for the
  machine's domain (the local machine in a workgroup).
- A prefilled **Other user** tile for a Remote Desktop credential (see below),
  selected and submitted automatically so that only the code is asked for.

`CPUS_CHANGE_PASSWORD` and `CPUS_CREDUI` are not supported (`E_NOTIMPL`);
Windows' own providers handle them.

### Credential provider filter

`ICredentialProviderFilter`, CLSID `{ee577068-fb7d-4be2-9f2e-2153b13f415c}`,
in the same DLL, registered under
`HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\Credential Provider Filters`.

Without it the Windows password provider (`{60b78e88-ead8-445c-9cfd-0b87f74ea6cd}`)
stays on the sign-in screen under *Sign-in options*, and signs in with the
password alone. The same goes for every other credential provider.

**`Filter`** runs for every sign-in screen. For `CPUS_LOGON` and
`CPUS_UNLOCK_WORKSTATION` it hides every provider except DoubleCheck and those
in `AllowedProviders` (default: smart card and FIDO2 providers). It changes
nothing when:

| Condition | Why |
|---|---|
| Any other scenario (`CPUS_CHANGE_PASSWORD`, `CPUS_CREDUI`, `CPUS_PLAP`) | DoubleCheck does not handle them; changing an expired password must keep working |
| The DoubleCheck provider is not in the list, or another filter hid it | Hiding the rest would leave no way to sign in |
| Safe Mode and `SafeModeBreakGlass` ≠ 0 | Break-glass |
| `TwoFAEnabled` = 0 | DoubleCheck is off |
| Remote Desktop session and `TwoFARequireForRdp` = 0 | No second factor over RDP |
| `HideOtherProviders` = 0 | Exemption for this machine |

It only ever clears entries of `rgbAllow`, so providers hidden by other
filters stay hidden.

**`UpdateRemoteCredential`** receives the credential a Remote Desktop client
sent with Network Level Authentication. Windows' password provider would sign
in with it immediately. When the filter is active for Remote Desktop, a
password credential (`KERB_INTERACTIVE_UNLOCK_LOGON`) is readdressed to
DoubleCheck. The provider then takes it in `SetSerialization` and shows the
prefilled tile, which goes straight to the second factor. Other credential
types, and credentials for a provider in `AllowedProviders`, are left alone.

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
| `TwoFAEnabled`, `TwoFARequireForRdp` | MSI | Local switches; the filter follows them too |
| `HideOtherProviders` | MSI (`HIDE_OTHER_PROVIDERS`) | 1: the filter hides the other sign-in options; 0: exemption |
| `AllowedProviders` | Administrator (REG_MULTI_SZ) | Provider CLSIDs that stay available; replaces the default list (smart card and FIDO2) |
| `SafeModeBreakGlass` | MSI (`SAFE_MODE_BREAK_GLASS`) | 1: the filter does nothing in Safe Mode |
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
provider can prevent all interactive sign-ins, and the filter hides the
built-in password provider you would otherwise fall back to. Keep a signed-in
administrator session (console or RDP) open while testing. From it you can set
`HideOtherProviders` to 0 or delete the filter's key under
`Credential Provider Filters` to get the password tile back. View debug output
with DebugView (`[2FA-DEBUG]` prefix).

For a development machine, `register.reg` registers provider and filter
(DLL in `System32`) and `Unregister.reg` removes both.

Check with the filter on:

- Sign-in and unlock show only DoubleCheck (and smart card/FIDO2, if
  present); *Sign-in options* has no key icon.
- *Other user* accepts `DOMAIN\user`, `user@domain` and `.\user`.
- RDP with Network Level Authentication asks only for the code; with
  `TwoFARequireForRdp` = 0 it signs in as before.
- An expired password can still be changed (`CPUS_CHANGE_PASSWORD`).
- Safe Mode shows the password tile (`SafeModeBreakGlass` = 1) or not (0).
