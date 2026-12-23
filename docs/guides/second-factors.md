# Second factors

Which types are allowed is set in the [policy](policies.md) that applies to
the user (**Policies → Allowed second factors**). A user can have any number;
the *primary* one is asked for first, and a code of any of them is accepted.

Users set up their first one at the Windows sign-in. More come from an
administrator (an enrollment code, or **Add** in the console), or, if the
organization allows it, from the user: Start menu → **DoubleCheck - Add a
second factor**, after a code of one they have (see
[Users](users.md#users-add-more-second-factors-themselves)).

| Type | How the user signs in | Offline sign-in |
|---|---|---|
| Authenticator app | Types the 6-digit code from Microsoft Authenticator, Google Authenticator, 1Password, etc. | Yes |
| YubiKey (time-based) | The client reads the code from the YubiKey automatically (OATH-TOTP) | Yes, as the user's primary second factor |
| YubiKey (counter) | The client reads the code from the YubiKey automatically (OATH-HOTP) | No |
| YubiKey (touch) | Touches the YubiKey; it types a Yubico OTP into the code field | No |
| Microsoft MFA | Scans a QR code and signs in at Microsoft on the phone; or, with a Network Policy Server, approves a notification or types a code. Nothing to set up in DoubleCheck for the user; the administrator [connects Microsoft](microsoft-mfa.md) once. Not for local accounts | No |

## Authenticator apps (TOTP)

Standard RFC 6238 codes: 6 digits, 30 seconds, SHA-1, a 160-bit secret. The
server accepts the previous, current and next code (±30 s clock drift) and
never accepts the same code twice.

At sign-in, Windows shows six boxes for the digits. The last digit submits the
code. *Use a recovery code* leads to a field for the PC's
[recovery code](recovery.md#recovery-code), and Esc goes back one step.

## YubiKey OATH (time-based or counter)

RegisterUI programs an OATH credential onto the YubiKey during enrollment. At
sign-in the credential provider reads the code from the key over PC/SC, so the
user does not type anything.

![Setting up a YubiKey: its name, and whether it waits for a touch at sign-in](../images/enroll-yubikey-light.png)

If the key is not connected at sign-in, Windows shows *Insert your YubiKey*
and continues as soon as it is there:

![Windows sign-in screen of Alex Miller that asks to insert the YubiKey, with the link Use a code instead](../images/signin-yubikey.png)

*Use a code instead* leads to six boxes for a code of another second factor of
the account (an authenticator app, for example). If the key gives no code or
the server refuses it, the screen says why and offers *Try again*.

A YubiKey has no clock. The client asks it for the code at the server's time,
so a PC with a wrong clock still enrolls and signs in.

**Without the server:** a time-based YubiKey that is the user's primary second
factor also signs in while the server cannot be reached, on PCs where the
user has signed in with the key online before and the policy allows
[offline sign-in](offline-sign-in.md). The sign-in looks the same: connect the
key, touch it if it asks. The PC checks the code itself, at its own
clock's time, so a wrong clock does not matter here either. A code of another
second factor is not accepted offline. Counter-based keys need the server.

**Touch policy:**

- `NEVER`: the code is read without touching the key (fastest).
- `ALWAYS`: the user touches the key at every sign-in (proves presence):

![Windows sign-in screen of Alex Miller that asks to touch the YubiKey when it blinks](../images/signin-yubikey-touch.png)

  The first touch is already part of the setup:

![Setting up a YubiKey: DoubleCheck asks the user to touch the blinking key](../images/enroll-yubikey-touch-light.png)

Counter-based (HOTP) credentials tolerate up to 10 unused codes (20 while
enrolling) before they need to be enrolled again.

## YubiKey touch (Yubico OTP)

RegisterUI writes a new AES key into slot 1 or 2 of the YubiKey. Each touch
produces a 44-character one-time password that only this DoubleCheck server
can check. The server rejects codes whose counters did not increase (replays)
and codes from a different key.

> Programming a slot overwrites whatever was there, including a Yubico Cloud
> credential in slot 1. Use slot 2 if slot 1 is in use.
