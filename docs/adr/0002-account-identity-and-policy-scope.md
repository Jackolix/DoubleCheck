# ADR 0002: Account identity and the scope of policies

- **Status:** Accepted and implemented. LAPS support, policies and moving
  second factors to another user were added on 2026-10-02, policies for machines
  and separate rules for the computer and Remote Desktop on 2026-12-20.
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

**DoubleCheck decides whether, where and how often a second factor is asked at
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
2. otherwise a user with that name and no SID of that kind matches (users
   added by hand, or created before SIDs were known). It is linked to the SID
   only after a correct code of its second factor, at sign-in or when a
   factor is enrolled: the status check needs no code, and linking there
   would let whoever holds a machine credential tie an invented SID to an
   enrolled user, so that the real account no longer finds it;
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

### LAPS

The LAPS-managed administrator is shared by technicians, its password changes
after use, and it is the way in when DoubleCheck itself is broken.

- The client reads the LAPS policy of its machine (Windows LAPS from Intune,
  Group Policy or local configuration, and legacy Microsoft LAPS) to learn
  which local account LAPS manages, and reports it with `laps_managed`.
- Tenant setting **The account managed by Windows LAPS**, independent of the
  setting for other local accounts: *LAPS password only* (the default: LAPS
  already provides a unique, rotating password with audited retrieval) or
  *technician's code*.
- **Technician's code:** at a LAPS sign-in DoubleCheck asks who is signing in;
  the technician enters their own DoubleCheck user name and code. Activity
  records "`PC01\Administrator` used by `CORP\jsmith`", and wrong codes count
  against the technician. Online only; when the server cannot be reached the
  LAPS password alone is enough.
- The LAPS-managed account never enrolls a second factor, in either mode.

### Policies

A policy has a handful of settings:

1. Who needs a second factor: everyone, enrolled users only, or nobody
2. Allowed second factors
3. Offline sign-in allowed, only with a TPM, and for how many days
4. At the computer: ask at sign-in or not, and at unlocking always, after *N*
   minutes, or never
5. Over Remote Desktop: the same two choices

The tenant's settings of the same names are the **default policy**. Directory
groups (Active Directory or Entra ID) and machines can have their own policy; a
policy that names both applies to those users on those machines. The list is
ordered and the first matching one wins. There is no rule builder.

Until 2026-12-20 there was one unlock rule and a switch "Remote Desktop always
asks", and signing in always asked. That could not express a terminal server
that asks remote users only, and it was hard to see what a combination did. Now
both places have the same two questions, and the console says the result in a
sentence. Stored settings are converted when they are read.

- Policies are stored with the tenant's settings (no extra query per sign-in
  for tenants without policies). Directory sync stores the members of the
  groups that policies name (`user_groups`); a sign-in of a known user reads
  that user's groups and picks the policy.
- Accounts that directory sync does not manage (unknown accounts, local
  accounts, users added by hand) are in no group: policies that name only
  machines apply to them, otherwise the default policy does.
- A policy names single machines. A machine that was removed stays in it, so
  that the policy does not turn into one for every machine.
- Where somebody signs in is the client's finding, sent as `place`. Without it
  (an older client, or Windows' answers disagree) the second factor is needed if
  either place asks for it.
- The unlock rules are applied by the Windows client, which gets them with the
  user status. Where signing in asks, an unlock skips the second factor only for
  the account's own session and only if that session began with a second
  factor on that machine. The client keeps the last rules it received for while the server cannot be reached.
- Enrollment, lockout and the local account settings stay tenant-wide.

### Moving second factors

An administrator can move the second factors of one user to another
(**Move second factors to another user**), for an account that was recreated
with a new SID. Secrets are bound to the method, not to the user, so they move
as they are; offline grants of the old user are dropped.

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
- A recreated account (new SID) is a new user. It enrolls again, or an
  administrator moves the old user's second factors to it. YubiKey OATH
  credentials are stored on the key under the account's name, so they only
  keep working if the name is the same.
- Two users can share a name. The console shows the SID on the user page to
  tell them apart.
- The account resolution was checked with a test program on a domain-joined
  machine. Sign-in on real machines (domain-joined, workgroup, Entra-joined,
  with a Microsoft account) still needs testing.
- The client side of LAPS detection, the technician's code prompt and the
  unlock rules compiles and passed a smoke test without a LAPS policy, but was
  not run on a sign-in screen yet. Test it in a virtual machine before a
  rollout (see [Testing](../architecture/windows-client.md#testing)).
