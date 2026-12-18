# Windows client

The client MSI installs:

| Part | Where | Purpose |
|---|---|---|
| Credential provider | `C:\Windows\System32\CredentialProvider.dll` | Asks for the second factor on the sign-in screen and over RDP |
| Credential provider filter | Same DLL | Hides the sign-in options that would skip the second factor (the Windows password tile under *Sign-in options*) |
| RegisterUI | `C:\Program Files\DoubleCheck\RegisterUI.exe` | Runs at every sign-in before the desktop; enrolls users without a second factor |
| Settings | `HKLM\SOFTWARE\DoubleCheck\2FA` | Server address, machine credential, log settings |

Supported: Windows 11 x64.

## Install

```powershell
msiexec /i DoubleCheck.msi /qn SERVER_ENDPOINT="https://2fa.example.com/api/v1" ENROLLMENT_TOKEN="dce_..."
```

| Property | Default | Meaning |
|---|---|---|
| `SERVER_ENDPOINT` | `http://localhost:8080/api/v1` | The server's API address, ending in `/api/v1`. Must start with `https://`: the client refuses plain HTTP to anything but the machine itself (`localhost`, `127.x`, `[::1]`) and then treats the server as unreachable |
| `ENROLLMENT_TOKEN` | none | Token from **Enrollment tokens** in the console. The machine registers with it at the next sign-in screen, then deletes it. Not written to MSI logs. |
| `TWOFA_ENABLED` | `1` | `0` turns DoubleCheck off on this machine (plain Windows sign-in) |
| `REQUIRE_FOR_RDP` | `1` | Ask for the second factor on RDP sign-ins. `0` also leaves the Windows password tile available in RDP sessions |
| `HIDE_OTHER_PROVIDERS` | `1` | Hide the other sign-in options (see [Sign-in options](#sign-in-options)). `0` is an exemption that leaves them available (the Windows password tile then bypasses DoubleCheck) |
| `SAFE_MODE_BREAK_GLASS` | `1` | Show all sign-in options in Safe Mode as a break-glass path. `0` protects Safe Mode too |
| `LOGGING_LEVEL` | `info` | `debug`, `info`, `warn`, `error` |
| `SEND_LOGS_TO_SERVER` | `0` | Upload client logs to the server log |

Everything else (who needs a second factor, how often, lockouts, offline
sign-in) comes from the server's **Policies** and **Settings** and applies
without reinstalling.

## Sign-in options

With the defaults, the sign-in and unlock screens offer DoubleCheck plus FIDO2
security keys, if the machine uses them. The Windows password, Windows Hello
PIN/face/fingerprint, picture password, web sign-in, smart cards and
third-party sign-in options are hidden. See
[Security model](../architecture/security.md#sign-in-options) for why Windows
Hello is not accepted as a second factor by default.

Smart cards are hidden for another reason than the rest: a YubiKey is also a
smart card reader. With the smart card option available, Windows switches to
it and tries to read certificates from the key as soon as a user connects the
key for DoubleCheck. If your machines sign in with smart cards, allow them
again (below); users with a YubiKey for DoubleCheck then have to switch back
to the DoubleCheck option after connecting the key.

- **Other user:** where Windows shows an *Other user* tile (domain-joined
  machines, *Don't display last signed-in*), DoubleCheck shows its own with a
  user name field: `DOMAIN\user`, `user@domain`, or `.\user` for a local
  account.
- **Remote Desktop:** with Network Level Authentication the user enters the
  password in the Remote Desktop client and only the code in the session.
- **Changing an expired password** still uses Windows' own password-change
  screen.

To keep other providers available, set `AllowedProviders` (REG_MULTI_SZ) under
`HKLM\SOFTWARE\DoubleCheck\2FA` to their CLSIDs. The list replaces the
default (FIDO2), so include it if you want to keep it. With smart cards added:

```bat
reg add HKLM\SOFTWARE\DoubleCheck\2FA /v AllowedProviders /t REG_MULTI_SZ /f /d "{8FD7E19C-3BF7-489B-A72C-846AB3678C96}\0{1b283861-754f-4022-ad47-a5eaaa618894}\0{1ee7337f-85ac-45e2-a23c-37c753209769}\0{94596c7e-3744-41ce-893e-bbf09122f76a}\0{F8A1793B-7873-4046-B2A7-1F318747F427}"
```

With smart cards and Windows Hello for Business (PIN, face, fingerprint) added:

```bat
reg add HKLM\SOFTWARE\DoubleCheck\2FA /v AllowedProviders /t REG_MULTI_SZ /f /d "{8FD7E19C-3BF7-489B-A72C-846AB3678C96}\0{1b283861-754f-4022-ad47-a5eaaa618894}\0{1ee7337f-85ac-45e2-a23c-37c753209769}\0{94596c7e-3744-41ce-893e-bbf09122f76a}\0{F8A1793B-7873-4046-B2A7-1F318747F427}\0{D6886603-9D2F-4EB2-B667-1971041FA96B}\0{8AF662BF-65A0-4D0A-A540-A338A999D36F}\0{BEC09223-B018-416D-A0AC-523971B639F5}"
```

An empty value leaves only DoubleCheck. The installed providers are listed
under `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\Credential Providers`.
Changes apply at the next sign-in screen; distribute them with Group Policy
Preferences (Registry) or Intune.

Machines that sign in automatically (kiosks with `AutoAdminLogon`) cannot
pass a second factor; install those with `TWOFA_ENABLED=0`.

## Enrollment tokens

Create one token per rollout. A token can be limited to a number of machines
and an expiry date, disabled at any time, and deleted without affecting the
machines registered with it. A machine that registers again (for example after
the client was reinstalled) keeps its console entry as long as the client's
machine ID (`MachineGuid` under `HKLM\SOFTWARE\DoubleCheck\2FA`) is unchanged.

If a single-tenant server is only reachable from your network, you can turn on
**Settings → Machines → Register machines without an enrollment token**
and install without `ENROLLMENT_TOKEN`.

## Group Policy

1. Copy `DoubleCheck.msi` to a share readable by domain computers.
2. Create a transform with the properties, because GPO software installation
   cannot pass properties on the command line (use Orca or
   `wix msi transform`), or deploy with a startup script instead:

   ```bat
   msiexec /i \\fileserver\software\DoubleCheck.msi /qn SERVER_ENDPOINT="https://2fa.example.com/api/v1" ENROLLMENT_TOKEN="dce_..."
   ```
3. Link the GPO to a pilot OU first.

## Intune

1. Add a **Line-of-business app** (Windows MSI) with `DoubleCheck.msi`.
2. Command-line arguments:
   `SERVER_ENDPOINT="https://2fa.example.com/api/v1" ENROLLMENT_TOKEN="dce_..."`
3. Assign to a pilot device group; install context **device**.

## SCCM / Configuration Manager

Create an application with deployment type *Windows Installer*, installation
program:

```bat
msiexec /i "DoubleCheck.msi" /qn SERVER_ENDPOINT="https://2fa.example.com/api/v1" ENROLLMENT_TOKEN="dce_..."
```

Detection method: the MSI product code.

## Verify an installation

```powershell
Get-ItemProperty HKLM:\SOFTWARE\DoubleCheck\2FA | Select-Object ServerEndpoint, MachineGuid
Test-Path C:\Windows\System32\CredentialProvider.dll
(Get-ItemProperty "HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon").Userinit
```

The last line should end in `RegisterUI.exe,`. After the next sign-in screen
the machine appears in the console under **Machines**.

The filter is registered when this returns `True`:

```powershell
Test-Path "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\Credential Provider Filters\{ee577068-fb7d-4be2-9f2e-2153b13f415c}"
```

Then lock the machine: *Sign-in options* must not offer the key icon
(password) any more. In the pilot, also test an *Other user* sign-in, a
Remote Desktop sign-in, changing an expired password, and your break-glass
path.

## Uninstall

```powershell
msiexec /x DoubleCheck.msi /qn
```

Uninstalling removes the credential provider and the filter, which brings
back all Windows sign-in options, and restores the standard Winlogon
`Userinit` value (`C:\Windows\system32\userinit.exe,`). Remove the machine in
the console afterwards to revoke its credential.

## Recovery

If a machine cannot reach the server and has no offline secret for a user, that
user cannot pass the second factor on that machine. Keep a
[break-glass account](../guides/administration.md#break-glass-accounts) that is
exempt from the second factor, and test it.

Because the Windows password tile is hidden, plan how to get into a machine
whose DoubleCheck sign-in does not work at all:

| Path | Needs |
|---|---|
| **Safe Mode** (default, `SafeModeBreakGlass` = 1): start Safe Mode, for example *Shift* + *Restart* on the sign-in screen → Troubleshoot → Advanced options → Startup Settings. All Windows sign-in options are back. | Console access and a Windows password (the BitLocker recovery key, if Windows asks for it) |
| **Remote registry or management tool:** set `HideOtherProviders` to `0` under `HKLM\SOFTWARE\DoubleCheck\2FA` (password tile back, DoubleCheck still offered) or `TwoFAEnabled` to `0` (DoubleCheck off). Applies at the next sign-in screen. | Administrator rights on the machine over the network |
| **Uninstall** remotely (Intune, Configuration Manager, `msiexec /x`) | The same |

Safe Mode is open to anyone at the console who knows a password. Where that
is not acceptable (shared or unattended machines), install with
`SAFE_MODE_BREAK_GLASS=0` and rely on the other paths.


## Logs

- Credential provider: `C:\ProgramData\DoubleCheck\logs\credprov.log`
- Filter decisions (which sign-in options were hidden, or why none): component `CustomFilter` in `C:\ProgramData\DoubleCheck\logs\application.log`
- RegisterUI: one file per Windows account,
  `C:\ProgramData\DoubleCheck\logs\registerui-<DOMAIN>_<user>.log` (for a local
  account, `<DOMAIN>` is the computer name). RegisterUI runs as the signed-in
  user, and a log file can only be written by the account that created it.
  `LOGGING_LEVEL` applies to these files too.
- A PC whose clock is more than 30 seconds off writes a warning with the
  difference to these logs, and the console shows it under **Machines**.
- Debug output: `OutputDebugString` with the prefix `[2FA-DEBUG]` (view with DebugView as administrator)
