# Directory sync

Directory sync keeps DoubleCheck's user list in step with Active Directory
(LDAP) or Microsoft Entra ID. It creates users, updates names and emails,
mirrors disabled accounts, and can disable users who leave the directory.
Second factors are never touched by sync.

Configure it under **Directory sync**. **Test connection** checks the settings
without saving them and shows a sample of the users it would sync.

Enter the credentials, test the connection, choose which users to sync, then
save.

## Active Directory (LDAP)

Only available for single-tenant servers (a cloud service usually cannot reach
your domain controllers).

| Field | Example |
|---|---|
| Server | `ldaps://dc01.corp.example.com:636` |
| Windows domain | `CORP` (the NetBIOS name users sign in with; taken from the search base if empty) |
| Bind account | `CN=svc-doublecheck,OU=Service Accounts,DC=corp,DC=example,DC=com` |
| Bind password | stored encrypted |
| Search base | `DC=corp,DC=example,DC=com` |
| Only members of a group | `DoubleCheck Users` (nested groups count) |
| User filter | `(&(objectCategory=person)(objectClass=user))` |

- **Test connection** first; after that you can search for the group by any part
  of its name, or paste its distinguished name. The search covers the whole
  domain, also outside the search base. Once the bind password is saved, you can
  search without testing again.
- The connection always uses TLS: `ldaps://`, or `ldap://` with StartTLS.
  DoubleCheck refuses to send the bind password unencrypted.
- *Skip certificate check* is for tests with a self-signed domain controller
  certificate only.
- The stored bind password is only sent to the server and bind account it was
  entered for. After changing the URL, the bind account or turning on *Skip
  certificate check*, enter it again (also for *Test connection*). The same
  holds for the Entra ID client secret and the tenant and client ID.
- The bind account needs read access to users (and group membership); a
  normal domain user is enough.
- Results are paged, so domains with more than 1,000 users sync completely.
- Accounts disabled in AD (`userAccountControl` bit 2) are disabled in DoubleCheck.
- Users are matched by `objectGUID`, so renames are followed. The account's
  SID (`objectSid`) is stored too; see [Existing users](#existing-users).

## Entra ID

Create an app registration in the Entra admin center:

1. **App registrations → New registration**, name it "DoubleCheck".
2. **API permissions → Add → Microsoft Graph → Application permissions:**
   `User.Read.All` and `GroupMember.Read.All`. Grant admin consent.
3. **Certificates & secrets → New client secret.** Copy the value.

In DoubleCheck enter the directory (tenant) ID, application (client) ID and
client secret, then **Test connection**. After that you can limit the sync to
the members of groups (members of nested groups count): type the start of a
group's name, or paste its object ID. Once the credentials are saved, you can
search for groups without testing again.

How Entra users map to Windows accounts:

| Entra user | Username | Domain |
|---|---|---|
| Synced from on-prem AD (hybrid) | `onPremisesSamAccountName` | first label of `onPremisesDomainName`, e.g. `CORP` |
| Cloud-only | part of the UPN before `@` | part of the UPN after `@` |

Set **Windows domain** to force one domain for everyone, for example when your
machines sign in with a different NetBIOS name.

Sync also stores both SIDs an Entra user can sign in with: the on-premises SID
(`onPremisesSecurityIdentifier`) for hybrid-joined and domain-joined machines,
and the Entra ID SID (`S-1-12-1-…`, derived from the object ID) for
Entra-joined machines. So a hybrid user is one DoubleCheck user whichever kind
of machine they sign in on, even though Windows shows `CORP\jdoe` on one and
`AzureAD\jdoe@contoso.com` on the other.

## Schedule

With **Sync automatically** on, the sync runs every *N* minutes (at least 15)
in the background. **Sync now** starts one immediately. In a cloud deployment
with several replicas, each tenant's sync still runs only once at a time.

## Users who leave

With **Disable users who leave the directory** on, each sync disables the
users it synced before and no longer finds. What it looks at is the selection
under *Users to sync*:

- **No group chosen:** users whose account was deleted from the directory.
- **Groups chosen:** users who are in none of these groups any more, even if
  their account still exists. This includes everyone outside the groups when
  you add the first group to a sync that covered all users until then.
- **Active Directory:** the search base and the user filter count too.

A disabled user cannot sign in on machines with DoubleCheck, not even with the
password alone. They keep their second factors, and the next sync that finds
them again enables them. Users who were added by hand or at their first sign-in
and that sync never found are left alone.

With the setting off, users who leave stay as they are. An account that is
*disabled* in the directory but still found by the sync is always disabled in
DoubleCheck, with the setting on or off.

## Groups for policies

A [policy](policies.md) can apply to the members of directory groups. For every
group that a policy names, each sync also reads the group's members (members
of nested groups count) and stores which DoubleCheck users are among them.
Saving a policy with a new group starts a sync.

- **Active Directory:** a group is identified by its distinguished name. If the
  group is renamed or moved, pick it again in the policy.
- **Entra ID:** a group is identified by its object ID; the app registration's
  `GroupMember.Read.All` permission covers it.
- A group that cannot be read (deleted, no permission) is listed under the
  sync's errors; its members stay as they were at the last successful read.
- The groups you sync users from and the groups of policies are independent: a
  policy group can be any group, but only synced users count as its members.

## Existing users

Sync finds existing users by the directory's object ID, then by SID, then by
`DOMAIN\username`. It takes a user over (keeping its second factors) when:

- it has the same SID (it signed in before, possibly under an older name), or
- it has the same name and no SID yet (added by hand).

A user with the same name but a **different** SID belongs to another account,
for example a former employee whose name was given to someone new. Sync leaves
it alone and creates a new user; the old one keeps its name until you delete it.

## Troubleshooting

| Message | Check |
|---|---|
| `connect to ...: ... connection refused` | Server address and port; firewall from the DoubleCheck server to the DC |
| `StartTLS ... failed` | Use `ldaps://`, or enable LDAP over TLS on the domain controller |
| `bind as ...: Invalid Credentials` | Bind DN (use the full DN, not `DOMAIN\user`) and password |
| `certificate signed by unknown authority` | Install the domain CA on the server, or (tests only) skip the check |
| `Entra ID sign-in: ... AADSTS7000215` | Wrong or expired client secret |
| `Insufficient privileges` (HTTP 403) | Graph application permissions missing or not consented |

Each sync run is listed under *Recent syncs* with counts and the first errors.
