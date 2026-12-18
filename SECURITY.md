# Security policy

## Reporting a vulnerability

Please do not open a public issue for a security problem. Report it privately
on GitHub: open the repository's **Security** tab and choose
[**Report a vulnerability**](https://github.com/Jackolix/DoubleCheck/security/advisories/new).

Include, as far as you know it:

- the affected part (server, web console, credential provider, RegisterUI, MSI) and its version
- the steps to reproduce it
- what an attacker needs (for example network access, a Windows password, local
  administrator rights) and what they gain

Remove passwords, codes, enrollment tokens and machine credentials from logs
before you attach them.

## Supported versions

Security fixes go into the latest release. Please update before you report a
problem in an older one.

## Known limits

The [security model](docs/architecture/security.md) describes what DoubleCheck
protects against, and its [known limits](docs/architecture/security.md#known-limits).
A way around the second factor that is not listed there is a vulnerability.
