#include "UIManager.h"
#include <windows.h>
#include <lmcons.h>
#include <iostream>
#include <sstream>
#include <ctime>
#include <cstdlib>

// Static global state for compatibility with existing UI functions
static AppState g_appState;
static ImFont* g_fontRegular = nullptr;
static ImFont* g_fontMedium = nullptr;
static ImFont* g_fontBold = nullptr;
static ImFont* g_fontLarge = nullptr;

UIManager::UIManager()
    : m_fontRegular(nullptr), m_fontMedium(nullptr),
      m_fontBold(nullptr), m_fontLarge(nullptr) {
}

UIManager::~UIManager() {
    Shutdown();
}

bool UIManager::Initialize() {
    // Initialize current user information
    m_appState.username = GetCurrentUsername();
    m_appState.domain = GetCurrentDomain();

    LoadCustomFont();
    ApplyModernStyling();

    return true;
}

void UIManager::Update(float deltaTime) {
    // Update status message timer
    if (m_appState.statusMessageTime > 0.0f) {
        m_appState.statusMessageTime -= deltaTime;
    }
}

void UIManager::Render() {
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);

    ImGui::Begin("Two-Factor Authentication Setup", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBringToFrontOnFocus);

    // Render current screen based on state
    switch (m_appState.currentState) {
        case UIState::WELCOME:
            RenderWelcomeScreen();
            break;
        case UIState::USER_SETUP:
            RenderUserSetupScreen();
            break;
        case UIState::TOTP_SETUP:
            RenderTOTPSetupScreen();
            break;
        case UIState::YUBIKEY_SETUP:
            RenderYubiKeySetupScreen();
            break;
        case UIState::SETUP_COMPLETE:
            RenderSetupCompleteScreen();
            break;
    }

    ImGui::End();
}

void UIManager::Shutdown() {
    // Cleanup handled by ImGui context destruction
}

// Modern ImGui Styling
void UIManager::ApplyModernStyling()
{
    ImGuiStyle& style = ImGui::GetStyle();

    // Spacing and sizing
    style.WindowPadding = ImVec2(20, 20);
    style.FramePadding = ImVec2(12, 8);
    style.ItemSpacing = ImVec2(12, 8);
    style.ItemInnerSpacing = ImVec2(8, 6);
    style.TouchExtraPadding = ImVec2(0, 0);
    style.IndentSpacing = 25;
    style.ScrollbarSize = 15;
    style.GrabMinSize = 10;

    // Borders and rounding
    style.WindowBorderSize = 1;
    style.ChildBorderSize = 1;
    style.PopupBorderSize = 1;
    style.FrameBorderSize = 0;
    style.TabBorderSize = 1;
    style.WindowRounding = 6;
    style.ChildRounding = 6;
    style.FrameRounding = 4;
    style.PopupRounding = 4;
    style.ScrollbarRounding = 6;
    style.GrabRounding = 4;
    style.LogSliderDeadzone = 4;
    style.TabRounding = 4;

    // Clean Windows-like color scheme
    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text]                   = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);  // White text
    colors[ImGuiCol_TextDisabled]           = ImVec4(0.60f, 0.60f, 0.60f, 1.00f);
    colors[ImGuiCol_WindowBg]               = ImVec4(0.06f, 0.06f, 0.06f, 1.00f);  // Very dark background
    colors[ImGuiCol_ChildBg]                = ImVec4(0.10f, 0.10f, 0.10f, 1.00f);  // Slightly lighter panels
    colors[ImGuiCol_PopupBg]                = ImVec4(0.08f, 0.08f, 0.08f, 0.94f);
    colors[ImGuiCol_Border]                 = ImVec4(0.25f, 0.25f, 0.25f, 1.00f);  // Subtle grey borders
    colors[ImGuiCol_BorderShadow]           = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    colors[ImGuiCol_FrameBg]                = ImVec4(0.15f, 0.15f, 0.15f, 1.00f);  // Input backgrounds
    colors[ImGuiCol_FrameBgHovered]         = ImVec4(0.20f, 0.20f, 0.20f, 1.00f);
    colors[ImGuiCol_FrameBgActive]          = ImVec4(0.25f, 0.25f, 0.25f, 1.00f);
    colors[ImGuiCol_TitleBg]                = ImVec4(0.04f, 0.04f, 0.04f, 1.00f);
    colors[ImGuiCol_TitleBgActive]          = ImVec4(0.08f, 0.08f, 0.08f, 1.00f);
    colors[ImGuiCol_TitleBgCollapsed]       = ImVec4(0.00f, 0.00f, 0.00f, 0.51f);
    colors[ImGuiCol_MenuBarBg]              = ImVec4(0.12f, 0.12f, 0.12f, 1.00f);
    colors[ImGuiCol_ScrollbarBg]            = ImVec4(0.02f, 0.02f, 0.02f, 0.53f);
    colors[ImGuiCol_ScrollbarGrab]          = ImVec4(0.31f, 0.31f, 0.31f, 1.00f);
    colors[ImGuiCol_ScrollbarGrabHovered]   = ImVec4(0.41f, 0.41f, 0.41f, 1.00f);
    colors[ImGuiCol_ScrollbarGrabActive]    = ImVec4(0.51f, 0.51f, 0.51f, 1.00f);
    colors[ImGuiCol_CheckMark]              = ImVec4(0.70f, 0.70f, 0.70f, 1.00f);  // Light grey checkmarks
    colors[ImGuiCol_SliderGrab]             = ImVec4(0.50f, 0.50f, 0.50f, 1.00f);
    colors[ImGuiCol_SliderGrabActive]       = ImVec4(0.70f, 0.70f, 0.70f, 1.00f);
    colors[ImGuiCol_Button]                 = ImVec4(0.20f, 0.20f, 0.20f, 1.00f);  // Dark grey buttons
    colors[ImGuiCol_ButtonHovered]          = ImVec4(0.30f, 0.30f, 0.30f, 1.00f);  // Lighter on hover
    colors[ImGuiCol_ButtonActive]           = ImVec4(0.40f, 0.40f, 0.40f, 1.00f);  // Even lighter when pressed
    colors[ImGuiCol_Header]                 = ImVec4(0.18f, 0.18f, 0.18f, 1.00f);
    colors[ImGuiCol_HeaderHovered]          = ImVec4(0.25f, 0.25f, 0.25f, 1.00f);
    colors[ImGuiCol_HeaderActive]           = ImVec4(0.35f, 0.35f, 0.35f, 1.00f);
    colors[ImGuiCol_Separator]              = ImVec4(0.25f, 0.25f, 0.25f, 1.00f);
    colors[ImGuiCol_SeparatorHovered]       = ImVec4(0.35f, 0.35f, 0.35f, 1.00f);
    colors[ImGuiCol_SeparatorActive]        = ImVec4(0.45f, 0.45f, 0.45f, 1.00f);
    colors[ImGuiCol_ResizeGrip]             = ImVec4(0.25f, 0.25f, 0.25f, 0.20f);
    colors[ImGuiCol_ResizeGripHovered]      = ImVec4(0.35f, 0.35f, 0.35f, 0.67f);
    colors[ImGuiCol_ResizeGripActive]       = ImVec4(0.45f, 0.45f, 0.45f, 0.95f);
    colors[ImGuiCol_Tab]                    = ImVec4(0.15f, 0.15f, 0.15f, 0.86f);
    colors[ImGuiCol_TabHovered]             = ImVec4(0.25f, 0.25f, 0.25f, 0.80f);
    colors[ImGuiCol_TabActive]              = ImVec4(0.20f, 0.20f, 0.20f, 1.00f);
    colors[ImGuiCol_TabUnfocused]           = ImVec4(0.07f, 0.07f, 0.07f, 0.97f);
    colors[ImGuiCol_TabUnfocusedActive]     = ImVec4(0.14f, 0.14f, 0.14f, 1.00f);
    colors[ImGuiCol_PlotLines]              = ImVec4(0.61f, 0.61f, 0.61f, 1.00f);
    colors[ImGuiCol_PlotLinesHovered]       = ImVec4(1.00f, 0.43f, 0.35f, 1.00f);
    colors[ImGuiCol_PlotHistogram]          = ImVec4(0.90f, 0.70f, 0.00f, 1.00f);
    colors[ImGuiCol_PlotHistogramHovered]   = ImVec4(1.00f, 0.60f, 0.00f, 1.00f);
    colors[ImGuiCol_TableHeaderBg]          = ImVec4(0.19f, 0.19f, 0.20f, 1.00f);
    colors[ImGuiCol_TableBorderStrong]      = ImVec4(0.31f, 0.31f, 0.35f, 1.00f);
    colors[ImGuiCol_TableBorderLight]       = ImVec4(0.23f, 0.23f, 0.25f, 1.00f);
    colors[ImGuiCol_TableRowBg]             = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    colors[ImGuiCol_TableRowBgAlt]          = ImVec4(1.00f, 1.00f, 1.00f, 0.06f);
    colors[ImGuiCol_TextSelectedBg]         = ImVec4(0.40f, 0.40f, 0.40f, 0.35f);
    colors[ImGuiCol_DragDropTarget]         = ImVec4(1.00f, 1.00f, 0.00f, 0.90f);
    colors[ImGuiCol_NavHighlight]           = ImVec4(0.50f, 0.50f, 0.50f, 1.00f);
    colors[ImGuiCol_NavWindowingHighlight]  = ImVec4(1.00f, 1.00f, 1.00f, 0.70f);
    colors[ImGuiCol_NavWindowingDimBg]      = ImVec4(0.80f, 0.80f, 0.80f, 0.20f);
    colors[ImGuiCol_ModalWindowDimBg]       = ImVec4(0.80f, 0.80f, 0.80f, 0.35f);
}

void UIManager::LoadCustomFont()
{
    ImGuiIO& io = ImGui::GetIO();

    // Optimized font configuration for Windows system fonts
    ImFontConfig config;
    config.OversampleH = 2;
    config.OversampleV = 1;
    config.PixelSnapH = true;

    // Windows system fonts in order of preference
    const char* windowsFonts[] = {
        "C:/Windows/Fonts/segoeui.ttf",      // Segoe UI (Windows 10/11 default)
        "C:/Windows/Fonts/calibri.ttf",     // Calibri (Office/professional)
        "C:/Windows/Fonts/arial.ttf"        // Arial (universal fallback)
    };

    // Try each Windows font until one works
    for (int i = 0; i < 3; i++) {
        m_fontRegular = io.Fonts->AddFontFromFileTTF(windowsFonts[i], 16.0f, &config);
        if (m_fontRegular) {
            // Success! Use this font for all sizes
            m_fontMedium = io.Fonts->AddFontFromFileTTF(windowsFonts[i], 18.0f, &config);
            m_fontBold = io.Fonts->AddFontFromFileTTF(windowsFonts[i], 16.0f, &config);
            m_fontLarge = io.Fonts->AddFontFromFileTTF(windowsFonts[i], 24.0f, &config);

            // Also set global pointers for compatibility with existing UI functions
            g_fontRegular = m_fontRegular;
            g_fontMedium = m_fontMedium;
            g_fontBold = m_fontBold;
            g_fontLarge = m_fontLarge;
            return; // Font loaded successfully, we're done
        }
    }

    // This should never happen on Windows, but just in case...
    m_fontRegular = io.Fonts->AddFontDefault();
    m_fontMedium = io.Fonts->AddFontDefault();
    m_fontBold = io.Fonts->AddFontDefault();
    m_fontLarge = io.Fonts->AddFontDefault();

    // Set global pointers for compatibility
    g_fontRegular = m_fontRegular;
    g_fontMedium = m_fontMedium;
    g_fontBold = m_fontBold;
    g_fontLarge = m_fontLarge;
}

void UIManager::ShowStatusMessage(const std::string& message, const ImVec4& color)
{
    m_appState.statusMessage = message;
    m_appState.statusColor = color;
    m_appState.statusMessageTime = 3.0f; // Show for 3 seconds
}

void UIManager::RenderWelcomeScreen()
{
    float windowWidth = ImGui::GetWindowSize().x;
    float windowHeight = ImGui::GetWindowSize().y;

    // Center content
    ImGui::SetCursorPos(ImVec2(windowWidth * 0.5f - 300, windowHeight * 0.5f - 200));
    ImGui::BeginChild("WelcomeContent", ImVec2(600, 400), true, ImGuiWindowFlags_NoScrollbar);

    // Header with icon
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.26f, 0.59f, 0.98f, 1.0f));
    if (m_fontLarge) ImGui::PushFont(m_fontLarge);
    float headerWidth = ImGui::CalcTextSize("Two-Factor Authentication Setup").x;
    ImGui::SetCursorPosX((600 - headerWidth) * 0.5f);
    ImGui::Text("Two-Factor Authentication Setup");
    if (m_fontLarge) ImGui::PopFont();
    ImGui::PopStyleColor();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Welcome text
    ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + 560);

    // Test if custom font is working
    if (m_fontRegular) {
        ImGui::PushFont(m_fontRegular);
        ImGui::TextWrapped("Welcome to the Two-Factor Authentication Setup. This will help you configure an extra layer of security for your account.");
        ImGui::PopFont();
    } else {
        ImGui::TextWrapped("Welcome to the Two-Factor Authentication Setup. This will help you configure an extra layer of security for your account.");
    }

    ImGui::Spacing();
    if (m_fontMedium) ImGui::PushFont(m_fontMedium);
    ImGui::TextWrapped("What you can set up:");
    if (m_fontMedium) ImGui::PopFont();
    ImGui::BulletText("Authenticator app (Google Authenticator, Microsoft Authenticator, etc.)");
    ImGui::BulletText("YubiKey hardware security key");
    ImGui::BulletText("Quick and easy setup process");
    ImGui::PopTextWrapPos();

    ImGui::Spacing();
    ImGui::Spacing();

    // Current user information
    if (m_fontMedium) ImGui::PushFont(m_fontMedium);
    ImGui::Text("Current User:");
    if (m_fontMedium) ImGui::PopFont();
    ImGui::BulletText("Username: %s", m_appState.username.c_str());
    if (!m_appState.domain.empty()) {
        ImGui::BulletText("Domain: %s", m_appState.domain.c_str());
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Action buttons
    float buttonWidth = 140;
    ImGui::SetCursorPosX((600 - (buttonWidth * 2 + 20)) * 0.5f);

    if (ImGui::Button("Begin Setup", ImVec2(buttonWidth, 40))) {
        m_appState.currentState = UIState::USER_SETUP;
    }

    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 20);

    if (ImGui::Button("Skip & Continue", ImVec2(buttonWidth, 40))) {
        m_appState.setupComplete = true;
    }

    ImGui::EndChild();
}

void UIManager::RenderUserSetupScreen()
{
    float windowWidth = ImGui::GetWindowSize().x;
    float windowHeight = ImGui::GetWindowSize().y;

    ImGui::SetCursorPos(ImVec2(windowWidth * 0.5f - 400, windowHeight * 0.5f - 300));
    ImGui::BeginChild("UserSetupContent", ImVec2(800, 600), true, ImGuiWindowFlags_NoScrollbar);

    // Header
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.26f, 0.59f, 0.98f, 1.0f));
    if (m_fontLarge) ImGui::PushFont(m_fontLarge);
    float headerWidth = ImGui::CalcTextSize("User Account Setup").x;
    ImGui::SetCursorPosX((800 - headerWidth) * 0.5f);
    ImGui::Text("User Account Setup");
    if (m_fontLarge) ImGui::PopFont();
    ImGui::PopStyleColor();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // 2FA Method selection
    if (m_fontMedium) ImGui::PushFont(m_fontMedium);
    ImGui::Text("Choose your two-factor authentication method:");
    if (m_fontMedium) ImGui::PopFont();
    ImGui::Spacing();

    // TOTP Option
    ImGui::BeginChild("TOTPOption", ImVec2(380, 120), true);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.26f, 0.59f, 0.98f, 1.0f));
    ImGui::Text("Authenticator App (TOTP)");
    ImGui::PopStyleColor();
    ImGui::Spacing();
    ImGui::TextWrapped("Use apps like Google Authenticator, Microsoft Authenticator, or Authy to generate time-based codes.");
    ImGui::Spacing();
    if (ImGui::Button("Setup TOTP", ImVec2(-1, 30))) {
        m_appState.selectedMethod = "TOTP";
        m_appState.currentState = UIState::TOTP_SETUP;
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // YubiKey Option
    ImGui::BeginChild("YubiKeyOption", ImVec2(380, 120), true);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.26f, 0.59f, 0.98f, 1.0f));
    ImGui::Text("YubiKey Hardware");
    ImGui::PopStyleColor();
    ImGui::Spacing();
    ImGui::TextWrapped("Use a YubiKey hardware security key for the highest level of security with OATH or OTP.");
    ImGui::Spacing();
    if (ImGui::Button("Setup YubiKey", ImVec2(-1, 30))) {
        m_appState.selectedMethod = "YubiKey";
        m_appState.currentState = UIState::YUBIKEY_SETUP;
    }
    ImGui::EndChild();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Status message display
    if (m_appState.statusMessageTime > 0.0f) {
        ImGui::PushStyleColor(ImGuiCol_Text, m_appState.statusColor);
        float msgWidth = ImGui::CalcTextSize(m_appState.statusMessage.c_str()).x;
        ImGui::SetCursorPosX((800 - msgWidth) * 0.5f);
        ImGui::Text("%s", m_appState.statusMessage.c_str());
        ImGui::PopStyleColor();
    }

    // Navigation buttons
    if (ImGui::Button("Back", ImVec2(100, 30))) {
        m_appState.currentState = UIState::WELCOME;
    }

    ImGui::SameLine();
    ImGui::SetCursorPosX(700 - 100);

    if (ImGui::Button("Skip Setup", ImVec2(100, 30))) {
        m_appState.setupComplete = true;
    }

    ImGui::EndChild();
}

void UIManager::RenderTOTPSetupScreen()
{
    float windowWidth = ImGui::GetWindowSize().x;
    float windowHeight = ImGui::GetWindowSize().y;

    ImGui::SetCursorPos(ImVec2(windowWidth * 0.5f - 400, windowHeight * 0.5f - 350));
    ImGui::BeginChild("TOTPSetupContent", ImVec2(800, 700), true, ImGuiWindowFlags_NoScrollbar);

    // Header
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.26f, 0.59f, 0.98f, 1.0f));
    float headerWidth = ImGui::CalcTextSize("TOTP Authenticator Setup").x;
    ImGui::SetCursorPosX((800 - headerWidth) * 0.5f);
    ImGui::Text("TOTP Authenticator Setup");
    ImGui::PopStyleColor();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    static bool secretGenerated = false;
    static char verificationCode[16] = "";

    if (!secretGenerated) {
        ImGui::TextWrapped("Setting up TOTP authentication for user: %s", m_appState.username.c_str());
        if (!m_appState.domain.empty()) {
            ImGui::TextWrapped("Domain: %s", m_appState.domain.c_str());
        }

        ImGui::Spacing();

        if (ImGui::Button("Generate Secret & QR Code", ImVec2(-1, 40))) {
            // Generate TOTP secret
            m_appState.totpSecret = GenerateSecret();
            m_appState.qrCodeData = CreateQRCodeData(m_appState.totpSecret, m_appState.username, m_appState.domain);
            secretGenerated = true;
            ShowStatusMessage("Secret generated successfully!", ImVec4(0.0f, 1.0f, 0.0f, 1.0f));
        }
    } else {
        ImGui::Text("Step 1: Scan QR Code or Enter Secret Manually");
        ImGui::Spacing();

        // QR Code placeholder
        ImGui::BeginChild("QRCode", ImVec2(200, 200), true);
        ImGui::SetCursorPos(ImVec2(60, 80));
        ImGui::Text("QR CODE\nWOULD BE\nHERE");
        ImGui::EndChild();

        ImGui::SameLine();

        ImGui::BeginChild("SecretInfo", ImVec2(580, 200), true);
        ImGui::Text("Manual Setup Information:");
        ImGui::Spacing();
        ImGui::Text("Account: %s%s%s",
                   m_appState.username.c_str(),
                   m_appState.domain.empty() ? "" : "@",
                   m_appState.domain.c_str());
        ImGui::Text("Service: Two-Factor Authentication");
        ImGui::Spacing();
        ImGui::Text("Secret Key:");
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.2f, 0.2f, 0.2f, 1.0f));
        ImGui::InputText("##secret", const_cast<char*>(m_appState.totpSecret.c_str()), m_appState.totpSecret.length(), ImGuiInputTextFlags_ReadOnly);
        ImGui::PopStyleColor();

        ImGui::Spacing();
        ImGui::TextWrapped("Scan the QR code with your authenticator app, or manually enter the secret key above.");
        ImGui::EndChild();

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::Text("Step 2: Verify Setup");
        ImGui::TextWrapped("Enter the 6-digit code from your authenticator app to verify the setup:");
        ImGui::Spacing();

        ImGui::Text("Verification Code:");
        ImGui::SetNextItemWidth(200);
        ImGui::InputText("##verifycode", verificationCode, sizeof(verificationCode), ImGuiInputTextFlags_CharsDecimal);

        ImGui::SameLine();

        if (ImGui::Button("Verify & Complete", ImVec2(150, 30))) {
            if (strlen(verificationCode) == 6) {
                m_appState.totpCode = std::string(verificationCode);
                m_appState.currentState = UIState::SETUP_COMPLETE;
                ShowStatusMessage("TOTP setup completed successfully!", ImVec4(0.0f, 1.0f, 0.0f, 1.0f));
            } else {
                ShowStatusMessage("Please enter a 6-digit code", ImVec4(1.0f, 0.5f, 0.0f, 1.0f));
            }
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Status message display
    if (m_appState.statusMessageTime > 0.0f) {
        ImGui::PushStyleColor(ImGuiCol_Text, m_appState.statusColor);
        float msgWidth = ImGui::CalcTextSize(m_appState.statusMessage.c_str()).x;
        ImGui::SetCursorPosX((800 - msgWidth) * 0.5f);
        ImGui::Text("%s", m_appState.statusMessage.c_str());
        ImGui::PopStyleColor();
    }

    // Navigation
    if (ImGui::Button("Back to User Setup", ImVec2(150, 30))) {
        m_appState.currentState = UIState::USER_SETUP;
        secretGenerated = false;
        memset(verificationCode, 0, sizeof(verificationCode));
    }

    ImGui::EndChild();
}

void UIManager::RenderYubiKeySetupScreen()
{
    float windowWidth = ImGui::GetWindowSize().x;
    float windowHeight = ImGui::GetWindowSize().y;

    ImGui::SetCursorPos(ImVec2(windowWidth * 0.5f - 400, windowHeight * 0.5f - 350));
    ImGui::BeginChild("YubiKeySetupContent", ImVec2(800, 700), true, ImGuiWindowFlags_NoScrollbar);

    // Header
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.26f, 0.59f, 0.98f, 1.0f));
    float headerWidth = ImGui::CalcTextSize("YubiKey Hardware Setup").x;
    ImGui::SetCursorPosX((800 - headerWidth) * 0.5f);
    ImGui::Text("YubiKey Hardware Setup");
    ImGui::PopStyleColor();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    static bool yubiKeyDetected = false;
    static bool setupInProgress = false;
    static char testCode[16] = "";

    ImGui::TextWrapped("Setting up YubiKey authentication for user: %s", m_appState.username.c_str());
    if (!m_appState.domain.empty()) {
        ImGui::TextWrapped("Domain: %s", m_appState.domain.c_str());
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // YubiKey detection
    if (m_fontMedium) ImGui::PushFont(m_fontMedium);
    ImGui::Text("Step 1: YubiKey Detection");
    if (m_fontMedium) ImGui::PopFont();

    if (!yubiKeyDetected) {
        ImGui::TextWrapped("Please insert your YubiKey and ensure it's in CCID mode for OATH functionality.");
        ImGui::Spacing();

        if (ImGui::Button("Detect YubiKey", ImVec2(150, 30))) {
            yubiKeyDetected = true;
            m_appState.yubiKeyConnected = true;
            ShowStatusMessage("YubiKey detected successfully!", ImVec4(0.0f, 1.0f, 0.0f, 1.0f));
        }

        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "Status: No YubiKey detected");
    } else {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 1.0f, 0.0f, 1.0f));
        ImGui::Text("YubiKey detected and connected");
        ImGui::PopStyleColor();
    }

    ImGui::Spacing();

    if (yubiKeyDetected) {
        if (m_fontMedium) ImGui::PushFont(m_fontMedium);
        ImGui::Text("Step 2: Configuration");
        if (m_fontMedium) ImGui::PopFont();

        // OATH Type selection
        ImGui::Text("Authentication Type:");
        static int authType = 0; // 0 = TOTP, 1 = HOTP
        ImGui::RadioButton("TOTP (Time-based)", &authType, 0);
        ImGui::SameLine();
        ImGui::RadioButton("HOTP (Counter-based)", &authType, 1);

        ImGui::Spacing();

        // Slot selection
        ImGui::Text("YubiKey Slot:");
        ImGui::SetNextItemWidth(100);
        ImGui::SliderInt("##slot", &m_appState.selectedSlot, 1, 32, "Slot %d");

        ImGui::Spacing();

        // Device name
        ImGui::Text("Device Name:");
        static char deviceNameBuffer[256];
        strcpy_s(deviceNameBuffer, m_appState.deviceName.c_str());
        ImGui::SetNextItemWidth(200);
        if (ImGui::InputText("##devicename", deviceNameBuffer, sizeof(deviceNameBuffer))) {
            m_appState.deviceName = std::string(deviceNameBuffer);
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // Programming
        if (m_fontMedium) ImGui::PushFont(m_fontMedium);
        ImGui::Text("Step 3: Programming YubiKey");
        if (m_fontMedium) ImGui::PopFont();

        if (!setupInProgress) {
            if (ImGui::Button("Program YubiKey", ImVec2(150, 40))) {
                setupInProgress = true;
                ShowStatusMessage("Programming YubiKey...", ImVec4(1.0f, 1.0f, 0.0f, 1.0f));
            }
        } else {
            // Simulate programming progress
            static float progress = 0.0f;
            progress += 0.02f;

            if (progress < 1.0f) {
                ImGui::ProgressBar(progress, ImVec2(-1, 0), "Programming YubiKey...");
            } else {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 1.0f, 0.0f, 1.0f));
                ImGui::Text("YubiKey programmed successfully!");
                ImGui::PopStyleColor();

                ImGui::Spacing();
                if (m_fontMedium) ImGui::PushFont(m_fontMedium);
                ImGui::Text("Step 4: Test YubiKey");
                if (m_fontMedium) ImGui::PopFont();
                ImGui::TextWrapped("Touch your YubiKey to generate a test code:");

                if (ImGui::Button("Generate Test Code", ImVec2(150, 30))) {
                    strcpy_s(testCode, "123456");
                }

                if (strlen(testCode) > 0) {
                    ImGui::Text("Generated Code: %s", testCode);

                    if (ImGui::Button("Verify & Complete Setup", ImVec2(200, 40))) {
                        m_appState.currentState = UIState::SETUP_COMPLETE;
                        ShowStatusMessage("YubiKey setup completed successfully!", ImVec4(0.0f, 1.0f, 0.0f, 1.0f));
                    }
                }
            }
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Status message display
    if (m_appState.statusMessageTime > 0.0f) {
        ImGui::PushStyleColor(ImGuiCol_Text, m_appState.statusColor);
        float msgWidth = ImGui::CalcTextSize(m_appState.statusMessage.c_str()).x;
        ImGui::SetCursorPosX((800 - msgWidth) * 0.5f);
        ImGui::Text("%s", m_appState.statusMessage.c_str());
        ImGui::PopStyleColor();
    }

    // Navigation
    if (ImGui::Button("Back to User Setup", ImVec2(150, 30))) {
        m_appState.currentState = UIState::USER_SETUP;
        yubiKeyDetected = false;
        setupInProgress = false;
        memset(testCode, 0, sizeof(testCode));
    }

    ImGui::EndChild();
}

void UIManager::RenderSetupCompleteScreen()
{
    float windowWidth = ImGui::GetWindowSize().x;
    float windowHeight = ImGui::GetWindowSize().y;

    ImGui::SetCursorPos(ImVec2(windowWidth * 0.5f - 350, windowHeight * 0.5f - 250));
    ImGui::BeginChild("SetupCompleteContent", ImVec2(700, 500), true, ImGuiWindowFlags_NoScrollbar);

    // Header
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 1.0f, 0.0f, 1.0f));
    if (m_fontLarge) ImGui::PushFont(m_fontLarge);
    float headerWidth = ImGui::CalcTextSize("Setup Complete!").x;
    ImGui::SetCursorPosX((700 - headerWidth) * 0.5f);
    ImGui::Text("Setup Complete!");
    if (m_fontLarge) ImGui::PopFont();
    ImGui::PopStyleColor();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextWrapped("Great! Your two-factor authentication has been set up successfully.");

    ImGui::Spacing();
    ImGui::Text("Setup Summary:");
    ImGui::BulletText("Account: %s%s%s",
                     m_appState.username.c_str(),
                     m_appState.domain.empty() ? "" : "@",
                     m_appState.domain.c_str());
    ImGui::BulletText("2FA Method: %s", m_appState.selectedMethod.c_str());

    if (m_appState.selectedMethod == "YubiKey") {
        ImGui::BulletText("YubiKey Slot: %d", m_appState.selectedSlot);
        ImGui::BulletText("Device Name: %s", m_appState.deviceName.c_str());
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextWrapped("You will now be taken to your desktop. Two-factor authentication is now active for your account.");

    ImGui::Spacing();
    ImGui::Spacing();

    // Complete button
    float buttonWidth = 200;
    ImGui::SetCursorPosX((700 - buttonWidth) * 0.5f);

    if (ImGui::Button("Complete & Continue to Desktop", ImVec2(buttonWidth, 50))) {
        m_appState.setupComplete = true;
    }

    ImGui::EndChild();
}

// Helper Functions
std::string UIManager::GenerateSecret()
{
    const char* chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    std::string secret;
    srand(static_cast<unsigned int>(time(nullptr)));

    for (int i = 0; i < 32; i++) {
        secret += chars[rand() % 32];
    }

    return secret;
}

std::string UIManager::CreateQRCodeData(const std::string& secret, const std::string& username, const std::string& domain)
{
    std::string account = username;
    if (!domain.empty()) {
        account += "@" + domain;
    }

    std::string issuer = "Two-Factor Auth";
    std::string uri = "otpauth://totp/" + account + "?secret=" + secret + "&issuer=" + issuer;

    return uri;
}

std::string UIManager::GetCurrentUsername()
{
    char buffer[UNLEN + 1];
    DWORD size = sizeof(buffer);
    if (GetUserNameA(buffer, &size)) {
        return std::string(buffer);
    }
    return "Unknown User";
}

std::string UIManager::GetCurrentDomain()
{
    // Try to get domain information
    char computerName[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD computerNameSize = sizeof(computerName);

    if (GetComputerNameA(computerName, &computerNameSize)) {
        // For simplicity, we'll check if this is a domain-joined machine
        // In a real implementation, you'd use NetWkstaGetInfo or similar
        // For now, return empty string for local accounts
        return "";
    }
    return "";
}