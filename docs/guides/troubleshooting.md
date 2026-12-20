# Troubleshooting

When many people are locked out, go to
[When nobody can sign in](recovery.md) first.

The client writes its log to `C:\ProgramData\DoubleCheck\logs\application.log`. To
see the last lines, as an administrator:

```powershell
Get-Content C:\ProgramData\DoubleCheck\logs\application.log -Tail 40
```

## A PC does not appear in the console

A PC registers when a sign-in screen appears after the installation. So lock it or
sign out once. If it is still missing under **Machines**, look into the log:

| The log says | Do this |
|---|---|
| `Server health check failed` | The PC does not reach the server: see [below](#a-pc-cannot-reach-the-server) |
| `Refusing plain HTTP to ...` or `The server address must start with https://` | Set up [HTTPS](../deployment/https.md), then install again with the `https://` address |
| `Machine is not registered and has no enrollment token` | Install again with `ENROLLMENT_TOKEN` |
| `Machine registration failed: The enrollment token is invalid, expired or used up.` | Create a new token and install again with it |
| `No ServerEndpoint in registry` | Install again with `SERVER_ENDPOINT` |

You do not have to uninstall first. Pass the property to the same MSI, see
[Upgrade](../deployment/windows-client.md#upgrade).

## A PC cannot reach the server

On that PC, in PowerShell:

```powershell
(Get-ItemProperty HKLM:\SOFTWARE\DoubleCheck\2FA).ServerEndpoint
Invoke-WebRequest https://2fa.example.com/healthz -UseBasicParsing
```

The first line shows the address the client uses. It must end in `/api/v1`. Use the
same name and port in the second line.

| Answer | Cause |
|---|---|
| `200` | Connection and certificate are fine **for you**. If the client still fails, the authority may be trusted only for your user: it belongs into the [computer's store](../deployment/https.md#make-the-pcs-trust-it) |
| The name could not be resolved | DNS: the PC does not know the name |
| Unable to connect, or a timeout | Firewall, wrong port, or the server is not running |
| Trust relationship, secure channel | The [certificate](../deployment/https.md) is expired, for another name, or from an authority the PC does not trust |
| `502`, `503`, `504` | The proxy runs, the server behind it does not |

## A code is not accepted

1. **Has it been used already?** Every code works once. Wait for the next one.
2. **Is the phone's clock right?** It should be set automatically.
3. **Is the server's clock right?** The console warns when it differs from your
   computer's. A server with a wrong clock rejects everyone's codes.
4. **Is the user locked?** The user's page shows it, and has **Unlock**.
5. **Is the PC offline?** Then its own clock counts, and only the user's primary
   second factor works. See [Offline sign-in](offline-sign-in.md).
6. **Does the policy allow this kind of second factor?** See
   [Policies](policies.md).

**Activity** shows every check with its reason.

## A user is not asked for a code

The user's page shows which [policy](policies.md) applies. Common reasons:

- The policy says *Nobody*, or *Enrolled users only* and the user has no second
  factor.
- The policy does not ask at this place (at the computer or over Remote Desktop),
  or not when unlocking.
- The user is *exempt*, or it is a local account with *Password only*.
- The PC has no client, or the [recovery script](recovery.md#the-recovery-script)
  switched it off.

## The setup screen does not appear

- With *Enrolled users only*, nobody is asked to set one up. Use *Everyone* for the
  groups whose turn it is, see [Roll out in a company](rollout.md).
- **Settings → Users enroll at the Windows sign-in** must be on.
- The setup appears after a sign-in, not after unlocking. Sign out first.

## The console does not let you sign in

- **You are back at the sign-in page although the password is right:** you opened
  the console with `http://`, but `DOUBLECHECK_PUBLIC_URL` starts with `https://`.
  Then browsers do not keep the sign-in. Open the `https://` address.
- **Password or second factor lost:** see
  [Console sign-in](administration.md#console-sign-in).

## A client does not update

The PC's page in the console shows the reason. See
[Automatic updates](../deployment/windows-client.md#automatic-updates).

## Directory sync fails

See [its own list of messages](directory-sync.md#troubleshooting).

## Report a problem

Open an [issue](https://github.com/Jackolix/DoubleCheck/issues) with the versions of
Windows, server and client, and the lines of the log around the problem. Remove
names and addresses first. Report security problems
[privately](../../SECURITY.md).
