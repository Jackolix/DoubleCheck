#pragma once

// RegisterUI.exe --preview, in Debug builds only: the enrollment screens in a
// window, without a server, a YubiKey or a sign-in. Nothing is sent, nothing
// is written to a key, and userinit.exe is not started.
//
//   --preview                 click through the screens
//   --preview --dark|--light  instead of the Windows setting
//   --preview --scale 1.5     as on a display with 150 % scaling
//   --preview --size 1024x600 as on a display of that many pixels
//   --preview --shots <dir>   save a PNG of every screen and state and of a
//                             keyboard tour through both ways, then exit

#ifdef _DEBUG
#include <string>
#endif

namespace Preview {

#ifdef _DEBUG
struct Settings {
    bool enabled = false;
    bool themeGiven = false;
    bool dark = false;
    float scale = 0.0f;         // 0: the display's
    int width = 0, height = 0;  // 0: a window that fits the screens
    std::wstring shotsDirectory;
};

inline Settings& Get() {
    static Settings settings;
    return settings;
}

inline bool Enabled() { return Get().enabled; }
#else
inline bool Enabled() { return false; }
#endif

} // namespace Preview
