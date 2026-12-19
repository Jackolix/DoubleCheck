# Policies

A policy decides whether, how and how often the second factor is asked at the
Windows sign-in. It never decides whether someone may sign in at all: logon
hours, allowed workstations and device compliance stay with Active Directory,
Group Policy and Intune (see
[ADR 0002](../adr/0002-account-identity-and-policy-scope.md#scope)).

Every server has a **default policy**. Members of directory groups can get a
policy of their own, for example stricter rules for administrators.

## What a policy sets

| Setting | Choices |
|---|---|
| Who needs a second factor | *Everyone*; *Enrolled users only* (for a rollout); *Nobody* |
| Allowed second factors | Authenticator app, YubiKey (time-based, counter, touch) |
| Unlocking | Ask *every time*; only *after a while* (the last second factor on that machine is older than *N* minutes); *never* |
| Remote Desktop | *Like at the machine*; *always ask* |
| Offline sign-in | Allowed or not, only with a TPM, and for how many days. See [Offline sign-in](offline-sign-in.md) |

Local accounts, enrollment, lockouts and machine registration are the same for
everyone and stay under **Settings**.

### Unlocking

Signing in always asks for the second factor. The unlock setting is about a
session that is already signed in and locked:

- **Every time** (default): unlocking asks like a sign-in.
- **After a while:** unlocking within *N* minutes of the user's last second
  factor on that machine needs the password only.
- **Never:** the password unlocks the session.

The exception applies only to the user's own session, and only when that
session was signed in with a second factor (or passed one since). Another user
who signs in on the lock screen is asked as at any sign-in. While the server
cannot be reached, the machine follows the rule it last received for that
user.

### Remote Desktop

With **Always ask**, the unlock exception does not apply inside a Remote
Desktop session: unlocking there asks for the second factor every time.
Connecting over Remote Desktop is a sign-in and always asks. The password comes
from the Remote Desktop client, so only the code is missing:

![Sign-in screen in a Remote Desktop session: the user name is filled in, the verification code is asked for](../images/signin-rdp.png)

## Policies for directory groups

Group policies need [directory sync](directory-sync.md): a policy applies to
the members of one or more groups of Active Directory or Entra ID.

1. **Policies → Add policy.** A new policy starts as a copy of the default one.
2. Name it, search for the groups and add them. Members of nested groups count.
3. Change what should differ and save.

The list is tried from the top: **the first policy that matches a user
applies**, and users that match none follow the default policy. Use the arrows
to change the order. Each group shows how many DoubleCheck users are in it as
of the last sync.

Group members are read at every directory sync, and right after you add a group
to a policy. A user who joins a group follows its policy after the next sync.
Only users that directory sync manages can be members; accounts DoubleCheck
does not know yet, local accounts and users added by hand follow the default
policy.

The user's page shows which policy applies to them.

### Asking only the members of some groups

Set the default policy to *Nobody* and add a policy with *Everyone* for the
groups that should be asked. When you choose *Nobody* in the default policy,
**Save and add a group policy** does both in one go.

Everyone else then signs in with the password alone: users in none of those
groups, accounts DoubleCheck does not know yet (for example new test
accounts) and, unless **Settings → Local accounts** already says *Password
only*, local accounts on every machine. A user who is left out of a group is
not asked either, so the policy list shows a warning while the default policy
asks nobody.

## Examples

| Goal | Policy |
|---|---|
| Roll out department by department | Default: *Enrolled users only*. Policy "Finance" for the finance group: *Everyone* |
| Stricter rules for administrators | Policy "Administrators" at the top: unlocking *every time*, Remote Desktop *always ask*, no offline sign-in |
| Second factor only for administrators and remote staff | Default: *Nobody*. Policy "MFA" for those groups: *Everyone* |
| Shared shop-floor terminals that lock often | Policy for that group: unlocking *after 30 minutes* |
