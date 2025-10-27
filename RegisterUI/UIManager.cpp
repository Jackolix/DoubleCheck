#include "UIManager.h"
#include "NetworkService.h"
#include "FileLogger.h"
#include "YubiKeyOATH.h"
#include <windows.h>
#include <lmcons.h>
#include <iostream>
#include <sstream>
#include <ctime>
#include <cstdlib>
#include <wincodec.h>

#pragma comment(lib, "windowscodecs.lib")

// Static global state for compatibility with existing UI functions
static AppState g_appState;
static ImFont* g_fontRegular = nullptr;
static ImFont* g_fontMedium = nullptr;
static ImFont* g_fontBold = nullptr;
static ImFont* g_fontLarge = nullptr;

UIManager::UIManager()
    : m_fontRegular(nullptr), m_fontMedium(nullptr),
      m_fontBold(nullptr), m_fontLarge(nullptr),
      m_d3dDevice(nullptr), m_d3dContext(nullptr),
      m_qrCodeTexture(nullptr), m_qrCodeWidth(0), m_qrCodeHeight(0) {
}

UIManager::~UIManager() {
    Shutdown();
}

void UIManager::SetD3DDevice(ID3D11Device* device, ID3D11DeviceContext* context) {
    m_d3dDevice = device;
    m_d3dContext = context;
}

bool UIManager::Initialize() {
    FileLogger::GetInstance().LogInfo("UIManager initializing for user: " + GetCurrentUsername(), "UIManager");

    // Initialize current user information
    m_appState.username = GetCurrentUsername();
    m_appState.domain = GetCurrentDomain();

    // Initialize network service and check user status
    NetworkService& networkService = NetworkService::GetInstance();
    if (networkService.Initialize()) {
        UserStatusRequest request;
        request.machine_guid = networkService.GetMachineGuid();
        request.username = m_appState.username;
        request.domain = m_appState.domain;

        UserStatusResponse response;
        if (networkService.CheckUserStatus(request, response)) {
            // Store user status information for use in UI
            if (response.user_exists && response.has_registered_method) {
                m_appState.currentState = UIState::SETUP_COMPLETE;
                m_appState.setupComplete = true;
                FileLogger::GetInstance().LogInfo("User already has 2FA configured", "UIManager");
            } else {
                FileLogger::GetInstance().LogInfo("User needs to configure 2FA", "UIManager");
            }
        }
    }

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
    ReleaseQRCodeTexture();
    // Cleanup handled by ImGui context destruction
}

void UIManager::ReleaseQRCodeTexture() {
    if (m_qrCodeTexture) {
        m_qrCodeTexture->Release();
        m_qrCodeTexture = nullptr;
    }
    m_qrCodeWidth = 0;
    m_qrCodeHeight = 0;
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

    // Header with gradient effect (simulated with color)
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.26f, 0.59f, 0.98f, 1.0f));
    if (m_fontLarge) ImGui::PushFont(m_fontLarge);
    float headerWidth = ImGui::CalcTextSize("Choose Your Authentication Method").x;
    ImGui::SetCursorPosX((800 - headerWidth) * 0.5f);
    ImGui::Text("Choose Your Authentication Method");
    if (m_fontLarge) ImGui::PopFont();
    ImGui::PopStyleColor();

    ImGui::Spacing();

    // Subtitle
    if (m_fontRegular) ImGui::PushFont(m_fontRegular);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
    std::string subtitle = "Select the security method that works best for you";
    float subtitleWidth = ImGui::CalcTextSize(subtitle.c_str()).x;
    ImGui::SetCursorPosX((800 - subtitleWidth) * 0.5f);
    ImGui::Text("%s", subtitle.c_str());
    ImGui::PopStyleColor();
    if (m_fontRegular) ImGui::PopFont();

    ImGui::Spacing();
    ImGui::Spacing();

    // 2FA Method selection with modern cards
    float cardWidth = 360;
    float cardHeight = 280;
    float spacing = 20;
    float totalWidth = cardWidth * 2 + spacing;
    float startX = (800 - totalWidth) * 0.5f;

    ImGui::SetCursorPosX(startX);
    float cursorY = ImGui::GetCursorPosY();

    // TOTP Option Card
    ImVec2 totpCardPos = ImGui::GetCursorScreenPos();

    // Invisible button covering the entire card area
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.12f, 0.12f, 0.12f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.15f, 0.15f, 0.15f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.18f, 0.18f, 0.18f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 12.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.3f, 0.3f, 0.3f, 1.0f));

    bool totpClicked = ImGui::Button("##totpCard", ImVec2(cardWidth, cardHeight));

    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(2);

    // Draw card content on top
    ImGui::SetCursorScreenPos(totpCardPos);
    ImGui::BeginChild("TOTPOption", ImVec2(cardWidth, cardHeight), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoInputs);

    ImGui::Spacing();

    // Icon area with symbol
    float iconSize = 64;
    float iconX = (cardWidth - iconSize) * 0.5f;

    // Draw circular background
    ImGui::SetCursorPosX(iconX);
    float iconPosY = ImGui::GetCursorPosY();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.26f, 0.59f, 0.98f, 0.25f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.26f, 0.59f, 0.98f, 0.25f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.26f, 0.59f, 0.98f, 0.25f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 32.0f);
    ImGui::Button("##totpIcon", ImVec2(iconSize, iconSize));
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);

    // Draw icon symbol (phone emoji/unicode)
    const char* phoneIcon = u8"\U0001F4F1"; // 📱 smartphone emoji
    if (m_fontLarge) ImGui::PushFont(m_fontLarge);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.26f, 0.59f, 0.98f, 1.0f));
    float iconTextWidth = ImGui::CalcTextSize(phoneIcon).x;
    ImGui::SetCursorPosX((cardWidth - iconTextWidth) * 0.5f);
    ImGui::SetCursorPosY(iconPosY + 16);
    ImGui::Text("%s", phoneIcon);
    ImGui::PopStyleColor();
    if (m_fontLarge) ImGui::PopFont();

    ImGui::Spacing();

    // Title
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
    if (m_fontMedium) ImGui::PushFont(m_fontMedium);
    float titleWidth = ImGui::CalcTextSize("Authenticator App").x;
    ImGui::SetCursorPosX((cardWidth - titleWidth) * 0.5f);
    ImGui::Text("Authenticator App");
    if (m_fontMedium) ImGui::PopFont();
    ImGui::PopStyleColor();

    ImGui::Spacing();

    // Description
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
    ImGui::SetCursorPosX(25);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + cardWidth - 50);
    ImGui::Text("Use your smartphone with apps like Google Authenticator or Microsoft Authenticator.");
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();

    ImGui::Spacing();

    // Features
    ImGui::SetCursorPosX(25);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.6f, 0.8f, 0.6f, 1.0f));
    ImGui::Text("  Easy to use");
    ImGui::SetCursorPosX(25);
    ImGui::Text("  Works offline");
    ImGui::PopStyleColor();

    ImGui::Spacing();

    // Click instruction
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.5f, 0.5f, 0.5f, 1.0f));
    std::string clickText = "Click to setup";
    float clickTextWidth = ImGui::CalcTextSize(clickText.c_str()).x;
    ImGui::SetCursorPosX((cardWidth - clickTextWidth) * 0.5f);
    ImGui::Text("%s", clickText.c_str());
    ImGui::PopStyleColor();

    ImGui::EndChild();

    // Handle card click
    if (totpClicked) {
        m_appState.selectedMethod = "TOTP";
        m_appState.currentState = UIState::TOTP_SETUP;
        FileLogger::GetInstance().LogInfo("User selected TOTP authentication method", "UIManager");
    }

    // YubiKey Option Card
    ImGui::SameLine();
    ImGui::SetCursorPosY(cursorY);

    ImVec2 yubiCardPos = ImGui::GetCursorScreenPos();

    // Invisible button covering the entire card area
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.12f, 0.12f, 0.12f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.15f, 0.15f, 0.15f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.18f, 0.18f, 0.18f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 12.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.3f, 0.3f, 0.3f, 1.0f));

    bool yubiClicked = ImGui::Button("##yubiCard", ImVec2(cardWidth, cardHeight));

    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(2);

    // Draw card content on top
    ImGui::SetCursorScreenPos(yubiCardPos);
    ImGui::BeginChild("YubiKeyOption", ImVec2(cardWidth, cardHeight), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoInputs);

    ImGui::Spacing();

    // Icon area with symbol
    float yubiIconPosY = ImGui::GetCursorPosY();

    // Draw circular background
    ImGui::SetCursorPosX(iconX);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.6f, 0.8f, 0.4f, 0.25f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.6f, 0.8f, 0.4f, 0.25f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.6f, 0.8f, 0.4f, 0.25f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 32.0f);
    ImGui::Button("##yubi", ImVec2(iconSize, iconSize));
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);

    // Draw icon symbol (key emoji/unicode)
    const char* keyIcon = u8"\U0001F511"; // 🔑 key emoji
    if (m_fontLarge) ImGui::PushFont(m_fontLarge);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.6f, 0.8f, 0.4f, 1.0f));
    float keyIconWidth = ImGui::CalcTextSize(keyIcon).x;
    ImGui::SetCursorPosX((cardWidth - keyIconWidth) * 0.5f);
    ImGui::SetCursorPosY(yubiIconPosY + 16);
    ImGui::Text("%s", keyIcon);
    ImGui::PopStyleColor();
    if (m_fontLarge) ImGui::PopFont();

    ImGui::Spacing();

    // Title
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
    if (m_fontMedium) ImGui::PushFont(m_fontMedium);
    float yubiTitleWidth = ImGui::CalcTextSize("YubiKey Hardware").x;
    ImGui::SetCursorPosX((cardWidth - yubiTitleWidth) * 0.5f);
    ImGui::Text("YubiKey Hardware");
    if (m_fontMedium) ImGui::PopFont();
    ImGui::PopStyleColor();

    ImGui::Spacing();

    // Description
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
    ImGui::SetCursorPosX(25);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + cardWidth - 50);
    ImGui::Text("Use a YubiKey hardware security key for maximum security and phishing protection.");
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();

    ImGui::Spacing();

    // Features
    ImGui::SetCursorPosX(25);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.6f, 0.8f, 0.6f, 1.0f));
    ImGui::Text("  Maximum security");
    ImGui::SetCursorPosX(25);
    ImGui::Text("  Phishing-resistant");
    ImGui::PopStyleColor();

    ImGui::Spacing();

    // Click instruction
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.5f, 0.5f, 0.5f, 1.0f));
    float clickTextWidth2 = ImGui::CalcTextSize(clickText.c_str()).x;
    ImGui::SetCursorPosX((cardWidth - clickTextWidth2) * 0.5f);
    ImGui::Text("%s", clickText.c_str());
    ImGui::PopStyleColor();

    ImGui::EndChild();

    // Handle card click
    if (yubiClicked) {
        m_appState.selectedMethod = "YubiKey";
        m_appState.currentState = UIState::YUBIKEY_SETUP;
        FileLogger::GetInstance().LogInfo("User selected YubiKey authentication method", "UIManager");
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

    ImGui::Spacing();

    // Navigation buttons with modern styling
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.25f, 0.25f, 0.25f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.30f, 0.30f, 0.30f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.35f, 0.35f, 0.35f, 1.0f));

    ImGui::SetCursorPosX(20);
    if (ImGui::Button("  Back", ImVec2(120, 35))) {
        m_appState.currentState = UIState::WELCOME;
    }

    ImGui::SameLine();
    ImGui::SetCursorPosX(800 - 140);

    if (ImGui::Button("Skip Setup  ", ImVec2(120, 35))) {
        m_appState.setupComplete = true;
    }

    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar();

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
    static bool generationAttempted = false;
    static char verificationCode[16] = "";

    // Auto-generate secret when first entering this screen
    if (!secretGenerated && !generationAttempted) {
        generationAttempted = true;

        // Call real backend to generate TOTP registration
        TOTPRegistrationRequest request;
        request.username = m_appState.username;
        request.domain = m_appState.domain;
        request.device_name = "RegisterUI App";

        TOTPRegistrationResponse response;
        NetworkService& networkService = NetworkService::GetInstance();

        if (networkService.RegisterTOTP(request, response) && response.success) {
            m_appState.totpSecret = response.secret;
            m_appState.qrCodeData = response.qr_code_data;
            m_appState.setupToken = response.setup_token;
            m_appState.methodId = response.method_id;
            secretGenerated = true;

            // Load QR code texture from base64 PNG data
            if (!response.qr_code_data.empty()) {
                LoadQRCodeTexture(response.qr_code_data);
            }

            FileLogger::GetInstance().LogInfo("TOTP registration initiated", "UIManager");
        } else {
            ShowStatusMessage("Failed to generate secret: " + response.message, ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
            FileLogger::GetInstance().LogError("TOTP registration failed: " + response.message, "UIManager");
        }
    }

    if (!secretGenerated) {
        // Show loading message while generating
        ImGui::SetCursorPos(ImVec2(300, 300));
        ImGui::Text("Generating QR Code...");
    } else {
        ImGui::Text("Step 1: Scan QR Code or Enter Secret Manually");
        ImGui::Spacing();

        // QR Code display
        ImGui::BeginChild("QRCode", ImVec2(220, 220), true, ImGuiWindowFlags_NoScrollbar);
        if (m_qrCodeTexture && m_qrCodeWidth > 0 && m_qrCodeHeight > 0) {
            // Display the QR code texture centered with cropped padding
            // The QR PNG has uneven padding: 10px top/left, 5px right/bottom
            ImVec2 imageSize(210, 210);

            // Calculate UV coordinates to crop all white padding from the image
            float cropLeft = 10.0f / (float)m_qrCodeWidth;
            float cropTop = 10.0f / (float)m_qrCodeHeight;
            float cropRight = 5.0f / (float)m_qrCodeWidth;
            float cropBottom = 5.0f / (float)m_qrCodeHeight;

            ImVec2 uv0(cropLeft, cropTop);
            ImVec2 uv1(1.0f - cropRight, 1.0f - cropBottom);

            // Center the image in the container
            float paddingX = (220.0f - imageSize.x) * 0.5f;
            float paddingY = (220.0f - imageSize.y) * 0.5f;
            ImGui::SetCursorPos(ImVec2(paddingX, paddingY));
            ImGui::Image((void*)m_qrCodeTexture, imageSize, uv0, uv1);
        } else {
            // Fallback placeholder
            ImGui::SetCursorPos(ImVec2(60, 90));
            ImGui::TextWrapped("QR CODE\nLOADING...");
        }
        ImGui::EndChild();

        ImGui::SameLine();

        ImGui::BeginChild("SecretInfo", ImVec2(560, 220), true, ImGuiWindowFlags_NoScrollbar);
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
                // Call real backend to verify TOTP code
                TOTPVerificationRequest request;
                request.username = m_appState.username;
                request.domain = m_appState.domain;
                request.otp_code = std::string(verificationCode);
                request.setup_token = m_appState.setupToken;
                request.method_id = m_appState.methodId;

                TOTPRegistrationResponse response;
                NetworkService& networkService = NetworkService::GetInstance();

                if (networkService.VerifyTOTP(request, response) && response.success) {
                    m_appState.totpCode = std::string(verificationCode);
                    m_appState.currentState = UIState::SETUP_COMPLETE;
                    ShowStatusMessage("TOTP setup completed successfully!", ImVec4(0.0f, 1.0f, 0.0f, 1.0f));
                    FileLogger::GetInstance().LogInfo("TOTP verification successful - setup complete", "UIManager");
                } else {
                    ShowStatusMessage("Verification failed: " + response.message, ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                    FileLogger::GetInstance().LogError("TOTP verification failed", "UIManager");
                }
            } else {
                ShowStatusMessage("Please enter a 6-digit code", ImVec4(1.0f, 0.5f, 0.0f, 1.0f));
            }
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
    }

    // Status message display (always visible)
    if (m_appState.statusMessageTime > 0.0f) {
        ImGui::PushStyleColor(ImGuiCol_Text, m_appState.statusColor);
        float msgWidth = ImGui::CalcTextSize(m_appState.statusMessage.c_str()).x;
        ImGui::SetCursorPosX((800 - msgWidth) * 0.5f);
        ImGui::Text("%s", m_appState.statusMessage.c_str());
        ImGui::PopStyleColor();
    }

    // Navigation (always visible)
    if (ImGui::Button("Back to User Setup", ImVec2(150, 30))) {
        m_appState.currentState = UIState::USER_SETUP;
        secretGenerated = false;
        generationAttempted = false;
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
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.6f, 0.8f, 0.4f, 1.0f));
    if (m_fontLarge) ImGui::PushFont(m_fontLarge);
    float headerWidth = ImGui::CalcTextSize("YubiKey Hardware Setup").x;
    ImGui::SetCursorPosX((800 - headerWidth) * 0.5f);
    ImGui::Text("YubiKey Hardware Setup");
    if (m_fontLarge) ImGui::PopFont();
    ImGui::PopStyleColor();

    ImGui::Spacing();
    ImGui::Spacing();

    static bool yubiKeyDetected = false;
    static bool setupInProgress = false;
    static bool autoDetectionAttempted = false;
    static bool isAutoDetecting = false;
    static char testCode[16] = "";

    // Auto-detection when entering this screen for the first time
    if (!autoDetectionAttempted && !isAutoDetecting) {
        isAutoDetecting = true;
        autoDetectionAttempted = true;
        FileLogger::GetInstance().LogInfo("Starting automatic YubiKey detection", "UIManager");
    }

    // Perform auto-detection
    if (isAutoDetecting) {
        // Check if YubiKey is present
        YubiKeyOATH::YubiKeyInterface yubikey;
        if (yubikey.Initialize()) {
            if (yubikey.IsYubiKeyPresent()) {
                yubiKeyDetected = true;
                m_appState.yubiKeyConnected = true;
                isAutoDetecting = false;
                ShowStatusMessage("YubiKey detected successfully!", ImVec4(0.0f, 1.0f, 0.0f, 1.0f));
                FileLogger::GetInstance().LogInfo("YubiKey auto-detected", "UIManager");
            } else {
                yubiKeyDetected = false;
                m_appState.yubiKeyConnected = false;
                isAutoDetecting = false;
                ShowStatusMessage("No YubiKey found. Please connect your YubiKey and click 'Detect YubiKey'.", ImVec4(1.0f, 0.5f, 0.0f, 1.0f));
                FileLogger::GetInstance().LogWarning("No YubiKey detected during auto-scan", "UIManager");
            }
        } else {
            yubiKeyDetected = false;
            m_appState.yubiKeyConnected = false;
            isAutoDetecting = false;
            ShowStatusMessage("Failed to initialize YubiKey interface: " + yubikey.GetLastError(), ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
            FileLogger::GetInstance().LogError("YubiKey initialization failed: " + yubikey.GetLastError(), "UIManager");
        }
    }

    // Step 1: YubiKey Detection Card
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10.0f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.12f, 0.12f, 0.12f, 1.0f));
    ImGui::BeginChild("DetectionCard", ImVec2(760, isAutoDetecting ? 130 : (yubiKeyDetected ? 120 : 160)), true, ImGuiWindowFlags_NoScrollbar);

    // Step header with icon
    const char* keyIcon = u8"\U0001F511"; // 🔑
    if (m_fontMedium) ImGui::PushFont(m_fontMedium);
    ImGui::Text("%s  Step 1: YubiKey Detection", keyIcon);
    if (m_fontMedium) ImGui::PopFont();

    ImGui::Spacing();

    if (isAutoDetecting) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
        ImGui::Text("Scanning for YubiKey...");
        ImGui::PopStyleColor();
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.6f, 0.8f, 0.4f, 1.0f));
        ImGui::ProgressBar(-1.0f * ImGui::GetTime(), ImVec2(-1, 8), "");
        ImGui::PopStyleColor();
    } else if (!yubiKeyDetected) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.9f, 0.6f, 0.4f, 1.0f));
        ImGui::Text("  No YubiKey detected");
        ImGui::PopStyleColor();
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
        ImGui::Text("  Please insert your YubiKey in CCID mode");
        ImGui::PopStyleColor();
        ImGui::Spacing();

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.6f, 0.8f, 0.4f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.65f, 0.85f, 0.45f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.55f, 0.75f, 0.35f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);

        if (ImGui::Button("  Retry Detection", ImVec2(160, 32))) {
            // Manually check if YubiKey is present
            YubiKeyOATH::YubiKeyInterface yubikey;
            if (yubikey.Initialize()) {
                if (yubikey.IsYubiKeyPresent()) {
                    yubiKeyDetected = true;
                    m_appState.yubiKeyConnected = true;
                    ShowStatusMessage("YubiKey detected successfully!", ImVec4(0.0f, 1.0f, 0.0f, 1.0f));
                    FileLogger::GetInstance().LogInfo("YubiKey detected", "UIManager");
                } else {
                    yubiKeyDetected = false;
                    m_appState.yubiKeyConnected = false;
                    ShowStatusMessage("No YubiKey found. Please insert a YubiKey and try again.", ImVec4(1.0f, 0.5f, 0.0f, 1.0f));
                    FileLogger::GetInstance().LogWarning("No YubiKey detected", "UIManager");
                }
            } else {
                yubiKeyDetected = false;
                m_appState.yubiKeyConnected = false;
                ShowStatusMessage("Failed to initialize YubiKey interface: " + yubikey.GetLastError(), ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                FileLogger::GetInstance().LogError("YubiKey initialization failed: " + yubikey.GetLastError(), "UIManager");
            }
        }

        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);
    } else {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.6f, 0.9f, 0.6f, 1.0f));
        ImGui::Text("  YubiKey connected and ready");
        ImGui::PopStyleColor();
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.6f, 0.9f, 0.6f, 1.0f));
        ImGui::ProgressBar(1.0f, ImVec2(-1, 8), "");
        ImGui::PopStyleColor();
    }

    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();

    ImGui::Spacing();

    if (yubiKeyDetected) {
        // Step 2: Configuration Card
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10.0f);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.12f, 0.12f, 0.12f, 1.0f));
        ImGui::BeginChild("ConfigCard", ImVec2(760, 230), true, ImGuiWindowFlags_NoScrollbar);

        // Step header
        const char* gearIcon = u8"\U00002699"; // ⚙
        if (m_fontMedium) ImGui::PushFont(m_fontMedium);
        ImGui::Text("%s  Step 2: Configuration", gearIcon);
        if (m_fontMedium) ImGui::PopFont();

        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
        ImGui::Text("  Your YubiKey will be programmed with TOTP credentials");
        ImGui::PopStyleColor();
        ImGui::Spacing();

        // Device name
        ImGui::Text("  Device Name:");
        ImGui::SameLine(ImGui::GetCursorPosX() + 80);
        static char deviceNameBuffer[256];
        strcpy_s(deviceNameBuffer, m_appState.deviceName.c_str());
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
        ImGui::SetNextItemWidth(400);
        if (ImGui::InputText("##devicename", deviceNameBuffer, sizeof(deviceNameBuffer))) {
            m_appState.deviceName = std::string(deviceNameBuffer);
        }
        ImGui::PopStyleVar();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 90);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.6f, 0.6f, 0.6f, 1.0f));
        ImGui::Text("(Optional: helps you identify this YubiKey)");
        ImGui::PopStyleColor();

        ImGui::Spacing();

        // Touch policy dropdown
        ImGui::Text("  Touch Policy:");
        ImGui::SameLine(ImGui::GetCursorPosX() + 80);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
        ImGui::SetNextItemWidth(400);

        const char* touchPolicies[] = { "Seamless (No Touch)", "Secure (Require Touch)" };
        static int currentTouchPolicy = 0; // Default to NEVER (Seamless)

        if (ImGui::Combo("##touchpolicy", &currentTouchPolicy, touchPolicies, IM_ARRAYSIZE(touchPolicies))) {
            // Update m_appState based on selection
            switch (currentTouchPolicy) {
                case 0:
                    m_appState.touchPolicy = "NEVER";
                    break;
                case 1:
                    m_appState.touchPolicy = "ALWAYS";
                    break;
            }
        }

        ImGui::PopStyleVar();
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 90);
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.6f, 0.6f, 0.6f, 1.0f));
        if (currentTouchPolicy == 0) {
            ImGui::Text("No physical touch required (most convenient)");
        } else {
            ImGui::Text("Touch required for every authentication (most secure)");
        }
        ImGui::PopStyleColor();

        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();

        ImGui::Spacing();

        // Step 3: Programming Card
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10.0f);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.12f, 0.12f, 0.12f, 1.0f));
        ImGui::BeginChild("ProgramCard", ImVec2(760, setupInProgress ? 150 : 200), true, ImGuiWindowFlags_NoScrollbar);

        // Step header
        const char* checkIcon = u8"\U00002705"; // ✅
        if (m_fontMedium) ImGui::PushFont(m_fontMedium);
        ImGui::Text("%s  Step 3: Program & Verify", checkIcon);
        if (m_fontMedium) ImGui::PopFont();

        ImGui::Spacing();

        if (!setupInProgress) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
            ImGui::Text("  Ready to program your YubiKey with secure credentials");
            ImGui::PopStyleColor();
            ImGui::Spacing();

            // Show touch instruction if touch policy is ALWAYS
            if (m_appState.touchPolicy == "ALWAYS") {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.8f, 0.2f, 1.0f));
                const char* touchIcon = u8"\U0001F446"; // 👆
                ImGui::Text("  %s You will need to TOUCH your YubiKey during verification", touchIcon);
                ImGui::PopStyleColor();
                ImGui::SetCursorPosX(30);
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.9f, 0.9f, 0.9f, 1.0f));
                ImGui::Text("Watch for the blinking prompt when your touch is needed");
                ImGui::PopStyleColor();
                ImGui::Spacing();
            }
            ImGui::Spacing();

            // Center the button
            float buttonWidth = 220;
            ImGui::SetCursorPosX((760 - buttonWidth) * 0.5f);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.6f, 0.8f, 0.4f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.65f, 0.85f, 0.45f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.55f, 0.75f, 0.35f, 1.0f));
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);

            if (ImGui::Button("  Program & Verify YubiKey", ImVec2(buttonWidth, 45))) {
                setupInProgress = true;
                memset(testCode, 0, sizeof(testCode)); // Clear any old codes
                ShowStatusMessage("Contacting server...", ImVec4(1.0f, 1.0f, 0.0f, 1.0f));

                // Step 1: Call backend to get the secret
                YubiKeyOATHRegistrationRequest request;
                request.username = m_appState.username;
                request.domain = m_appState.domain;
                request.device_name = m_appState.deviceName.empty() ? "YubiKey" : m_appState.deviceName;
                request.slot = 1; // Always use slot 1
                request.oath_type = "totp"; // Always use TOTP (time-based)
                request.touch_policy = m_appState.touchPolicy; // Pass selected touch policy

                TOTPRegistrationResponse response;
                NetworkService& networkService = NetworkService::GetInstance();

                if (!networkService.RegisterYubiKeyOATH(request, response) || !response.success) {
                    ShowStatusMessage("Server registration failed: " + response.message, ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                    FileLogger::GetInstance().LogError("YubiKey server registration failed: " + response.message, "UIManager");
                    setupInProgress = false;
                } else {
                    // Step 2: Decode the secret from Base32
                    m_appState.setupToken = response.setup_token;
                    m_appState.methodId = response.method_id;
                    m_appState.totpSecret = response.secret;

                    ShowStatusMessage("Programming YubiKey hardware...", ImVec4(1.0f, 1.0f, 0.0f, 1.0f));
                    FileLogger::GetInstance().LogInfo("Secret received from server, programming YubiKey", "UIManager");

                    // Step 3: Program the YubiKey with the secret
                    YubiKeyOATH::YubiKeyInterface yubikey;
                    if (!yubikey.Initialize()) {
                        ShowStatusMessage("Failed to initialize YubiKey: " + yubikey.GetLastError(), ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                        FileLogger::GetInstance().LogError("YubiKey init failed: " + yubikey.GetLastError(), "UIManager");
                        setupInProgress = false;
                    } else if (!yubikey.Connect()) {
                        ShowStatusMessage("Failed to connect to YubiKey: " + yubikey.GetLastError(), ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                        FileLogger::GetInstance().LogError("YubiKey connect failed: " + yubikey.GetLastError(), "UIManager");
                        setupInProgress = false;
                    } else {
                        // Decode Base32 secret
                        std::vector<BYTE> secretBytes = YubiKeyOATH::YubiKeyInterface::Base32Decode(response.secret);
                        if (secretBytes.empty()) {
                            ShowStatusMessage("Failed to decode secret from server", ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                            FileLogger::GetInstance().LogError("Base32 decode failed for secret", "UIManager");
                            setupInProgress = false;
                        } else {
                            // CRITICAL: YubiKey requires exactly 20-byte secrets
                            if (secretBytes.size() != 20) {
                                FileLogger::GetInstance().LogInfo("Secret size is " + std::to_string(secretBytes.size()) +
                                    " bytes, resizing to 20 bytes", "UIManager");
                                secretBytes.resize(20, 0);
                            }

                            // Build credential (always TOTP)
                            YubiKeyOATH::OATHCredential credential;
                            credential.name = m_appState.username + (m_appState.domain.empty() ? "" : "@" + m_appState.domain);
                            credential.secret = secretBytes;
                            credential.type = YubiKeyOATH::OATH_TYPE_TOTP;
                            credential.algorithm = YubiKeyOATH::OATH_ALG_SHA1;
                            credential.digits = 6;
                            credential.counter = 0;
                            credential.touch_policy = m_appState.touchPolicy; // Use selected touch policy

                            FileLogger::GetInstance().LogInfo("Programming YubiKey with credential: " + credential.name, "UIManager");

                            // Note: PUT command does NOT require touch, only CALCULATE does
                            // So we don't show a touch prompt here

                            // Program the YubiKey
                            if (!yubikey.PutCredential(credential)) {
                                std::string errorMsg = "Failed to program YubiKey: " + yubikey.GetLastError();
                                ShowStatusMessage(errorMsg, ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                                FileLogger::GetInstance().LogError(errorMsg, "UIManager");
                                setupInProgress = false;
                            } else {
                                ShowStatusMessage("YubiKey programmed successfully!", ImVec4(0.0f, 1.0f, 0.0f, 1.0f));
                                FileLogger::GetInstance().LogInfo("YubiKey programmed successfully", "UIManager");
                                // setupInProgress stays true to show the progress bar
                            }
                        }
                    }
                }
            }

            ImGui::PopStyleVar();
            ImGui::PopStyleColor(3);

            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.6f, 0.6f, 0.6f, 1.0f));
            ImGui::SetCursorPosX(20);
            ImGui::Text("This will automatically program and verify your YubiKey");
            ImGui::PopStyleColor();
        } else {
            // Simulate programming progress and auto-validation
            static float progress = 0.0f;
            static bool verificationStarted = false;
            progress += 0.02f;

            if (progress < 0.5f) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
                ImGui::Text("  Programming YubiKey hardware...");
                ImGui::PopStyleColor();
                ImGui::Spacing();
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.6f, 0.8f, 0.4f, 1.0f));
                ImGui::ProgressBar(progress * 2.0f, ImVec2(-1, 12), "");
                ImGui::PopStyleColor();
            } else if (progress < 1.0f) {
                // Auto-generate code in the background
                static YubiKeyOATH::YubiKeyInterface* yubikey = nullptr;
                static bool yubikeyInitialized = false;
                static bool touchPromptShown = false;
                static bool codeGenerated = false;
                static bool touchModalOpen = false;

                if (!verificationStarted) {
                    verificationStarted = true;
                    codeGenerated = false;
                    ShowStatusMessage("Generating verification code...", ImVec4(1.0f, 1.0f, 0.0f, 1.0f));

                    // Initialize YubiKey connection
                    if (!yubikeyInitialized) {
                        yubikey = new YubiKeyOATH::YubiKeyInterface();
                        if (!yubikey->Initialize()) {
                            ShowStatusMessage("Failed to initialize YubiKey: " + yubikey->GetLastError(), ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                            FileLogger::GetInstance().LogError("YubiKey init failed: " + yubikey->GetLastError(), "UIManager");
                            setupInProgress = false;
                            progress = 0.0f;
                            verificationStarted = false;
                            delete yubikey;
                            yubikey = nullptr;
                        } else if (!yubikey->Connect()) {
                            ShowStatusMessage("Failed to connect to YubiKey: " + yubikey->GetLastError(), ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                            FileLogger::GetInstance().LogError("YubiKey connect failed: " + yubikey->GetLastError(), "UIManager");
                            setupInProgress = false;
                            progress = 0.0f;
                            verificationStarted = false;
                            delete yubikey;
                            yubikey = nullptr;
                        } else {
                            yubikeyInitialized = true;
                        }
                    }
                }

                // Keep trying to generate code until successful (handles touch requirement)
                if (verificationStarted && yubikeyInitialized && !codeGenerated) {
                    std::string credentialName = m_appState.username + (m_appState.domain.empty() ? "" : "@" + m_appState.domain);

                    // For touch-required credentials, wait a moment before first attempt
                    // This allows UI to render the touch prompt BEFORE YubiKey starts blinking
                    static int frameDelay = 0;
                    if (m_appState.touchPolicy == "ALWAYS" && !touchPromptShown) {
                        FileLogger::GetInstance().LogInfo("Waiting for YubiKey touch to generate code", "UIManager");
                        touchPromptShown = true;
                        frameDelay = 0; // Reset frame counter
                    }

                    // Wait 10 frames (~150ms) so user sees the prompt before YubiKey blinks
                    bool readyToGenerateCode = true;
                    if (m_appState.touchPolicy == "ALWAYS" && frameDelay < 10) {
                        frameDelay++;
                        readyToGenerateCode = false; // Don't call CalculateTOTP yet

                        // Open modal popup after a few frames
                        if (frameDelay == 3 && !touchModalOpen) {
                            ImGui::OpenPopup("Touch YubiKey");
                            touchModalOpen = true;
                        }
                    }

                    if (readyToGenerateCode) {
                        std::string generatedCode = yubikey->CalculateTOTP(credentialName);

                        if (generatedCode.empty()) {
                            std::string error = yubikey->GetLastError();

                            // Check if error is 0x6982 (27010) - Security status not satisfied (need touch)
                            if (error.find("27010") != std::string::npos || error.find("6982") != std::string::npos) {
                                // Keep retrying - modal is showing to prompt for touch
                            } else {
                                // Close modal on error
                                if (touchModalOpen) {
                                    ImGui::CloseCurrentPopup();
                                    touchModalOpen = false;
                                }

                                ShowStatusMessage("Failed to generate code: " + error, ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                                FileLogger::GetInstance().LogError("YubiKey code generation failed: " + error, "UIManager");
                                setupInProgress = false;
                                progress = 0.0f;
                                verificationStarted = false;
                                yubikeyInitialized = false;
                                touchPromptShown = false;
                                if (yubikey) {
                                    delete yubikey;
                                    yubikey = nullptr;
                                }
                            }
                        } else {
                            strcpy_s(testCode, generatedCode.c_str());
                            FileLogger::GetInstance().LogInfo("YubiKey generated code: " + generatedCode, "UIManager");
                            codeGenerated = true;
                            touchPromptShown = false;
                            yubikeyInitialized = false;

                            // Close the touch modal if it was open
                            if (touchModalOpen) {
                                ImGui::CloseCurrentPopup();
                                touchModalOpen = false;
                            }
                            if (yubikey) {
                                delete yubikey;
                                yubikey = nullptr;
                            }
                        }
                    }
                }

                // Show normal status when not waiting for touch
                if (codeGenerated || m_appState.touchPolicy != "ALWAYS") {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
                    ImGui::Text("  Verifying credentials...");
                    ImGui::PopStyleColor();
                } else {
                    // Touch is required, status shown in modal instead
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
                    ImGui::Text("  Waiting for YubiKey touch...");
                    ImGui::PopStyleColor();
                }

                // Render touch modal popup if open
                if (touchModalOpen) {
                    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
                    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
                    ImGui::SetNextWindowSize(ImVec2(500, 0), ImGuiCond_Appearing);

                    if (ImGui::BeginPopupModal("Touch YubiKey", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
                        ImGui::Spacing();

                        // Large warning icon with blinking effect
                        static float blinkTimer = 0.0f;
                        blinkTimer += 0.05f;
                        bool showIcon = (int)(blinkTimer * 2) % 2 == 0;

                        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize("👆").x) * 0.5f);
                        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.8f, 0.0f, 1.0f));
                        if (showIcon) {
                            const char* touchIcon = u8"\U0001F446"; // 👆
                            ImGui::Text("%s", touchIcon);
                        } else {
                            ImGui::Text(" ");
                        }
                        ImGui::PopStyleColor();

                        ImGui::Spacing();

                        // Main message
                        ImGui::PushFont(ImGui::GetIO().Fonts->Fonts[0]);
                        const char* message = "Touch your YubiKey now";
                        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(message).x) * 0.5f);
                        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
                        ImGui::Text("%s", message);
                        ImGui::PopStyleColor();
                        ImGui::PopFont();

                        ImGui::Spacing();

                        // Subtitle
                        const char* subtitle = "Your YubiKey should be blinking";
                        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(subtitle).x) * 0.5f);
                        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
                        ImGui::Text("%s", subtitle);
                        ImGui::PopStyleColor();

                        ImGui::Spacing();
                        ImGui::Spacing();

                        ImGui::EndPopup();
                    }
                }
                ImGui::Spacing();
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.6f, 0.8f, 0.4f, 1.0f));
                ImGui::ProgressBar((progress - 0.5f) * 2.0f, ImVec2(-1, 12), "");
                ImGui::PopStyleColor();
            } else {
                // Auto-verify
                if (strlen(testCode) > 0) {
                    // Call real backend to verify YubiKey OATH
                    TOTPVerificationRequest request;
                    request.username = m_appState.username;
                    request.domain = m_appState.domain;
                    request.otp_code = testCode;
                    request.setup_token = m_appState.setupToken;
                    request.method_id = m_appState.methodId;

                    TOTPRegistrationResponse response;
                    NetworkService& networkService = NetworkService::GetInstance();

                    FileLogger::GetInstance().LogInfo("Auto-verifying YubiKey OATH with code: " + std::string(testCode), "UIManager");

                    if (networkService.VerifyYubiKeyOATH(request, response) && response.success) {
                        m_appState.currentState = UIState::SETUP_COMPLETE;
                        ShowStatusMessage("YubiKey setup completed successfully!", ImVec4(0.0f, 1.0f, 0.0f, 1.0f));
                        FileLogger::GetInstance().LogInfo("YubiKey OATH setup and verification successful", "UIManager");
                        // Reset for next time
                        progress = 0.0f;
                        verificationStarted = false;
                    } else {
                        ShowStatusMessage("YubiKey verification failed: " + response.message, ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                        FileLogger::GetInstance().LogError("YubiKey OATH verification failed: " + response.message, "UIManager");
                        setupInProgress = false;
                        progress = 0.0f;
                        verificationStarted = false;
                    }
                } else {
                    ShowStatusMessage("No verification code generated!", ImVec4(1.0f, 0.0f, 0.0f, 1.0f));
                    FileLogger::GetInstance().LogError("Verification attempted with empty code", "UIManager");
                    setupInProgress = false;
                    progress = 0.0f;
                    verificationStarted = false;
                }
            }
        }

        ImGui::EndChild();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
    }

    ImGui::Spacing();
    ImGui::Spacing();

    // Status message display
    if (m_appState.statusMessageTime > 0.0f) {
        ImGui::PushStyleColor(ImGuiCol_Text, m_appState.statusColor);
        float msgWidth = ImGui::CalcTextSize(m_appState.statusMessage.c_str()).x;
        ImGui::SetCursorPosX((800 - msgWidth) * 0.5f);
        ImGui::Text("%s", m_appState.statusMessage.c_str());
        ImGui::PopStyleColor();
        ImGui::Spacing();
    }

    // Navigation
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.25f, 0.25f, 0.25f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.30f, 0.30f, 0.30f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.35f, 0.35f, 0.35f, 1.0f));

    ImGui::SetCursorPosX(20);
    if (ImGui::Button("  Back to User Setup", ImVec2(180, 35))) {
        m_appState.currentState = UIState::USER_SETUP;
        yubiKeyDetected = false;
        setupInProgress = false;
        autoDetectionAttempted = false;
        isAutoDetecting = false;
        memset(testCode, 0, sizeof(testCode));
    }

    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar();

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

// Load QR Code PNG from base64 data into DirectX11 texture
bool UIManager::LoadQRCodeTexture(const std::string& base64PngData) {
    if (!m_d3dDevice || base64PngData.empty()) {
        FileLogger::GetInstance().LogError("Cannot load QR code: no D3D device or empty data", "UIManager");
        return false;
    }

    // Release any existing texture
    ReleaseQRCodeTexture();

    // Strip data URL prefix if present (e.g., "data:image/png;base64,")
    std::string base64Only = base64PngData;
    size_t commaPos = base64PngData.find(',');
    if (commaPos != std::string::npos) {
        base64Only = base64PngData.substr(commaPos + 1);
        FileLogger::GetInstance().LogInfo("Stripped data URL prefix, base64 length: " + std::to_string(base64Only.length()), "UIManager");
    }

    // Decode base64 to PNG bytes
    std::vector<BYTE> pngData = NetworkService::DecodeBase64(base64Only);
    if (pngData.empty()) {
        FileLogger::GetInstance().LogError("Failed to decode base64 QR code data", "UIManager");
        return false;
    }

    // Initialize WIC (Windows Imaging Component)
    IWICImagingFactory* wicFactory = nullptr;
    HRESULT hr = CoCreateInstance(
        CLSID_WICImagingFactory,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_IWICImagingFactory,
        (LPVOID*)&wicFactory
    );

    if (FAILED(hr)) {
        FileLogger::GetInstance().LogError("Failed to create WIC factory", "UIManager");
        return false;
    }

    // Create stream from memory
    IWICStream* stream = nullptr;
    hr = wicFactory->CreateStream(&stream);
    if (FAILED(hr)) {
        wicFactory->Release();
        FileLogger::GetInstance().LogError("Failed to create WIC stream", "UIManager");
        return false;
    }

    hr = stream->InitializeFromMemory(pngData.data(), (DWORD)pngData.size());
    if (FAILED(hr)) {
        stream->Release();
        wicFactory->Release();
        FileLogger::GetInstance().LogError("Failed to initialize WIC stream from memory", "UIManager");
        return false;
    }

    // Create decoder
    IWICBitmapDecoder* decoder = nullptr;
    hr = wicFactory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr)) {
        stream->Release();
        wicFactory->Release();
        FileLogger::GetInstance().LogError("Failed to create PNG decoder", "UIManager");
        return false;
    }

    // Get first frame
    IWICBitmapFrameDecode* frame = nullptr;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr)) {
        decoder->Release();
        stream->Release();
        wicFactory->Release();
        FileLogger::GetInstance().LogError("Failed to get PNG frame", "UIManager");
        return false;
    }

    // Get image dimensions
    UINT width, height;
    frame->GetSize(&width, &height);
    m_qrCodeWidth = (int)width;
    m_qrCodeHeight = (int)height;

    // Convert to RGBA format
    IWICFormatConverter* converter = nullptr;
    hr = wicFactory->CreateFormatConverter(&converter);
    if (FAILED(hr)) {
        frame->Release();
        decoder->Release();
        stream->Release();
        wicFactory->Release();
        FileLogger::GetInstance().LogError("Failed to create format converter", "UIManager");
        return false;
    }

    hr = converter->Initialize(
        frame,
        GUID_WICPixelFormat32bppRGBA,
        WICBitmapDitherTypeNone,
        nullptr,
        0.0,
        WICBitmapPaletteTypeCustom
    );

    if (FAILED(hr)) {
        converter->Release();
        frame->Release();
        decoder->Release();
        stream->Release();
        wicFactory->Release();
        FileLogger::GetInstance().LogError("Failed to initialize format converter", "UIManager");
        return false;
    }

    // Copy pixels
    std::vector<BYTE> pixels(width * height * 4);
    hr = converter->CopyPixels(nullptr, width * 4, (UINT)pixels.size(), pixels.data());

    // Cleanup WIC resources
    converter->Release();
    frame->Release();
    decoder->Release();
    stream->Release();
    wicFactory->Release();

    if (FAILED(hr)) {
        FileLogger::GetInstance().LogError("Failed to copy pixels", "UIManager");
        return false;
    }

    // Create DirectX11 texture
    D3D11_TEXTURE2D_DESC texDesc = {};
    texDesc.Width = width;
    texDesc.Height = height;
    texDesc.MipLevels = 1;
    texDesc.ArraySize = 1;
    texDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    texDesc.SampleDesc.Count = 1;
    texDesc.Usage = D3D11_USAGE_DEFAULT;
    texDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA initData = {};
    initData.pSysMem = pixels.data();
    initData.SysMemPitch = width * 4;

    ID3D11Texture2D* texture = nullptr;
    hr = m_d3dDevice->CreateTexture2D(&texDesc, &initData, &texture);
    if (FAILED(hr)) {
        FileLogger::GetInstance().LogError("Failed to create D3D11 texture", "UIManager");
        return false;
    }

    // Create shader resource view
    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
    srvDesc.Format = texDesc.Format;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;

    hr = m_d3dDevice->CreateShaderResourceView(texture, &srvDesc, &m_qrCodeTexture);
    texture->Release();

    if (FAILED(hr)) {
        FileLogger::GetInstance().LogError("Failed to create shader resource view", "UIManager");
        return false;
    }

    FileLogger::GetInstance().LogInfo("QR code texture loaded successfully: " +
        std::to_string(width) + "x" + std::to_string(height), "UIManager");
    return true;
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