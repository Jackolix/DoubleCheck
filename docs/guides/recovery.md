# When nobody can sign in

DoubleCheck sits in the Windows sign-in. A broken update, another program or a
server that is down can keep people out of their PCs. This page is for system
administrators: what to prepare, which way leads in, and how to take
DoubleCheck out of the sign-in of one machine or many.

For a single user who lost a phone or is locked out, see
[Administration](administration.md#a-user-lost-their-phone-or-yubikey).

## Prepare before you need it

- **Give every machine a local administrator managed by Windows LAPS.** It is
  the only account that signs in with its password alone when the server
  cannot be reached. An *exempt* domain account does not: the machine asks the
  server whether an account is exempt.
- **Keep LAPS passwords and BitLocker recovery keys where you can read them**
  without a machine that DoubleCheck protects.
- **Update the server, then the clients,** to a version after 2.4.0, so that
  every machine has a [recovery code](#recovery-code). The machine's page in the
  console says *Ready* when it has one.
- **Encrypt the disks with BitLocker.** Without it, anyone who starts a machine
  from a USB stick can take DoubleCheck out of its sign-in.
- **Keep a copy of the recovery script** `disable-doublecheck.cmd` on a USB
  stick and a file share. It is attached to every
  [release](https://github.com/Jackolix/DoubleCheck/releases) after 2.4.0.
- **Have a way to run commands on the machines from a distance** that does not
  need the sign-in screen: Intune, Configuration Manager or the *Remote
  Registry* service.
- **Update a few machines first,** Windows and DoubleCheck alike, and lock,
  unlock and restart them before you update the rest.
- **Practise it** on a test machine: Safe Mode, the script, and the way back.

## Find the way in

| What happens | What to do |
|---|---|
| Wrong policy: people are asked who should not be | In the console, set **Who needs a second factor** to *Nobody* in the [policy](policies.md). Works while the server and the sign-in tile work |
| One person cannot use their second factor, and the PC has no network | [Recovery code](#recovery-code) |
| The server is down | [The server is down](#the-server-is-down) |
| The DoubleCheck tile crashes or is missing, or the sign-in screen stays black | [Safe Mode](#safe-mode), or the script [over the network](#another-machine-over-the-network) |
| The sign-in works, but no desktop appears | The script [over the network](#another-machine-over-the-network) or [from the recovery environment](#a-windows-that-does-not-start). Safe Mode can have the same problem |
| Windows does not get to the sign-in screen | The script [from the recovery environment](#a-windows-that-does-not-start) |
| Many machines at once | [Many machines](#many-machines) |

## Recovery code

Every machine has a code of its own that replaces the second factor for one
sign-in. The machine checks it without the server, so it also helps on the
road, after a lost phone. The Windows password is still needed.

1. Make sure you know who is asking. With the code and the Windows password,
   anyone signs in to that machine.
2. In the console, open the machine under **Machines** and click **Show code**.
3. The user enters the Windows password, clicks *Use a recovery code* below the
   six boxes, types the code and presses Enter. Dashes and upper or lower case
   do not matter. If the screen asks for a YubiKey instead, *Use a code instead*
   leads to the boxes. If it shows a single field *Verification Code*, the
   recovery code goes in there.

![Windows sign-in screen of Alex Miller with a field for the recovery code](../images/signin-recovery.png)

Good to know:

- The code works for any account on that machine, once. The same person can
  unlock the screen with it again until they sign out or restart the PC.
- **Signing out or restarting without a network needs another code, and the PC
  has none** until it reaches the server again. Tell the user to lock the PC or
  let it sleep, and to connect it to the network soon.
- After a use, the machine reports it and gets a new code the next time its
  sign-in screen reaches the server. A code that was shown but not used is
  replaced the same way after 24 hours.
- If the console shows two codes, the machine was offered a new one and did not
  confirm it yet. The first one is the likely one.
- **Activity** shows who looked at a code, and who signed in with it. A use
  without a network appears there once the machine is back in contact.
- Owners and administrators can show codes, viewers cannot.

A recovery code does not help when the DoubleCheck tile itself is broken, or
when the server answers that the account is locked or disabled: unlock it in the
console. When the server is down, the console is too, and you cannot look up
codes: use the [LAPS account](#the-server-is-down).

## The server is down

While the server cannot be reached:

| Account | Signs in? |
|---|---|
| User with [offline sign-in](offline-sign-in.md) on this machine | Yes, with a code or YubiKey as usual |
| Local administrator managed by Windows LAPS | Yes, with the LAPS password |
| Anyone with the machine's [recovery code](#recovery-code) | Yes, once, if you looked it up before |
| Everyone else, *exempt* and *password only* accounts included | No |

Get the server back first: that fixes every machine at once.

A reverse proxy or load balancer before the server may answer in its place. The
machines count *502 Bad Gateway*, *503 Service Unavailable* and *504 Gateway
Timeout* from it as a server that cannot be reached. **Any other answer counts as
the server's and refuses these sign-ins too,** for example a *404* of a proxy that
no longer knows the server, a maintenance page, or an error number of your
provider's own (Cloudflare's 52x). Then, and with clients up to version 2.4.0,
stop the proxy until the server is back. For a single machine, disconnecting it
from the network does the same.

A server that runs but answers with an error, for example because its database is
down, is not *unreachable* either. Stop it while you repair it. A machine that is
blocked under **Machines** gets an answer as well: unblock it, or disconnect it
from the network.

## Safe Mode

Safe Mode shows all Windows sign-in options, and the Windows password is enough.

1. On the sign-in screen, hold *Shift* and choose *Restart*.
2. Choose Troubleshoot → Advanced options → Startup Settings → Restart, then
   *Enable Safe Mode*. Windows may ask for the BitLocker recovery key.
3. Sign in as an administrator.
4. Open a command prompt as administrator and take DoubleCheck out of the
   sign-in with [the script](#on-the-machine). Uninstalling usually does not
   work there, because Windows Installer does not run in Safe Mode.
5. Restart.

This way is open to anyone at the machine who knows a Windows password. Where
that is not acceptable (shared or unattended machines), install with
`SAFE_MODE_BREAK_GLASS=0`. Test that setting on your Windows version before you
rely on it: Windows may not load DoubleCheck in Safe Mode at all, and then the
password is still enough.

## The recovery script

`disable-doublecheck.cmd` takes DoubleCheck out of the Windows sign-in:

- the Windows sign-in options are back, and the DoubleCheck tile is gone
- Windows starts the desktop itself again

It deletes nothing else. Settings, the machine's registration and offline
secrets stay, so you can [turn DoubleCheck on again](#turn-doublecheck-on-again).

> [!WARNING]
> Afterwards the Windows password alone is enough to sign in to that machine,
> also over Remote Desktop. The server does not learn about it: the machine only
> stops reporting under **Machines**. Write down which machines you changed.

The script needs administrator rights on the machine, or its disk. It is no
secret, and no way around the second factor for users: an administrator can make
the same changes by hand.

### On the machine

In a command prompt as administrator, also in Safe Mode:

```bat
"C:\Program Files\DoubleCheck\disable-doublecheck.cmd"
```

Then restart the machine.

### Another machine, over the network

Run it from a copy of the script, as an administrator of the other machine. Its
*Remote Registry* service must run, and its firewall must let you in:

```bat
disable-doublecheck.cmd /computer PC01
```

Use a domain account that is an administrator there. Over the network, Windows
gives no administrator rights to local accounts, a LAPS-managed one included,
except the built-in *Administrator*. The script then says *NOT everything was
changed*. To allow it for all local administrators of a machine, set
`LocalAccountTokenFilterPolicy` to `1` (DWORD) under
`HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Policies\System` before you need
it, and weigh that against the protection it removes.

Then restart the other machine, for example with
`shutdown /r /t 0 /m \\PC01`.

### A Windows that does not start

1. Start the recovery environment. It comes up by itself after Windows failed
   to start a few times, or from a Windows installation USB stick (*Repair your
   computer*).
2. Choose Troubleshoot → Advanced options → Command Prompt.
3. Find the drive of the installed Windows. The letters can differ from the
   usual ones: `dir C:\` shows a `Windows` folder on the right one.
4. If BitLocker locks the drive, unlock it:
   ```bat
   manage-bde -unlock C: -RecoveryPassword YOUR-RECOVERY-KEY
   ```
5. Run the script, from the drive or from your USB stick:
   ```bat
   "C:\Program Files\DoubleCheck\disable-doublecheck.cmd" /offline C:
   ```
6. Close the command prompt and restart.

### Many machines

With Intune, Configuration Manager or another management tool, run the script
[as on the machine](#on-the-machine), in the **system** context. It asks
nothing. It returns 0 when everything was changed, 1 when something failed, and
2 for wrong arguments.

Over the network, with one computer name per line in `pcs.txt`, in PowerShell:

```powershell
Get-Content pcs.txt | ForEach-Object { .\disable-doublecheck.cmd /computer $_ }
```

Stop the deployment of the update that caused the problem too, or it comes back.

## Turn DoubleCheck on again

Fix the cause first, for example by installing a newer version. Then, on the
machine, in a command prompt as administrator:

```bat
"C:\Program Files\DoubleCheck\disable-doublecheck.cmd" /restore
```

Installing a version of DoubleCheck turns it on again too.

**Stay signed in and test before you sign out:** sign in over Remote Desktop, or
lock the machine and unlock it with the second factor. If that fails, run the
script without `/restore` in the session that is still open.

Check in the console that the machine reports again under **Machines**. Change
the LAPS passwords you used, if LAPS does not do it by itself.

## Other ways

| Way | Needs | Note |
|---|---|---|
| Set `HideOtherProviders` to `0` under `HKLM\SOFTWARE\DoubleCheck\2FA` | Administrator rights, also over the network | The Windows password is available next to DoubleCheck, from the next sign-in screen. Does not help when the tile crashes the sign-in screen |
| Set `TwoFAEnabled` to `0` there | The same | DoubleCheck asks nobody. The same limit applies |
| Uninstall: Intune, Configuration Manager, `msiexec /x` | The same | Removes DoubleCheck and restores the Windows sign-in |

## Find out what went wrong

Look at these files in `C:\ProgramData\DoubleCheck\logs` before you reinstall:

| File | Says |
|---|---|
| `credprov.log` | What the sign-in tile did |
| `application.log` | Which sign-in options were hidden, or why none |
| `logon-<DOMAIN>_<user>.log` | How the enrollment app ended, and whether the desktop was started |
| `registerui-<DOMAIN>_<user>.log` | What the enrollment app did |

A crash of the sign-in screen is in the Windows event log under
**Application**, as an *Application Error* of `LogonUI.exe`. If
`CredentialProvider.dll` is the faulting module, please
[report it](https://github.com/Jackolix/DoubleCheck/issues) with the versions of
Windows and DoubleCheck. Remove names and addresses from logs first.
