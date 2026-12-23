# Security model

## What DoubleCheck protects against

- **Stolen or guessed Windows passwords:** a sign-in also needs a code from a
  device the user holds.
- **Choosing another sign-in option:** at sign-in and unlock, locally and over
  Remote Desktop, the client hides the Windows password tile and every other
  sign-in option that would skip the second factor. Remote Desktop
  credentials (Network Level Authentication) go through DoubleCheck instead of
  signing in directly. See [Sign-in options](#sign-in-options).
- **Guessing codes:** per-user lockout after N wrong codes (shared by all
  machines; a right code in a request that raced the locking ones does not
  count), rate limits per machine and per IP address (an IPv6 /64 counts as
  one address), and codes that are only valid for ±30 seconds. Offline, each
  machine counts wrong codes per user: after three, every try waits longer
  (up to an hour), and after twenty the offline secret is deleted.
- **Replayed codes:** every accepted TOTP time step, HOTP counter and Yubico
  OTP counter is stored; the same code is never accepted twice, also not by
  two requests racing each other.
- **Attackers adding their own second factor:** a workstation can only enroll
  a factor for a user who has none, or with a one-time enrollment code. The
  code comes from an administrator or, if the organization allows users to add
  factors themselves, from `/client/enroll/confirm` after a correct code of one
  of the user's own factors. That check counts towards the lockout like a
  sign-in, so the password or the machine's credential alone is never enough.
- **Database theft:** second-factor secrets, YubiKey keys and directory
  credentials are encrypted (AES-256-GCM) with a per-tenant key, which is
  encrypted with the master key. The master key is not in the database.

## Keys and secrets

| Secret | Stored as |
|---|---|
| Master key | File (`master.key`, single mode) or environment/secret store; never in the database |
| Tenant data key | Encrypted with the master key, bound to the tenant ID |
| TOTP/HOTP seeds, YubiKey AES keys and private IDs | Encrypted with the tenant key, bound to tenant, column and row |
| Directory bind password / Entra client secret | Encrypted with the tenant key |
| Admin passwords | bcrypt (cost 12) |
| Console sessions, machine credentials, enrollment tokens | SHA-256 of 256-bit random values |
| Recovery codes of machines | Encrypted with the tenant key; the machine only gets a salted SHA-256 (see [below](#recovery-codes)) |
| Enrollment codes | SHA-256, single use; 24 hours from an administrator, 10 minutes after the user's own code |

Binding ciphertexts to their row means a database attacker cannot, for example,
copy a known TOTP seed onto another user's row.

## Console

- Cookie session (`HttpOnly`, `Secure` behind HTTPS, `SameSite=Strict`) plus a
  required `X-Requested-With` header on writes (CSRF).
- Optional TOTP for administrators, with replay protection (also against the
  same code in parallel requests). Five wrong codes lock code sign-in for that
  administrator for 15 minutes, counted in the database across IP addresses
  and replicas.
- The stored directory bind password or Entra client secret is only used for
  the server, bind account and certificate check (or Entra tenant and app) it
  was entered for. Changing any of them in the console asks for it again, so a
  console administrator cannot have it sent to a server of their own.
- Content Security Policy without inline scripts, `frame-ancestors 'none'`.
- Every request is validated against the OpenAPI schema before it reaches a handler.
- Failed sign-ins take the same time whether the account exists or not.
- Roles: owner, administrator, viewer (read-only), per tenant. In multi mode
  platform administrators may open every tenant as its owner; other accounts
  only the tenants they were given. A tenant owner can only reset the password
  of, or disable, accounts that manage no other tenant, and can only add new
  accounts: emails are not verified, so only a platform administrator can give
  an existing account access to another tenant. Platform administrators see
  every tenant's data. Nobody changes their own role, and the main platform
  administrator (the first) cannot be demoted, disabled, removed or given a
  new password by others, so the service always has one.

## Outgoing connections

Besides its database, the server opens only these connections:

| To | When | What it sends |
|---|---|---|
| Your domain controllers, or Microsoft Entra ID (`login.microsoftonline.com`, `graph.microsoft.com`) | Only with [directory sync](../guides/directory-sync.md) set up | The credentials you entered for it, and queries for users and groups |
| `login.microsoftonline.com` | Only with [Microsoft MFA](../guides/microsoft-mfa.md) on the phone | Nothing about users: it fetches Microsoft's public keys. The phone's browser signs in there itself |
| Your Network Policy Server (RADIUS, UDP) | Only with Microsoft MFA through such a server | The name of the user who signs in, and the code Microsoft asked for. Never the Windows password |
| GitHub (`api.github.com`) | Once a day, unless you [turn it off](../guides/administration.md#new-server-versions) | A request for the latest DoubleCheck release |

The request to GitHub has no host name, ID, version or number of users, and its
`User-Agent` is only `DoubleCheck`. GitHub does see the public IP address it
comes from, so it can tell that someone there uses DoubleCheck.

The answer is only used to show a notice. The server downloads and installs
nothing, takes only a version number from the answer, and makes the link to the
release notes itself. Someone who forges the answer can announce a version that
does not exist or hide a new one, no more. The notice is shown to signed-in
administrators who can update the server; the public `/meta` does not have it.

## Windows client

- The second factor starts only after Windows accepted the password (see
  [Password check](windows-client.md#password-check)). At the sign-in screen,
  knowing a user name is not enough to reach the code prompt or to lock an
  account's second factor with wrong codes.
- The machine credential identifies the machine and its tenant. It is stored in
  `HKLM\SOFTWARE\DoubleCheck\2FA`.
- The enrollment token is deleted from the registry after registration, or
  unused if the machine is already registered. So a machine that an administrator
  removes cannot register again by itself.
- A machine replaces its credential only when the server answers that it does
  not know it (401 with the code `unknown_machine`), and only once the new
  registration succeeded. An unreachable server, a proxy's error or a blocked
  machine changes nothing.
- Offline secrets are sealed with a TPM key (DPAPI fallback) in a registry key
  readable only by SYSTEM and Administrators. See
  [Offline sign-in](../guides/offline-sign-in.md#what-this-trusts).
- The client falls back to offline checking only if the server cannot be
  reached at all; a rejection from the server is final. A 502, 503 or 504 without
  the server's `X-Server-Time` header comes from a proxy whose server is down and
  counts as not reached. That gives an attacker nothing new: whoever can forge
  it can also cut the connection.
- A [policy](../guides/policies.md#when-to-ask-for-the-code) can let an unlock
  skip the second factor. Where signing in asks, the client only does so for the
  account's own session, when that session began with a second factor on this
  machine, and records the time of
  each second factor under `HKLM\SOFTWARE\DoubleCheck\2FA\Sessions`, which only
  SYSTEM and administrators can write.
- A policy can also ask at one place only, at the computer or over Remote
  Desktop. The client decides where a sign-in happens and tells the server; when
  Windows' answers do not agree, the second factor is needed if either place asks
  (see [the client](windows-client.md#at-the-computer-or-over-remote-desktop)).
- The account that Windows LAPS manages has no second factor of its own. By
  default its (unique, rotating) password is enough; with *technician's code*
  the person using it proves who they are with their own second factor, and
  the sign-in is recorded under their name.

### Client updates

The [updater](../deployment/windows-client.md#automatic-updates) installs an MSI
as SYSTEM, so whoever decides what it installs controls every machine. That is
not the server:

- **Every client is signed** (RSA-3072, SHA-256) when a release is built. No
  server has the key. The client has the public keys built in and checks the
  signature, which covers the version, the size and the SHA-256 of the MSI. Someone who takes over a DoubleCheck server or the
  network cannot make machines install a program of their own.
- **GitHub builds and signs the MSI.** The key is a secret that only the signing
  job of a release can read. Someone who takes over the maintainer's GitHub
  account can still release a signed client of their own, so updates are as
  trustworthy as that account. A reserve key that is not on GitHub can then
  replace the stolen one.
- **No way back:** the updater and the MSI refuse an older version, so a signed
  client with a known flaw cannot be put back.
- The MSI is downloaded to a folder that only SYSTEM and administrators can
  open.
- The server decides *when* a machine updates, so a server that was taken over
  can withhold updates.
- The MSI has no Authenticode signature. Windows shows an unknown publisher when
  someone installs it by hand.

### Recovery codes

A [recovery code](../guides/recovery.md#recovery-code) replaces the second
factor for one sign-in at one machine, without the server. How it works is
public, so nothing in it depends on being hidden:

- **The server makes the code** at random: 20 characters, about 98 bits. The
  machine stores only its SHA-256, salted with the code's ID. Reading the
  registry or the disk does not lead to the code, and no key in the client
  could produce one. Guessing is hopeless, so wrong codes are not counted.
- **The Windows password comes first,** as for every second factor. The code
  alone opens nothing.
- **It works once.** The machine deletes the hash before it lets the user in;
  of several sign-in screens that check it at the same moment, one succeeds.
  Afterwards the same code only unlocks the session it started, for the same
  account. Without that, a user without a network would be locked out by the
  first screen lock.
- **A code that was shown does not last.** The server offers the machine a new
  one at its first contact after 24 hours. It keeps the old one until the
  machine confirms the new one, so the console never loses the code of a
  machine that is offline.
- **It gives administrators no new power:** whoever may show a code may also
  exempt a user from the second factor. Showing and using codes is in the audit
  log; a use without a network is reported later, by the machine's word.
- **Local administrators** can replace the stored hash with one of their own.
  They can turn DoubleCheck off as well (see [Known limits](#known-limits)).
- Someone who restores an old image of the disk gets the used code's hash back.
  They still need that code and the Windows password.

### Sign-in options

Every credential provider on the sign-in screen is a separate way in. Windows'
own password provider stays available under *Sign-in options* next to a
third-party provider and signs in with the password alone. So the client
installs a credential provider filter that, at sign-in and unlock, hides the
options that need nothing besides the password:

| Sign-in option | Second factor? | Default |
|---|---|---|
| DoubleCheck | Yes | Shown |
| Smart card, including virtual smart cards and PIV keys | Yes: the card and its PIN, no password involved | Hidden, because a YubiKey is a smart card reader too: Windows would switch to this option when a user connects the key for DoubleCheck. Allow it with `AllowedProviders` where smart cards are used |
| FIDO2 security key (Microsoft Entra accounts) | Yes: the key and its PIN or fingerprint | Shown |
| Windows Hello PIN, face, fingerprint | Not in general: a PIN on a local account can be reset on the sign-in screen with the account password, and a convenience PIN only unlocks the stored password | Hidden |
| Windows password, picture password, web sign-in, other third-party providers | No, or not DoubleCheck's | Hidden |

With **Windows Hello for Business** (keys in the TPM, PIN reset protected by
Microsoft Entra ID), Hello is a second factor of its own. You can allow its
providers with `AllowedProviders` ([deployment](../deployment/windows-client.md#sign-in-options)).
Those sign-ins then do not go through DoubleCheck: no DoubleCheck audit entry,
lockout or enrollment. The same applies to smart cards and security keys.

The filter does not touch changing a password (an expired password must stay
changeable) or CredUI prompts. A Remote Desktop password credential is
handed to DoubleCheck, which asks only for the second factor.

## Known limits

- **Safe Mode is a break-glass path by default.** With `SafeModeBreakGlass`
  = 1 the filter hides nothing in Safe Mode. Anyone at the console who knows a
  password can start Safe Mode (for example *Shift* + *Restart* on the sign-in
  screen) and sign in without the second factor. Set `SAFE_MODE_BREAK_GLASS=0`
  where console access is a concern, test it on your Windows version (Windows
  may not load DoubleCheck in Safe Mode at all), and plan the
  [other ways in](../guides/recovery.md).
- **Local administrators can turn the protection off** (`TwoFAEnabled`,
  `HideOtherProviders`, `AllowedProviders`, uninstall), as they can for any
  local security software. The
  [recovery script](../guides/recovery.md#the-recovery-script) makes
  the same changes and needs the same rights. Without BitLocker, anyone who can
  start the machine from another disk can make them too. Administrators can also
  change the LAPS policy values the
  client reads to tell which account LAPS manages, and the recorded time of the
  last second factor.
- **The LAPS-managed account signs in with its password alone when the server
  cannot be reached**, also in *technician's code* mode: it is the break-glass
  account. Whoever knows the current LAPS password and can keep the machine
  from reaching the server gets in without a second factor.
- **A place that does not ask is protected by the password only.** With *Don't
  ask* at the computer, that includes a virtual machine's console in the
  hypervisor and programs such as TeamViewer or VNC. Somebody who signed in there
  can also reach what the machine's users over Remote Desktop can, within their
  Windows rights.
- **An unlock that skips the second factor is protected by the password only.**
  With *Ask after a set time* or *Don't ask*, someone who knows the password and reaches
  the locked machine in time unlocks the session.
- **Only the sign-in screen is covered.** Other Windows logons check the
  password only: network sign-ins (file shares, WinRM/PowerShell remoting)
  and logons from an existing session (`runas`, UAC credential prompts).
  Restrict them with Windows policy. Remote Desktop
  credentials that are not passwords (for example Remote Credential Guard)
  are not passed to DoubleCheck. Their provider stays hidden unless it is in
  `AllowedProviders`.
- **Pre-logon access providers** (PLAP, such as VPN "start before logon") are
  not filtered.
- **`TwoFARequireForRdp` = 0** leaves the password tile available in Remote
  Desktop sessions, so anyone who can reach the machine over RDP with a
  password gets in.

- **The machine credential is readable by local users.** RegisterUI runs in
  the user's session and uses the machine credential from
  `HKLM\SOFTWARE\DoubleCheck\2FA`, so that key cannot be restricted to SYSTEM
  today. A local user who reads it can call the client API as that machine:
  look up whether accounts exist and are enrolled, try codes (rate-limited and
  subject to lockout, which can lock a victim out), and enroll a first factor
  for accounts that have none. It cannot read secrets or bypass the second
  factor of enrolled users. *Planned fix:* the credential provider (SYSTEM)
  requests a short-lived enrollment ticket scoped to the signed-in user and
  hands only that to RegisterUI; then the key can be locked down.
- **Self-enrollment trusts the Windows password.** A user without a second
  factor enrolls one right after entering the password. Whoever knows the
  password of a not-yet-enrolled account can enroll first. Roll out with
  *Enrolled users only*, enroll accounts quickly, or turn self-enrollment off
  and enroll in the console.
- **Enrollment can be put off, without a limit by default.** A user without a
  second factor can choose *Set up later* at every sign-in, and so can anyone
  who knows that user's password. Set a
  [limit](../guides/users.md#how-long-users-can-put-the-setup-off).
  Until it is reached, the desktop also starts when RegisterUI is ended,
  crashes or cannot reach the server, so that a fault in it locks nobody out.
  An enrolled user's second factor is not affected: the sign-in screen has
  checked it by then.
- **The limit is enforced in the user's own session.** Windows has signed the
  user in when the setup appears. After the limit, the desktop does not start
  without a second factor, also when RegisterUI is ended or the network is
  unplugged. But someone with the password can open Task Manager from
  *Ctrl*+*Alt*+*Del* and start programs from there. Where that matters, turn
  self-enrollment off and enroll in the console: then the sign-in screen itself
  refuses users without a second factor. The limit needs client 2.6.0 or later;
  older clients keep offering *Set up later*. It applies at sign-ins, not when
  a session is unlocked, and not to sign-in options that bypass DoubleCheck.
- **Microsoft MFA on the phone trusts Microsoft's signed answer.** It counts only with
  a valid signature, for this tenant, app and sign-in, for the account at the PC (by its
  ID, not its name), with MFA done, once, and while the PC waits. It must come from the
  browser whose user pressed the button on the page that names the PC. What remains:
  someone who knows the password can send the link to the user and hope that they press the
  button and sign in, and a phone whose browser stays signed in at Microsoft may not be asked
  for MFA again. See [its limits](../guides/microsoft-mfa.md#limits-of-the-sign-in-on-the-phone).
- **Microsoft MFA through a Network Policy Server is as safe as that server.** It is set to accept
  users without checking a password, so without Microsoft's extension it would
  accept everyone. DoubleCheck refuses every answer while the server accepts a user
  that does not exist, and an approval that comes faster than a person can tap.
  A server that refuses unknown users by itself and lost its extension
  is noticed by the second check only. See
  [Microsoft MFA](../guides/microsoft-mfa.md#how-doublecheck-notices-a-server-that-does-not-ask).
- **A notification can be approved by mistake.** Microsoft's extension
  asks users of Microsoft Authenticator for a code, unless it is set to send notifications
  or the user has no code set up. A notification shows no number to compare, so someone
  who knows the password can hope for a thoughtless tap. Refused notifications count as wrong codes and lock the account.
- **Offline secrets on machines without a TPM** can be read by local
  administrators of that machine. Require a TPM for offline sign-in.
- **Rate limits are per replica.** With N replicas an attacker gets N times the
  per-IP budget; account lockouts are enforced in the database and are not affected.
- **No master-key rotation yet.**

## Reporting a vulnerability

Report security issues privately, not in a public issue. See
[SECURITY.md](../../SECURITY.md).
