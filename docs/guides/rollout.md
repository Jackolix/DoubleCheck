# Roll out in a company

From the first test to every PC, without locking anyone out. Each step can take as
long as you like: until a policy asks them, users sign in as before.

## 1. Prepare

- The server runs [over HTTPS](../deployment/https.md), under a name that all PCs
  can resolve, also laptops outside the office if they should sign in online there.
- It is [backed up](../deployment/backup.md).
- Two people are owners in the console, both with
  [two-factor sign-in](administration.md#console-sign-in).
- Users come from [Active Directory or Entra ID](directory-sync.md), so you can
  make policies for groups.
- Every PC has a local administrator managed by Windows LAPS, and you know the
  [ways in](recovery.md) when nobody can sign in.

## 2. Ask nobody yet

Under **Policies**, set *Who needs a second factor* in the default policy to
*Enrolled users only*. You can now install the client anywhere: users without a
second factor sign in with their password as before, and are not asked to set one
up.

## 3. Pilot

1. Pick five to ten people from different departments, some with laptops. Put them
   into a directory group, for example "DoubleCheck pilot".
2. Create an [enrollment token](../deployment/windows-client.md#enrollment-tokens)
   for the pilot and install the client on their PCs.
3. Add a policy for the group with *Everyone*. At their next sign-in, they
   [set up their second factor](for-employees.md).

Test on these PCs before you go on:

- sign in, lock and unlock, restart
- Remote Desktop, if you use it
- a laptop without a network, if you allow [offline sign-in](offline-sign-in.md)
- *Other user*, and changing an expired password
- a lost phone: [enrollment code](users.md#a-user-lost-their-phone-or-yubikey)
- the LAPS account, with the network cable unplugged
- a Windows update and an update of the client

Let the pilot run for a week or two.

> [!NOTE]
> The client supports Windows 11 x64. Terminal servers can have
> [their own policy](policies.md#terminal-servers-ask-over-remote-desktop-only), but
> Windows Server is not on the list of supported systems. Test the client there
> separately before you rely on it.

## 4. Install the client everywhere

With [Intune](../deployment/windows-client.md#intune),
[Group Policy](../deployment/windows-client.md#group-policy) or
[Configuration Manager](../deployment/windows-client.md#configuration-manager), in
waves. Use one token per wave: **Machines** then shows which wave a PC belongs to,
and you can stop one wave without touching the others.

![List of PCs in the console with status, last contact, client version and the token they registered with](../images/console-machines-light.png)

Still nobody else is asked for a code.

## 5. Tell people

Send the page [For employees](for-employees.md) a few days before it is their turn.
They need a phone with an authenticator app, or a YubiKey from you.

## 6. Require it, group by group

Add a policy with *Everyone* for one department after the other, or add groups to
the policy of the pilot. Its members set up their second factor at the next
sign-in.

- They can choose *Set up later* as often as they like. Set a
  [limit](users.md#how-long-users-can-put-the-setup-off) when you want an end
  to that.
- Enroll accounts quickly: until then, somebody who knows the password could do it
  instead of the user.

The **Overview** shows how many users have a second factor, and
**Users → Not enrolled** who is missing.

## 7. Finish

When only a few are left, set the default policy to *Everyone*. From then on it
also applies to new accounts. Check first that your
[break-glass accounts](users.md#break-glass-accounts) still get in.

Afterwards, the server [updates the clients](../deployment/windows-client.md#automatic-updates),
and you look at the [overview](administration.md) now and then.

## If something goes wrong

Set *Who needs a second factor* to *Nobody* in the policy. It applies at the next
sign-in, without changing anything on the PCs, as long as the server runs. For
everything else, see [When nobody can sign in](recovery.md).
