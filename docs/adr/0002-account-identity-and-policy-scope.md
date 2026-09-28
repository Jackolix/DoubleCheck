# ADR 0002: Account identity and the scope of policies

- **Status:** Accepted. Account identity (including matching by SID) and the
  local account setting are implemented; LAPS support and group policies are
  planned.
- **Date:** 2026-09-26

## Context

Two questions came up after 2.0.0:

1. How should DoubleCheck handle Windows accounts that are not domain
   accounts: local accounts (including the LAPS-managed administrator),
   Microsoft accounts and Entra ID accounts?
2. How many rules should DoubleCheck have? Products like UserLock (concurrent
   sessions, logon hours, allowed workstations) or Duo (device health, risk)
   are access-control suites. DoubleCheck should stay simple and fast, with a
   few powerful features.

Looking at the first question showed that 2.0.0 did not identify accounts
consistently:

- On a domain-joined machine the credential provider replaced the domain of a
  local account with the machine's domain: `PC01\admin` became `CORP\admin`.
  A local account inherited the second factor and the exemption of a domain
  account with the same name.
- On a workgroup machine local accounts were sent with an empty domain, so
  `Administrator` on every workgroup machine was one DoubleCheck user with one
  secret.
- The credential provider sent the domain's DNS name (`corp.example.com`),
  RegisterUI the NetBIOS name for its status check and an empty domain when
  enrolling, and directory sync stores the NetBIOS name. One person could be
  three users.
- RegisterUI named YubiKey OATH credentials `username@domain`, the sign-in
  screen asked the key for `username`, so seamless YubiKey sign-in failed on
  domain-joined machines.

## Decision

### Scope

**DoubleCheck decides whether, how and how often a second factor is asked at
Windows sign-in. It never decides whether someone may sign in at all.**

Access policy stays with the tools that already own it:

| Rule | Where it belongs |
|---|---|
| Logon hours | Active Directory `logonHours` |
| Allowed workstations | Active Directory "Log On To" |
| Who may sign in locally or over RDP | Group Policy user rights |
| Device compliance, location, risk | Intune, Entra ID Conditional Access |
| Local administrator passwords | Windows LAPS |
| Concurrent sessions | Not a second-factor concern |

A proposed rule belongs in DoubleCheck only if it changes when or how the
second factor is asked. Blocking a user (**Disabled**) and blocking a machine
stay: they are the kill switches an MFA provider needs.

### Account identity

The Windows client resolves every account from its SID, with one shared
implementation (`windows-credential-provider/AccountIdentity.h`, used by the
credential provider and RegisterUI), and sends `account_type` and `sid` with
every request about a user:

| Type | Detected by | Identified on the server by | Shown as |
|---|---|---|---|
| `domain` | anything else | SID; name (NetBIOS domain) until the SID is known | `CORP\jdoe` |
| `entra` | SID `S-1-12-1-…` | Entra SID; UPN until it is known | `contoso.com\jdoe` |
| `local` | SID in the machine's own account database | **machine and SID** | `PC01\admin` |

- A local account is a user of its machine only. The same name on another
  machine, the same SID on a cloned machine, or a domain account with the same
  name are different users. The server names local accounts after the machine
  that asks and ignores the domain a client claims for them.
- Microsoft accounts are local accounts (their SID comes from the machine's
  account database), so they are handled like local accounts.
- Domain and Entra ID accounts are matched by SID (below); that lookup never
  returns a local account.
- Removing a machine removes its local accounts.
- YubiKey OATH credentials are named `username@domain` everywhere.
- Clients without `account_type` are treated as before (a domain account,
  looked up by name).

### Matching domain and Entra ID accounts by SID

Names are reused (a new employee gets a former employee's user name) and
change (renames); SIDs are neither. A user has up to two SIDs: `sid` (the
Windows SID from Active Directory) and `entra_sid` (the SID Windows gives an
Entra ID account on Entra-joined devices, derived from its object ID). A
hybrid user signs in with the first on domain- or hybrid-joined machines and
with the second on Entra-joined ones.

At sign-in, with the SID the client sends:

1. the user with that SID matches;
2. otherwise a user with that name and no SID of that kind is linked to it
   (users added by hand, or created before SIDs were known);
3. a user with that name and a different SID is another account and never
   matches, so it is created as a new user.

Directory sync stores the SIDs of its users (AD `objectSid`; Entra
`onPremisesSecurityIdentifier` and the cloud SID computed from the object
ID) and adopts existing users by object ID, then SID, then name under the same
rule. Names are unique only among users without a SID; the console refuses to
add a name that exists. Clients that send no SID are matched by name and
refused (`ACCOUNT_AMBIGUOUS`) when two users share it.

### Local accounts setting

One tenant setting, **Local accounts**:

- **Same as other accounts** (default): local accounts follow the enforcement
  rules like everyone else, enrolled per machine.
- **Password only**: local accounts are never asked for a second factor. For
  organizations whose local accounts are break-glass or LAPS accounts.

### LAPS (planned)

The LAPS-managed administrator is shared by technicians, its password changes
after use, and it is the way in when DoubleCheck itself is broken. Plan:

- The client reads the Windows LAPS policy to learn which local account LAPS
  manages and reports it.
- Setting **LAPS-managed accounts:** *password only* (LAPS already provides a
  unique, rotating password with audited retrieval) or *technician's code*.
- **Technician's code:** at a LAPS sign-in DoubleCheck asks who is signing in;
  the technician enters their own DoubleCheck username and code. Activity
  records "`PC01\Administrator` used by `CORP\jsmith`". Online only; when the
  server cannot be reached the LAPS password alone is enough.

### Policies (planned)

A policy has a handful of settings:

1. Second factor required or not
2. Allowed second factors
3. Offline sign-in allowed, and for how many days
4. Ask again when unlocking: always, after *N* minutes, or never
5. Remote Desktop: same as local sign-in, or always ask

Today's settings become the **default policy**. Directory groups (Active
Directory or Entra ID, from directory sync) can have their own policy; the
first matching one wins. Machine groups may follow. There is no rule builder.

## Consequences

- Users that 2.0.0 created for local accounts (with an empty domain, or under
  the domain's name) and for domain users enrolled through RegisterUI (with an
  empty domain) no longer match; they enroll again, local accounts once per
  machine. Users with an empty domain can be deleted.
- The server keeps accepting 2.0.0 clients, with their old behavior, until the
  clients are updated.
- Hybrid users on Entra-joined devices match their `CORP\sam` user through the
  cloud SID when Entra ID sync is used. With Active Directory sync only, the
  cloud SID is unknown and they become a separate Entra ID user.
- A recreated account (new SID) is a new user and enrolls again. There is no
  way yet to move an old user's second factors to a new account; deleting the
  old user and enrolling is the path.
- Two users can share a name. The console shows the SID on the user page to
  tell them apart.
- The account resolution was checked with a test program on a domain-joined
  machine. Sign-in on real machines (domain-joined, workgroup, Entra-joined,
  with a Microsoft account) still needs testing.
