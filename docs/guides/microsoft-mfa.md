# Microsoft MFA

Users who already have MFA with Microsoft can use it at the Windows sign-in,
after their password. They set up nothing in DoubleCheck.

There are two ways, and a server (in multi-tenant mode, a tenant) uses one of them:

| | [Sign-in on the phone](#sign-in-on-the-phone) | [Network Policy Server](#network-policy-server) |
|---|---|---|
| What users do | Scan a QR code on the Windows screen and sign in at Microsoft | Approve a notification, or type a code |
| Accounts | Entra ID accounts, with or without an Active Directory | Active Directory accounts that are in Entra ID too |
| MFA methods | Everything Microsoft offers, also passkeys and number matching | Notification without a number, codes, phone call |
| You need | An app registration, and an https address of the DoubleCheck server that phones reach | A Windows Server with the NPS role and Microsoft's extension |
| Licence | Any with MFA. Conditional Access needs Entra ID P1 | Entra ID P1 or P2 |
| Multi-tenant server | Yes | No |

**No Active Directory? Use the sign-in on the phone.** The Network Policy Server is
quicker for users who only have to tap, but it is one more server to run.

> Microsoft's own way to run the Network Policy Server without an Active Directory of
> your own is
> [Entra Domain Services](https://learn.microsoft.com/en-us/entra/identity/domain-services/secure-remote-vm-access):
> a managed domain that you pay for, plus a virtual machine for the server. Microsoft describes
> it for Remote Desktop, not for RADIUS clients in general, and we have not tested it with
> DoubleCheck.

> **Windows' own web sign-in.** Entra-joined PCs (Windows 11 22H2 or later) and hybrid-joined ones
> (24H2 or later) can show Microsoft's sign-in page themselves, see
> [Web sign-in](https://learn.microsoft.com/en-us/windows/security/identity-protection/web-sign-in/).
> Microsoft lists passwordless sign-in with the Authenticator, the Temporary Access Pass and
> federated accounts for it. It adds a way to sign in: it does not take the password away. We have
> not tested it together with DoubleCheck.

> **Prototype.** Try it with a few test users first.
>
> - *Sign-in on the phone*: tested at the Windows sign-in on Windows Server 2025 with a real Entra
>   tenant, both accepted and refused because of the wrong account. The link was opened in a browser
>   on a computer, not on a phone, and the two accounts were linked by hand. Not tested yet: a phone
>   over https, an Entra-joined PC, and users synced from an Active Directory.
> - *Network Policy Server*: tested at the Windows sign-in with Microsoft's extension 1.2.2893.1
>   on Windows Server 2025 and a real Entra tenant.

Both ways need the DoubleCheck client of this server's version on the PCs. Update them
first: an older client refuses users who have no other second factor.

## Sign-in on the phone

### How it works

```
PC ── shows QR code ──> phone ──> page of the DoubleCheck server ──> Microsoft sign-in
 ^                                                                          |
 └── "accepted" ── DoubleCheck server <── signed ID token, through the phone ┘
```

1. The user types the Windows password, which Windows checks as always. DoubleCheck
   never sends it anywhere.
2. The Windows screen shows a QR code. It holds a link to the DoubleCheck server that
   works once and for three minutes, while the PC waits.
3. The page on the phone names the PC and the account. The user presses **Continue with
   Microsoft**.
4. Microsoft signs the user in, in its own page, with whatever MFA the account has.
5. Microsoft sends the phone back with an ID token (OpenID Connect). The DoubleCheck
   server checks its signature and that it is meant for this tenant, this app and this
   sign-in, that the account belongs to the Windows account, and that MFA was done (claim
   `amr` contains `mfa`).
6. The PC, which asks the server once a second, continues.

This is the normal, documented sign-in of Entra ID. DoubleCheck gets no access to your
tenant and stores no secret of it: the app registration has no permissions besides
signing users in, and no client secret that could expire.

### What you need

- Users with an account in **Entra ID** who have **set up MFA** there.
- MFA that Microsoft **asks for** at this app: security defaults, or a Conditional Access
  policy (Entra ID P1). See [step 4](#set-up-entra-id).
- An **https address** of the DoubleCheck server that the phones reach, with a
  certificate they trust, set as
  [`DOUBLECHECK_PUBLIC_URL`](../reference/configuration.md). A server that is only in the company
  network works for phones that are in its Wi-Fi or VPN. See
  [HTTPS](../deployment/https.md). In multi-tenant mode with a base domain, the address is that
  of the tenant.
- From the DoubleCheck server, HTTPS to `login.microsoftonline.com`. The phones need it too.
- The right to create app registrations in Entra ID (for example *Application
  Administrator*).
- A reverse proxy in front of the server must pass on `/m/` and `/microsoft/callback`, not only
  the console and `/api`.

### Set up Entra ID

DoubleCheck shows the redirect URI under **Settings → Microsoft MFA**. Keep that page open.

1. In the [Entra admin center](https://entra.microsoft.com), open **App registrations →
   New registration**.
   - *Name*: `DoubleCheck`. Users see it when they sign in.
   - *Supported account types*: this tenant only (single tenant).
   - *Redirect URI*: platform **Web**, and the address from DoubleCheck, for example
     `https://2fa.example.com/microsoft/callback`.
2. In the new app, open **Authentication → Settings** and turn on **ID tokens (used for
   implicit and hybrid flows)**. Leave access tokens off.
3. Open **Manifest** and replace `"optionalClaims": null` with the following, then **Save**:

   ```json
   "optionalClaims": {
     "idToken": [
       { "name": "amr", "essential": false },
       { "name": "onprem_sid", "essential": false }
     ],
     "accessToken": [],
     "saml2Token": []
   }
   ```

   - `amr` tells how the user signed in. **Without it, DoubleCheck refuses everyone.** The list
     under **Token configuration** does not offer it, which is why it goes into the manifest. That
     page then shows it with a warning sign.
   - `onprem_sid` is only for users synced from an Active Directory, see
     [Which account belongs to whom](#which-account-belongs-to-whom).

   Microsoft describes this under
   [optional claims](https://learn.microsoft.com/en-us/entra/identity-platform/optional-claims).
4. Make Microsoft ask for MFA. DoubleCheck refuses a sign-in without it.
   - *With Entra ID P1*: **Conditional Access → New policy**; *Users*: those who use
     DoubleCheck; *Target resources*: the app `DoubleCheck`; *Grant*: **Require multifactor
     authentication**. Under *Session*, a short **sign-in frequency** (or *Every time*) makes
     Microsoft ask at each Windows sign-in, see [Limits](#limits-of-the-sign-in-on-the-phone).
   - *Without*: turn on [security defaults](https://learn.microsoft.com/en-us/entra/fundamentals/security-defaults).
     Microsoft then decides itself when it asks.
5. Consent once for everybody, so that users are not asked: **Enterprise applications →
   DoubleCheck → Permissions → Grant admin consent**.
6. Optional: under **Enterprise applications → DoubleCheck → Properties**, turn on
   *Assignment required* and assign the users or groups that may use it.
7. From **Overview**, copy the *Directory (tenant) ID* and the *Application (client) ID*.

### Set up DoubleCheck

1. **Settings → Microsoft MFA**: choose **Sign-in on the phone** and enter the two IDs.
2. Press **Test** and open the test page. Sign in there, best on a phone. The page says whether
   MFA was done and what is missing in the app registration.
3. Turn on **Use Microsoft MFA** and save.
4. Allow *Microsoft MFA* in a [policy](policies.md). Start with one that applies to a few
   test users.

It is never allowed by default. To turn it off again, first remove it from every policy.

### Which account belongs to whom

The Microsoft account on the phone must belong to the account at the PC. DoubleCheck
compares IDs that never change, not names:

| Account at the PC | Matched by | You have to |
|---|---|---|
| Entra ID (Entra-joined PC) | The object ID, which is part of the Windows account | Nothing |
| Active Directory, synced to Entra ID | The Windows SID | Add the optional claim `onprem_sid`, or use [directory sync](directory-sync.md) from Entra ID |
| Active Directory, separate account in Entra ID | | Not possible |

A user you added by hand has no such ID yet. The first sign-in links them, if the name of
the Microsoft account is the same too: `jsmith@example.com` for `jsmith`. If the names differ,
use directory sync.

### Limits of the sign-in on the phone

- **Not offline.** The PC needs the DoubleCheck server, and the phone needs the server and
  Microsoft. Laptops need a second factor of DoubleCheck's own for
  [offline sign-in](offline-sign-in.md), or a [recovery code](recovery.md#recovery-code).
- **Scanning is slower than tapping** a notification: the user takes the phone, scans,
  and presses a button. Microsoft asks for the password on the phone too when its browser is
  not signed in.
- **A phone that stays signed in may not be asked again.** Microsoft remembers MFA in the
  phone's browser and says so in its answer. The sign-in then proves that the user has this phone
  and can unlock it, not that they approved anew. Only Conditional Access (sign-in frequency)
  changes that.
- **Someone who knows the password can send the link to the user** and hope that they sign in.
  The page names the PC and warns, the link works for three minutes while that PC waits, and the
  user must press the button. It cannot be ruled out: tell users to scan only the screen in front of
  them, and never to open such a link from a message.
- **Accounts without MFA at Microsoft are open to whoever knows the password first.** Microsoft can
  let a user set up MFA during the sign-in, and that counts. Have your users set it up before you
  allow Microsoft MFA, and restrict the setup with a Conditional Access policy for the user action
  *Register security information*.
- Not for local accounts and LAPS-managed ones, and not for accounts that come from another tenant
  (guests).
- Only Microsoft's public cloud, not its clouds for governments or China.

### Problems with the sign-in on the phone

| What happens | Check |
|---|---|
| DoubleCheck shows no redirect URI | `DOUBLECHECK_PUBLIC_URL` is missing or does not begin with `https://`. Restart the server after setting it |
| The phone cannot open the page | The phone does not reach the address (Wi-Fi, VPN, firewall), or does not trust the certificate |
| Microsoft: `AADSTS50011` | The redirect URI in the app registration differs from the one in DoubleCheck |
| `AADSTS700054` or `unsupported_response_type` | *ID tokens* are off under **Authentication → Settings** |
| `AADSTS700016` | The client ID or tenant ID is wrong |
| `AADSTS50105` | *Assignment required* is on, and the user is not assigned |
| *No second factor* | The optional claim `amr` is missing, or Microsoft did not ask for MFA (step 4). The test page tells which |
| *Wrong account* | The phone is signed in with another account: **Use another account**. If it is the right one, see [Which account belongs to whom](#which-account-belongs-to-whom) |
| *This sign-in is over* | More than three minutes passed, the PC was left, or the browser blocked the cookie, for example because the link was opened in one browser and finished in another |
| *Microsoft's answer could not be checked* | The server cannot reach `login.microsoftonline.com`, or its clock is wrong |

**Activity** shows each accepted sign-in with the Microsoft account that was used, and why
others were refused.

## Network Policy Server

### How the Network Policy Server works

Microsoft has no interface that lets another program send a user the notification
directly. The supported way is a **Network Policy Server** (NPS, the
RADIUS server of Windows Server) with Microsoft's **NPS extension for Microsoft
Entra multifactor authentication**:

```
PC ──HTTPS──> DoubleCheck server ──RADIUS──> NPS + extension ──HTTPS──> Microsoft ──> phone
```

The NPS runs on one of your own Windows Servers. Nothing is installed on the PCs
besides the DoubleCheck client, and nothing on the DoubleCheck server.

Windows checks the password as always. DoubleCheck never sends it to the NPS,
only the user name, and the code if Microsoft asks for one.

### What the Network Policy Server needs

- Users in Active Directory that are **synced to Entra ID**. It does not work for
  accounts that exist only in Entra ID, for local accounts, or for
  LAPS-managed ones.
- Entra ID P1 or P2 (or a plan that includes it) for these users, and at least one
  MFA method that they have set up.
- A Windows Server that is a member of the domain, for the NPS. Use one of its own:
  the extension asks for MFA for **every** RADIUS request the server handles, also
  those of a VPN or Wi-Fi.
- From that server, HTTPS to `login.microsoftonline.com`,
  `strongauthenticationservice.auth.microsoft.com` and
  `adnotifications.windowsazure.com`.
- From the DoubleCheck server to the NPS, UDP port 1812.
- A single-tenant DoubleCheck server.

### Set up the Network Policy Server

1. Install the role: Server Manager → **Add roles and features** → **Network
   Policy and Access Services**, or

   ```powershell
   Install-WindowsFeature NPAS -IncludeManagementTools
   ```

2. Install Microsoft's extension on the same server and connect it to your
   tenant with its script `AzureMfaNpsExtnConfigSetup.ps1`. Microsoft describes
   both in
   [Integrate your existing NPS infrastructure](https://learn.microsoft.com/en-us/entra/identity/authentication/howto-mfa-nps-extension).
3. In the **Network Policy Server** console, under **RADIUS Clients**, add the
   DoubleCheck server: its address and a long random shared secret. Turn on
   *Access-Request messages must contain the Message-Authenticator attribute*.
4. Under **Policies → Connection Request Policies**, add a policy that comes first:
   - *Conditions*: **Client Friendly Name** or **Client IPv4 Address** of the
     DoubleCheck server, so that it applies to nothing else.
   - *Settings → Authentication*: **Accept users without validating credentials**.

   Windows has checked the password already. Without this setting, the NPS takes
   what DoubleCheck sends for a wrong password, refuses everyone, and Active
   Directory can lock the accounts.
5. Leave the extension's registry value `REQUIRE_USER_MATCH` unset or `TRUE`
   (`HKLM\SOFTWARE\Microsoft\AzureMfa`). With `FALSE`, users without MFA get in
   without a second factor.

### Set up DoubleCheck for it

1. **Settings → Microsoft MFA**: choose **Network Policy Server** and enter the server and the
   shared secret. **Test**
   without a user checks the connection; with a user name, that user's phone asks.
2. Save, then allow *Microsoft MFA* in a [policy](policies.md). Start with one that
   applies to a few test users.

### What users see

After the password, the code window says that Microsoft is asking. The sign-in
continues as soon as the user approves. If Microsoft wants a code, the window shows
six boxes for it. Which of the two happens is decided by Microsoft: users of
Microsoft Authenticator are asked for its code, because the extension cannot show the
number that notifications ask for. To send them *Approve* or *Deny* instead, set
`OVERRIDE_NUMBER_MATCHING_WITH_OTP` (text) to `FALSE` in
`HKLM\SOFTWARE\Microsoft\AzureMfa` on the NPS and restart its service. The code is safer:
nobody can approve it by mistake.

- Microsoft shows no number to compare for these sign-ins, only *Approve* and *Deny*.
- A refused notification or wrong code counts as a failed attempt, and too many
  [lock the user](users.md). No answer does not count.

### Limits of the Network Policy Server

- **Not offline.** Without the DoubleCheck server, the NPS or Microsoft, nobody can
  approve anything. Laptops need a second factor of DoubleCheck's own for
  [offline sign-in](offline-sign-in.md), or a
  [recovery code](recovery.md#recovery-code).
- **The notification has no number to compare.** Someone who knows the password can make the phone
  ask and hope that the user approves. Each refusal counts like a wrong code and locks the account
  in the end. Tell users to decline what they did not start, and to report it.

### How DoubleCheck notices a server that does not ask

An NPS that accepts users without validating credentials, and has no working
extension, accepts everyone. So DoubleCheck checks two things:

- It asks the NPS about a user that does not exist, at most every ten minutes. If
  that user is accepted, all sign-ins with Microsoft MFA are refused. Each of these checks
  leaves an entry *User not found* for `doublecheck-test-…` in the event log
  *AuthZAdminCh* of the NPS. That is normal.
- It refuses an approval that comes in less than a second without asking for a code.

**Activity** then shows that the Network Policy Server is not protected.

Answers without a Message-Authenticator are refused too, since someone in the
network could forge them (CVE-2024-3596). A Windows Server with current updates
sends it. The setting *Accept answers without a Message-Authenticator* is only for
servers that cannot be updated.

### Problems with the Network Policy Server

| What happens | Check |
|---|---|
| The test gets no answer | The address, UDP 1812 in the firewall, and that the shared secret and the RADIUS client's address match. An NPS ignores clients it does not know |
| Everyone is refused at once | The connection request policy: *Accept users without validating credentials* must apply. Event 6273 with reason 16 in the Security log means the NPS checked the password |
| One user is refused, or gets no answer | The event log *Microsoft → AzureMfa → AuthZ → AuthZAdminCh* on the NPS has the reason. `USERNAME_CANONICALIZATION_ERROR`: the account has no user principal name in Active Directory. A user who is not in Entra ID gets no answer until the time is up |
| *Not safe* in the test | The extension is not installed or not loaded, or `REQUIRE_USER_MATCH` is `FALSE`. Restart the *Network Policy Server* service after installing it |
| The phone asks, but the sign-in ends first | Raise the time to wait in the settings, at least 60 seconds |

## In both ways

- A user with a second factor of DoubleCheck's own is asked for that one, and can
  choose **Sign in with Microsoft** instead.
- A user who can use Microsoft MFA needs an enrollment code from an administrator to
  add a second factor of DoubleCheck's own. Otherwise the password alone would be
  enough to add one.
- *Enrolled users only* does not count Microsoft MFA as enrolled.
- Users whose primary second factor is a YubiKey (touch) are not offered Microsoft MFA.
- It needs the [code window](../architecture/windows-client.md#code-window). Where that
  is turned off, or right after the sign-in screen crashed, a user with no other second
  factor sees only a code field, and only a recovery code works there.
- A sign-in that waits is kept in the server's memory. After a restart of the server,
  the user starts again. Several servers behind a load balancer need sticky sessions, which
  the phone and the PC cannot share: run one server.
