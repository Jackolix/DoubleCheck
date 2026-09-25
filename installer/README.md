# Windows client installer

WiX source for `DoubleCheck.msi`: the credential provider, RegisterUI and
their registry settings.

```powershell
# after building both Visual Studio solutions in Release|x64
dotnet tool install --global wix --version 6.0.2
wix build Product-configurable.wxs -arch x64 -o DoubleCheck.msi
```

Install:

```powershell
msiexec /i DoubleCheck.msi /qn SERVER_ENDPOINT="https://2fa.example.com/api/v1" ENROLLMENT_TOKEN="dce_..."
```

Properties, Group Policy / Intune / SCCM rollout, verification and uninstall
are described in [docs/deployment/windows-client.md](../docs/deployment/windows-client.md).
