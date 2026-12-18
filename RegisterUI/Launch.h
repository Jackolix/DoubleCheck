#pragma once

// How RegisterUI was started.
//
//   RegisterUI.exe         as Winlogon's Userinit, after every sign-in: set up a
//                          second factor if the account needs one, then start
//                          the desktop (userinit.exe)
//   RegisterUI.exe --add   by the user, from the Start menu: add another second
//                          factor after a code of one they have, in a window.
//                          Never starts userinit.exe or signs out.

namespace Launch {

inline bool& AddModeFlag() {
    static bool add = false;
    return add;
}

inline bool AddMode() { return AddModeFlag(); }

} // namespace Launch
