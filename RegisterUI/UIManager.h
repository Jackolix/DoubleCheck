#pragma once
#include "external/imgui/imgui.h"
#include "AppTypes.h"
#include <string>

class UIManager {
public:
    UIManager();
    ~UIManager();

    bool Initialize();
    void Shutdown();
    void Update(float deltaTime);
    void Render();
    bool IsSetupComplete() const { return m_appState.setupComplete; }

private:
    AppState m_appState;

    // Font references
    ImFont* m_fontRegular;
    ImFont* m_fontMedium;
    ImFont* m_fontBold;
    ImFont* m_fontLarge;

    void LoadCustomFont();
    void ApplyModernStyling();
    void ShowStatusMessage(const std::string& message, const ImVec4& color = ImVec4(1.0f, 1.0f, 1.0f, 1.0f));

    // UI Screen rendering functions
    void RenderWelcomeScreen();
    void RenderUserSetupScreen();
    void RenderTOTPSetupScreen();
    void RenderYubiKeySetupScreen();
    void RenderSetupCompleteScreen();

    // Helper Functions
    std::string GenerateSecret();
    std::string CreateQRCodeData(const std::string& secret, const std::string& username, const std::string& domain);
    std::string GetCurrentUsername();
    std::string GetCurrentDomain();
};