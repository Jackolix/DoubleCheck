# Security model

## What DoubleCheck protects against

- **Stolen or guessed Windows passwords:** a sign-in also needs a code from a
  device the user holds.
- **Guessing codes:** per-user lockout after N wrong codes (shared by all
  machines), rate limits per machine and per IP address, and codes that are
  only valid for ±30 seconds.
- **Replayed codes:** every accepted TOTP time step, HOTP counter and Yubico
  OTP counter is stored; the same code is never accepted twice, also not by
  two requests racing each other.
- **Attackers adding their own second factor:** a workstation can only enroll
  a factor for a user who has none, or with a one-time enrollment code from an
  administrator.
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
| Enrollment codes | SHA-256, 24-hour lifetime, single use |

Binding ciphertexts to their row means a database attacker cannot, for example,
copy a known TOTP seed onto another user's row.

## Console

- Cookie session (`HttpOnly`, `Secure` behind HTTPS, `SameSite=Strict`) plus a
  required `X-Requested-With` header on writes (CSRF).
- Optional TOTP for administrators, with replay protection.
- Content Security Policy without inline scripts, `frame-ancestors 'none'`.
- Every request is validated against the OpenAPI schema before it reaches a handler.
- Failed sign-ins take the same time whether the account exists or not.
- Roles: owner, administrator, viewer (read-only); platform admins cannot read tenant data.

## Windows client

- The machine credential identifies the machine and its tenant. It is stored in
  `HKLM\SOFTWARE\DoubleCheck\2FA`.
- The enrollment token is deleted from the registry after registration.
- Offline secrets are sealed with a TPM key (DPAPI fallback) in a registry key
  readable only by SYSTEM and Administrators. See
  [Offline sign-in](../guides/offline-sign-in.md#what-this-trusts).
- The client falls back to offline checking only if the server cannot be
  reached at all; a rejection from the server is final.

## Known limits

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
- **Offline secrets on machines without a TPM** can be read by local
  administrators of that machine. Require a TPM for offline sign-in.
- **Rate limits are per replica.** With N replicas an attacker gets N times the
  per-IP budget; account lockouts are enforced in the database and are not affected.
- **No master-key rotation yet.**

## Reporting a vulnerability

Please report security issues privately to the maintainers instead of opening
a public issue.
