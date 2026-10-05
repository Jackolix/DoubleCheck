#include "EnrollmentJobs.h"
#include "FileLogger.h"
#include "Preview.h"
#include "YubiKeyOATH.h"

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

StatusResult CheckStatus(const AccountRef& account) {
    StatusResult result;
    if (Preview::Enabled()) {
        Sleep(1200);
        result.reached = true;
        result.status.success = true;
        result.status.require_setup = true;
        result.status.can_enroll = true;
        result.status.allowed_method_types = {"totp", "yubikey_totp"};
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

AuthenticatorSetup BeginAuthenticator(const AccountRef& account) {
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

YubiKeyResult SetUpYubiKey(const AccountRef& account, const std::string& name, bool requireTouch, TaskContext& context) {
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

    // 1. The server creates the pending second factor and its secret
    context.progress = result.failedStep = YubiKeyStepRegister;
    YubiKeyOATHRegistrationRequest request;
    request.account = account;
    request.device_name = name.empty() ? "YubiKey" : name;
    request.slot = 1;
    request.oath_type = "totp";
    request.touch_policy = requireTouch ? "ALWAYS" : "NEVER";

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

        if (requireTouch) {
            // The prompt is on screen before the key starts to blink
            context.attention = true;
            Sleep(150);
            log.LogInfo("Waiting for YubiKey touch to generate code", kComponent);
        }

        const ULONGLONG deadline = GetTickCount64() + 60 * 1000;
        for (;;) {
            if (context.cancel) {
                result.cancelled = true;
                return result;
            }
            code = key.CalculateTOTP(credential.name);
            if (!code.empty()) break;

            const std::string keyError = key.GetLastError();
            if (!WaitsForTouch(keyError)) {
                result.error = "The YubiKey didn’t return a code. Plug it in again, then try again.";
                log.LogError("YubiKey code generation failed: " + keyError, kComponent);
                return result;
            }
            if (GetTickCount64() > deadline) {
                result.error = "The YubiKey wasn’t touched in time. Try again and touch the key when it blinks.";
                log.LogError("No YubiKey touch within a minute", kComponent);
                return result;
            }
            Sleep(100);
        }
        context.attention = false;
        if (context.cancel) {
            result.cancelled = true;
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
