#pragma once
#include <string>

#include "CurrentAccount.h"

enum class Screen {
    Connect,        // waiting for the server to say what this account needs
    Confirm,        // adding a factor (Launch.h): a code of one the account has
    Unavailable,    // adding a factor isn't possible for this account
    Choose,         // which second factor
    Authenticator,
    YubiKey,
    Done
};

// How the enrollment screens ended.
enum class Outcome {
    None,     // still open
    Desktop,  // enrolled, or put off: start the desktop
    SignOut,  // a second factor is required and cannot be set up here
    Leave     // the setup cannot be put off, and the user signs out instead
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

// Adding another second factor: proving one the account has.
struct ConfirmState {
    char code[8] = "";
    bool typingOTP = false;     // the YubiKey types a Yubico OTP into otp when touched
    char otp[72] = "";
    bool checking = false;      // a typed code is with the server
    bool readingKey = false;    // the code comes from the YubiKey
    bool waitsForTouch = false;
    std::string error;
    bool focusCode = true;
};

struct AppState {
    Screen screen = Screen::Connect;
    double screenSince = 0.0;
    Outcome outcome = Outcome::None;
    AccountRef account;     // the signed-in Windows account

    // Adding another second factor (Launch.h)
    bool addMode = false;
    bool offerKeyConfirm = false;  // the account has a YubiKey OATH credential to read a code from
    bool offerTouchOTP = false;    // the account has a YubiKey that types a code when touched
    std::string unavailable;       // why adding isn't possible (Screen::Unavailable)
    ConfirmState confirm;
    std::string enrollmentCode;    // one-time, from the confirmation
    bool enrollmentCodeUsed = false; // sent with a setup: the next one needs a new confirmation

    // Connect
    bool mustSetUp = false;         // no desktop before the setup (Jobs::MustSetUp)
    int daysLeft = 0;               // for how many days it can still be put off; 0: without a limit
    bool unreachable = false;       // the server did not answer the last request
    double nextStatusCheck = 0.0;

    // Choose: what the account's policy allows and this screen can set up
    bool offerAuthenticator = true;
    bool offerYubiKey = true;

    AuthenticatorState authenticator;
    YubiKeyState yubiKey;
    EnrolledWith enrolledWith = EnrolledWith::Nothing;
};
