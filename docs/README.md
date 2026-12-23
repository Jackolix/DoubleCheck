# DoubleCheck documentation

DoubleCheck is a second factor for every Windows PC in your company. After the
password, Windows asks for a code from an app or for a YubiKey: at the PC, over
Remote Desktop and offline. You manage all PCs and users centrally, on your own
server.

![Windows sign-in screen of Alex Miller with six boxes for the code from the authenticator app](images/signin-code.png)

## Start here

- [Getting started](getting-started.md): install the server, create the first administrator, protect the first PC.
- [Roll out in a company](guides/rollout.md): from a pilot group to every PC, step by step.
- [Troubleshooting](guides/troubleshooting.md): a PC does not appear, a code is not accepted, and other problems.

## Deployment

- [HTTPS and certificates](deployment/https.md): needed before the first client. A certificate, a reverse proxy, and how PCs trust it.
- [Windows Server](deployment/windows-server.md): the server as a Windows service with SQLite.
- [Docker](deployment/docker.md): single tenant with SQLite or PostgreSQL.
- [Cloud (multi-tenant)](deployment/cloud.md): experimental; several replicas, PostgreSQL, one tenant per customer.
- [Windows client](deployment/windows-client.md): the MSI, enrollment tokens, Group Policy, Intune, Configuration Manager.
- [Backup and restore](deployment/backup.md): what to save, and how to get the server back.

## Guides

- [Users](guides/users.md): account types, lost phones, lockouts, break-glass accounts.
- [PCs](guides/machines.md): client versions, wrong clocks, lost and retired PCs.
- [The console](guides/administration.md): overview, administrators and roles, console sign-in, activity.
- [Policies](guides/policies.md): who is asked for a second factor, where and how often.
- [Second factors](guides/second-factors.md): authenticator apps, YubiKey OATH and Yubico OTP.
- [Microsoft MFA](guides/microsoft-mfa.md): users sign in with the MFA they already have at Microsoft, on their phone or through a Network Policy Server.
- [Offline sign-in](guides/offline-sign-in.md): how laptops sign in without the server, and what that trusts.
- [Directory sync](guides/directory-sync.md): Active Directory and Entra ID.
- [When nobody can sign in](guides/recovery.md): what to prepare, the ways into a PC, and the recovery script.
- [For employees](guides/for-employees.md): a page to send to your users.

## Reference

- [Security model](architecture/security.md): what is protected how, and known limits.
- [Configuration](reference/configuration.md): all `DOUBLECHECK_*` settings.
- [Command line](reference/cli.md): `doublecheck serve`, `service`, `admin`, `tenant`, `keygen`.

## For developers

- [Architecture overview](architecture/overview.md): components and the main flows.
- [Windows client internals](architecture/windows-client.md): credential provider, RegisterUI, registry.
- [API](reference/api.md): the REST API and the client protocol.
- [Development](development.md): build, test and run everything locally.
- Decisions: [ADR 0001: server architecture](adr/0001-server-architecture.md),
  [ADR 0002: account identity and the scope of policies](adr/0002-account-identity-and-policy-scope.md).
