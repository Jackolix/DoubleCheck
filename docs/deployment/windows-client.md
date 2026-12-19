# Windows client

The client MSI installs:

| Part | Where | Purpose |
|---|---|---|
| Credential provider | `C:\Windows\System32\CredentialProvider.dll` | Asks for the second factor on the sign-in screen and over RDP |
| Credential provider filter | Same DLL | Hides the sign-in options that would skip the second factor (the Windows password tile under *Sign-in options*) |
| Desktop launcher | `C:\Program Files\DoubleCheck\DoubleCheckLogon.exe` | Runs RegisterUI at every sign-in, then starts the desktop, also when RegisterUI is missing, crashes or hangs |
| Recovery script | `C:\Program Files\DoubleCheck\disable-doublecheck.cmd` | For administrators: takes DoubleCheck out of the sign-in, see [When nobody can sign in](../guides/recovery.md#the-recovery-script) |
| Updater | `C:\Program Files\DoubleCheck\DoubleCheckUpdate.exe` | Installs new versions from your server, see [Automatic updates](#automatic-updates). Runs as the scheduled task *DoubleCheck Update* |
| RegisterUI | `C:\Program Files\DoubleCheck\RegisterUI.exe` | Runs at every sign-in before the desktop; enrolls users without a second factor |
| Settings | `HKLM\SOFTWARE\DoubleCheck\2FA` | Server address, machine credential, log settings |

Supported: Windows 11 x64. The MSI refuses to install on PCs with an ARM processor.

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

The defaults apply to a new installation. On a machine that already has
DoubleCheck, a property you leave out keeps its current value, see
[Upgrade](#upgrade).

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

A registered machine does not use a token you pass; it deletes it at the next
sign-in screen. If the machine was
[removed in the console](../guides/administration.md#machines), it registers
again with the token. It then deletes the offline secrets of its earlier
registration, so each user has to sign in online once before offline sign-in
works again.

Registering again needs server and client later than 2.6.1. With an older one,
delete the value `MachineClientSecret` under `HKLM\SOFTWARE\DoubleCheck\2FA`
before you install with the new token.

Every machine needs a token: a registered machine can look up users and check
their codes, so the server never accepts a machine without one.

## Group Policy

1. Copy `DoubleCheck.msi` to a share readable by domain computers.
2. Create a transform with the properties, because GPO software installation
   cannot pass properties on the command line (use Orca or
   `wix msi transform`; add a row to the `Property` table for each property you
   set, the MSI has none for them), or deploy with a startup script instead:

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

The last line should end in `DoubleCheckLogon.exe,`. After the next sign-in screen
the machine appears in the console under **Machines**.

The filter is registered when this returns `True`:

```powershell
Test-Path "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Authentication\Credential Provider Filters\{ee577068-fb7d-4be2-9f2e-2153b13f415c}"
```

Then lock the machine: *Sign-in options* must not offer the key icon
(password) any more. In the pilot, also test an *Other user* sign-in, a
Remote Desktop sign-in, changing an expired password, and your break-glass
path.

## Automatic updates

From 2.7.0 on, machines can update their client themselves. Every server
release contains the client of the same version, and machines download it from
your server; they need no access to GitHub. So you update the server, and the
machines follow.

1. Roll out client 2.7.0 or later once, the way you installed the client
   before (see [Upgrade](#upgrade)). Older clients have no updater.
2. Update the server. The machines install its client by themselves.

To decide yourself when machines update, turn off **Settings → Keep clients up
to date**. Then nothing installs by itself, and **Update now** under
**Machines** updates one machine or all outdated ones. In 2.7.0 the switch was
off by default: if settings were saved on that version, it stays off until you
turn it on.

A scheduled task asks the server for an update every 15 minutes, or less often
if you raise **Machines check in every** in the settings. The update installs
in the background, also while someone works. It never restarts the machine; a
sign-in screen that is open keeps the old version, and the next one uses the
new version. Registration and settings stay.

If an update fails, the old client stays installed and keeps working. The
console shows the reason on the machine's page, and the machine tries again
when you choose **Try again**, or by itself after 24 hours if **Keep clients up
to date** is on. A machine where the
[recovery script](../guides/recovery.md#the-recovery-script) switched
DoubleCheck off is not updated, because an update would switch it on again.

For details on a machine, as an administrator:

```powershell
Get-ScheduledTask "DoubleCheck Update"
Get-Content "C:\Program Files\DoubleCheck\Update\update.log"   # msi.log: the last installation
& "C:\Program Files\DoubleCheck\DoubleCheckUpdate.exe" /now      # ask the server right away
```

Machines only install an MSI that the DoubleCheck project has signed, see
[Security model](../architecture/security.md#client-updates). A server you
built yourself contains no client and cannot update machines, unless you
[sign your own](../development.md#releases).

## Upgrade

Machines from 2.7.0 on can [do this themselves](#automatic-updates). By hand,
install the new MSI over the old one, without any properties:

```powershell
msiexec /i DoubleCheck.msi /qn
```

The machine keeps its registration and needs no new enrollment token. It also
keeps its settings. For each property in the [table above](#install), the
installer uses the first of:

1. the property you pass,
2. the value in `HKLM\SOFTWARE\DoubleCheck\2FA`, also when it was changed
   there after the installation,
3. the default.

So pass only what you want to change, for example a new server address:

```powershell
msiexec /i DoubleCheck.msi /qn SERVER_ENDPOINT="https://new-2fa.example.com/api/v1"
```

An installation program in Intune, SCCM or a startup script that passes
properties can stay as it is; it sets them again at every upgrade.

Check the server address afterwards (see
[Verify an installation](#verify-an-installation)). 2.4.0 and older do not
keep the settings: an upgrade **to** one of those versions sets every property
you leave out to its default. A machine that lost its server address this way
cannot reach the server, and only users with offline sign-in can still sign in.
Install again with `SERVER_ENDPOINT` to repair it.

Uninstalling deletes these settings, so do not uninstall the old version first.
The registration stays, see [Uninstall](#uninstall).

If the installation fails, Windows Installer puts the old version back, and the
machine stays protected. This is a property of the new MSI, whatever version it
replaces. MSIs up to 2.6.0 remove the old version first: when one of those
fails to install, the machine can be left without DoubleCheck, and Windows
then accepts the password alone.

While 2.6.1 or an older version is being replaced, the machine is without
DoubleCheck for less than a second. From 2.7.0 on, the registration stays in
place, and only the DLL is missing for a few milliseconds while it is exchanged.

The MSI never restarts the machine; `msiexec` returns 3010 if a restart is
needed to finish. A sign-in screen that is open during the upgrade needs none:
it keeps the old version, and the next one uses the new version.

The console shows which machines still need the new version, see
[Machines](../guides/administration.md#machines).

## Uninstall

```powershell
msiexec /x DoubleCheck.msi /qn
```

Uninstalling removes the credential provider and the filter, which brings
back all Windows sign-in options, and restores the standard Winlogon
`Userinit` value (`C:\Windows\system32\userinit.exe,`). Remove the machine in
the console afterwards to revoke its credential.

The settings from the [table above](#install) are deleted. What the client wrote
itself stays under `HKLM\SOFTWARE\DoubleCheck\2FA`: the machine ID, the machine
credential, and sealed offline secrets and recovery data. So a machine that you
did not remove in the console keeps its registration when you install the client
again. To delete everything after uninstalling, as an administrator:

```powershell
Remove-Item HKLM:\SOFTWARE\DoubleCheck\2FA -Recurse
```

The machine then registers as a new one if you install the client again.

On a machine that was upgraded from 2.4.0 or older, Windows may keep a count
for the removed DLL: the value `C:\Windows\System32\CredentialProvider.dll`
under `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\SharedDLLs`. It has no
effect. Should the DLL itself still be in `C:\Windows\System32` after a restart,
you can delete it: without its registration, Windows does not load it.

## Recovery

The Windows password tile is hidden, so plan how to get into a machine whose
DoubleCheck sign-in does not work, before you roll out the client.
[When nobody can sign in](../guides/recovery.md) has the preparations, the ways
in (Safe Mode, over the network, from the recovery environment) and the way back.

## Logs

- Credential provider: `C:\ProgramData\DoubleCheck\logs\credprov.log`
- Filter decisions (which sign-in options were hidden, or why none): component `CustomFilter` in `C:\ProgramData\DoubleCheck\logs\application.log`
- Desktop launcher: one line per sign-in (how RegisterUI ended, and whether the desktop was started),
  `C:\ProgramData\DoubleCheck\logs\logon-<DOMAIN>_<user>.log`
- RegisterUI: one file per Windows account,
  `C:\ProgramData\DoubleCheck\logs\registerui-<DOMAIN>_<user>.log` (for a local
  account, `<DOMAIN>` is the computer name). RegisterUI runs as the signed-in
  user, and a log file can only be written by the account that created it.
  `LOGGING_LEVEL` applies to these files too.
- A PC whose clock is more than 30 seconds off writes a warning with the
  difference to these logs, and the console shows it under **Machines**.
- Debug output: `OutputDebugString` with the prefix `[2FA-DEBUG]` (view with DebugView as administrator)
