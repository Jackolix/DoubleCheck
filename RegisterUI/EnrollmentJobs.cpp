#include "EnrollmentJobs.h"
#include "FileLogger.h"
#include "Launch.h"
#include "Preview.h"
#include "YubiKeyOATH.h"
#include "../windows-credential-provider/SetupRequired.h"

namespace {

const char* const kComponent = "Enrollment";

// What the user reads when a request failed: the server's own sentence, or
// that the server did not answer.
std::string Problem(const std::string& serverMessage) {
    if (!serverMessage.empty()) return serverMessage;
    return "This PC can’t reach the DoubleCheck server. Check the network connection and try again.";
}

// The key answers 0x6982 (27010) until it has been touched.
bool WaitsForTouch(const std::string& keyError) {
    return keyError.find("27010") != std::string::npos || keyError.find("6982") != std::string::npos;
}

// Reads a code of the credential from a connected key: time-based, or the
// next one of a counter-based (hotp) credential. Waits up to a minute for a
// touch when the credential asks for one. announceTouch puts the touch prompt
// on screen before the first try (the credential is known to need it). False
// with error set, or with cancelled set.
bool ReadKeyCode(YubiKeyOATH::YubiKeyInterface& key, const std::string& name, bool hotp, bool announceTouch,
                 TaskContext& context, std::string& code, std::string& error, bool& cancelled) {
    FileLogger& log = FileLogger::GetInstance();
    if (announceTouch) {
        // The prompt is on screen before the key starts to blink
        context.attention = true;
        Sleep(150);
        log.LogInfo("Waiting for YubiKey touch to generate code", kComponent);
    }

    const ULONGLONG deadline = GetTickCount64() + 60 * 1000;
    for (;;) {
        if (context.cancel) {
            context.attention = false;
            cancelled = true;
            return false;
        }
        code = hotp ? key.CalculateHOTP(name) : key.CalculateTOTP(name);
        if (!code.empty()) break;

        const std::string keyError = key.GetLastError();
        if (!WaitsForTouch(keyError)) {
            context.attention = false;
            error = "The YubiKey didn’t return a code. Plug it in again, then try again.";
            log.LogError("YubiKey code generation failed: " + keyError, kComponent);
            return false;
        }
        context.attention = true;
        if (GetTickCount64() > deadline) {
            context.attention = false;
            error = "The YubiKey wasn’t touched in time. Try again and touch the key when it blinks.";
            log.LogError("No YubiKey touch within a minute", kComponent);
            return false;
        }
        Sleep(100);
    }
    context.attention = false;
    if (context.cancel) {
        cancelled = true;
        return false;
    }
    return true;
}

// The kind of the key's credential of this name: OATH_TYPE_TOTP,
// OATH_TYPE_HOTP, or 0 for none. A key that doesn't answer the list is asked
// for a time-based code instead: it refuses an unknown name, and one that
// waits for a touch exists. (Never a counter-based code: that would use one up.)
BYTE KeyCredentialType(YubiKeyOATH::YubiKeyInterface& key, const std::string& name) {
    BYTE type = 0;
    if (key.GetCredentialType(name, type)) return type;
    FileLogger::GetInstance().LogWarning("The YubiKey didn't list its credentials: " + key.GetLastError(), kComponent);
    if (!key.CalculateTOTP(name).empty() || WaitsForTouch(key.GetLastError())) return YubiKeyOATH::OATH_TYPE_TOTP;
    return 0;
}

} // namespace

namespace Jobs {

Decision Decide(const StatusResult& result) {
    if (!result.reached) return Decision::Unreachable;
    const UserStatusResponse& status = result.status;
    if (status.has_registered_method || !status.require_setup) return Decision::Desktop;
    // A second factor is required but may not be enrolled here. The credential
    // provider normally refuses this sign-in already; never hand out a desktop.
    if (!status.can_enroll) return Decision::SignOut;
    // Unknown accounts are created by the server when they enroll.
    return Decision::Enroll;
}

bool MustSetUp(const StatusResult& result) {
    switch (Decide(result)) {
    case Decision::Enroll:      return !result.status.can_skip_setup;
    case Decision::Unreachable: return !Preview::Enabled() && SetupRequired::InThisSession();
    default:                    return false;
    }
}

AddDecision DecideAdd(const StatusResult& result) {
    if (!result.reached) return AddDecision::Unreachable;
    if (!result.status.has_registered_method) return AddDecision::NoFactor;
    return result.status.can_add_methods ? AddDecision::Confirm : AddDecision::NotAllowed;
}

StatusResult CheckStatus(const AccountRef& account) {
    StatusResult result;
    if (Preview::Enabled()) {
        Sleep(1200);
        result.reached = true;
        result.status.success = true;
        result.status.require_setup = true;
        result.status.can_enroll = true;
        result.status.allowed_method_types = {"totp", "yubikey_totp"};
        result.status.has_registered_method = Launch::AddMode();
        result.status.can_add_methods = Launch::AddMode();
        result.status.has_yubikey_oath = Launch::AddMode();
        result.status.has_yubico_otp = Launch::AddMode();
        return result;
    }

    NetworkService& network = NetworkService::GetInstance();
    if (!network.Initialize()) {
        FileLogger::GetInstance().LogWarning("Failed to initialize NetworkService - cannot check user status", kComponent);
        return result;
    }

    UserStatusRequest request;
    request.machine_guid = network.GetMachineGuid();
    request.account = account;
    result.reached = network.CheckUserStatus(request, result.status) && result.status.success;
    if (!result.reached) {
        FileLogger::GetInstance().LogWarning("The server did not answer the user status request", kComponent);
    }
    return result;
}

ConfirmResult Confirm(const AccountRef& account, const std::string& code) {
    ConfirmResult result;
    if (Preview::Enabled()) {
        Sleep(600);
        result.ok = code != "000000";
        result.error = "The code is not valid.";
        result.enrollmentCode = "PREVIEW";
        return result;
    }

    EnrollConfirmRequest request;
    request.account = account;
    request.otp_code = code;
    EnrollConfirmResponse response;
    if (NetworkService::GetInstance().ConfirmForEnrollment(request, response) && response.success) {
        result.ok = true;
        result.enrollmentCode = response.enrollment_code;
        FileLogger::GetInstance().LogInfo("Second factor confirmed - the user may add another one", kComponent);
    } else {
        result.error = Problem(response.message);
        FileLogger::GetInstance().LogWarning("Confirmation refused: " + response.error, kComponent);
    }
    return result;
}

ConfirmResult ConfirmWithYubiKey(const AccountRef& account, TaskContext& context) {
    ConfirmResult result;
    if (Preview::Enabled()) {
        Sleep(800);
        context.attention = true;
        for (int i = 0; i < 20 && !context.cancel; i++) Sleep(100);
        context.attention = false;
        result.cancelled = context.cancel;
        result.ok = !result.cancelled;
        result.enrollmentCode = "PREVIEW";
        return result;
    }

    std::string code;
    {
        YubiKeyOATH::YubiKeyInterface key;
        if (!key.Initialize() || !key.IsYubiKeyPresent() || !key.Connect()) {
            result.noKeyCredential = true;
            result.error = "No YubiKey found. Plug in the key you sign in with, then try again.";
            FileLogger::GetInstance().LogWarning("No YubiKey to confirm with: " + key.GetLastError(), kComponent);
            return result;
        }
        const BYTE type = KeyCredentialType(key, account.OathCredentialName());
        if (type != YubiKeyOATH::OATH_TYPE_TOTP && type != YubiKeyOATH::OATH_TYPE_HOTP) {
            result.noKeyCredential = true;
            result.error = "This YubiKey isn’t set up for your account. Plug in the key you sign in with, or type a code instead.";
            FileLogger::GetInstance().LogWarning("The YubiKey has no credential for this account", kComponent);
            return result;
        }
        const bool hotp = type == YubiKeyOATH::OATH_TYPE_HOTP;
        FileLogger::GetInstance().LogInfo(std::string("Reading a ") + (hotp ? "counter-based" : "time-based") +
                                          " code from the YubiKey", kComponent);
        if (!ReadKeyCode(key, account.OathCredentialName(), hotp, false, context, code, result.error, result.cancelled)) {
            return result;
        }
    }
    if (context.cancel) {
        result.cancelled = true;
        return result;
    }
    return Confirm(account, code);
}

AuthenticatorSetup BeginAuthenticator(const AccountRef& account, const std::string& enrollmentCode) {
    AuthenticatorSetup result;
    if (Preview::Enabled()) {
        Sleep(700);
        result.ok = true;
        result.secret = "JBSWY3DPEHPK3PXPJBSWY3DPEHPK3PXP";
        result.methodId = "preview";
        return result;
    }

    TOTPRegistrationRequest request;
    request.account = account;
    request.device_name = "Authenticator app";
    request.enrollment_code = enrollmentCode;

    TOTPRegistrationResponse response;
    if (NetworkService::GetInstance().RegisterTOTP(request, response) && response.success) {
        result.ok = true;
        result.secret = response.secret;
        result.qrImage = response.qr_code_data;
        result.methodId = response.method_id;
        FileLogger::GetInstance().LogInfo("Authenticator app enrollment started", kComponent);
    } else {
        result.error = Problem(response.message);
        FileLogger::GetInstance().LogError("Authenticator app enrollment failed: " + response.message, kComponent);
    }
    return result;
}

VerifyResult VerifyCode(const AccountRef& account, const std::string& methodId, const std::string& code) {
    VerifyResult result;
    if (Preview::Enabled()) {
        Sleep(600);
        result.ok = code != "000000";
        result.error = "That code wasn’t accepted.";
        return result;
    }

    TOTPVerificationRequest request;
    request.account = account;
    request.otp_code = code;
    request.method_id = methodId;

    TOTPRegistrationResponse response;
    if (NetworkService::GetInstance().VerifyTOTP(request, response) && response.success) {
        result.ok = true;
        FileLogger::GetInstance().LogInfo("First code accepted - second factor is active", kComponent);
    } else {
        result.error = Problem(response.message);
        FileLogger::GetInstance().LogError("First code refused: " + response.message, kComponent);
    }
    return result;
}

bool DetectYubiKey() {
    if (Preview::Enabled()) {
        static const ULONGLONG start = GetTickCount64();
        return GetTickCount64() - start > 2500;
    }

    // Without a reader Windows stops the Smart Card service, and the context
    // cannot be established: that is "no key", not an error.
    YubiKeyOATH::YubiKeyInterface key;
    return key.Initialize() && key.IsYubiKeyPresent();
}

YubiKeyResult SetUpYubiKey(const AccountRef& account, const std::string& name, bool requireTouch,
                           const std::string& enrollmentCode, TaskContext& context) {
    FileLogger& log = FileLogger::GetInstance();
    YubiKeyResult result;

    if (Preview::Enabled()) {
        for (int step = 0; step < YubiKeyStepCount; step++) {
            context.progress = step;
            if (step == YubiKeyStepReadCode && requireTouch) {
                context.attention = true;
                for (int i = 0; i < 40 && !context.cancel; i++) Sleep(100);
                context.attention = false;
                if (context.cancel) {
                    result.cancelled = true;
                    return result;
                }
            } else {
                Sleep(700);
            }
        }
        result.ok = true;
        return result;
    }

    // Adding a key next to a factor the account has: the key must not hold the
    // account's credential yet. Writing it again would replace the one that
    // the other second factor signs in with.
    if (!enrollmentCode.empty()) {
        YubiKeyOATH::YubiKeyInterface key;
        if (key.Initialize() && key.Connect() && KeyCredentialType(key, account.OathCredentialName()) != 0) {
            result.error = "This YubiKey is already set up for your account. To add a key, plug in another one.";
            log.LogWarning("The YubiKey already holds this account's credential - not overwriting it", kComponent);
            return result;
        }
    }

    // 1. The server creates the pending second factor and its secret
    context.progress = result.failedStep = YubiKeyStepRegister;
    YubiKeyOATHRegistrationRequest request;
    request.account = account;
    request.device_name = name.empty() ? "YubiKey" : name;
    request.slot = 1;
    request.oath_type = "totp";
    request.touch_policy = requireTouch ? "ALWAYS" : "NEVER";
    request.enrollment_code = enrollmentCode;

    TOTPRegistrationResponse registered;
    NetworkService& network = NetworkService::GetInstance();
    if (!network.RegisterYubiKeyOATH(request, registered) || !registered.success) {
        result.error = Problem(registered.message);
        log.LogError("YubiKey server registration failed: " + registered.message, kComponent);
        return result;
    }

    // 2. Write the credential to the key
    context.progress = result.failedStep = YubiKeyStepWrite;
    std::vector<BYTE> secret = YubiKeyOATH::YubiKeyInterface::Base32Decode(registered.secret);
    if (secret.empty()) {
        result.error = "The server sent a secret that this PC can’t read. Try again.";
        log.LogError("Base32 decode failed for secret", kComponent);
        return result;
    }
    // The key takes exactly 20 bytes
    if (secret.size() != 20) {
        log.LogInfo("Secret size is " + std::to_string(secret.size()) + " bytes, resizing to 20 bytes", kComponent);
        secret.resize(20, 0);
    }

    YubiKeyOATH::OATHCredential credential{};
    credential.name = account.OathCredentialName();
    credential.secret = secret;
    credential.type = YubiKeyOATH::OATH_TYPE_TOTP;
    credential.algorithm = YubiKeyOATH::OATH_ALG_SHA1;
    credential.digits = 6;
    credential.counter = 0;
    credential.touch_policy = request.touch_policy;

    {
        YubiKeyOATH::YubiKeyInterface key;
        if (!key.Initialize() || !key.Connect()) {
            result.error = "This PC lost the connection to the YubiKey. Plug it in again, then try again.";
            log.LogError("YubiKey connect failed: " + key.GetLastError(), kComponent);
            return result;
        }
        log.LogInfo("Programming YubiKey with credential: " + credential.name, kComponent);
        // Writing needs no touch; only reading a code does
        if (!key.PutCredential(credential)) {
            const std::string keyError = key.GetLastError();
            result.error = keyError.find("NO_SPACE") != std::string::npos
                ? "This YubiKey has no room for another credential. Remove one that you no longer use, then try again."
                : "The YubiKey didn’t accept the credential. Plug it in again, then try again.";
            log.LogError("Failed to program YubiKey: " + keyError, kComponent);
            return result;
        }
        log.LogInfo("YubiKey programmed successfully", kComponent);
    }

    // 3. Read a first code from the key
    context.progress = result.failedStep = YubiKeyStepReadCode;
    std::string code;
    {
        YubiKeyOATH::YubiKeyInterface key;
        if (!key.Initialize() || !key.Connect()) {
            result.error = "This PC lost the connection to the YubiKey. Plug it in again, then try again.";
            log.LogError("YubiKey connect failed: " + key.GetLastError(), kComponent);
            return result;
        }

        if (!ReadKeyCode(key, credential.name, false, requireTouch, context, code, result.error, result.cancelled)) {
            return result;
        }
    }

    // 4. The server checks that code and activates the second factor
    context.progress = result.failedStep = YubiKeyStepConfirm;
    TOTPVerificationRequest verification;
    verification.account = account;
    verification.otp_code = code;
    verification.method_id = registered.method_id;

    TOTPRegistrationResponse verified;
    if (!network.VerifyYubiKeyOATH(verification, verified) || !verified.success) {
        result.error = Problem(verified.message);
        log.LogError("YubiKey OATH verification failed: " + verified.message, kComponent);
        return result;
    }

    log.LogInfo("YubiKey OATH setup and verification successful", kComponent);
    result.ok = true;
    return result;
}

} // namespace Jobs
