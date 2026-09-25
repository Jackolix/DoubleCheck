# Windows client

The client MSI installs:

| Part | Where | Purpose |
|---|---|---|
| Credential provider | `C:\Windows\System32\CredentialProvider.dll` | Asks for the second factor on the sign-in screen and over RDP |
| RegisterUI | `C:\Program Files\DoubleCheck\RegisterUI.exe` | Runs at every sign-in before the desktop; enrolls users without a second factor |
| Settings | `HKLM\SOFTWARE\DoubleCheck\2FA` | Server address, machine credential, log settings |

Supported: Windows 11 x64.

## Install

```powershell
msiexec /i DoubleCheck.msi /qn SERVER_ENDPOINT="https://2fa.example.com/api/v1" ENROLLMENT_TOKEN="dce_..."
```

| Property | Default | Meaning |
|---|---|---|
| `SERVER_ENDPOINT` | `http://localhost:8080/api/v1` | The server's API address, ending in `/api/v1` |
| `ENROLLMENT_TOKEN` | none | Token from **Enrollment tokens** in the console. The machine registers with it at the next sign-in screen, then deletes it. Not written to MSI logs. |
| `REQUIRE_FOR_RDP` | `1` | Ask for the second factor on RDP sign-ins |
| `LOGGING_LEVEL` | `info` | `debug`, `info`, `warn`, `error` |
| `SEND_LOGS_TO_SERVER` | `0` | Upload client logs to the server log |

Everything else (who needs a second factor, lockouts, offline sign-in) comes
from the server's **Settings** and applies without reinstalling.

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

## Uninstall

```powershell
msiexec /x DoubleCheck.msi /qn
```

Uninstalling restores the standard Winlogon `Userinit` value
(`C:\Windows\system32\userinit.exe,`). Remove the machine in the console
afterwards to revoke its credential.

## Recovery

If a machine cannot reach the server and has no offline secret for a user, that
user cannot pass the second factor on that machine. Keep a
[break-glass account](../guides/administration.md#break-glass-accounts) that is
exempt from the second factor, and test it.


## Logs

- Credential provider: `C:\ProgramData\DoubleCheck\logs\credprov.log`
- RegisterUI: `C:\ProgramData\DoubleCheck\logs\registerui.log`
- Debug output: `OutputDebugString` with the prefix `[2FA-DEBUG]` (view with DebugView as administrator)
