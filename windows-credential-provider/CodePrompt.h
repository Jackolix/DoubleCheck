//
// CodePrompt.h - the window that asks for the second factor: a YubiKey that the
// client reads itself, a 6-digit code in six boxes, the machine's recovery
// code in one field, or Microsoft's MFA (a QR code for the phone, a notification
// there, or a code).
//
// LogonUI draws the fields of a tile itself and knows only plain text fields.
// This window looks like the password field, takes its place on the tile, and is transparent otherwise. For everything else (a
// technician's user name), and when the window cannot be shown, the caller
// shows the code field on the tile.
//
// The window stays open while LogonUI waits for the user, not during a call of
// LogonUI: then LogonUI shows its own progress in the same place. LogonUI
// handles the messages of the thread that it uses for credential providers, so
// all of this runs on that thread.
//
// HKLM\SOFTWARE\DoubleCheck\2FA, CodeWindow (DWORD) = 0 turns the window off.
// When LogonUI crashed with the window open, the next LogonUI does without it.
//

#pragma once

#include <windows.h>
#include <functional>
#include <string>

namespace CodePrompt {

enum class Result {
    Accepted, // a check accepted a code
    Cancelled // by the user, or nothing was typed for two minutes
};

// Checks a code. It runs while the window says so and may take a moment. False
// with the reason in error leaves the window open for another code.
using Check = std::function<bool(const std::wstring& code, std::wstring& error)>;

// Reads the user's YubiKey. Both functions run on a thread of their own, which
// can outlive the window and the owner (a key that waits for a touch cannot be
// interrupted): they must not use the owner.
struct KeyReader {
    bool touch = false;                  // the key wants to be touched
    std::function<bool()> isConnected;
    std::function<std::wstring()> read;  // the code, after the touch; empty if the key gave none
};

// Where a sign-in with Microsoft's MFA stands
struct MicrosoftState {
    enum class Step {
        Waiting,  // for the user to approve it on the phone; ask again in a second
        Code,     // the user has to type a code; with error, the last one was wrong
        Accepted,
        Failed    // over, error says why
    };
    Step step = Step::Failed;
    std::wstring error;
    // Waiting only: the QR code that the user scans, its squares row by row, '1'
    // for dark. Empty when the phone asks by itself.
    std::wstring qr;
};

// Asks the server about it. Runs while the window waits, on its thread.
struct Microsoft {
    std::function<MicrosoftState()> start;                         // also to start again
    std::function<MicrosoftState(const std::wstring& code)> next;  // with a code, or empty to only ask
};

struct Request {
    Check checkCode;     // gets six digits. Empty if the user has no such code: then microsoft is set.
    Check checkRecovery; // gets a text that looks like a recovery code (RecoveryCode.h)

    // With a YubiKey the window asks for it first. key is called for every try.
    std::function<KeyReader()> key;
    Check checkKey;

    // Microsoft's MFA, if the account can use it: next to the others, or the
    // only second factor
    Microsoft microsoft;
};

// Called once, when the window has closed by itself
using Finished = std::function<void(Result)>;

// Whether the window is used at all (see above).
bool IsEnabled();

// Opens the window over parent for the owner, as soon as LogonUI has cleared
// the tile. It takes the place of the tile's first text field (field 0) or of
// one below it: the caller hides that field.
// False if the window is turned off or cannot be shown.
bool Open(const void* owner, HWND parent, int field, Request request, Finished finished);

// Closes the owner's window, if it is open, without calling finished.
void Close(const void* owner);

} // namespace CodePrompt
