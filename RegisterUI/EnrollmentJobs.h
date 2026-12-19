#pragma once

// What the enrollment screens ask the server and the YubiKey to do. Every
// function blocks until it is done, so the UI runs them as a BackgroundTask.

#include "BackgroundTask.h"
#include "NetworkService.h"
#include <string>

// What happens after the sign-in of this account.
enum class Decision {
    Desktop,     // has a second factor, is exempt, or none is required
    Enroll,      // needs one and may set it up here
    SignOut,     // needs one but may not set it up here
    Unreachable  // the server did not say
};

namespace Jobs {

struct StatusResult {
    bool reached = false; // the server answered
    UserStatusResponse status;
};

Decision Decide(const StatusResult& result);

// Whether the account gets no desktop before it has set up a second factor:
// the server says so, or the server does not answer now but told the sign-in
// screen (SetupRequired.h).
bool MustSetUp(const StatusResult& result);

// Adding another second factor (RegisterUI --add): may this account do it here?
enum class AddDecision {
    Confirm,      // yes, after a code of a factor it has
    NoFactor,     // it has none yet: the setup at sign-in is the way
    NotAllowed,   // the organization doesn't let users add factors themselves, or the account is locked
    Unreachable   // the server did not say
};
AddDecision DecideAdd(const StatusResult& result);

struct ConfirmResult {
    bool ok = false;
    bool cancelled = false;
    bool noKeyCredential = false; // no YubiKey, or none with the account's OATH credential
    std::string error;
    std::string enrollmentCode; // one-time, for the enrollment that follows
};

struct AuthenticatorSetup {
    bool ok = false;
    std::string error;
    std::string secret;   // Base32, for typing it into the app
    std::string qrImage;  // data:image/png;base64,...
    std::string methodId;
};

struct VerifyResult {
    bool ok = false;
    std::string error;
};

// The steps of SetUpYubiKey, as TaskContext::progress reports them.
enum YubiKeyStep {
    YubiKeyStepRegister = 0, // the server creates the second factor and its secret
    YubiKeyStepWrite,        // the secret goes onto the key
    YubiKeyStepReadCode,     // the key shows that it works (with a touch, if asked for)
    YubiKeyStepConfirm,      // the server checks that code
    YubiKeyStepCount
};

struct YubiKeyResult {
    bool ok = false;
    bool cancelled = false;
    int failedStep = YubiKeyStepRegister;
    std::string error;
};

StatusResult CheckStatus(const AccountRef& account);

// A code of one of the account's second factors. The server checks it like a
// sign-in, so wrong codes count towards the lockout.
ConfirmResult Confirm(const AccountRef& account, const std::string& code);
// The same, with the code read from the account's OATH credential (time- or
// counter-based) on a plugged-in YubiKey. While the job waits for a touch,
// TaskContext::attention is set.
ConfirmResult ConfirmWithYubiKey(const AccountRef& account, TaskContext& context);

// enrollmentCode: from Confirm, when the account already has a second factor
AuthenticatorSetup BeginAuthenticator(const AccountRef& account, const std::string& enrollmentCode = std::string());
VerifyResult VerifyCode(const AccountRef& account, const std::string& methodId, const std::string& code);

// Whether a YubiKey is plugged in.
bool DetectYubiKey();

// While the job waits for a touch, TaskContext::attention is set; cancel ends the wait.
// enrollmentCode: from Confirm, when the account already has a second factor
YubiKeyResult SetUpYubiKey(const AccountRef& account, const std::string& name, bool requireTouch,
                           const std::string& enrollmentCode, TaskContext& context);

} // namespace Jobs
