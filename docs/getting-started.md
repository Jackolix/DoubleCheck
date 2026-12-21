# Getting started

This guide takes you from nothing to a first PC that asks for a second factor. It
takes about 15 minutes, plus the time to get a certificate for the server.

For all PCs of a company, continue with
[Roll out in a company](guides/rollout.md) afterwards.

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

The console's overview then lists the steps below and checks off each one it
sees done, until the first user has a second factor.

## 3. Set up HTTPS

The client refuses to talk to a server over plain HTTP, so do this before you
install it on a PC. Give the server a name and a certificate, or put it behind a
reverse proxy: [HTTPS and certificates](deployment/https.md) shows the ways.

From now on, open the console at its `https://` address.

## 4. Decide the rules

Under **Policies**, edit the default policy:

- **Who needs a second factor:** leave it at *Everyone* for this first PC. Change it
  to *Enrolled users only* before you install the client on the PCs of others who
  should not be asked yet.
- **Offline sign-in:** turn it on if laptops must work without reaching the
  server. See [Offline sign-in](guides/offline-sign-in.md).

Under **Settings**:

- **Users enroll at the Windows sign-in:** leave this on. Users without a
  second factor set one up right after entering their password.
- **Limit how long users can put it off:** off by default, so users can choose
  *Set up later* at every sign-in. See
  [Users](guides/users.md#how-long-users-can-put-the-setup-off).

Groups of users can get rules of their own later; see
[Policies](guides/policies.md).

## 5. Protect a PC

1. Under **Enrollment tokens**, click **Create token**, name it (for example
   "Pilot laptops") and copy the token. It is only shown once.

   ![List of enrollment tokens in the console, with how many PCs used each one](images/console-tokens-light.png)

2. Download the client from the
   [releases page](https://github.com/Jackolix/DoubleCheck/releases/latest). The file
   is called `DoubleCheck-<version>.msi`; the commands here use `DoubleCheck.msi`, so
   rename it. Install it on a Windows 11 PC, as an administrator:

   ```powershell
   msiexec /i DoubleCheck.msi /qn SERVER_ENDPOINT="https://2fa.example.com/api/v1" ENROLLMENT_TOKEN="dce_..."
   ```

3. Restart the PC or sign out. On the next sign-in screen the PC
   registers itself; it appears under **Machines**.

## 6. Enroll and sign in

Sign in on that PC with a normal Windows account. The sign-in screen looks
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
- [Roll out in a company](guides/rollout.md), step by step.
- Install the client with [Group Policy, Intune or Configuration Manager](deployment/windows-client.md).
- Set up a [backup](deployment/backup.md).
- Turn on [two-factor sign-in for the console](guides/administration.md#console-sign-in) itself.
- Keep a [break-glass account](guides/users.md#break-glass-accounts), and prepare for
  [the day nobody can sign in](guides/recovery.md).
