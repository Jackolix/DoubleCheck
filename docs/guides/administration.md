# Administration

## Users

A user is a Windows account. Users appear in three ways:

- **At first sign-in** on a protected machine, when *Accept Windows accounts
  DoubleCheck does not know yet* is on (the default).
- **Directory sync** from Active Directory or Entra ID.
- **By hand** under **Users → Add user** (domain and Entra ID accounts).

### Account types

| Type | Example | One user for |
|---|---|---|
| Active Directory | `CORP\jdoe` | the account on every machine |
| Microsoft Entra ID | `contoso.com\jdoe` (from the UPN `jdoe@contoso.com`) | the account on every machine |
| Local account | `PC01\admin`, tagged **Local** | this machine only |

A **local account** exists on one machine, so it is a separate user there: the
`Administrator` of `PC01` and the `Administrator` of `PC02` enroll separately,
and neither has anything to do with a domain account called `CORP\Administrator`.
Microsoft accounts signed in on a machine count as local accounts of that
machine. Removing a machine also removes its local accounts.

Local accounts need no directory. DoubleCheck learns about one the first time
it signs in on a protected machine, and then lists it under **Users** with the
tag **Local**. Its second factors are stored on the server, like those of any
other user. Directory sync does not manage local accounts, so they follow the
default [policy](policies.md), as users added by hand do.

**Settings → Local accounts** decides whether local accounts need a second
factor at all:

- **Same as other accounts** (default): they enroll and are asked for a code
  like everyone else, once per machine.
- **Password only**: they are never asked. Choose this when your local accounts
  are break-glass accounts.

### The account managed by Windows LAPS

The local administrator whose password Windows LAPS rotates is shared by
technicians and is the way in when something is broken, so it never enrolls a
second factor of its own. The Windows client reads the LAPS policy of its
machine to know which account that is. **Settings → Local accounts → The
account managed by Windows LAPS** decides what a sign-in with it needs,
whatever the setting for other local accounts:

- **LAPS password only** (default): LAPS already gives every machine its own
  password, changes it after use and records who read it.
- **Technician's code**: after the LAPS password, the sign-in screen asks who
  is signing in. The technician enters their own user name (`CORP\jsmith`,
  `jsmith@contoso.com`, or just `jsmith` if only one user has that name) and a
  code of their own second factor. Activity shows
  "`PC01\Administrator` used by `CORP\jsmith`". Wrong codes count against the
  technician. A local account cannot vouch for the LAPS account.

When the server cannot be reached, the LAPS password alone is enough in both
modes.

### Names and SIDs

DoubleCheck recognizes accounts by their SID (security identifier), which
Windows never reuses. Names are compared case-insensitively, the way Windows
does, but only until the SID is known:

- A user added by hand is linked to the account's SID at its first sign-in
  with a correct code (or when it enrolls its first second factor).
  Directory sync stores the SIDs of the users it syncs.
- Renaming an account (or, for local accounts, the machine) keeps the user and
  its second factors.
- A **new account that reuses a name**, such as a new employee who gets a
  former employee's user name, is a new user. It enrolls its own second factor
  and can never use the old one. Both users are listed under the same name;
  the user page shows each one's SID. Delete the old one when it is no longer
  needed.

### An account was recreated

A recreated account (deleted and created again, or moved to another domain)
has a new SID, so it is a new user without a second factor. If the same person
uses it, give it the old user's second factors instead of enrolling again:

1. Open the **old** user, then **⋯ → Move second factors to another user**.
2. Search for the new user and select it. It appears after its first sign-in,
   after a directory sync, or when you add it by hand.
3. Optionally tick **Delete … afterwards**.

The new user then signs in with the same authenticator app or YubiKey. If it
already had second factors, it keeps them and its primary one. Offline sign-in
is set up again at the new user's next online sign-in on each machine.

A YubiKey stores time- and counter-based codes under the account's name
(`username@domain`). They only work for the new user if it has the same name;
otherwise enroll the YubiKey again.

The 2.0 Windows client sends no SID. It is matched by name and refused with
*several accounts with this name* once two users share it; update it.

### User states

| State | Meaning |
|---|---|
| Enrolled | Has at least one active second factor |
| Not enrolled | Will be asked to enroll at the next sign-in (if self-enrollment is on). For how long that can be put off is [a setting](#how-long-users-can-put-the-setup-off) |
| Locked | Too many wrong codes; unlocks after the lockout time or by an admin |
| Exempt | Signs in with the password only (break-glass and service accounts) |
| Disabled | Cannot pass the second factor; machines delete their offline secret for this user at the user's next online sign-in there |

### How long users can put the setup off

Users who need a second factor and have none are asked to set one up at every
sign-in. By default they can choose *Set up later* as often as they like, and
keep working with the password alone.

**Settings → Enrollment → Limit how long users can put it off** sets a number of
days. The setup screen then says how many are left. After that, *Set up later*
is gone: the user sets up a second factor or signs out.

- The time starts at the first sign-in that asks the user while the limit is on,
  also for users who put it off before. It is the same time on all machines,
  and the server keeps it.
- With **0 days**, users set it up at their next sign-in.
- Changing the number counts from the same start. Turning the limit off forgets
  the time of all users; turning it on again gives everyone the full number.
- A user whose last second factor you remove after the time is over sets up a new
  one at the next sign-in. There are no new days.
- It needs client 2.6.0 or later. Older clients keep offering *Set up later*.
- Before you turn it on, make sure that users *can* enroll there: the setup
  screen offers authenticator apps and YubiKeys (OATH). If a policy allows only
  Yubico OTP, users whose time is over cannot sign in until you add one for them.

If it keeps someone out, for example because the setup does not work on their PC,
they can set it up on another one. Or add a second factor on their page, or make
them *exempt* for a while. See also the
[known limits](../architecture/security.md#known-limits).

### Lockouts

After *N* wrong codes in a row (**Settings → Wrong codes**) the user is locked
for the configured time. The lockout counts across all machines. Unlock a user
early on the user's page with **Unlock**.

### A user lost their phone or YubiKey

1. Open the user and remove the lost second factor.
2. Click **Enrollment code** and give the user the code (for example by
   phone after verifying their identity). It is valid for 24 hours and one
   enrollment.
3. At the next Windows sign-in the user enrolls the new device with that code.

If their PC has no network now, give them the machine's
[recovery code](recovery.md#recovery-code) for one sign-in.

Adding a second factor from a workstation needs an enrollment code when the
user already has one. Otherwise anyone who learned the password could register
their own authenticator.

### Users add more second factors themselves

With **Settings → Enrollment → Users add more second factors themselves** on
(off by default), users add an authenticator app or a YubiKey on their own:
Start menu → **DoubleCheck - Add a second factor**. They first confirm with a
second factor they already have: a code from an authenticator app, or their
YubiKey (the window reads the code from a time- or counter-based key, and a
touch-type key types its code into a field). That code
is checked like a sign-in: wrong codes count towards the lockout, and the same
code is never accepted twice. A correct code allows one enrollment within ten
minutes.

This does not help a user who lost their only second factor: they have nothing
to confirm with, and need an enrollment code from you.

You can also enroll an authenticator app or YubiKey OATH credential directly
in the console: **Add** on the user's page shows a QR code to scan while the
user is with you.

### Break-glass accounts

Keep a way to sign in when something is broken, and test it regularly:

- **When the server is down** and a machine has no offline secret: a local
  administrator per machine, managed by Windows LAPS (see
  [The account managed by Windows LAPS](#the-account-managed-by-windows-laps)).
  No other account signs in with its password alone then.
- **When second factors do not work, but the server does:** a domain account
  that is **exempt** from the second factor, with a long password kept in a
  safe. It does not work while the server is down, because the machine asks the
  server whether an account is exempt.

A local account cannot be exempted before it has signed in once, because
DoubleCheck only learns about it then; use LAPS or the *Password only* setting
for local break-glass accounts. Only LAPS works without the server.

The Windows password tile is hidden on protected machines, so these accounts
sign in on the DoubleCheck tile too; if that tile itself does not work, see
[When nobody can sign in](recovery.md).

## Machines

**Machines** lists every registered Windows client with its last contact, IP
address, client version and whether it reported a TPM.

A machine whose client is older than the server is marked *Outdated*, and
**Outdated client** lists only those; the overview shows how many there are.
Server and client are released together with the same version number.

Clients from 2.7.0 on update themselves from your server, unless you turn off
**Settings → Keep clients up to date**. Then use **Update now** on the machine's page, or **Update all
now** in the list of outdated clients. The machine installs the update the next
time it checks in (*Update waiting*), without a restart. *Update failed* means
that the old client is still there and working; the machine's page shows why.
See [Automatic updates](../deployment/windows-client.md#automatic-updates).

On machines with an older client, install the MSI of the server's version once
(see [Upgrade](../deployment/windows-client.md#upgrade)). These report their
version only when a sign-in or lock screen appears, so they stay marked until
then. Clients up to 2.6.0 cannot tell their real version: the console shows
*not reported* for them.

A machine whose clock is more than 30 seconds from the server's is marked
(*Clock 2 minutes behind*). Signing in online works regardless, because codes
are checked against the server's clock; offline sign-in with an authenticator
app needs the machine's clock to be right (a YubiKey does not). If the console itself warns that the server's clock differs
from your computer's, check the server first: a server with a wrong clock
rejects the codes of every authenticator app.

- **Block machine:** the server rejects the machine's requests; users there
  cannot pass the second factor online. Use it for lost or stolen devices.
- **Remove:** deletes the machine, its credential and its local accounts with
  their second factors. Its users cannot pass the second factor online until it
  registers again: uninstall the client there and install it with a valid
  [enrollment token](../deployment/windows-client.md#enrollment-tokens), or pass
  the token when you upgrade it. Remove the machine first: while it is still
  registered, it deletes a new token unused. A blocked machine does not register
  again and stays blocked.

## New server versions

When a newer DoubleCheck release exists, the **Overview** says so, with its
version and a link to the release notes. The server does not update itself:
[update it](../deployment/docker.md#update) ([on Windows
Server](../deployment/windows-server.md#update)) when it suits you. The machines
then [follow by themselves](../deployment/windows-client.md#automatic-updates).

For this, the server asks GitHub (`api.github.com`, HTTPS) once a day, the first
time about a minute after it starts. The request says nothing about your
installation; see
[Outgoing connections](../architecture/security.md#outgoing-connections).

- The check is on by default, also after an update from a version without it.
  Turn it off under **Settings → Tell me when a new server version is
  available**. The server then no longer contacts GitHub, and the notice is
  gone.
- Without internet access everything else works as usual, and the console shows
  no error. The server's log has one line a day about the failed check; turn it
  off to avoid that.
- Pre-releases are not announced, and development builds do not check.
- In multi-tenant mode, only platform administrators see the notice and have
  the switch (**Settings** in the platform console). Tenants cannot update the
  server.

## Administrators and roles

| Role | Can |
|---|---|
| Owner | Everything, including managing administrators |
| Administrator | Users, machines, tokens, directory sync, policies, settings |
| Viewer | Read everything, change nothing (help desk, auditors) |

There is always at least one enabled owner. Changing another administrator's
password signs them out everywhere.

## Console sign-in

Protect the console with its own second factor: **Account and sign-in → Set
up two-factor sign-in**, scan the QR code, confirm a code. Afterwards the
console asks for a code after the password.

If an administrator loses access, another owner can set a new password. If no
owner can sign in, use the command line on the server:

```bash
doublecheck admin reset --email owner@example.com --password "a new long password" --disable-mfa
```

## Activity

**Activity** records every second-factor check at a Windows sign-in (with the
machine and IP address), enrollments, offline grants, directory syncs, and
every change made in the console. Sign-ins show as two checks: the first stands
for the Windows password, the second for the DoubleCheck code.

Entries are kept for 365 days by default (`DOUBLECHECK_AUDIT_RETENTION_DAYS`).
