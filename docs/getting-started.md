# Getting started

This guide takes you from nothing to a Windows machine that asks for a second
factor. It takes about 15 minutes.

## 1. Run the server

Pick one:

**Docker** (any OS):

```bash
docker run -d --name doublecheck -p 8080:8080 -v doublecheck-data:/data ghcr.io/jackolix/doublecheck
docker logs doublecheck
```

**Windows Server** (elevated PowerShell), with `doublecheck.exe` from the
[releases page](https://github.com/Jackolix/DoubleCheck/releases):

```powershell
New-Item -ItemType Directory "C:\Program Files\DoubleCheck" | Out-Null
Copy-Item .\doublecheck-*-windows-amd64.exe "C:\Program Files\DoubleCheck\doublecheck.exe"
& "C:\Program Files\DoubleCheck\doublecheck.exe" service install
& "C:\Program Files\DoubleCheck\doublecheck.exe" service start
Get-Content C:\ProgramData\DoubleCheck\setup-token.txt
```

On first start the server creates a database, a master key, and a **setup
token**. It prints the token to its log and writes it to `setup-token.txt` in
the data directory.

> Back up the data directory. The master key in it is needed to read the
> stored second-factor secrets. Without it, every user has to enroll again.

## 2. Create the first administrator

Open `http://<server>:8080`. The console asks for the setup token, your name,
email and a password (at least 12 characters). The setup token stops working
once the first administrator exists.

Put a TLS reverse proxy in front before you roll out to users, or configure
TLS on the server directly. See [Configuration](reference/configuration.md#tls).

## 3. Decide the rules

Under **Policies**, edit the default policy:

- **Who needs a second factor:** start with *Enrolled users only* while you
  roll out. Switch to *Everyone* when all users are enrolled.
- **Offline sign-in:** turn it on if laptops must work without reaching the
  server. See [Offline sign-in](guides/offline-sign-in.md).

Under **Settings**:

- **Users enroll at the Windows sign-in:** leave this on. Users without a
  second factor set one up right after entering their password.
- **Limit how long users can put it off:** off by default, so users can choose
  *Set up later* at every sign-in. Turn it on when all machines have client
  2.6.0 or later, see
  [Administration](guides/administration.md#how-long-users-can-put-the-setup-off).

Groups of users can get rules of their own later; see
[Policies](guides/policies.md).

## 4. Protect a machine

1. Under **Enrollment tokens**, click **Create token**, name it (for example
   "Pilot laptops") and copy the token. It is only shown once.
2. Install the client MSI on a Windows 11 machine:

   ```powershell
   msiexec /i DoubleCheck.msi /qn SERVER_ENDPOINT="https://2fa.example.com/api/v1" ENROLLMENT_TOKEN="dce_..."
   ```

3. Restart the machine or sign out. On the next sign-in screen the machine
   registers itself; it appears under **Machines**.

## 5. Enroll and sign in

Sign in on that machine with a normal Windows account. The sign-in screen looks
as before:

![Windows sign-in screen of Alex Miller with the password field](images/signin-password.png)

After the password, DoubleCheck opens the enrollment screen:

![Enrollment screen that offers an authenticator app or a YubiKey](images/enroll-choose-light.png)

Scan the QR code with an authenticator app (or set up a
[YubiKey](guides/second-factors.md#yubikey-oath-time-based-or-counter)) and
enter the first code:

![Setting up an authenticator app: a QR code to scan and six boxes for the code](images/enroll-authenticator-light.png)

![Confirmation that the second factor is set up, with a button to continue to the desktop](images/enroll-done-light.png)

The user now appears under **Users** as *Enrolled*. From now on the sign-in asks
for a 6-digit code after the password. The last digit submits it:

![Windows sign-in screen of Alex Miller with six boxes for the code from the authenticator app](images/signin-code.png)

## Next steps

- Import users from [Active Directory or Entra ID](guides/directory-sync.md).
- Roll out the client with [Group Policy, Intune or SCCM](deployment/windows-client.md).
- Turn on [two-factor sign-in for the console](guides/administration.md#console-sign-in) itself.
- Keep a [break-glass account](guides/administration.md#break-glass-accounts), and prepare for
  [the day nobody can sign in](guides/recovery.md).
