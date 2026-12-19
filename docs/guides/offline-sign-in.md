# Offline sign-in

Laptops are not always connected. With offline sign-in, a machine can check a
user's code itself while the server is unreachable.

## How it works

1. The user signs in online with the primary second factor: a typed code of
   an authenticator app, or a time-based YubiKey that the client reads. The
   code is checked by the server as usual.
2. If the tenant allows offline sign-in, the machine is allowed for this user
   (see below) and does not hold the secret yet, the server returns the secret
   of that second factor with the successful response and records an
   **offline grant**.
3. The machine seals the secret:
   - with a **TPM** key that cannot leave the chip (Microsoft Platform Crypto
     Provider), or
   - without a TPM, with Windows **DPAPI** (machine scope),

   and stores it under `HKLM\SOFTWARE\DoubleCheck\2FA\OfflineSecrets`, readable
   only by SYSTEM and Administrators.
4. When the server cannot be reached, the credential provider checks the code
   against the sealed secret. The same code is never accepted twice.

The sign-in screen says that the server cannot be reached and asks for a code:

![Windows sign-in screen with the message that the DoubleCheck server cannot be reached](../images/signin-offline.png)

With an authenticator app, the user types the code as usual. With a YubiKey,
the machine remembers from the server's last answer that the account signs in
with a time-based key, and whether the key wants a touch. It then asks for
the key and reads the code as it does online; nothing is typed.

The machine holds the secret of one second factor per user, the primary one.
A user whose primary second factor is a YubiKey signs in offline with that
key only. A code of another second factor that is typed online neither brings
a secret to the machine nor works offline.

A machine only falls back to offline checking when it **cannot reach the
server at all**. If the server answers (wrong code, locked account, blocked
machine), that answer is final. A reverse proxy that answers 502, 503 or 504
because the server behind it is down does not count as the server.

After the sign-in, DoubleCheck cannot find out whether the account still has to
set up a second factor. It says so and keeps trying; *Continue to desktop* goes
on without waiting:

![Message after the sign-in that the DoubleCheck server cannot be reached, with the buttons Continue to desktop and Try again](../images/enroll-server-unreachable-light.png)

Someone without offline sign-in, or without their second factor, gets in with
the machine's [recovery code](recovery.md#recovery-code).

Offline, the machine counts wrong codes per user. After three, each further
try has to wait (30 seconds, doubling up to an hour). After twenty, the
machine deletes the offline secret: the user has to sign in online again. A
right code, offline or online, resets the count.

Offline, the machine checks the code against **its own clock**. A clock that
is more than about 30 seconds off rejects the codes of an authenticator app.
**Machines** in the console shows how far each machine's clock is from the
server's; correct the time on machines that are marked there. A YubiKey has no
clock: offline, the machine asks it for the code at the machine's own time, so
a YubiKey signs in on a machine with a wrong clock too.

Because a code works once, a second offline sign-in or unlock within the same
30 seconds is refused; half a minute later it works. After the clock of a
machine was set back, offline sign-in is refused until the clock has passed
the time of the last offline sign-in again.

## Settings

**Policies → Default → Offline sign-in** (a [policy](policies.md) for a
directory group has the same settings for its members):

| Setting | Effect |
|---|---|
| Allow offline sign-in | Master switch. When it is off, a machine deletes a user's secret the next time that user signs in there online; secrets on machines that stay offline expire after the configured days. |
| Only on machines with a TPM | Machines without a TPM never receive secrets. Recommended. |
| Stop working after *N* days offline | A secret expires *N* days after the last successful online sign-in on that machine (0 = never). |

Per user, the switch **Offline sign-in** on each second factor allows or
forbids offline use of that factor. Offline sign-in works for authenticator
apps and time-based YubiKey credentials only, and only for the user's primary
second factor. Counter-based YubiKeys and YubiKey touch (Yubico OTP) need the
server.

## Revoking

- **One machine:** on the user's page under *Offline sign-in*, click **Revoke**.
  The machine deletes the secret the next time the user signs in there online,
  and it does not get a new one for that factor.
- **Lost or stolen laptop:** block or remove the machine under **Machines**,
  and reset the user's second factor (remove it, issue an enrollment code).
  A machine that never comes online again keeps its sealed secret until it
  expires, so treat the second factor as compromised.
- **Everyone:** turn off offline sign-in in Settings. Existing secrets are
  deleted at each user's next online sign-in, or expire.

## What this trusts

Offline sign-in means the machine holds a copy of the secret of the user's
authenticator app or time-based YubiKey credential.

- **With a TPM,** the secret can only be decrypted on that machine by a process
  running as SYSTEM or administrator. Copying the disk to another computer does
  not reveal it.
- **With DPAPI,** a local administrator of that machine, or someone with the
  disk and the machine's DPAPI keys (for example an unencrypted disk), can read
  the secret. Use BitLocker, and prefer *Only on machines with a TPM*.

Someone who holds a user's password *and* the secret can produce valid codes
for that user everywhere, not only on that machine. Keep the offline period
short for sensitive accounts, or disable offline sign-in for their second
factor.
