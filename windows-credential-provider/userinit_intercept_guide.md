# Userinit Login Intercept Method

## Overview
Replace Windows `userinit.exe` with your application to intercept login before desktop loads. Works perfectly with RDP/Terminal Server.

## How It Works
1. User authenticates → Windows looks for userinit in registry
2. **Your app runs instead of userinit.exe**  
3. User completes setup in your app
4. Your app manually runs userinit.exe
5. Your app restores registry and exits
6. Windows continues with explorer.exe (desktop)

## Implementation

### 1. Registry Modification
```registry
[HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon]
"Userinit"="C:\\Path\\To\\YourApp.exe,"
```
**Note:** Keep the trailing comma!

### 2. Your Application Flow
```cpp
int main()
{
    // Show your setup UI
    ShowSetupDialog();
    
    // After setup complete:
    RunOriginalUserinit();
    RestoreRegistry();
    
    return 0;
}

void RunOriginalUserinit()
{
    ShellExecuteW(NULL, L"open", 
        L"C:\\Windows\\System32\\userinit.exe", 
        NULL, NULL, SW_HIDE);
}

void RestoreRegistry()
{
    // Restore original userinit
    HKEY hKey;
    RegOpenKeyExW(HKEY_LOCAL_MACHINE, 
        L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon",
        0, KEY_WRITE, &hKey);
    
    RegSetValueExW(hKey, L"Userinit", 0, REG_SZ,
        (BYTE*)L"C:\\Windows\\System32\\userinit.exe,",
        (wcslen(L"C:\\Windows\\System32\\userinit.exe,") + 1) * sizeof(wchar_t));
        
    RegCloseKey(hKey);
}
```

### 3. Integration with Credential Provider
```cpp
// In your credential provider after successful 2FA:
HRESULT GetSerialization(/* ... */)
{
    if (UserNeedsSetup())
    {
        SetUserinit(L"C:\\Path\\To\\YourApp.exe,");
    }
    return S_OK;
}
```

## Modern C++ UI Options

### Dear ImGui (Recommended)
```cpp
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"

void ShowSetupDialog()
{
    // Create window, init DirectX/ImGui
    while (!setupComplete)
    {
        ImGui::NewFrame();
        
        ImGui::Begin("System Setup Required");
        ImGui::Text("Please configure your settings:");
        
        if (ImGui::Button("Complete Setup"))
            setupComplete = true;
            
        ImGui::End();
        ImGui::Render();
        // Render frame
    }
}
```

### Win32 Modern Controls
```cpp
void CreateModernDialog()
{
    // Use TaskDialog for modern look
    TASKDIALOGCONFIG config = {0};
    config.cbSize = sizeof(config);
    config.pszMainInstruction = L"System Setup Required";
    config.pszContent = L"Configure your settings to continue.";
    config.dwCommonButtons = TDCBF_OK_BUTTON;
    
    TaskDialogIndirect(&config, NULL, NULL, NULL);
}
```

## Advantages
- ✅ **Perfect timing**: Runs before desktop loads
- ✅ **RDP/Terminal compatible**: Works in all session types  
- ✅ **Built-in Windows mechanism**: Reliable and safe
- ✅ **Clean recovery**: If app crashes, Windows continues normally
- ✅ **Session-aware**: Automatic session context handling

## Error Handling
```cpp
try 
{
    ShowSetupDialog();
    RunOriginalUserinit();
    RestoreRegistry();
}
catch (...)
{
    // Always restore registry on error
    RestoreRegistry();
    RunOriginalUserinit();
}
```

## Testing
1. Test on local machine
2. Test via RDP
3. Test on Terminal Server
4. Test crash scenarios
5. Verify registry restoration

## Recovery
If locked out: Boot to Safe Mode and restore registry:
```registry
[HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon]
"Userinit"="C:\\Windows\\System32\\userinit.exe,"
```

## Complete Flow Example
```
Registry: "C:\MyApp.exe,"
↓
User logs in
↓  
Windows runs MyApp.exe (instead of userinit)
↓
MyApp shows setup UI
↓
User completes setup
↓
MyApp calls: userinit.exe
MyApp restores registry to: "userinit.exe,"  
MyApp exits
↓
Windows continues → explorer.exe loads → Desktop appears
```