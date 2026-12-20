# DoubleCheck documentation

DoubleCheck is a second factor for every Windows PC in your company. After the
password, Windows asks for a code from an app or for a YubiKey: at the PC, over
Remote Desktop and offline. You manage all PCs and users centrally, on your own
server.

![Windows sign-in screen of Alex Miller with six boxes for the code from the authenticator app](images/signin-code.png)

## Start here

- [Getting started](getting-started.md): install the server, create the first administrator, protect the first PC.

## Deployment

- [Windows Server](deployment/windows-server.md): the server as a Windows service with SQLite.
- [Docker](deployment/docker.md): single tenant with SQLite or PostgreSQL.
- [Cloud (multi-tenant)](deployment/cloud.md): experimental; several replicas, PostgreSQL, one tenant per customer.
- [Windows client](deployment/windows-client.md): the MSI, enrollment tokens, Group Policy, Intune, SCCM.

## Guides

- [Administration](guides/administration.md): users, lockouts, enrollment codes, roles, console sign-in.
- [Policies](guides/policies.md): who is asked for a second factor and how often, per directory group.
- [Second factors](guides/second-factors.md): authenticator apps, YubiKey OATH and Yubico OTP.
- [Offline sign-in](guides/offline-sign-in.md): how laptops sign in without the server, and what that trusts.
- [Directory sync](guides/directory-sync.md): Active Directory and Entra ID.
- [When nobody can sign in](guides/recovery.md): what to prepare, the ways into a machine, and the recovery script.

## Architecture

- [Overview](architecture/overview.md): components and the main flows.
- [Security model](architecture/security.md): what is protected how, and known limits.
- [Windows client internals](architecture/windows-client.md): credential provider, RegisterUI, registry.
- Decisions: [ADR 0001: server architecture](adr/0001-server-architecture.md),
  [ADR 0002: account identity and the scope of policies](adr/0002-account-identity-and-policy-scope.md).

## Reference

- [Configuration](reference/configuration.md): all `DOUBLECHECK_*` settings.
- [Command line](reference/cli.md): `doublecheck serve`, `service`, `admin`, `tenant`, `keygen`.
- [API](reference/api.md): the REST API and the client protocol.

## Contributing

- [Development](development.md): build, test and run everything locally.
