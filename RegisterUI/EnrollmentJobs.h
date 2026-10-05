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

AuthenticatorSetup BeginAuthenticator(const AccountRef& account);
VerifyResult VerifyCode(const AccountRef& account, const std::string& methodId, const std::string& code);

// Whether a YubiKey is plugged in.
bool DetectYubiKey();

// While the job waits for a touch, TaskContext::attention is set; cancel ends the wait.
YubiKeyResult SetUpYubiKey(const AccountRef& account, const std::string& name, bool requireTouch, TaskContext& context);

} // namespace Jobs
