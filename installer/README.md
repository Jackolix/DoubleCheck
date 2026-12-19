# Windows client installer

WiX source for `DoubleCheck.msi`: the credential provider, RegisterUI, the
desktop launcher, the updater, the recovery script and their registry settings.

```powershell
# after building both Visual Studio solutions in Release|x64
dotnet tool install --global wix --version 6.0.2
wix build Product-configurable.wxs -arch x64 -d Version=2.6.0 -o DoubleCheck.msi  # the ClientVersion of the build
```

Install:

```powershell
msiexec /i DoubleCheck.msi /qn SERVER_ENDPOINT="https://2fa.example.com/api/v1" ENROLLMENT_TOKEN="dce_..."
```

`recovery/disable-doublecheck.cmd` takes DoubleCheck out of the sign-in of a
machine nobody can sign in to. `recovery/test-recovery.ps1` tests it and the
desktop launcher, and `test-upgrade.ps1` tests upgrading the MSI; run them only
on a throwaway machine.

Properties, Group Policy / Intune / SCCM rollout, verification and uninstall
are described in [docs/deployment/windows-client.md](../docs/deployment/windows-client.md).
