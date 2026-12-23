# Windows client internals

## Components

| Component | Runs as | Source |
|---|---|---|
| Credential provider and filter (`CredentialProvider.dll`) | LogonUI, SYSTEM | `windows-credential-provider/` |
| Desktop launcher (`DoubleCheckLogon.exe`) | The signed-in user, instead of `userinit.exe` | `RegisterUI/Launcher/` |
| RegisterUI (`RegisterUI.exe`) | The signed-in user, started by the desktop launcher | `RegisterUI/` |

### Credential provider

A V2 credential provider (`ICredentialProvider` / `ICredentialProviderCredential2`),
CLSID `{5fd3d285-0dd9-4362-8855-e0abaacd4af6}`.

| File | Role |
|---|---|
| `CustomProvider.cpp` | Enumerates tiles; on first use registers the machine (`/client/register`) |
| `CustomCredential.cpp` | The sign-in steps: password → user status → code or YubiKey → serialization |
| `CodePrompt.cpp` | The [code window](#code-window): six boxes, the recovery code, the YubiKey steps |
| `CustomFilter.cpp` | Credential provider filter: hides the other sign-in options, redirects Remote Desktop credentials |
| `NetworkService.cpp` | WinHTTP client for the client API |
| `LocalSecretManager.cpp` | Offline secrets: TPM sealing, DPAPI fallback, expiry, replay protection |
| `RecoveryCode.cpp` | The machine's one-time recovery code: check, storage, what to report |
| `TOTPGenerator.cpp` | RFC 6238 codes for offline checks |
| `YubiKeyOATH.cpp`, `YubiKeyOTP.cpp` | PC/SC access to YubiKey OATH and OTP slots |
| `ConfigService.cpp` | Settings in `HKLM\SOFTWARE\DoubleCheck\2FA` |
| `AccountIdentity.h` | Which account is signing in, and whether LAPS manages it (shared with RegisterUI) |
| `SignInPlace.h` | Whether a session is at the computer or over Remote Desktop (shared with RegisterUI) |
| `SecondFactorSession.cpp` | When a sign-in or an unlock may skip the second factor; the account's policy and primary second factor as of the server's last answer |

Sign-in steps, on each submit (`Connect`, then `GetSerialization`):

1. Check the password with Windows (see [Password check](#password-check)).
   Refused → show Windows' message and ask for the password again. Nothing
   below happens without the right password.
2. `POST /client/users/status`, with the [place](#at-the-computer-or-over-remote-desktop):
   second factor needed here? locked? needs enrollment?
   primary factor? seamless YubiKey? offline allowed? unlock rule? technician's code?
3. Locked, or enrollment required but not allowed → refuse with a message.
4. No second factor needed (exempt, not enforced, not asked at this place,
   password-only local or LAPS account), or an unlock that the policy lets through (see
   [Unlocking](#unlocking)) → step 9.
5. No factor yet → let the sign-in continue; RegisterUI enrolls before the desktop.
6. YubiKey OATH primary → the [code window](#code-window) asks for the key if
   it is not connected (for up to two minutes), and for the touch if the key
   wants one, reads the code and verifies it. A key that gives no code and a
   code that the server refuses can be tried again, or the user types a code of
   another second factor. The sign-in never continues without an accepted code.
   The request is the `POST /client/auth/verify` of step 7, so the key's secret
   arrives for offline sign-in the same way.
7. Otherwise the code window shows the six boxes; verify with
   `POST /client/auth/verify`. The code field on the tile is there instead for a
   Yubico OTP, for a LAPS-managed account in *technician's code* mode (with the
   field for the technician's user name), and where there is no window.
   A [recovery code](#recovery-code) is checked on the machine instead, whether
   or not the server can be reached. The code field tells it apart by its form.
8. Server unreachable (no answer, or a 502, 503 or 504 of a proxy before it: one
   without `X-Server-Time`, see `IsServerAnswer`) → the LAPS-managed account continues with its password;
   everyone else needs a code that matches the offline secret, if any. The
   same holds when the server answers the status check with an error (a
   blocked machine, a rate limit, a server error): without the server's
   answer about the account, the sign-in never continues without a code, and
   a code the server rejects stays rejected. An account without a second
   factor cannot enroll then and is refused until the server answers. If the
   server's last answer named a time-based YubiKey as the account's primary
   factor and the machine holds an offline secret for the account, the client
   reads the key as in step 6 and checks the code against that secret.
   Otherwise it shows the code field.
9. Hand the credential to Windows. If Windows refuses the sign-in
   (`ReportResult`), the tile goes back to step 1.

The user status is also fetched when a tile is selected, because `Connect`
needs the YubiKey touch policy. Nothing of it is shown or acted on before
step 1 has passed. Each status request, answered or not, decides anew whether
the YubiKey is read for the server or for the offline secret
(`UpdateOfflineYubiKey`). If that changes between a touch in `Connect` and
`GetSerialization`, the code is dropped and the tile asks for the touch again.
With the code window, `Connect` leaves the key alone.

### Code window

A tile can only have the fields that Windows offers, and none of them is a row
of boxes. So `CodePrompt` puts a window of its own over the tile, in the place
of the password field: a layered window owned by LogonUI's (`OnCreatingWindow`),
drawn with GDI+ in the look of the sign-in screen.

- `GetSerialization` opens it after the password was accepted and returns
  `CPGSR_NO_CREDENTIAL_NOT_FINISHED`. LogonUI runs on; the window gets its
  messages on the same thread. Only reading the YubiKey has a thread of its own.
- The window calls back with what was typed or read, and the checks are the same
  ones as for the code field. It closes when one accepts.
- LogonUI has no call to submit a tile. `CustomProvider::SubmitCredential` calls
  `CredentialsChanged`, `GetCredentialCount` then names the tile as the default
  to sign in with, and `GetSerialization` finds the accepted code
  (`TakeAcceptedCode`). An accepted code counts once, for ten seconds, and only
  for the password and user name it was given for.
- Esc goes back one step and in the end to the password. Two minutes without
  input, another tile, or the end of the tile close the window, and the sign-in
  starts with the password again.

With Microsoft MFA the window asks the server once a second how the sign-in
stands (`AskMicrosoft`), on LogonUI's thread; the server waits for Microsoft, not
the client. When the answer has a QR code (`qr`), the window draws it in place of the boxes
and grows for it. An account whose only second factor is Microsoft's has no way without
the window, except a recovery code.

The code field is still there as the way without the window. It is used when the
window cannot be shown, with `CodeWindow` = 0 (see [Registry](#registry)), and
after a crash: while the window is open, `CodeWindowOpen` has a value for the
process. If a process ends and leaves its value there, the next LogonUI uses the
code field until it ends itself.

### Recovery code

The machine's code (see [Security](security.md#recovery-codes)) has its own
field in the code window, behind *Use a recovery code*. The code field takes it
too: `RecoveryCode::LooksLike` tells it apart by its form, 20 letters and
digits, which no other code has. `NetworkService::SyncRecoveryCode` sends
`POST /client/recovery-code` with the ID of the code the machine has and the
last use, if it was not reported yet. An answer with a `verifier` is a new code:
the client stores it and asks again, which confirms it. This happens when the
sign-in screen comes up and the server answers, after the first accepted code
if it could not then, and after a use with the server in reach.

### Clocks

A YubiKey has no clock: the client gives it the time for a time-based code,
and the server checks the code against its own clock. So the client uses the
server's time, which every API answer carries (`X-Server-Time`, see
`ServerClock.h`), in the credential provider and in RegisterUI. A PC whose
clock is off still enrolls a key and signs in with it.

The client sends its own time with every request (`X-Client-Time`). The
console shows machines that are more than 30 seconds off, and the client logs
a warning. Codes that the machine checks itself while the server cannot be
reached (offline sign-in, `LocalSecretManager`) use the PC's clock, so for the
typed code of an authenticator app the clock matters there. For a YubiKey it
does not: offline, the client gives the key the PC's time as well
(`ReadYubiKeyCode`), also when this LogonUI process learned the server's time
earlier, so the key and the check agree. The PC's clock, and not the server's
last known time, because the expiry and the last used time step of the offline
secret are kept in PC time across restarts.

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
in `AllowedProviders` (default: the FIDO2 provider; the smart card providers
are left out because a YubiKey is a smart card reader too, and Windows would
switch to its smart card tile when the key is connected). It changes nothing
when:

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

### LAPS-managed accounts

`AccountIdentity.h` marks a local account as LAPS-managed (`laps_managed` in
every request) when the machine's LAPS policy says so. It reads the policy
roots in the order Windows LAPS does and uses the first one that has any
value:

| Root under `HKLM\SOFTWARE` | Source |
|---|---|
| `Microsoft\Policies\LAPS` | Intune (CSP) |
| `Microsoft\Windows\CurrentVersion\Policies\LAPS` | Group Policy |
| `Microsoft\Windows\CurrentVersion\LAPS\Config` | Local configuration |
| `Policies\Microsoft Services\AdmPwd` | Legacy Microsoft LAPS |

With `BackupDirectory` 1 or 2 (legacy: `AdmPwdEnabled` 1) the managed account
is the one named in `AdministratorAccountName` (legacy: `AdminAccountName`),
or the built-in Administrator (RID 500) if no name is set. With
`AutomaticAccountManagementEnabled` it is the built-in Administrator
(`AutomaticAccountManagementTarget` 0) or the account named by
`AutomaticAccountManagementNameOrPrefix` (default `WLapsAdmin`; a prefix when
`AutomaticAccountManagementRandomizeName` is set).

The server decides what that account needs (**Settings → Local accounts**).
RegisterUI never shows enrollment for it.

### At the computer or over Remote Desktop

A policy has one rule for the computer and one for Remote Desktop.
`SignInPlace.h` (shared with RegisterUI) decides at every submit where the
session is shown:

| `WTSClientProtocolType` | `SM_REMOTESESSION` | Session on the machine's screen | Place |
|---|---|---|---|
| 0 | 0 | yes | at the computer |
| not 0 | any | any | Remote Desktop |
| anything else, or Windows does not say | | | unclear |

`SM_REMOTESESSION` alone is not enough: it can be 0 in a Remote Desktop session
with a virtual GPU. The client sends the place with `/client/users/status`, and
the answer is about that place. When the place is unclear it sends none, and the
second factor is needed if either place asks for it.

Programs that show the machine's own screen (a hypervisor's console, VNC,
TeamViewer) count as the computer. Windows does not tell them apart.

### Unlocking

The user status carries the account's rule for each place: `computer_sign_in`,
`computer_unlock_mode` (`always`, `after_minutes`, `never`) and
`computer_unlock_minutes`, and the same with `rdp_`. Servers up to 2.7.0 send
`unlock_mode`, `unlock_minutes` and `remote_desktop_mode` instead, which the
client turns into these rules. `SecondFactorSession.cpp` lets an unlock continue
after the password when all of this holds:

- the rule of the place does not ask at sign-in, or its mode is `never`, or
  `after_minutes` and the account's last second factor on this machine is at
  most that old (if the place is unclear, for both rules);
- LogonUI runs in a session of the account itself (found by its SID and the name of
  the session's user among the logons that LSA knows; `WTSQueryUserToken` needs
  a privilege that LogonUI does not have), and its last second factor is not
  older than five minutes before that session's logon: the session began with a
  second factor, or had one since.

A place that does not ask at all needs none of this: the server then answers
that no second factor is needed.

Otherwise it asks as at a sign-in. The usage scenario does not decide: since
Windows 10 the lock screen usually has `CPUS_LOGON`, like a sign-in. After a
start of Windows, LogonUI's session has no user yet, and on the lock screen it
has a different one than another account that signs in there: both are asked.

The time of each accepted second factor (online, seamless YubiKey or offline)
and the rules from the server's last answer are kept per SID under
`HKLM\SOFTWARE\DoubleCheck\2FA\Sessions`. While the server cannot be reached,
the kept rules decide, also about signing in. For accounts that have none on
this machine, `ServerAsksAtComputer` and `ServerAsksOverRdp` do: whether the
server asks any account at that place on this machine. The same key keeps the type and touch policy of the
account's primary second factor, for step 8 of the sign-in.

### RegisterUI

The installer sets `Winlogon\Userinit` to `DoubleCheckLogon.exe,`. Windows
shows no desktop unless that program starts `userinit.exe`, so it is small, has
no dependencies and does little: it runs `RegisterUI.exe --sign-in`, waits for
it, and starts the desktop.

| RegisterUI | Then |
|---|---|
| ends with `0x4442` (`Launch::kExitDesktop`) | desktop |
| ends with `0x4443` (`Launch::kExitSignedOut`): it signs the user out | no desktop |
| ends with any other exit code, a crash included | desktop, or sign-out if the setup is overdue |
| is missing or does not start | the same |
| has a window that does not respond for a minute, or no window for two minutes | it is ended, then the same |
| Safe Mode and `SafeModeBreakGlass` ≠ 0 | not started, desktop |

The setup is *overdue* when the server limits how long users may put it off and
the user's time is over (`can_skip_setup` is false in the user status).
RegisterUI runs as the user, so it cannot be the only one to know: otherwise
ending it, or unplugging the network after the password, would lead to the
desktop. The credential provider, which runs as SYSTEM and has just had the
server's answer, writes the time of that answer to `SetupRequiredAt` under
`Sessions\<SID>` (`SetupRequired.h`), where the user can read but not write. The
launcher and RegisterUI follow it when it is from at most five minutes before
the session's logon. Any other answer removes it, and so does a sign-in without
the server's answer: that one needs a code, for example a recovery code, and
must not end at a setup that needs the server.

If `userinit.exe` does not start, it tries `explorer.exe`. Starting the
desktop when RegisterUI fails does not skip a second factor: the credential
provider has asked for it before. It puts off an enrollment that is not overdue
yet, as *Continue to desktop* does; the next sign-in asks again.

RegisterUI runs after every sign-in, asks the server whether the user needs to enroll, and if
so shows the enrollment screens (Dear ImGui on Direct3D 11, filling the
primary display): QR code for an authenticator app, or programming a YubiKey
OATH credential, whichever of the two the account's policy allows. Afterwards,
and immediately when nothing is to do, it ends, and the launcher starts the
desktop.

Requests to the server and commands to the YubiKey run on their own threads
(`BackgroundTask.h`, `EnrollmentJobs.cpp`), so the screens keep drawing. The
window only appears when there is something to set up, or when the server
takes longer than 1.5 seconds to say so. If the server does not answer,
RegisterUI says so, tries again every few seconds, and offers *Continue to
desktop*. If the screens cannot be drawn at all, it starts the desktop. When the
setup is overdue, it offers *Sign out* instead, and signs the user out.

The screens can be worked on without a server or a sign-in: see
[RegisterUI/README.md](../../RegisterUI/README.md#working-on-the-screens).

The MSI restores the standard `Userinit` value on uninstall.

### Recovery script

`installer/recovery/disable-doublecheck.cmd` undoes what connects DoubleCheck
to the sign-in, for machines nobody can sign in to: it deletes the filter's key
under `Credential Provider Filters`, sets `Disabled` = 1 on the provider's key
under `Credential Providers`, and sets `Userinit` back. `/restore` does the
opposite, and the MSI removes `Disabled` when it installs. See
[When nobody can sign in](../guides/recovery.md).

## Registry

`HKLM\SOFTWARE\DoubleCheck\2FA`:

| Value | Written by | Meaning |
|---|---|---|
| `ServerEndpoint` | MSI | API base URL |
| `EnrollmentToken` | MSI | Deleted after registration, or when the machine is already registered |
| `MachineGuid` | Client | Random ID of this installation |
| `MachineClientSecret` | Client | Machine credential `dcm_...`; replaced when the server does not know it any more and there is an `EnrollmentToken` |
| `TwoFAEnabled`, `TwoFARequireForRdp` | MSI | Local switches; the filter follows them too |
| `ServerAsksAtComputer`, `ServerAsksOverRdp` | Client | 0: the server asks nobody for a second factor at this place on this machine, as of its last answer. Used only while it cannot be reached |
| `HideOtherProviders` | MSI (`HIDE_OTHER_PROVIDERS`) | 1: the filter hides the other sign-in options; 0: exemption |
| `AllowedProviders` | Administrator (REG_MULTI_SZ) | Provider CLSIDs that stay available; replaces the default list (FIDO2) |
| `CodeWindow` | Administrator | 0: no [code window](#code-window), the tile has the code field. Missing: the window |
| `SafeModeBreakGlass` | MSI (`SAFE_MODE_BREAK_GLASS`) | 1: the filter does nothing in Safe Mode |
| `LoggingLevel`, `LoggingLocalFile`, `LoggingSendToServer` | MSI | Logging |

`HKLM\SOFTWARE\DoubleCheck\2FA\OfflineSecrets` (SYSTEM and Administrators only):
one binary value per `domain\user` with the sealed secret, expiry and last used
time step.

`HKLM\SOFTWARE\DoubleCheck\2FA\Recovery` (SYSTEM and Administrators only):
`Code` (ID and verifier of the unused recovery code) and `Used` (the last used
one, by whom and when, and whether the server knows).

`HKLM\SOFTWARE\DoubleCheck\2FA\CodeWindowOpen`: one value per process that shows
the [code window](#code-window) right now. Gone after a restart of Windows.

`HKLM\SOFTWARE\DoubleCheck\2FA\Sessions\<SID>`: `LastSecondFactor` (time of the
account's last accepted second factor on this machine), `ComputerSignIn`,
`ComputerUnlockMode`, `ComputerUnlockMinutes` and the same three with
`RemoteDesktop` (its rules as of the server's last answer, see
[Unlocking](#unlocking)), and `PrimaryMethod`, `TouchPolicy` (its
primary second factor as of the server's last answer, for example
`yubikey_totp` and `ALWAYS`). `SetupRequiredAt` is there after a sign-in that
must not get a desktop before the user has set up a second factor, see
[RegisterUI](#registerui). An account without a SID (a domain account on an
*Other user* tile whose name cannot be resolved) has no such key and gets the
code field while the server cannot be reached.

## Building

Visual Studio 2022 with the *Desktop development with C++* workload:

```powershell
git submodule update --init   # Dear ImGui for RegisterUI
msbuild windows-credential-provider\CredentialProvider.sln /p:Configuration=Release /p:Platform=x64 /p:ClientVersion=2.6.0
msbuild RegisterUI\RegisterUI.sln /p:Configuration=Release /p:Platform=x64 /p:ClientVersion=2.6.0
dotnet tool install --global wix --version 6.0.2
wix build installer\Product-configurable.wxs -arch x64 -d Version=2.6.0 -o DoubleCheck.msi
```

`ClientVersion` is what the client reports to the server and the file version
of the DLL and the programs (`Directory.Build.targets`). The MSI needs the
same version. Without them both are 0.0.1, which does not install over a
release. The release workflow takes the version from the tag; CI uses one patch
version after the latest release.

## Updater

`DoubleCheckUpdate.exe` (`RegisterUI/Updater`) is started by the scheduled task
*DoubleCheck Update* as SYSTEM, every 15 minutes and two minutes after a start
of Windows. The MSI creates and deletes the task (`/register`, `/unregister`).

1. It skips the run if the last check was less than **Machines check in every**
   ago (`LastCheck` and `CheckMinutes` under `HKLM\SOFTWARE\DoubleCheck\Update`)
   and waits up to two minutes, so that not all machines ask at once.
2. `POST /client/update` reports the client's version. The answer contains a
   signed manifest if this machine should update now.
3. It checks the signature against `update-keys.pem`, which is built in, and that
   the version is newer and DoubleCheck is not switched off. Then it downloads
   the MSI (`GET /client/update/msi`) and checks size and SHA-256.
4. A copy of the updater, `Update\DoubleCheckInstall.exe`, runs `msiexec`,
   because the MSI replaces the updater itself. Then the new updater reports the
   new version, or the old one the error.

The manifest is this text, and the signature covers every byte of it:

```text
DoubleCheck client update 1
version 2.7.0
size 1241774
sha256 <64 hex digits>
```

When the MSI replaces 2.7.0 or later, the old version leaves its files and
registry values for the new one to overwrite (`NOT UPGRADINGPRODUCTCODE` in
`Product-configurable.wxs`), so the provider and the filter stay registered.
Only the DLL is missing for a few milliseconds while Windows Installer exchanges
it. A file or value that a new version no longer has must therefore be
removed by that version explicitly.

`installer/test-upgrade.ps1` installs an old MSI, lets an upgrade fail and then
succeed, and checks that the machine is protected after each. CI runs it; run it
yourself only on a throwaway machine.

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

- Sign-in and unlock show only DoubleCheck (and FIDO2, if present);
  *Sign-in options* has no key icon, and connecting a YubiKey does not switch
  to a smart card tile.
- *Other user* accepts `DOMAIN\user`, `user@domain` and `.\user`.
- RDP with Network Level Authentication asks only for the code; with
  `TwoFARequireForRdp` = 0 it signs in as before.
- An expired password can still be changed (`CPUS_CHANGE_PASSWORD`).
- Safe Mode shows the password tile (`SafeModeBreakGlass` = 1) or not (0).

Check the way to the desktop (`logon-*.log` says what the launcher did):

- With `RegisterUI.exe` renamed, and with another program in its place that
  crashes, a sign-in still ends on the desktop.
- Ending RegisterUI in Task Manager during an enrollment starts the desktop.
- With the limit on putting the enrollment off at 0 days, a user without a
  second factor gets no desktop: not in the cases above, and not when the server
  is stopped right after the password. A new second factor leads to the desktop.
- An account that needs a second factor but may not enroll is signed out.
- Signing in in Safe Mode starts the desktop without RegisterUI.

Check the recovery script in each of its ways: on the running Windows, in Safe
Mode, with `/computer`, and with `/offline` from the recovery environment, also
on a BitLocker drive. Sign in with the password alone, run it with `/restore`,
and sign in with the second factor again. CI runs
`installer\recovery\test-recovery.ps1`, which checks the registry changes and
the launcher's decisions, but no real sign-in.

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

Check the code window:

- A wrong code turns the boxes red and empties them; the right one signs in by
  itself. Esc leads back to the password field, which is empty.
- Selecting another tile closes the window. Coming back starts with the password.
- The YubiKey steps with touch policy `NEVER` and `ALWAYS`: the key connected
  before and during the step, no touch, the wrong key, and *Try again*.
- With LogonUI ended in the middle (`Stop-Process -Name LogonUI` from a
  session as SYSTEM), the next sign-in uses the code field, the one after a
  restart the window again. With `CodeWindow` = 0 it is always the field.
- Over Remote Desktop, the window sits below the user name. Also when the user is
  still signed in at the machine's own screen, with another resolution: the
  screen changes its size after the window has opened.

Check the places with a policy for the machine that does not ask at the
computer, but over Remote Desktop:

- At the machine's screen the password is enough, also for a user without a
  second factor: no code prompt and no setup window.
- Over Remote Desktop the code is asked, or the setup window opens.
- Without network both stay the same, also for a user who never signed in there.
- With the opposite policy, the places swap.

Check the unlock rule with a policy that asks *after a set time* or not at all:

- Signing in asks for the second factor; locking and unlocking right away
  needs the password only. After *1 minute*, unlocking two minutes later
  asks again.
- A wrong password at the unlock is refused as before.
- On the lock screen, *Other user* with another account asks that account for
  its second factor.
- With *Always ask* for Remote Desktop only, unlocking inside a Remote Desktop
  session asks every time.
- Without network, the unlock follows the rule the machine last received.
- A YubiKey with touch is not asked for a touch at an unlock that skips the
  second factor.

Check offline sign-in with a time-based YubiKey as the primary second factor,
with touch policy `NEVER` and `ALWAYS`, and a policy that allows offline
sign-in:

- After one online sign-in with the key, `OfflineSecrets` has a value for the
  account, Activity shows *Offline sign-in enabled*, and `Sessions\<SID>` has
  `PrimaryMethod` = `yubikey_totp`.
- Without network: sign-in and unlock ask for the key (and the touch) and get
  in; without the key, *Insert your YubiKey* waits.
- Without network and with the PC's clock set an hour forward: the key still
  signs in. Do this in a virtual machine; setting the clock back afterwards
  blocks offline sign-in until that hour has passed.
- Another YubiKey, or a second sign-in within the same 30 seconds, is refused.
- Network lost after the tile was selected, or back again: the sign-in asks
  to press Enter once more and then works.
- With offline sign-in turned off in the policy, the next online sign-in
  removes the value under `OfflineSecrets`, and without network the tile shows
  the code field.
- A counter-based YubiKey gets no offline secret and the code field offline.

Check a server behind a reverse proxy, with the server stopped and the proxy
running: offline sign-in and the LAPS-managed account work as without network,
and `application.log` says that a proxy answered.

Check the recovery code:

- After the first sign-in screen with the server in reach, the machine's page
  says *Ready*.
- Without network: the Windows password and then the code sign in. Locking and
  unlocking with the same code works, also after the PC slept. After a sign-out
  or a restart the same code is refused, and so it is for another account.
- With a YubiKey as the second factor, *Use a code instead* and then *Use a
  recovery code* lead to the field, and the code works there.
- With the server in reach, Activity shows the sign-in at once, and the console
  shows another code.

Check LAPS on a machine with a Windows LAPS policy (and one with a custom
`AdministratorAccountName`):

- *LAPS password only*: the managed account signs in with its password, other
  local accounts are asked to enroll, RegisterUI shows nothing for the managed
  account.
- *Technician's code*: after the password the tile shows the user name and
  code fields; a technician's name and code sign in, an unknown name or a
  wrong code do not, and Activity names the technician.
- Without network the managed account signs in with its password in both modes.
