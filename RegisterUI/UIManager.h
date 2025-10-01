#pragma once
#include "external/imgui/imgui.h"
#include "AppTypes.h"
#include <string>
#include <d3d11.h>

class UIManager {
public:
    UIManager();
    ~UIManager();

    bool Initialize();
    void Shutdown();
    void Update(float deltaTime);
    void Render();
    bool IsSetupComplete() const { return m_appState.setupComplete; }

    // Set DirectX device for texture loading
    void SetD3DDevice(ID3D11Device* device, ID3D11DeviceContext* context);

private:
    AppState m_appState;

    // Font references
    ImFont* m_fontRegular;
    ImFont* m_fontMedium;
    ImFont* m_fontBold;
    ImFont* m_fontLarge;

    // DirectX resources
    ID3D11Device* m_d3dDevice;
    ID3D11DeviceContext* m_d3dContext;
    ID3D11ShaderResourceView* m_qrCodeTexture;
    int m_qrCodeWidth;
    int m_qrCodeHeight;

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

    // QR Code texture loading
    bool LoadQRCodeTexture(const std::string& base64PngData);
    void ReleaseQRCodeTexture();
};