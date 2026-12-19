#pragma once

// How RegisterUI was started, and what it tells the program that started it.
//
//   RegisterUI.exe --sign-in  by DoubleCheckLogon.exe (Launcher/), which is
//                             Winlogon's Userinit, after every sign-in: set up
//                             a second factor if the account needs one, then
//                             end. DoubleCheckLogon.exe starts the desktop
//                             (userinit.exe), also when RegisterUI crashed.
//   RegisterUI.exe            the same, but starts the desktop itself: for
//                             machines whose Userinit still names RegisterUI
//   RegisterUI.exe --add      by the user, from the Start menu: add another
//                             second factor after a code of one they have, in
//                             a window. Never starts userinit.exe or signs out.

namespace Launch {

// Exit code of "this user is being signed out: do not start the desktop".
constexpr int kExitSignedOut = 0x4443;

// Exit code of "the desktop may start". Every other exit code, a crash
// included, lets the desktop start too, unless the account must set up a
// second factor first (SetupRequired.h).
constexpr int kExitDesktop = 0x4442;

inline bool& DesktopFlag() {
    static bool desktop = false;
    return desktop;
}

inline bool& AddModeFlag() {
    static bool add = false;
    return add;
}

inline bool AddMode() { return AddModeFlag(); }

// DoubleCheckLogon.exe waits for this process and starts the desktop.
inline bool& LauncherWaitsFlag() {
    static bool waits = false;
    return waits;
}

inline bool LauncherWaits() { return LauncherWaitsFlag(); }

inline bool& SignedOutFlag() {
    static bool signedOut = false;
    return signedOut;
}

} // namespace Launch
