# Policies

A policy decides whether, where and how often the second factor is asked at the
Windows sign-in. It never decides whether someone may sign in at all: logon
hours, allowed workstations and device compliance stay with Active Directory,
Group Policy and Intune (see
[ADR 0002](../adr/0002-account-identity-and-policy-scope.md#scope)).

Every server has a **default policy**. Groups of users and machines can get
policies of their own, for example stricter rules for administrators or other
rules for terminal servers.

![List of policies in the console: administrators, terminal servers, finance, and the default policy for everyone else](../images/console-policies-light.png)

## What a policy sets

| Setting | Choices |
|---|---|
| Who needs a second factor | *Everyone*; *Enrolled users only* (for a rollout); *Nobody* |
| Allowed second factors | Authenticator app, YubiKey (time-based, counter, touch), and [Microsoft MFA](microsoft-mfa.md) once it is set up |
| When to ask for the code | For the computer and for Remote Desktop: at sign-in and at unlocking. See [below](#when-to-ask-for-the-code) |
| Offline sign-in | Allowed or not, only with a TPM, and for how many days. See [Offline sign-in](offline-sign-in.md) |

Local accounts, enrollment, lockouts and machine registration are the same for
everyone and stay under **Settings**.

### When to ask for the code

A policy has the same two questions for two places:

| | At the computer | Remote Desktop |
|---|---|---|
| **Signing in** | *Ask* or *Don't ask* | *Ask* or *Don't ask* |
| **Unlocking** | *Always ask*, *Ask after a set time* or *Don't ask* | the same choices |

The default asks everywhere, every time. Below the choices, the console says
in a sentence what they mean together.

**At the computer** is the machine's own screen. For a virtual machine that is
its console in Proxmox, Hyper-V or VMware. DoubleCheck cannot tell programs that
show and control this screen, such as TeamViewer or VNC, from somebody sitting
there. With *Don't ask*, whoever reaches the screen in one of these ways needs
only a Windows password.

**Remote Desktop** is every remote session, also on a terminal server. The
password comes from the Remote Desktop client, so only the code is missing: the
sign-in screen shows the user name, and the boxes for the code below it:

![Sign-in screen in a Remote Desktop session: the user name is filled in, with six boxes for the code below it](../images/signin-rdp.png)

**Signing in** starts a session or connects to one over Remote Desktop. Where
it does not ask, unlocking does not ask either, and users without a second
factor are not told to set one up there.

**Unlocking** is about a session that is already signed in and locked:

- **Always ask** (default): like a sign-in.
- **Ask after a set time:** for *N* minutes after the user's last code on that
  machine, the password is enough. Then unlocking asks for the code again.
- **Don't ask:** the password unlocks the session.

Where signing in asks, unlocking skips the code only in the user's own session,
and only when that session was signed in with a second factor (or passed one
since). Another user who signs in on the lock screen is asked as at any sign-in.

While the server cannot be reached, the machine follows the rules it last
received. If Windows does not say clearly where a session is shown, the code is
needed if either place asks for it.

Clients up to 2.7.0 ask at sign-in if either place does, and may ask more often
at unlocking. Update the client on a machine before you rely on *Don't ask*
there.

## Who and where a policy applies

A policy applies to **users**, to **machines**, or to both:

- **Only groups:** to the members of these groups, on every machine.
- **Only machines:** to everyone who signs in there, including local accounts
  and accounts DoubleCheck does not know yet.
- **Both:** to the members of these groups, on these machines.

To add one:

1. **Policies → Add policy.** A new policy starts as a copy of the default one.
2. Name it and add groups, machines or both. Members of nested groups count.
3. Change what should differ and save.

The list is tried from the top: **the first policy that matches applies**, and
a sign-in that matches none follows the default policy. Use the arrows to
change the order.

**Groups** need [directory sync](directory-sync.md). Each one shows how many
DoubleCheck users are in it as of the last sync. Members are read at every
directory sync, and right after you add a group to a policy. A user who joins a
group follows its policy after the next sync. Only users that directory sync
manages can be members.

**Machines** need no directory. A machine that is removed from DoubleCheck stays
in the policy, marked *removed*. If it registers again, it is a new machine: add
it to the policy again.

The user's page shows which policy applies to them, and which other ones do on
certain machines. Settings for single accounts come first: users exempt from
the second factor, local accounts with *Password only*, and the account that
Windows LAPS manages keep their own rules.

### Terminal servers: ask over Remote Desktop only

1. **Policies → Add policy**, for example "Terminal servers".
2. Add the terminal servers under **Machines**.
3. Under **When to ask for the code**, set *At the computer → Signing in* to
   *Don't ask* and leave *Remote Desktop* at *Ask*:

   ![Policy for terminal servers: signing in at the computer does not ask, Remote Desktop asks](../images/console-policy-ask-light.png)

4. Move the policy above others that match the same users, for example one for
   administrators, unless those should still ask at the console.

Remote sessions then ask for the code, and the server's console needs only the
password. Restrict who can open that console: see the note about virtual
machines above.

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
| Stricter rules for administrators | Policy "Administrators" at the top: *Ask* and *Always ask* at both places, no offline sign-in |
| Second factor only for administrators and remote staff | Default: *Nobody*. Policy "MFA" for those groups: *Everyone* |
| Shared shop-floor terminals that lock often | Policy for that group: At the computer, unlocking *Ask after a set time*, 30 minutes |
| Terminal servers that ask only over Remote Desktop | Policy for those machines: at the computer *Don't ask*. See [above](#terminal-servers-ask-over-remote-desktop-only) |
