# HTTPS and certificates

The Windows client only talks to the server over HTTPS. Over plain HTTP, anyone
on the network could answer that an account needs no second factor. So the
server needs a certificate **before you install the client on the first PC**.

You need:

- a name for the server that every PC can resolve, for example
  `2fa.corp.example.com`
- a certificate for exactly this name
- PCs that trust the authority that issued it

Choose the name well: every client stores it. If the server moves later, keep
the name and only change where it points.

## Which way fits

| You have | Use |
|---|---|
| A reverse proxy or load balancer that already does HTTPS | [The proxy](#a-reverse-proxy) |
| Docker, and a server that the internet reaches on ports 80 and 443 | [Caddy with Let's Encrypt](#docker-with-caddy) |
| A Windows certificate authority (AD CS) | [A certificate from it](#a-certificate-from-your-windows-authority) |
| A certificate you bought, as a PFX file | [Convert it](#a-pfx-file) |

## A certificate from your Windows authority

Domain-joined PCs trust an enterprise certificate authority already.

1. Create a key and a request, with OpenSSL (it comes with Git for Windows):

   ```bash
   openssl req -new -newkey rsa:2048 -nodes -keyout server.key -out server.csr -subj "/CN=2fa.corp.example.com" -addext "subjectAltName=DNS:2fa.corp.example.com"
   ```

2. Submit the request on a domain-joined machine, with an account that may use
   the template *Web Server*:

   ```powershell
   certreq -submit -attrib "CertificateTemplate:WebServer" server.csr server.crt
   ```

3. If an intermediate authority issued it, add that authority's certificate (as
   PEM) at the end of `server.crt`. The server's own certificate comes first.

Then [give both files to the server](#give-the-certificate-to-the-server).

## A PFX file

DoubleCheck reads PEM files. Split the PFX with OpenSSL; it asks for the PFX
password:

```bash
openssl pkcs12 -in server.pfx -clcerts -nokeys -out server.crt
openssl pkcs12 -in server.pfx -cacerts -nokeys -out chain.crt
openssl pkcs12 -in server.pfx -nocerts -nodes -out server.key
```

Add the content of `chain.crt` at the end of `server.crt`.

`server.key` is not encrypted. Delete copies you do not need.

## Give the certificate to the server

Set both files and the address in the server's
[configuration](../reference/configuration.md), then restart the server:

```ini
DOUBLECHECK_LISTEN=:8443
DOUBLECHECK_PUBLIC_URL=https://2fa.corp.example.com:8443
DOUBLECHECK_TLS_CERT=C:\ProgramData\DoubleCheck\tls\server.crt
DOUBLECHECK_TLS_KEY=C:\ProgramData\DoubleCheck\tls\server.key
```

On Windows these lines go into `C:\ProgramData\DoubleCheck\doublecheck.env`. In
Docker, mount the files and set the paths inside the container. The container
does not run as root: its user (ID 65532) must be able to read them.

## A reverse proxy

The proxy has the certificate and passes requests on to port 8080. Tell the
server its public address and which proxy to believe:

```ini
DOUBLECHECK_PUBLIC_URL=https://2fa.example.com
DOUBLECHECK_TRUSTED_PROXIES=10.0.0.5
```

`DOUBLECHECK_TRUSTED_PROXIES` is the proxy's address as the server sees it. With
it, the console shows the PCs' addresses instead of the proxy's. The proxy must
send `X-Forwarded-For`.

The proxy must not ask for a sign-in of its own, and it must not replace the
server's answers with pages of its own. What the client makes of errors from a
proxy is explained in [The server is down](../guides/recovery.md#the-server-is-down).

## Docker with Caddy

Caddy gets a certificate from Let's Encrypt and renews it. The name must point to
this host, and the internet must reach its ports 80 and 443. Save this as
`docker-compose.yml`, with your own name in both places:

```yaml
services:
  doublecheck:
    image: ghcr.io/jackolix/doublecheck:latest
    restart: unless-stopped
    volumes:
      - doublecheck-data:/data
    environment:
      DOUBLECHECK_PUBLIC_URL: "https://2fa.example.com"
      DOUBLECHECK_TRUSTED_PROXIES: "172.16.0.0/12"

  caddy:
    image: caddy:2
    restart: unless-stopped
    command: caddy reverse-proxy --from 2fa.example.com --to doublecheck:8080
    ports:
      - "80:80"
      - "443:443"
    volumes:
      - caddy-data:/data

volumes:
  doublecheck-data:
  caddy-data:
```

## Make the PCs trust it

Nothing to do for a public authority, or for an enterprise authority on
domain-joined PCs. Otherwise, distribute the authority's root certificate to the
**computer's** store *Trusted Root Certification Authorities*:

- **Group Policy:** Computer Configuration → Policies → Windows Settings →
  Security Settings → Public Key Policies → Trusted Root Certification
  Authorities.
- **Intune:** a device configuration profile of the type *Trusted certificate*.

The store of a user is not enough: the sign-in screen runs before anyone is
signed in.

## Check it

On a PC, in PowerShell:

```powershell
Invoke-WebRequest https://2fa.corp.example.com:8443/healthz -UseBasicParsing
```

`StatusCode 200` means that the PC reaches the server and you trust its
certificate. An error about a *trust relationship* or *secure channel* means that
the authority is not trusted or the name does not match.

## Renew it

The server reads the files only when it starts. Replace them, then restart it.

> [!WARNING]
> With an expired certificate, the PCs treat the server as unreachable. Then only
> people with [offline sign-in](../guides/offline-sign-in.md), a recovery code or
> the LAPS account get in. Put the expiry date into your calendar or monitoring.
