# RegisterUI - Two-Factor Authentication Setup

A modern Windows application for configuring two-factor authentication (2FA) during system initialization. Built with ImGui and DirectX 11, this component provides an intuitive setup wizard for TOTP authenticator apps and YubiKey hardware security keys.

## Features

- **Interactive Setup Wizard**: Step-by-step 2FA configuration
- **TOTP Support**: Compatible with Google Authenticator, Microsoft Authenticator, Authy, etc.
- **YubiKey Integration**: Hardware security key setup with OATH/OTP support
- **Modern UI**: Clean, responsive interface built with Dear ImGui
- **System Integration**: Seamless integration with Windows credential provider
- **Skip Option**: Allows users to defer 2FA setup

## Architecture

The application follows a clean, modular architecture:

```
RegisterUI/
├── AppTypes.h              # UI state definitions and data structures
├── Application.h/.cpp      # Main application lifecycle management
├── WindowManager.h/.cpp    # Window creation and message handling
├── RenderSystem.h/.cpp     # DirectX 11 and ImGui rendering
├── UIManager.h/.cpp        # UI screens and user interactions
└── RegisterUI_New.cpp      # Application entry point
```

### Core Components

- **Application**: Orchestrates all subsystems and manages application lifecycle
- **WindowManager**: Handles Win32 window creation, message processing, and cleanup
- **RenderSystem**: Manages DirectX 11 device, ImGui context, and rendering pipeline
- **UIManager**: Contains all UI screens, state management, and user interaction logic

## UI Flow

1. **Welcome Screen**: Introduction and current user information
2. **Method Selection**: Choose between TOTP authenticator or YubiKey
3. **Setup Process**:
   - **TOTP**: QR code generation and verification
   - **YubiKey**: Device detection, programming, and testing
4. **Completion**: Summary and system handoff

## Build Requirements

- **Visual Studio 2022** with C++17 support
- **Windows SDK 10.0** or later
- **DirectX 11** runtime libraries

### Dependencies

- **Dear ImGui**: Immediate mode GUI framework
- **DirectX 11**: Graphics rendering
- **Windows API**: System integration

## Building

1. Open `RegisterUI.sln` in Visual Studio
2. Select Release/x64 configuration
3. Build solution (Ctrl+Shift+B)

The built executable will be located in `x64/Release/RegisterUI.exe`

## Integration

RegisterUI is designed to be launched during Windows system initialization:

1. **Credential Provider**: Called by the custom credential provider after authentication
2. **System Events**: Notifies shell readiness via `ShellDesktopSwitchEvent`
3. **Desktop Launch**: Starts `userinit.exe` to continue normal Windows startup

## Configuration

The application automatically detects:
- Current Windows username and domain
- Available system fonts (Segoe UI, Calibri, Arial)
- YubiKey devices (when connected)

## Security Considerations

- **TOTP Secrets**: Generated using cryptographically secure random methods
- **QR Codes**: Created with proper TOTP URI format for authenticator compatibility
- **YubiKey Programming**: Supports multiple slots with OATH-TOTP/HOTP
- **No Persistence**: Secrets are only stored temporarily during setup

## Development Notes

- **Modern C++**: Uses RAII, smart pointers, and exception safety
- **Error Handling**: Robust error checking and graceful degradation
- **Resource Management**: Automatic cleanup of DirectX and ImGui resources
- **Thread Safety**: Single-threaded design optimized for UI responsiveness

## Future Enhancements

- **FIDO2/WebAuthn**: Support for modern passwordless authentication
- **Biometric Integration**: Windows Hello fingerprint/face recognition
- **Multiple Devices**: Support for backup authentication methods
- **Enterprise Policies**: Group Policy configuration support

## License

Part of the Custom Credential Provider project. See main repository for licensing information.