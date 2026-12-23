# PCs

The console calls every PC with the DoubleCheck client a *machine*. This page is
about the list under **Machines**.

![List of PCs in the console with status, last contact, client version and the token they registered with](../images/console-machines-light.png)

**Machines** lists every registered Windows client with its last contact, IP
address, client version and whether it reported a TPM.

Narrow the list to PCs that were **Not seen for 7 days**, have **No recovery
code**, or can check a user's code themselves (**Offline sign-in**). These three
leave out blocked PCs. A PC has no recovery code when its client is too old, or
until its sign-in screen has reached the server.

## Client versions

A PC whose client is older than the server is marked *Outdated*, and
**Outdated client** lists only those; the overview shows how many there are.
Server and client are released together with the same version number.

Clients from 2.7.0 on update themselves from your server, unless you turn off
**Settings → Keep clients up to date**. Then use **Update now** on the PC's page, or **Update all
now** in the list of outdated clients. The PC installs the update the next
time it checks in (*Update waiting*), without a restart. *Update failed* means
that the old client is still there and working; the PC's page shows why.
See [Automatic updates](../deployment/windows-client.md#automatic-updates).

On PCs with an older client, install the MSI of the server's version once
(see [Upgrade](../deployment/windows-client.md#upgrade)). These report their
version only when a sign-in or lock screen appears, so they stay marked until
then. Clients up to 2.6.0 cannot tell their real version: the console shows
*not reported* for them.

## Wrong clocks

A PC whose clock is more than 30 seconds from the server's is marked
(*Clock 2 minutes behind*). Signing in online works regardless, because codes
are checked against the server's clock; offline sign-in with an authenticator
app needs the PC's clock to be right (a YubiKey does not). If the console itself warns that the server's clock differs
from your computer's, check the server first: a server with a wrong clock
rejects the codes of every authenticator app.

## Lost or retired PCs

- **Block machine:** the server rejects the PC's requests; users there
  cannot pass the second factor online. Use it for lost or stolen devices.
- **Remove:** deletes the PC, its credential and its local accounts with
  their second factors. Its users cannot pass the second factor online until it
  registers again: uninstall the client there and install it with a valid
  [enrollment token](../deployment/windows-client.md#enrollment-tokens), or pass
  the token when you upgrade it. Remove the PC first: while it is still
  registered, it deletes a new token unused. A blocked PC does not register
  again and stays blocked.
