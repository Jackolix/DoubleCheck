#pragma once
#include <string>

#include "CurrentAccount.h"

enum class Screen {
    Connect,        // waiting for the server to say what this account needs
    Choose,         // which second factor
    Authenticator,
    YubiKey,
    Done
};

// How the enrollment screens ended.
enum class Outcome {
    None,     // still open
    Desktop,  // enrolled, or put off: start the desktop
    SignOut   // a second factor is required and cannot be set up here
};

enum class EnrolledWith { Nothing, Authenticator, YubiKey, YubiKeyWithTouch };

struct AuthenticatorState {
    enum class Stage { Loading, Ready, Failed };
    Stage stage = Stage::Loading;
    std::string loadError;
    std::string secret;     // Base32, for typing it into the app
    std::string methodId;
    bool showSecret = false;
    char code[8] = "";
    bool verifying = false;
    std::string codeError;
    bool focusCode = false; // put the keyboard into the code boxes on the next frame
};

struct YubiKeyState {
    enum class Stage { Insert, Options, Working, Failed };
    Stage stage = Stage::Insert;
    char name[64] = "YubiKey";
    bool requireTouch = false;
    int step = 0;           // the Jobs::YubiKeyStep that runs, or the one that failed
    bool waitsForTouch = false;
    bool cancelling = false;
    std::string error;
    double nextDetection = 0.0;
};

struct AppState {
    Screen screen = Screen::Connect;
    double screenSince = 0.0;
    Outcome outcome = Outcome::None;
    AccountRef account;     // the signed-in Windows account

    // Connect
    bool unreachable = false;       // the server did not answer the last request
    double nextStatusCheck = 0.0;

    // Choose: what the account's policy allows and this screen can set up
    bool offerAuthenticator = true;
    bool offerYubiKey = true;

    AuthenticatorState authenticator;
    YubiKeyState yubiKey;
    EnrolledWith enrolledWith = EnrolledWith::Nothing;
};
