# API

The complete, authoritative description is [`api/openapi.yaml`](../../api/openapi.yaml).
The server's handler interfaces and the web console's client are generated
from it, and every request is validated against it.

Base URL: `https://<server>/api/v1`

## Authentication

| Scheme | Used by | How |
|---|---|---|
| `adminSession` | Administrators with a tenant open (console) | Cookie `dc_session`; write requests also send `X-Requested-With: doublecheck` |
| `platformSession` | Platform administrators (multi mode), whichever tenant is open | Same cookie |
| `accountSession` | Any signed-in administrator, also with no tenant open | Same cookie |

In multi mode `PUT /auth/tenant` opens another tenant for the session.
| `machineToken` | Windows client | `Authorization: Bearer dcm_<machine id>_<secret>` |

## Errors

Console and platform endpoints use HTTP status codes with a JSON body:

```json
{ "error": { "code": "not_found", "message": "user not found" } }
```

Client endpoints answer business outcomes with HTTP 200 and
`"success": false` plus an `error` code (for example `INVALID_CODE`,
`ACCOUNT_LOCKED`, `ENROLLMENT_CODE_REQUIRED`, `ACCOUNT_AMBIGUOUS`), because the client reads the
body regardless of status. Authentication failures are HTTP 401.

Every response carries `X-Server-Time`, the server's clock in Unix seconds.
Codes are checked against that clock, so the Windows client asks a YubiKey
for codes at the server's time. The client sends `X-Client-Time` (the PC's
clock) with every request; the difference is the machine's
`clock_skew_seconds`.

## Client protocol

| Endpoint | Purpose |
|---|---|
| `POST /client/register` | Register the machine with an enrollment token; returns `client_secret` once |
| `POST /client/heartbeat` | Report host name, version, TPM; returns the current policy |
| `POST /client/config` | The current policy |
| `POST /client/users/status` | What the sign-in screen should ask this user for |
| `POST /client/auth/verify` | Check a code; optionally returns the offline secret |
| `POST /client/auth/microsoft/start` | Have Microsoft ask the user for the second factor |
| `POST /client/auth/microsoft/continue` | Where that stands; with `otp_code`, hands in the code Microsoft asked for |
| `POST /client/enroll/otp` | Start enrolling an authenticator app or YubiKey OATH credential |
| `POST /client/enroll/yubikey-otp` | Start enrolling a YubiKey in Yubico OTP mode |
| `POST /client/enroll/verify` | Activate the pending factor with a first code |
| `POST /client/enroll/confirm` | A code of one of the user's factors; returns a one-time `enrollment_code` to add another (when `self_service_methods` is on) |
| `POST /client/logs` | Upload client log lines |
| `POST /client/update` | The updater reports the client version, or a failed update; returns the signed update to install, if any |
| `GET /client/update/msi` | The MSI of that update |

A request with a machine credential that is not valid (any more), because the
machine was removed or registered again, gets 401 with the code
`unknown_machine`. A blocked machine or a disabled organization gets 401 with
`unauthorized`.

Requests about a user carry the Windows account: `username`, `domain`,
`account_type` (`domain`, `entra` or `local`) and `sid`. The server finds the
user by SID; see [ADR 0002](../adr/0002-account-identity-and-policy-scope.md).
A local account that Windows LAPS manages is sent with `laps_managed: true`.

`/client/users/status` takes the `place` of the sign-in (`computer` or
`remote_desktop`) and answers whether a second factor is needed there, and which.
Without a `place`, it is needed if either place asks. The answer carries the
account's rules for both places (`computer_sign_in`, `computer_unlock_mode`,
`computer_unlock_minutes`, and the same with `rdp_`), for unlocking and for when
the server cannot be reached. `unlock_mode`, `unlock_minutes` and
`remote_desktop_mode` are for clients up to 2.7.0. It also has
`technician_required` for a LAPS-managed account in *technician's code* mode.
The client then sends the technician's user name as `technician` with
`/client/auth/verify`.

A client that knows Microsoft MFA sends `microsoft_mfa: true` with the status
request, and gets `microsoft_mfa: true` for an account that can use it. It then
calls `start` and asks `continue` about once a second until `status` is
`accepted` or `rejected`; with `code`, it asks the user for a code. While `waiting`, `qr`
holds the QR code to show, if the user has to sign in on the phone. That code opens
`/m/<token>`, a page of the server for the phone, and Microsoft sends the browser back to
`/microsoft/callback`. Neither is part of the API. A client that
does not send it gets `require_setup` without `can_enroll` for an account with no
other second factor, and refuses the sign-in.

## Console endpoints

Grouped by tag in the OpenAPI file: `auth`, `users`, `machines`, `enrollment`,
`audit`, `settings`, `directory`, `admins`, `platform`, `system`.

Policies are part of the settings document: `GET` / `PUT /settings` carries
the default policy (`enforcement`, `allowed_methods`, `offline_login`,
`at_computer`, `over_rdp`) and `policies`, the ordered list of policies for
directory groups and machines. `GET /directory/groups?q=` searches the groups to choose from, and
`POST /users/{userId}/move-methods` gives a user's second factors to another
user.

`GET /server-update` tells whether a newer server version was released. In multi
mode it is for platform administrators, who turn the check on or off with
`PUT /platform/server-update`; in single mode that is `check_server_updates` in
the settings.

Browse them with any OpenAPI viewer, for example:

```bash
npx @redocly/cli preview-docs api/openapi.yaml
```

## Other endpoints

| Path | Purpose |
|---|---|
| `GET /healthz` | Liveness |
| `GET /readyz` | Readiness (database reachable) |
| `GET /tls-allowed?domain=` | For on-demand TLS in reverse proxies: 200 for the base domain and tenant hosts |
