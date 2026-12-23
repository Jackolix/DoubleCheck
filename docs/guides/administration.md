# The console

The **Overview** shows how many users have a second factor, the checks of the last
days, and what needs your attention:

![Overview page of the web console: 9 of 11 users can pass the second factor, a chart of second-factor checks over 14 days, and recent activity](../images/console-overview-light.png)

Under **Machines** it shows how many PCs were connected in the last 24 hours, how
many have a [recovery code](recovery.md#recovery-code), and how many can check
the codes of at least one user [offline](offline-sign-in.md). PCs that were not
in contact for 7 days or have no recovery code are also listed under *Needs
attention*. Click a number's link for the list of PCs. Blocked PCs do not count.

The offline number says which PCs were given a secret that was not revoked. The
server does not know when a secret has since expired on a PC.

For what you manage in the console, see [Users](users.md), [PCs](machines.md) and
[Policies](policies.md).

## New server versions

When a newer DoubleCheck release exists, the **Overview** says so, with its
version and a link to the release notes. The server does not update itself:
[update it](../deployment/docker.md#update) ([on Windows
Server](../deployment/windows-server.md#update)) when it suits you. The PCs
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
PC and IP address), enrollments, offline grants, directory syncs, and
every change made in the console. Sign-ins show as two checks: the first stands
for the Windows password, the second for the DoubleCheck code.

Search for a user, a machine or an administrator by name, or part of it, and
narrow the list by kind of activity and result. The search looks at the names
as the entries show them (`CORP\jdoe`), not at display names.

Entries are kept for 365 days by default (`DOUBLECHECK_AUDIT_RETENTION_DAYS`).
