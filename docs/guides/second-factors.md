# Second factors

Which types are allowed is set in the [policy](policies.md) that applies to
the user (**Policies → Allowed second factors**). A user can have several; the
*primary* one is asked for first.

| Type | How the user signs in | Offline sign-in |
|---|---|---|
| Authenticator app | Types the 6-digit code from Microsoft Authenticator, Google Authenticator, 1Password, etc. | Yes |
| YubiKey (time-based) | The client reads the code from the YubiKey automatically (OATH-TOTP) | Yes |
| YubiKey (counter) | The client reads the code from the YubiKey automatically (OATH-HOTP) | No |
| YubiKey (touch) | Touches the YubiKey; it types a Yubico OTP into the code field | No |

## Authenticator apps (TOTP)

Standard RFC 6238 codes: 6 digits, 30 seconds, SHA-1, a 160-bit secret. The
server accepts the previous, current and next code (±30 s clock drift) and
never accepts the same code twice.

## YubiKey OATH (time-based or counter)

RegisterUI programs an OATH credential onto the YubiKey during enrollment. At
sign-in the credential provider reads the code from the key over PC/SC, so the
user does not type anything.

**Touch policy:**

- `NEVER`: the code is read without touching the key (fastest).
- `ALWAYS`: the user touches the key at every sign-in (proves presence).

Counter-based (HOTP) credentials tolerate up to 10 unused codes (20 while
enrolling) before they need to be enrolled again.

## YubiKey touch (Yubico OTP)

RegisterUI writes a new AES key into slot 1 or 2 of the YubiKey. Each touch
produces a 44-character one-time password that only this DoubleCheck server
can check. The server rejects codes whose counters did not increase (replays)
and codes from a different key.

> Programming a slot overwrites whatever was there, including a Yubico Cloud
> credential in slot 1. Use slot 2 if slot 1 is in use.
