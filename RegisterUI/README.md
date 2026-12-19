# RegisterUI

The enrollment app of the DoubleCheck Windows client. `DoubleCheckLogon.exe`
(`Launcher/`), which the installer registers as Winlogon `Userinit`, runs it in
the user's session after every sign-in, before the desktop. When RegisterUI
ends, crashes or hangs, the launcher starts the desktop (`userinit.exe`):

- User has a second factor, is exempt, or none is required: end immediately.
- User needs one and may enroll here: show the enrollment screens
  (authenticator app with QR code, or YubiKey OATH), then end.
- User needs one but may not enroll: sign out, and tell the launcher not to
  start the desktop (`Launch.h`).
- The server does not answer: say so and keep asking. *Continue to desktop*
  ends without enrolling.

The server is asked before any window exists. The window appears when there is
something to set up, or when the answer takes longer than 1.5 seconds.

`RegisterUI.exe --add` (Start menu: *DoubleCheck - Add a second factor*)
adds another second factor in a window on the desktop, when the organization
allows it (`can_add_methods` of the user status). The user first confirms with
a code of a factor they have (`/client/enroll/confirm`): typed from an
authenticator app, read from the account's OATH credential on a YubiKey (the
key's credential list says whether it is time- or counter-based), or typed by a
YubiKey in Yubico OTP mode when touched; the one-time enrollment code that comes back goes
with the setup that follows. A YubiKey that already holds the account's
credential is not written again: that would replace the credential the other
factor signs in with. This mode never starts `userinit.exe` and never signs
out (`Launch.h`).

Built with Dear ImGui on Direct3D 11 (`external/imgui` is a git submodule):

```powershell
git submodule update --init
msbuild RegisterUI.sln /p:Configuration=Release /p:Platform=x64
```

| File | Role |
|---|---|
| `Launcher/DoubleCheckLogon.cpp` | Winlogon's `Userinit`: runs RegisterUI, then starts the desktop. No dependencies, keep it small |
| `Application.cpp` | Start-up decision (see above) and main loop |
| `UIManager.cpp` | The enrollment screens and what they wait for |
| `Widgets.cpp` | What the screens are built from: buttons, rows, the code boxes, icons |
| `Theme.cpp` | Colors (the console's palette, light and dark with Windows), fonts, scaling |
| `EnrollmentJobs.cpp` | The requests and YubiKey commands behind the screens; they run off the UI thread (`BackgroundTask.h`) |
| `NetworkService.cpp` | Client API calls (`/client/users/status`, `/client/enroll/*`) |
| `YubiKeyOATH.cpp`, `YubiKeyOTP.cpp` | Programming YubiKeys over PC/SC |
| `ConfigService.cpp` | Reads `HKLM\SOFTWARE\DoubleCheck\2FA` |

The screens offer the second factors that the account's policy allows
(`allowed_method_types` of the user status) and that they can set up: `totp`
and `yubikey_totp`.

Log: `C:\ProgramData\DoubleCheck\logs\registerui-<DOMAIN>_<user>.log`, one file
per Windows account, at the level of the registry value `LoggingLevel`.

## Working on the screens

A Debug build shows the screens without a server, a YubiKey or a sign-in
(`Preview.h`). Nothing is sent, nothing is written to a key, and
`userinit.exe` is not started:

```powershell
msbuild RegisterUI.sln /p:Configuration=Debug /p:Platform=x64
x64\Debug\RegisterUI.exe --preview                     # click through
x64\Debug\RegisterUI.exe --preview --dark --scale 1.5  # dark, as at 150 % display scaling
x64\Debug\RegisterUI.exe --preview --shots shots       # a PNG of every screen and state
x64\Debug\RegisterUI.exe --preview --add                # adding a second factor
```

`--shots` also walks both ways through the screens by keyboard and writes
`Tour: ... ended on the desktop` to the log when they work. In the preview the
code `000000` is refused and every other code is accepted, and a YubiKey is
"found" after a few seconds.

Sizes in the screens' code are in units of one pixel at 100 % display scaling
(`Theme::Px`). On a display that is too small for the screens at its scaling,
the scale goes down until they fit.

More: [Windows client internals](../docs/architecture/windows-client.md).
