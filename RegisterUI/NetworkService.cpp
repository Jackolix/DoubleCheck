#include "NetworkService.h"
#include "ConfigService.h"
#include "FileLogger.h"
#include "../windows-credential-provider/ServerClock.h"
#include "../windows-credential-provider/SignInPlace.h"
#include <iostream>
#include <sstream>
#include <vector>
#include <thread>
#include <chrono>
#include <wincrypt.h>

#pragma comment(lib, "crypt32.lib")

NetworkService& NetworkService::GetInstance() {
    static NetworkService instance;
    return instance;
}

NetworkService::~NetworkService() {
    Cleanup();
}

bool NetworkService::Initialize() {
    if (initialized_) return true;

    // Load configuration from registry
    ConfigService& configService = ConfigService::GetInstance();
    if (!configService.Initialize()) {
        FileLogger::GetInstance().LogError("Failed to initialize ConfigService", "NetworkService");
        return false;
    }

    // Get server configuration
    serverHost_ = configService.GetServerHost();
    serverPort_ = static_cast<INTERNET_PORT>(configService.GetServerPort());
    serverPath_ = configService.GetServerPath();
    useHttps_ = configService.UseHttps();
    timeoutMs_ = static_cast<DWORD>(configService.GetTimeoutMs());

    FileLogger::GetInstance().LogInfo("Using server " + serverHost_ + ":" + std::to_string(serverPort_) + serverPath_, "NetworkService");

    // Plain HTTP only to this machine itself (a test server): enrollment sends
    // the new factor's secret, which nobody on the network may read.
    if (!useHttps_) {
        std::string host = serverHost_;
        for (auto& c : host) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
        const bool loopback = host == "localhost" || host == "[::1]" || host == "::1" || host.rfind("127.", 0) == 0;
        if (!loopback) {
            FileLogger::GetInstance().LogError("Refusing plain HTTP to " + serverHost_ + ": the server address must start with https://", "NetworkService");
            return false;
        }
    }

    // Initialize WinHTTP
    hSession_ = WinHttpOpen(L"RegisterUI/1.0",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS, 0);

    if (!hSession_) {
        FileLogger::GetInstance().LogError("Failed to open WinHTTP session", "NetworkService");
        return false;
    }

    // Convert server host to wide string
    int wideLen = MultiByteToWideChar(CP_UTF8, 0, serverHost_.c_str(), -1, nullptr, 0);
    if (wideLen <= 0) {
        FileLogger::GetInstance().LogError("Failed to convert host to wide string", "NetworkService");
        return false;
    }

    std::vector<wchar_t> wideHost(wideLen);
    MultiByteToWideChar(CP_UTF8, 0, serverHost_.c_str(), -1, wideHost.data(), wideLen);

    // Connect to server
    hConnect_ = WinHttpConnect(hSession_, wideHost.data(), serverPort_, 0);
    if (!hConnect_) {
        FileLogger::GetInstance().LogError("Failed to connect to " + serverHost_ + ":" + std::to_string(serverPort_), "NetworkService");
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
        return false;
    }

    initialized_ = true;
    FileLogger::GetInstance().LogInfo("Initialized successfully", "NetworkService");
    return true;
}

void NetworkService::Cleanup() {
    if (hConnect_) {
        WinHttpCloseHandle(hConnect_);
        hConnect_ = nullptr;
    }
    if (hSession_) {
        WinHttpCloseHandle(hSession_);
        hSession_ = nullptr;
    }
    initialized_ = false;
}

bool NetworkService::CheckUserStatus(const UserStatusRequest& request, UserStatusResponse& response) {
    if (!Initialize()) return false;

    std::string jsonData = CreateJsonFromUserStatusRequest(request);
    std::string responseData;

    if (SendHttpRequest("/client/users/status", jsonData, responseData)) {
        return ParseUserStatusResponse(responseData, response);
    }

    // Return default response if network fails
    response.success = false;
    response.message = "Network error - using defaults";
    response.user_exists = false;
    response.requires_2fa = true;
    response.has_registered_method = false;
    response.enforcement_mode = "all_users";
    response.show_otp_field = true;
    response.seamless_auth = false;

    return true; // Return true so caller can proceed with defaults
}

bool NetworkService::RegisterTOTP(const TOTPRegistrationRequest& request, TOTPRegistrationResponse& response) {
    if (!Initialize()) return false;

    std::string jsonData = CreateJsonFromTOTPRequest(request);
    std::string responseData;

    if (SendHttpRequest("/client/enroll/otp", jsonData, responseData)) {
        return ParseTOTPResponse(responseData, response);
    }

    return false;
}

bool NetworkService::VerifyTOTP(const TOTPVerificationRequest& request, TOTPRegistrationResponse& response) {
    if (!Initialize()) return false;

    std::string jsonData = CreateJsonFromTOTPVerifyRequest(request);
    std::string responseData;

    if (SendHttpRequest("/client/enroll/verify", jsonData, responseData)) {
        return ParseTOTPResponse(responseData, response);
    }

    return false;
}

bool NetworkService::RegisterYubiKeyOATH(const YubiKeyOATHRegistrationRequest& request, TOTPRegistrationResponse& response) {
    if (!Initialize()) return false;

    std::string jsonData = CreateJsonFromYubiKeyOATHRequest(request);
    std::string responseData;

    if (SendHttpRequest("/client/enroll/otp", jsonData, responseData)) {
        return ParseTOTPResponse(responseData, response);
    }

    return false;
}

bool NetworkService::VerifyYubiKeyOATH(const TOTPVerificationRequest& request, TOTPRegistrationResponse& response) {
    if (!Initialize()) return false;

    std::string jsonData = CreateJsonFromTOTPVerifyRequest(request);
    std::string responseData;

    if (SendHttpRequest("/client/enroll/verify", jsonData, responseData)) {
        return ParseTOTPResponse(responseData, response);
    }

    return false;
}

bool NetworkService::SetupYubiKeyOTP(const YubiKeyOTPSetupRequest& request, YubiKeyOTPSetupResponse& response) {
    if (!Initialize()) return false;

    std::string jsonData = CreateJsonFromYubiKeyOTPRequest(request);
    std::string responseData;

    if (SendHttpRequest("/client/enroll/yubikey-otp", jsonData, responseData)) {
        return ParseYubiKeyOTPResponse(responseData, response);
    }

    return false;
}

bool NetworkService::ConfirmForEnrollment(const EnrollConfirmRequest& request, EnrollConfirmResponse& response) {
    if (!Initialize()) return false;

    const std::string jsonData = "{" + AccountJson(request.account) + ",\"otp_code\":\"" +
                                 EscapeJsonString(request.otp_code) + "\"}";
    std::string responseData;
    if (!SendHttpRequest("/client/enroll/confirm", jsonData, responseData)) {
        return false;
    }

    // The values are plain strings without quotes inside: the error codes, the
    // server's sentences and a code of letters and digits
    const auto field = [&responseData](const char* key) {
        const std::string marker = std::string("\"") + key + "\":\"";
        const size_t start = responseData.find(marker);
        if (start == std::string::npos) return std::string();
        const size_t from = start + marker.size();
        const size_t end = responseData.find('"', from);
        return end == std::string::npos ? std::string() : responseData.substr(from, end - from);
    };
    response.success = responseData.find("\"success\":true") != std::string::npos;
    response.error = field("error");
    response.message = field("message");
    response.enrollment_code = field("enrollment_code");
    if (response.success && response.enrollment_code.empty()) {
        response.success = false; // a server before self-service
    }
    if (!response.success && response.message.empty()) {
        response.message = "The DoubleCheck server refused the request.";
    }
    FileLogger::GetInstance().LogInfo(response.success ? "Second factor confirmed for adding another one"
                                                       : "Confirmation refused: " + response.error, "NetworkService");
    return true;
}

bool NetworkService::SendHttpRequest(const std::string& path, const std::string& jsonData, std::string& response) {
    if (!hConnect_) {
        FileLogger::GetInstance().LogError("No connection handle available", "NetworkService");
        return false;
    }

    std::string fullPath = serverPath_ + path;
    FileLogger::GetInstance().LogInfo("Sending POST to " + fullPath, "NetworkService");
    FileLogger::GetInstance().LogInfo("Request body: " + std::to_string(jsonData.size()) + " bytes", "NetworkService");

    // Convert path to wide string
    int wideLen = MultiByteToWideChar(CP_UTF8, 0, fullPath.c_str(), -1, nullptr, 0);
    if (wideLen <= 0) {
        FileLogger::GetInstance().LogError("Failed to convert path to wide string", "NetworkService");
        return false;
    }

    std::vector<wchar_t> widePath(wideLen);
    MultiByteToWideChar(CP_UTF8, 0, fullPath.c_str(), -1, widePath.data(), wideLen);

    // Open request
    HINTERNET hRequest = WinHttpOpenRequest(hConnect_, L"POST", widePath.data(),
        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
        useHttps_ ? WINHTTP_FLAG_SECURE : 0);

    if (!hRequest) {
        FileLogger::GetInstance().LogError("Failed to open HTTP request - error: " + std::to_string(GetLastError()), "NetworkService");
        return false;
    }

    // Set headers
    std::wstring headers = L"Content-Type: application/json\r\n";

    // Add authentication header if client secret is available
    ConfigService& config = ConfigService::GetInstance();
    std::string clientSecret = config.GetClientSecret();
    if (!clientSecret.empty()) {
        // Convert client secret to wide string
        int secretWideLen = MultiByteToWideChar(CP_UTF8, 0, clientSecret.c_str(), -1, nullptr, 0);
        if (secretWideLen > 0) {
            std::vector<wchar_t> wideSecret(secretWideLen);
            MultiByteToWideChar(CP_UTF8, 0, clientSecret.c_str(), -1, wideSecret.data(), secretWideLen);
            headers += L"Authorization: Bearer ";
            headers += wideSecret.data();
            headers += L"\r\n";
            FileLogger::GetInstance().LogInfo("Added Authorization header", "NetworkService");
        }
    } else {
        FileLogger::GetInstance().LogWarning("No client secret available - request may fail", "NetworkService");
    }

    // Add machine GUID header
    std::string machineGUID = config.GetMachineGUID();
    if (!machineGUID.empty()) {
        // Convert GUID to wide string
        int guidWideLen = MultiByteToWideChar(CP_UTF8, 0, machineGUID.c_str(), -1, nullptr, 0);
        if (guidWideLen > 0) {
            std::vector<wchar_t> wideGUID(guidWideLen);
            MultiByteToWideChar(CP_UTF8, 0, machineGUID.c_str(), -1, wideGUID.data(), guidWideLen);
            headers += L"X-Machine-GUID: ";
            headers += wideGUID.data();
            headers += L"\r\n";
            FileLogger::GetInstance().LogInfo("Added X-Machine-GUID header", "NetworkService");
        }
    }

    // The PC's clock, so that the console can show machines whose clock is off
    headers += L"X-Client-Time: " + std::to_wstring(static_cast<long long>(time(nullptr))) + L"\r\n";

    // Set timeout
    WinHttpSetTimeouts(hRequest, timeoutMs_, timeoutMs_, timeoutMs_, timeoutMs_);

    // Send request
    BOOL result = WinHttpSendRequest(hRequest, headers.c_str(), -1,
        (LPVOID)jsonData.c_str(), (DWORD)jsonData.length(), (DWORD)jsonData.length(), 0);

    if (!result) {
        FileLogger::GetInstance().LogError("Failed to send HTTP request - error: " + std::to_string(GetLastError()), "NetworkService");
        WinHttpCloseHandle(hRequest);
        return false;
    }

    // Receive response
    result = WinHttpReceiveResponse(hRequest, nullptr);
    if (!result) {
        FileLogger::GetInstance().LogError("Failed to receive HTTP response - error: " + std::to_string(GetLastError()), "NetworkService");
        WinHttpCloseHandle(hRequest);
        return false;
    }
    LearnServerTime(hRequest);

    // Read response data
    DWORD dwSize = 0;
    response.clear();

    do {
        dwSize = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &dwSize)) break;

        if (dwSize == 0) break;

        std::vector<char> buffer(dwSize + 1);
        DWORD dwDownloaded = 0;
        if (!WinHttpReadData(hRequest, buffer.data(), dwSize, &dwDownloaded)) break;

        buffer[dwDownloaded] = '\0';
        response.append(buffer.data(), dwDownloaded);

    } while (dwSize > 0);

    FileLogger::GetInstance().LogInfo("Response received: " + std::to_string(response.size()) + " bytes", "NetworkService");
    WinHttpCloseHandle(hRequest);
    return true;
}

// Reads the server's clock from an answer (X-Server-Time, see ServerClock.h)
// and logs when the PC's clock is off.
void NetworkService::LearnServerTime(HINTERNET hRequest) {
    WCHAR szServerTime[32] = {};
    DWORD cbServerTime = sizeof(szServerTime);
    if (!WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CUSTOM, L"X-Server-Time", szServerTime, &cbServerTime, WINHTTP_NO_HEADER_INDEX)) {
        return; // a server before X-Server-Time: the key gets the PC's time
    }
    const long long serverTime = _wtoi64(szServerTime);
    if (serverTime <= 0) {
        return;
    }
    ServerClock::Learn(serverTime);

    // Once per difference, not with every request
    const long long offset = ServerClock::OffsetSeconds();
    const bool off = offset > ServerClock::ToleranceSeconds || offset < -ServerClock::ToleranceSeconds;
    if (off && (offset > loggedClockOffset_ + 5 || offset < loggedClockOffset_ - 5)) {
        loggedClockOffset_ = offset;
        FileLogger::GetInstance().LogWarning("This PC's clock is " + std::to_string(offset > 0 ? offset : -offset) +
            (offset > 0 ? " seconds behind" : " seconds ahead of") + " the server's. YubiKey codes use the server's time; "
            "offline sign-in needs the PC's clock to be right.", "NetworkService");
    }
}

// The account fields of every request about a user (see ClientUserRef in api/openapi.yaml).
std::string NetworkService::AccountJson(const AccountRef& account) {
    std::string json = "\"username\":\"" + EscapeJsonString(account.username) + "\","
                       "\"domain\":\"" + EscapeJsonString(account.domain) + "\"";
    if (!account.type.empty()) {
        json += ",\"account_type\":\"" + EscapeJsonString(account.type) + "\"";
    }
    if (!account.sid.empty()) {
        json += ",\"sid\":\"" + EscapeJsonString(account.sid) + "\"";
    }
    if (account.laps_managed) {
        json += ",\"laps_managed\":true";
    }
    return json;
}

// JSON creation methods (simplified implementations)
std::string NetworkService::CreateJsonFromUserStatusRequest(const UserStatusRequest& request) {
    // Where the account signed in. Not sent when that is unclear: the server then
    // asks if either place does.
    const char* const place = SignInPlaceName(CurrentSignInPlace());

    std::ostringstream json;
    json << "{"
         << "\"machine_guid\":\"" << EscapeJsonString(request.machine_guid) << "\","
         << AccountJson(request.account);
    if (*place) json << ",\"place\":\"" << place << "\"";
    // An account that signed in with Microsoft's MFA has nothing to set up
    json << ",\"microsoft_mfa\":true}";
    return json.str();
}

std::string NetworkService::CreateJsonFromTOTPRequest(const TOTPRegistrationRequest& request) {
    std::ostringstream json;
    json << "{"
         << AccountJson(request.account) << ","
         << "\"device_name\":\"" << EscapeJsonString(request.device_name) << "\","
         << "\"method_type\":\"totp\"";
    if (!request.enrollment_code.empty()) {
        json << ",\"enrollment_code\":\"" << EscapeJsonString(request.enrollment_code) << "\"";
    }
    json << "}";
    return json.str();
}

std::string NetworkService::CreateJsonFromTOTPVerifyRequest(const TOTPVerificationRequest& request) {
    std::ostringstream json;
    json << "{"
         << AccountJson(request.account) << ","
         << "\"otp_code\":\"" << EscapeJsonString(request.otp_code) << "\","
         << "\"method_id\":\"" << EscapeJsonString(request.method_id) << "\""
         << "}";
    return json.str();
}

std::string NetworkService::CreateJsonFromYubiKeyOATHRequest(const YubiKeyOATHRegistrationRequest& request) {
    std::ostringstream json;
    json << "{"
         << AccountJson(request.account) << ","
         << "\"device_name\":\"" << EscapeJsonString(request.device_name) << "\","
         << "\"method_type\":\"" << (request.oath_type == "hotp" ? "yubikey_hotp" : "yubikey_totp") << "\","
         << "\"touch_policy\":\"" << (request.touch_policy == "ALWAYS" ? "ALWAYS" : "NEVER") << "\"";
    if (!request.enrollment_code.empty()) {
        json << ",\"enrollment_code\":\"" << EscapeJsonString(request.enrollment_code) << "\"";
    }
    json << "}";
    return json.str();
}

std::string NetworkService::CreateJsonFromYubiKeyOTPRequest(const YubiKeyOTPSetupRequest& request) {
    std::ostringstream json;
    json << "{"
         << AccountJson(request.account) << ","
         << "\"device_name\":\"" << EscapeJsonString(request.device_name) << "\","
         << "\"slot\":" << request.slot << ","
         << "\"method_type\":\"" << EscapeJsonString(request.method_type) << "\""
         << "}";
    return json.str();
}

// Simple JSON parsing (production code should use proper JSON library)
bool NetworkService::ParseUserStatusResponse(const std::string& jsonResponse, UserStatusResponse& response) {
    if (jsonResponse.find("\"success\":true") != std::string::npos) {
        response.success = true;

        // Extract message
        size_t messageStart = jsonResponse.find("\"message\":\"");
        if (messageStart != std::string::npos) {
            messageStart += 11; // Length of "\"message\":\""
            size_t messageEnd = jsonResponse.find("\"", messageStart);
            if (messageEnd != std::string::npos) {
                response.message = jsonResponse.substr(messageStart, messageEnd - messageStart);
            }
        }

        // Extract user_exists
        if (jsonResponse.find("\"user_exists\":true") != std::string::npos) {
            response.user_exists = true;
        } else if (jsonResponse.find("\"user_exists\":false") != std::string::npos) {
            response.user_exists = false;
        }

        // Extract twofa_enabled (backend sends "twofa_enabled" not "requires_2fa")
        if (jsonResponse.find("\"twofa_enabled\":true") != std::string::npos) {
            response.requires_2fa = true;
        } else if (jsonResponse.find("\"twofa_enabled\":false") != std::string::npos) {
            response.requires_2fa = false;
        }

        response.require_setup = jsonResponse.find("\"require_setup\":true") != std::string::npos;
        response.can_enroll = jsonResponse.find("\"can_enroll\":true") != std::string::npos;
        // Servers that do not send it have no limit
        response.can_skip_setup = jsonResponse.find("\"can_skip_setup\":false") == std::string::npos;
        const size_t daysLeft = jsonResponse.find("\"setup_days_left\":");
        if (daysLeft != std::string::npos) {
            response.setup_days_left = atoi(jsonResponse.c_str() + daysLeft + 18); // Length of "\"setup_days_left\":"
        }
        response.can_add_methods = jsonResponse.find("\"can_add_methods\":true") != std::string::npos;
        // Only the account's factors (available_methods) have a "type" field
        response.has_yubikey_oath = jsonResponse.find("\"type\":\"yubikey_totp\"") != std::string::npos ||
                                    jsonResponse.find("\"type\":\"yubikey_hotp\"") != std::string::npos;
        response.has_yubico_otp = jsonResponse.find("\"type\":\"yubikey_otp\"") != std::string::npos;
        response.is_locked = jsonResponse.find("\"is_locked\":true") != std::string::npos;

        // Extract allowed_method_types (an array of strings)
        size_t allowedStart = jsonResponse.find("\"allowed_method_types\":[");
        if (allowedStart != std::string::npos) {
            allowedStart += 24; // Length of "\"allowed_method_types\":["
            const size_t allowedEnd = jsonResponse.find("]", allowedStart);
            size_t pos = allowedStart;
            while (allowedEnd != std::string::npos) {
                const size_t open = jsonResponse.find("\"", pos);
                if (open == std::string::npos || open > allowedEnd) break;
                const size_t close = jsonResponse.find("\"", open + 1);
                if (close == std::string::npos || close > allowedEnd) break;
                response.allowed_method_types.push_back(jsonResponse.substr(open + 1, close - open - 1));
                pos = close + 1;
            }
        }

        // Extract has_registered_method (backend sends "has_registered_method")
        if (jsonResponse.find("\"has_registered_method\":true") != std::string::npos) {
            response.has_registered_method = true;
        } else if (jsonResponse.find("\"has_registered_method\":false") != std::string::npos) {
            response.has_registered_method = false;
        }

        // Extract enforcement_mode
        size_t enforcementStart = jsonResponse.find("\"enforcement_mode\":\"");
        if (enforcementStart != std::string::npos) {
            enforcementStart += 20; // Length of "\"enforcement_mode\":\""
            size_t enforcementEnd = jsonResponse.find("\"", enforcementStart);
            if (enforcementEnd != std::string::npos) {
                response.enforcement_mode = jsonResponse.substr(enforcementStart, enforcementEnd - enforcementStart);
            }
        }

        // Extract allow_fallback
        if (jsonResponse.find("\"allow_fallback\":true") != std::string::npos) {
            response.allow_fallback = true;
        } else if (jsonResponse.find("\"allow_fallback\":false") != std::string::npos) {
            response.allow_fallback = false;
        }

        // Extract smart login flow fields
        if (jsonResponse.find("\"show_otp_field\":true") != std::string::npos) {
            response.show_otp_field = true;
        } else if (jsonResponse.find("\"show_otp_field\":false") != std::string::npos) {
            response.show_otp_field = false;
        }

        if (jsonResponse.find("\"seamless_auth\":true") != std::string::npos) {
            response.seamless_auth = true;
        } else if (jsonResponse.find("\"seamless_auth\":false") != std::string::npos) {
            response.seamless_auth = false;
        }

        // Extract primary_method_type
        size_t methodStart = jsonResponse.find("\"primary_method_type\":\"");
        if (methodStart != std::string::npos) {
            methodStart += 23; // Length of "\"primary_method_type\":\""
            size_t methodEnd = jsonResponse.find("\"", methodStart);
            if (methodEnd != std::string::npos) {
                response.primary_method_type = jsonResponse.substr(methodStart, methodEnd - methodStart);
            }
        }

        FileLogger::GetInstance().LogInfo("User status check successful for user " +
            std::string(response.user_exists ? "(exists)" : "(new)"), "NetworkService");
        return true;
    } else {
        response.success = false;

        // Extract error message
        size_t errorStart = jsonResponse.find("\"error\":\"");
        if (errorStart != std::string::npos) {
            errorStart += 9; // Length of "\"error\":\""
            size_t errorEnd = jsonResponse.find("\"", errorStart);
            if (errorEnd != std::string::npos) {
                response.error = jsonResponse.substr(errorStart, errorEnd - errorStart);
            }
        } else {
            // Try message field as fallback
            size_t messageStart = jsonResponse.find("\"message\":\"");
            if (messageStart != std::string::npos) {
                messageStart += 11; // Length of "\"message\":\""
                size_t messageEnd = jsonResponse.find("\"", messageStart);
                if (messageEnd != std::string::npos) {
                    response.error = jsonResponse.substr(messageStart, messageEnd - messageStart);
                } else {
                    response.error = "User status check failed";
                }
            } else {
                response.error = "User status check failed";
            }
        }
        FileLogger::GetInstance().LogError("User status check failed: " + response.error, "NetworkService");
        return false;
    }
}

bool NetworkService::ParseTOTPResponse(const std::string& jsonResponse, TOTPRegistrationResponse& response) {
    if (jsonResponse.find("\"success\":true") != std::string::npos) {
        response.success = true;

        // Extract message
        size_t messageStart = jsonResponse.find("\"message\":\"");
        if (messageStart != std::string::npos) {
            messageStart += 11; // Length of "\"message\":\""
            size_t messageEnd = jsonResponse.find("\"", messageStart);
            if (messageEnd != std::string::npos) {
                response.message = jsonResponse.substr(messageStart, messageEnd - messageStart);
            }
        }

        // Extract QR code data if present
        size_t qrStart = jsonResponse.find("\"qr_code_image\":\"");
        if (qrStart != std::string::npos) {
            qrStart += 17; // Length of "\"qr_code_image\":\""
            size_t qrEnd = jsonResponse.find("\"", qrStart);
            if (qrEnd != std::string::npos) {
                response.qr_code_data = jsonResponse.substr(qrStart, qrEnd - qrStart);
            }
        }

        // Extract secret if present
        size_t secretStart = jsonResponse.find("\"secret\":\"");
        if (secretStart != std::string::npos) {
            secretStart += 10; // Length of "\"secret\":\""
            size_t secretEnd = jsonResponse.find("\"", secretStart);
            if (secretEnd != std::string::npos) {
                response.secret = jsonResponse.substr(secretStart, secretEnd - secretStart);
            }
        }

        // Extract setup_token if present
        size_t setupTokenStart = jsonResponse.find("\"setup_token\":\"");
        if (setupTokenStart != std::string::npos) {
            setupTokenStart += 15; // Length of "\"setup_token\":\""
            size_t setupTokenEnd = jsonResponse.find("\"", setupTokenStart);
            if (setupTokenEnd != std::string::npos) {
                response.setup_token = jsonResponse.substr(setupTokenStart, setupTokenEnd - setupTokenStart);
            }
        }

        // Extract method_id if present
        size_t methodIdStart = jsonResponse.find("\"method_id\":\"");
        if (methodIdStart != std::string::npos) {
            methodIdStart += 13; // Length of "\"method_id\":\""
            size_t methodIdEnd = jsonResponse.find("\"", methodIdStart);
            if (methodIdEnd != std::string::npos) {
                response.method_id = jsonResponse.substr(methodIdStart, methodIdEnd - methodIdStart);
            }
        }

        FileLogger::GetInstance().LogInfo("TOTP operation successful", "NetworkService");
        return true;
    } else {
        response.success = false;

        // Extract error message
        size_t messageStart = jsonResponse.find("\"message\":\"");
        if (messageStart != std::string::npos) {
            messageStart += 11; // Length of "\"message\":\""
            size_t messageEnd = jsonResponse.find("\"", messageStart);
            if (messageEnd != std::string::npos) {
                response.message = jsonResponse.substr(messageStart, messageEnd - messageStart);
            } else {
                response.message = "The DoubleCheck server refused the request.";
            }
        } else {
            response.message = "The DoubleCheck server refused the request.";
        }
        FileLogger::GetInstance().LogError("TOTP operation failed: " + response.message, "NetworkService");
        return false;
    }
}

bool NetworkService::ParseYubiKeyOTPResponse(const std::string& jsonResponse, YubiKeyOTPSetupResponse& response) {
    // Simple JSON parsing for YubiKey OTP response
    response.success = jsonResponse.find("\"success\":true") != std::string::npos;

    // Extract message
    size_t msgStart = jsonResponse.find("\"message\":\"");
    if (msgStart != std::string::npos) {
        msgStart += 11; // Skip "message":"
        size_t msgEnd = jsonResponse.find("\"", msgStart);
        if (msgEnd != std::string::npos) {
            response.message = jsonResponse.substr(msgStart, msgEnd - msgStart);
        }
    }

    // Extract error
    size_t errStart = jsonResponse.find("\"error\":\"");
    if (errStart != std::string::npos) {
        errStart += 9; // Skip "error":"
        size_t errEnd = jsonResponse.find("\"", errStart);
        if (errEnd != std::string::npos) {
            response.error = jsonResponse.substr(errStart, errEnd - errStart);
        }
    }

    // Extract setup_token
    size_t tokenStart = jsonResponse.find("\"setup_token\":\"");
    if (tokenStart != std::string::npos) {
        tokenStart += 15; // Skip "setup_token":"
        size_t tokenEnd = jsonResponse.find("\"", tokenStart);
        if (tokenEnd != std::string::npos) {
            response.setup_token = jsonResponse.substr(tokenStart, tokenEnd - tokenStart);
        }
    }

    // Extract method_id
    size_t methodStart = jsonResponse.find("\"method_id\":\"");
    if (methodStart != std::string::npos) {
        methodStart += 13; // Skip "method_id":"
        size_t methodEnd = jsonResponse.find("\"", methodStart);
        if (methodEnd != std::string::npos) {
            response.method_id = jsonResponse.substr(methodStart, methodEnd - methodStart);
        }
    }

    // Extract aes_key
    size_t aesStart = jsonResponse.find("\"aes_key\":\"");
    if (aesStart != std::string::npos) {
        aesStart += 11; // Skip "aes_key":"
        size_t aesEnd = jsonResponse.find("\"", aesStart);
        if (aesEnd != std::string::npos) {
            response.aes_key = jsonResponse.substr(aesStart, aesEnd - aesStart);
        }
    }

    // Extract private_id
    size_t privStart = jsonResponse.find("\"private_id\":\"");
    if (privStart != std::string::npos) {
        privStart += 14; // Skip "private_id":"
        size_t privEnd = jsonResponse.find("\"", privStart);
        if (privEnd != std::string::npos) {
            response.private_id = jsonResponse.substr(privStart, privEnd - privStart);
        }
    }

    // Extract slot
    size_t slotStart = jsonResponse.find("\"slot\":");
    if (slotStart != std::string::npos) {
        slotStart += 7; // Skip "slot":
        size_t slotEnd = jsonResponse.find_first_of(",}", slotStart);
        if (slotEnd != std::string::npos) {
            std::string slotStr = jsonResponse.substr(slotStart, slotEnd - slotStart);
            response.slot = std::stoi(slotStr);
        }
    }

    // Extract method_type
    size_t typeStart = jsonResponse.find("\"method_type\":\"");
    if (typeStart != std::string::npos) {
        typeStart += 15; // Skip "method_type":"
        size_t typeEnd = jsonResponse.find("\"", typeStart);
        if (typeEnd != std::string::npos) {
            response.method_type = jsonResponse.substr(typeStart, typeEnd - typeStart);
        }
    }

    if (response.success) {
        FileLogger::GetInstance().LogInfo("YubiKey OTP setup successful for slot " + std::to_string(response.slot), "NetworkService");
    } else {
        FileLogger::GetInstance().LogError("YubiKey OTP setup failed: " + response.error, "NetworkService");
    }

    return true;
}

std::string NetworkService::EscapeJsonString(const std::string& str) {
    std::string escaped;
    for (char c : str) {
        switch (c) {
            case '"': escaped += "\\\""; break;
            case '\\': escaped += "\\\\"; break;
            case '\b': escaped += "\\b"; break;
            case '\f': escaped += "\\f"; break;
            case '\n': escaped += "\\n"; break;
            case '\r': escaped += "\\r"; break;
            case '\t': escaped += "\\t"; break;
            default: escaped += c; break;
        }
    }
    return escaped;
}

std::string NetworkService::UrlEncode(const std::string& value) {
    std::ostringstream escaped;
    for (unsigned char c : value) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            escaped << c;
        } else {
            escaped << '%' << std::hex << (int)c;
        }
    }
    return escaped.str();
}

std::string NetworkService::GetHostname() {
    char buffer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD size = sizeof(buffer);
    if (GetComputerNameA(buffer, &size)) {
        return std::string(buffer);
    }
    return "unknown-host";
}

std::string NetworkService::GetLocalIPAddress() {
    // Simplified implementation
    return "127.0.0.1";
}

std::string NetworkService::GetMachineGuid() {
    ConfigService& configService = ConfigService::GetInstance();
    return configService.GetMachineGUID();
}

void NetworkService::LogNetworkRequest(const std::string& method, const std::string& path, const std::string& status) {
    // For debugging - could integrate with logging system
    std::cout << "[NetworkService] " << method << " " << path << " - " << status << std::endl;
}

// Base64 decode function for QR code images
std::vector<BYTE> NetworkService::DecodeBase64(const std::string& base64String) {
    if (base64String.empty()) {
        return {};
    }

    DWORD decodedLength = 0;

    // First call to get the required buffer size
    if (!CryptStringToBinaryA(base64String.c_str(), (DWORD)base64String.length(),
                              CRYPT_STRING_BASE64, nullptr, &decodedLength, nullptr, nullptr)) {
        FileLogger::GetInstance().LogError("Failed to get base64 decode buffer size", "NetworkService");
        return {};
    }

    std::vector<BYTE> decodedData(decodedLength);

    // Second call to actually decode
    if (!CryptStringToBinaryA(base64String.c_str(), (DWORD)base64String.length(),
                              CRYPT_STRING_BASE64, decodedData.data(), &decodedLength, nullptr, nullptr)) {
        FileLogger::GetInstance().LogError("Failed to decode base64 data", "NetworkService");
        return {};
    }

    decodedData.resize(decodedLength);
    FileLogger::GetInstance().LogInfo("Successfully decoded base64 data: " + std::to_string(decodedLength) + " bytes", "NetworkService");
    return decodedData;
}