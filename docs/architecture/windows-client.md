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
| `AccountIdentity.h` | Which account is signing in (shared with RegisterUI) |

Sign-in steps, on each submit (`Connect`, then `GetSerialization`):

1. Check the password with Windows (see [Password check](#password-check)).
   Refused → show Windows' message and ask for the password again. Nothing
   below happens without the right password.
2. `POST /client/users/status`: locked? needs enrollment? primary factor? seamless YubiKey? offline allowed?
3. Locked, or enrollment required but not allowed → refuse with a message.
4. No factor yet → let the sign-in continue; RegisterUI enrolls before the desktop.
5. YubiKey OATH primary → read the code from the key and verify without showing a field.
6. Otherwise show the code field; verify with `POST /client/auth/verify`.
7. Server unreachable → check the code against the offline secret, if any.
8. Hand the credential to Windows. If Windows refuses the sign-in
   (`ReportResult`), the tile goes back to step 1.

The user status is also fetched when a tile is selected, because `Connect`
needs the YubiKey touch policy. Nothing of it is shown or acted on before
step 1 has passed.

### Password check

Before anything of the second factor, the credential provider asks Windows
whether the password is right: one interactive logon with LSA
(`LsaLogonUser`, logon type *Interactive*, `LogonPackedCredential` in
`helpers.cpp`), after which the token is closed again. Without the password
nobody reaches the code prompt, so knowing a user name is not enough to lock
an account's second factor with wrong codes.

- **The request** is the packed password logon (`KERB_INTERACTIVE_LOGON`
  with domain, user name and password) that the tile returns for local users
  and *Other user* sign-ins. LSA resolves the name and decrypts a
  `CredProtect`-ed password from a Remote Desktop client as it does at the
  sign-in. Listed users that are not local accounts are checked with the
  `DOMAIN\name` on their tile (`CORP\name`, `MicrosoftAccount\email`,
  `AzureAD\...`).
- **Interactive, not network logon** (`LOGON32_LOGON_NETWORK`). A network
  logon has no cached credentials, so domain users could not sign in without
  a domain controller in reach, and it is refused to accounts under *Deny
  access to this computer from the network* (local accounts, with the
  Microsoft security baselines).
- **Account lockout:** a wrong password is one failed logon per submit, as on
  the Windows password tile. Winlogon gets the credential only after the
  check passed, and the check never retries with another logon type or name.
  With the right password the Security log shows two logons (event 4624):
  the check and the sign-in.
- **The password is right, but Windows will object:** *password expired*,
  *password must be changed* and *logon type not granted* (no *Allow log on
  locally*, which a Remote Desktop sign-in does not need) come only after the
  password matched. The sign-in continues to the second factor, and Windows
  answers afterwards as without DoubleCheck, for example with its
  change-password screen.
- **Everything else stops the sign-in** with Windows' message: wrong password
  or user name, account locked out or disabled, no domain controller and no
  cached credentials.

`Connect` runs the check first, with a status message, so that a YubiKey
touch is only asked for with the right password. `GetSerialization` uses that
result, or checks itself if LogonUI did not call `Connect`: one submit is one
logon attempt.

The tile returns to the password step (password and code cleared, password
field shown) when Windows refuses the password, when Windows refuses the
sign-in after the second factor (`ReportResult`), and when the tile is
deselected. A Remote Desktop tile whose password was refused shows its
password field from then on.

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

*Other user* and Remote Desktop tiles have a name but no SID from LogonUI. The
credential provider looks the SID up from the name, so the server sees the
same account as from the user's own tile. If the name cannot be resolved (for
example a domain account without a domain controller in reach), it sends the
name alone, which the server treats as a domain account.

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

Check the password step (see [Password check](#password-check)) with a local
account, a domain account, and a Microsoft or Entra ID account if you use
them:

- A wrong password shows Windows' message, no code prompt and no YubiKey
  touch prompt, and counts once towards the account lockout threshold.
- The right password leads to the code prompt, also for a domain account
  without a domain controller in reach (cached credentials).
- An expired password, or *User must change password at next logon*, leads to
  the code prompt and then to Windows' change-password screen. Afterwards the
  tile asks for the password again.
- A wrong password that gets past the check anyway (change it on another
  machine between the two steps) is refused by Windows, and the tile is back
  at the password field.
- RDP with Network Level Authentication still asks only for the code. A user
  who may sign in through Remote Desktop but not locally gets in.
- Selecting another tile and coming back starts with the password again.
