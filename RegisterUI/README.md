# RegisterUI

The enrollment app of the DoubleCheck Windows client. The installer registers
it as Winlogon `Userinit`, so it runs in the user's session after every
sign-in, before the desktop:

- User has a second factor, is exempt, or none is required: start
  `userinit.exe` immediately.
- User needs one and may enroll here: show the enrollment screens
  (authenticator app with QR code, YubiKey OATH, or YubiKey Yubico OTP), then
  start `userinit.exe`.
- User needs one but may not enroll: sign out.

Built with Dear ImGui on Direct3D 11 (`external/imgui` is a git submodule):

```powershell
git submodule update --init
msbuild RegisterUI.sln /p:Configuration=Release /p:Platform=x64
```

| File | Role |
|---|---|
| `Application.cpp` | Start-up decision (see above) and main loop |
| `UIManager.cpp` | Enrollment screens |
| `NetworkService.cpp` | Client API calls (`/client/users/status`, `/client/enroll/*`) |
| `YubiKeyOATH.cpp`, `YubiKeyOTP.cpp` | Programming YubiKeys over PC/SC |
| `ConfigService.cpp` | Reads `HKLM\SOFTWARE\DoubleCheck\2FA` |

Log: `C:\ProgramData\DoubleCheck\logs\registerui.log`.

More: [Windows client internals](../docs/architecture/windows-client.md).
