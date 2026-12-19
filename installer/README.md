# Windows client installer

WiX source for `DoubleCheck.msi`: the credential provider, RegisterUI, the
desktop launcher, the recovery script and their registry settings.

```powershell
# after building both Visual Studio solutions in Release|x64
dotnet tool install --global wix --version 6.0.2
wix build Product-configurable.wxs -arch x64 -o DoubleCheck.msi
```

Install:

```powershell
msiexec /i DoubleCheck.msi /qn SERVER_ENDPOINT="https://2fa.example.com/api/v1" ENROLLMENT_TOKEN="dce_..."
```

`recovery/disable-doublecheck.cmd` takes DoubleCheck out of the sign-in of a
machine nobody can sign in to. `recovery/test-recovery.ps1` tests it and the
desktop launcher; run it only on a throwaway machine.

Properties, Group Policy / Intune / SCCM rollout, verification and uninstall
are described in [docs/deployment/windows-client.md](../docs/deployment/windows-client.md).
