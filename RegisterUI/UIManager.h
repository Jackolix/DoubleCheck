#pragma once
#include "external/imgui/imgui.h"
#include "AppTypes.h"
#include "BackgroundTask.h"
#include "EnrollmentJobs.h"
#include <string>
#include <d3d11.h>

// The enrollment screens: which one is shown, what it draws, and the
// background jobs it waits for.
class UIManager {
public:
    UIManager();
    ~UIManager();

    // scale: pixels per layout unit (see Theme.h)
    bool Initialize(const AccountRef& account, float scale, bool dark);
    void Shutdown();
    void Update(float deltaTime);
    void Render();

    // Start with the server's answer, or with the request that is still on its way.
    void ShowStatus(const Jobs::StatusResult& status);
    void AwaitStatus(const BackgroundTask<Jobs::StatusResult>& check);

    Outcome GetOutcome() const { return m_state.outcome; }

    // Set DirectX device for texture loading
    void SetD3DDevice(ID3D11Device* device, ID3D11DeviceContext* context);

#ifdef _DEBUG
    // Preview (see Preview.h): every screen in every state, without the jobs behind it
    static int SceneCount();
    static const char* SceneName(int scene);
    void ShowScene(int scene);
    void LeaveScenes(); // back to the screens as they run, from the start
#endif

private:
    AppState m_state;
    bool m_frozen = false; // a preview scene: no jobs, no timers

    BackgroundTask<Jobs::StatusResult> m_statusCheck;
    BackgroundTask<Jobs::AuthenticatorSetup> m_authenticatorSetup;
    BackgroundTask<Jobs::VerifyResult> m_codeCheck;
    BackgroundTask<bool> m_keyDetection;
    BackgroundTask<Jobs::YubiKeyResult> m_keySetup;
    BackgroundTask<Jobs::ConfirmResult> m_confirm;

    // The inside of the card, in screen coordinates
    ImVec2 m_contentMin;
    ImVec2 m_contentSize;

    // DirectX resources
    ID3D11Device* m_d3dDevice;
    ID3D11DeviceContext* m_d3dContext;
    ID3D11ShaderResourceView* m_qrCodeTexture;

    void Go(Screen screen);
    void Finish(Outcome outcome);

    // Background jobs
    void StartStatusCheck();
    void ShowAddStatus(const Jobs::StatusResult& status);
    void StartConfirm(bool withKey);
    void BackToChoose(); // or to the confirmation, when its code is used up
    void StartAuthenticator();
    void StartCodeCheck();
    void StartKeySetup();
    void LeaveAuthenticator();
    void LeaveYubiKey();

    // Screens
    void RenderBackdrop(ImVec2 viewportSize, ImVec2 cardMin, ImVec2 cardMax);
    void RenderConnectScreen();
    void RenderConfirmScreen();
    void RenderUnavailableScreen();
    void RenderChooseScreen();
    void RenderAuthenticatorScreen();
    void RenderYubiKeyScreen();
    void RenderDoneScreen();

    // The row of buttons at the bottom of the card
    bool FooterLeft(const char* label, bool quiet = false, bool enabled = true);
    bool FooterRight(const char* label, bool enabled = true);
    void FooterSignOut();

    // QR code texture
    bool LoadQRCodeTexture(const std::string& base64PngData);
    bool CreateQRCodeTexture(const unsigned char* rgba, unsigned int width, unsigned int height);
    void ReleaseQRCodeTexture();
};
