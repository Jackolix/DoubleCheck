# Administration

## Users

A user is a Windows account (`DOMAIN\username`, or `username` for local
accounts). Users appear in three ways:

- **At first sign-in** on a protected machine, when *Accept Windows accounts
  DoubleCheck does not know yet* is on (the default).
- **Directory sync** from Active Directory or Entra ID.
- **By hand** under **Users → Add user**.

Names are compared case-insensitively, the way Windows does.

### User states

| State | Meaning |
|---|---|
| Enrolled | Has at least one active second factor |
| Not enrolled | Will be asked to enroll at the next sign-in (if self-enrollment is on) |
| Locked | Too many wrong codes; unlocks after the lockout time or by an admin |
| Exempt | Signs in with the password only (break-glass and service accounts) |
| Disabled | Cannot pass the second factor; machines delete their offline secret for this user at the user's next online sign-in there |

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

Adding a second factor from a workstation always needs an enrollment code
when the user already has one. Otherwise anyone who learned the password could
register their own authenticator.

You can also enroll an authenticator app or YubiKey OATH credential directly
in the console: **Add** on the user's page shows a QR code to scan while the
user is with you.

### Break-glass accounts

Keep at least one local administrator account per machine (or one domain
account) that is **exempt** from the second factor, with a long password kept
in a safe. Use it when the server is down and a machine has no offline secret,
and test it regularly. The Windows password tile is hidden on protected
machines, so the exempt account signs in on the DoubleCheck tile too; if that
tile itself does not work, see
[Recovery](../deployment/windows-client.md#recovery).

## Machines

**Machines** lists every registered Windows client with its last contact, IP
address, client version and whether it reported a TPM.

- **Block machine:** the server rejects the machine's requests; users there
  cannot pass the second factor online. Use it for lost or stolen devices.
- **Remove:** deletes the machine and its credential. It has to register again
  with an enrollment token.

## Administrators and roles

| Role | Can |
|---|---|
| Owner | Everything, including managing administrators |
| Administrator | Users, machines, tokens, directory sync, settings |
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
