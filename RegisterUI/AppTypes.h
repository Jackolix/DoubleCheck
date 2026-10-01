#pragma once
#include "external/imgui/imgui.h"
#include <string>

#include "CurrentAccount.h"

// UI State Management
enum class UIState {
    WELCOME,
    USER_SETUP,
    TOTP_SETUP,
    YUBIKEY_SETUP,
    SETUP_COMPLETE
};

struct AppState {
    UIState currentState = UIState::WELCOME;
    AccountRef account;     // the signed-in Windows account
    std::string selectedMethod;
    std::string totpSecret;
    std::string qrCodeData;
    bool setupComplete = false;
    bool showAdvanced = false;
    std::string statusMessage;
    float statusMessageTime = 0.0f;
    ImVec4 statusColor = ImVec4(1.0f, 1.0f, 1.0f, 1.0f);

    // TOTP specific
    std::string totpCode;
    std::string setupToken;
    std::string methodId;

    // YubiKey specific
    std::string deviceName = "YubiKey";
    bool yubiKeyConnected = false;
    std::string touchPolicy = "NEVER"; // Default to NEVER (seamless, no touch required)
};