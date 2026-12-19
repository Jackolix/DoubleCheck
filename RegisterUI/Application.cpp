#include "Application.h"
#include "ConfigService.h"
#include "EnrollmentJobs.h"
#include "NetworkService.h"
#include "FileLogger.h"
#include "Launch.h"
#include "Preview.h"
#include "Theme.h"
#include <shellapi.h>
#include <lmcons.h>
#include <lm.h>

#pragma comment(lib, "netapi32.lib")

// External functions
void launchexplorer();
void NotifyShellReady();

// Static pointer to current RenderSystem for window proc callback
RenderSystem* g_currentRenderSystem = nullptr;

void launchexplorer()
{
    if (Preview::Enabled()) return;
    Launch::DesktopFlag() = true;
    if (Launch::LauncherWaits()) return; // DoubleCheckLogon.exe starts it when this process ends
    ShellExecute(NULL, NULL, L"C:\\Windows\\System32\\userinit.exe", NULL, NULL, SW_HIDE);
}

void NotifyShellReady()
{
    HANDLE hEvent;
    hEvent = OpenEvent(EVENT_MODIFY_STATE, FALSE, L"ShellDesktopSwitchEvent");
    if (hEvent != NULL) {
        SetEvent(hEvent);
        CloseHandle(hEvent);
    }
}

namespace {

// How long a sign-in waits for the server's answer without showing anything.
// Most sign-ins need no enrollment and should not see a window flash by.
const ULONGLONG kQuietCheckMs = 1500;

// A second factor is required but may not be enrolled here. The credential
// provider normally refuses this sign-in already; never hand out a desktop.
void RefuseAndSignOut() {
    FileLogger& logger = FileLogger::GetInstance();
    logger.LogWarning("Second factor required but enrollment not allowed - signing out", "Application");
    logger.Flush();
    if (Preview::Enabled()) return;
    Launch::SignedOutFlag() = true;
    MessageBoxW(nullptr,
        L"A second factor is required for this account. Contact your administrator to set one up.",
        L"DoubleCheck", MB_OK | MB_ICONWARNING | MB_SYSTEMMODAL);
    ExitWindowsEx(EWX_LOGOFF, SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED);
}

// The user signs out instead of setting up the second factor they need now.
void SignOut() {
    FileLogger::GetInstance().Flush();
    if (Preview::Enabled()) return;
    Launch::SignedOutFlag() = true;
    ExitWindowsEx(EWX_LOGOFF, SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED);
}

void ContinueToDesktop() {
    NotifyShellReady();
    launchexplorer();
    FileLogger::GetInstance().Flush();
}

// Started from the Start menu (Launch.h) and cannot go on: say why and end.
void ExplainAndClose(const wchar_t* text) {
    FileLogger::GetInstance().Flush();
    if (Preview::Enabled()) return;
    MessageBoxW(nullptr, text, L"DoubleCheck", MB_OK | MB_ICONINFORMATION);
}

} // namespace

Application::Application() : m_running(false), m_shutdown(false) {
}

Application::~Application() {
    Shutdown();
}

bool Application::Initialize(HINSTANCE hInstance) {
    // Initialize file logger
    FileLogger& logger = FileLogger::GetInstance();
    logger.Initialize();

    logger.LogInfo("Application::Initialize - Starting RegisterUI", "Application");
    const bool preview = Preview::Enabled();
    if (Launch::AddMode()) {
        return InitializeAddMode(hInstance);
    }

    // Validate configuration before showing any UI
    if (!preview && !ConfigService::GetInstance().ValidateConfiguration()) {
        logger.LogInfo("Configuration validation failed - required registry values not set. Exiting without UI.", "Application");
        logger.LogInfo("The credential provider should handle configuration. RegisterUI is only for 2FA setup.", "Application");
        ContinueToDesktop();
        return false;
    }

    // The signed-in account, resolved like the sign-in screen does (AccountIdentity.h)
    const AccountRef account = CurrentAccount();
    if (account.username.empty()) {
        logger.LogError("Failed to get current username. Exiting without UI.", "Application");
        ContinueToDesktop();
        return false;
    }
    logger.LogInfo("Current user: " + account.Display() + " (" + account.type + ")", "Application");

    // The LAPS-managed account is shared and never enrolls. It is also the way
    // in when the server cannot be reached, so do not ask the server first.
    if (!preview && account.laps_managed) {
        logger.LogInfo("LAPS-managed account - no enrollment. Exiting without UI.", "Application");
        ContinueToDesktop();
        return false;
    }

    // Ask the server what this account needs. The window only appears when
    // there is something to set up, or when the answer takes long.
    BackgroundTask<Jobs::StatusResult> check;
    check.Start([account](TaskContext&) { return Jobs::CheckStatus(account); });
    const ULONGLONG deadline = GetTickCount64() + kQuietCheckMs;
    while (check.Running() && GetTickCount64() < deadline) {
        Sleep(10);
    }

    Jobs::StatusResult status;
    const bool answered = check.TryTake(status);
    if (answered) {
        switch (Jobs::Decide(status)) {
        case Decision::Desktop:
            // Enrolled, exempt, or no second factor required: nothing to do.
            logger.LogInfo("No enrollment needed. Exiting without UI.", "Application");
            ContinueToDesktop();
            return false;
        case Decision::SignOut:
            RefuseAndSignOut();
            return false;
        case Decision::Enroll:
            logger.LogInfo("User needs a second factor - showing RegisterUI for setup", "Application");
            break;
        case Decision::Unreachable:
            logger.LogWarning("Failed to check user status - showing UI anyway", "Application");
            break;
        }
    } else {
        logger.LogInfo("The server has not answered yet - showing UI while waiting", "Application");
    }

    if (!CreateUserInterface(hInstance, account)) {
        // No screen to enroll on must not leave the user without a desktop.
        // The server's answer still counts if it says that this account may not sign in.
        logger.LogError("The enrollment screens cannot be shown - continuing without them", "Application");
        while (check.Running()) {
            Sleep(10);
        }
        if (!answered) check.TryTake(status);
        if (Jobs::Decide(status) == Decision::SignOut) {
            RefuseAndSignOut();
        } else if (Jobs::MustSetUp(status)) {
            MessageBoxW(nullptr,
                L"Your account needs a second factor before you can use this PC, and the setup can’t be shown. Contact your administrator.",
                L"DoubleCheck", MB_OK | MB_ICONWARNING | MB_SYSTEMMODAL);
            SignOut();
        } else {
            ContinueToDesktop();
        }
        return false;
    }

    if (answered) {
        m_uiManager->ShowStatus(status);
    } else {
        m_uiManager->AwaitStatus(check);
    }

    NotifyShellReady();
    logger.LogInfo("Application initialization complete", "Application");
    m_running = true;
    return true;
}

// RegisterUI --add: the user adds another second factor, in a window on the
// desktop. Nothing here starts userinit.exe or signs out.
bool Application::InitializeAddMode(HINSTANCE hInstance) {
    FileLogger& logger = FileLogger::GetInstance();
    logger.LogInfo("Started to add a second factor", "Application");
    const bool preview = Preview::Enabled();

    if (!preview && !ConfigService::GetInstance().ValidateConfiguration()) {
        logger.LogWarning("DoubleCheck is not configured on this PC", "Application");
        ExplainAndClose(L"DoubleCheck isn’t set up on this PC.");
        return false;
    }
    const AccountRef account = CurrentAccount();
    if (account.username.empty()) {
        logger.LogError("Failed to get current username", "Application");
        ExplainAndClose(L"DoubleCheck couldn’t find out which account is signed in.");
        return false;
    }
    logger.LogInfo("Current user: " + account.Display() + " (" + account.type + ")", "Application");
    if (!preview && account.laps_managed) {
        ExplainAndClose(L"This account is shared, so it has no second factor of its own.");
        return false;
    }

    BackgroundTask<Jobs::StatusResult> check;
    check.Start([account](TaskContext&) { return Jobs::CheckStatus(account); });
    if (!CreateUserInterface(hInstance, account)) {
        logger.LogError("The screens cannot be shown", "Application");
        ExplainAndClose(L"DoubleCheck couldn’t open its window.");
        return false;
    }
    m_uiManager->AwaitStatus(check);
    m_running = true;
    return true;
}

bool Application::CreateUserInterface(HINSTANCE hInstance, const AccountRef& account) {
    FileLogger& logger = FileLogger::GetInstance();
    bool windowed = Launch::AddMode(), visible = true;
    bool dark = Theme::WindowsUsesDarkMode();
#ifdef _DEBUG
    if (Preview::Enabled()) {
        windowed = true;
        visible = Preview::Get().shotsDirectory.empty();
        if (Preview::Get().themeGiven) dark = Preview::Get().dark;
    }
#endif

    // Create and initialize window manager
    m_windowManager = std::make_unique<WindowManager>();
    if (!m_windowManager->Initialize(hInstance, windowed, visible)) {
        logger.LogError("Failed to initialize WindowManager", "Application");
        return false;
    }
    logger.LogInfo("WindowManager initialized successfully", "Application");

    // Create and initialize render system
    m_renderSystem = std::make_unique<RenderSystem>();
    if (!m_renderSystem->Initialize(m_windowManager->GetHandle())) {
        logger.LogError("Failed to initialize RenderSystem", "Application");
        return false;
    }
    logger.LogInfo("RenderSystem initialized successfully", "Application");

    // Set global pointer for window proc
    g_currentRenderSystem = m_renderSystem.get();

    // Create and initialize UI manager
    m_uiManager = std::make_unique<UIManager>();

    // Pass DirectX device to UIManager for texture loading
    m_uiManager->SetD3DDevice(m_renderSystem->GetDevice(), m_renderSystem->GetDeviceContext());

    if (!m_uiManager->Initialize(account, m_windowManager->GetScale(), dark)) {
        logger.LogError("Failed to initialize UIManager", "Application");
        return false;
    }
    m_renderSystem->SetClearColor(ImGui::ColorConvertU32ToFloat4(Theme::Colors().backdrop));
    logger.LogInfo("UIManager initialized successfully", "Application");
    return true;
}

void Application::Run() {
#ifdef _DEBUG
    if (!Preview::Get().shotsDirectory.empty()) {
        SaveScenes(Preview::Get().shotsDirectory);
        return;
    }
#endif

    while (m_running && !m_windowManager->ShouldClose()) {
        m_windowManager->ProcessMessages();

        if (m_windowManager->ShouldClose()) {
            break;
        }

        RenderFrame();
        m_renderSystem->Render();

        // Enrolled, put off, or not allowed: the screens are done
        if (m_uiManager->GetOutcome() != Outcome::None) {
            m_running = false;
        }
    }
}

void Application::RenderFrame() {
    m_renderSystem->BeginFrame();
    m_uiManager->Update(ImGui::GetIO().DeltaTime);
    m_uiManager->Render();
    m_renderSystem->EndFrame();
}

#ifdef _DEBUG
// One PNG per screen and state (Preview.h).
void Application::SaveScenes(const std::wstring& directory) {
    CreateDirectoryW(directory.c_str(), nullptr);
    for (int scene = 0; scene < UIManager::SceneCount(); scene++) {
        m_uiManager->ShowScene(scene);

        // Long enough for what draws itself in to have finished
        const ULONGLONG until = GetTickCount64() + 1300;
        while (GetTickCount64() < until) {
            m_windowManager->ProcessMessages();
            RenderFrame();
            m_renderSystem->Render();
        }

        const std::string name = UIManager::SceneName(scene);
        const std::wstring path = directory + L"\\" + std::wstring(name.begin(), name.end()) +
            (Theme::IsDark() ? L"-dark.png" : L"-light.png");
        RenderFrame();
        m_renderSystem->SaveFrame(path.c_str());
        m_renderSystem->Render();
    }

    // The tour walks the screens of the sign-in
    if (!Launch::AddMode()) PlayTour(directory);
}

// Both ways through the screens as they run in the preview, by keyboard, with
// a PNG after every step. The tour ends on the desktop button of the last screen.
void Application::PlayTour(const std::wstring& directory) {
    struct Step {
        int waitMs;         // then...
        ImGuiKey key;       // ...press this key,
        const char* text;   // type this,
        const char* shot;   // and save the frame under this name
    };
    const Step steps[] = {
        // Authenticator app: a refused code, then an accepted one
        {2000, ImGuiKey_None, nullptr, "tour-01-choose"},
        {0, ImGuiKey_Tab, nullptr, "tour-02-first-option-focused"},
        {0, ImGuiKey_Enter, nullptr, "tour-03-authenticator-loading"},
        {1200, ImGuiKey_None, "0000", "tour-04-typing"},
        {0, ImGuiKey_None, "00", "tour-05-checking"},
        {1000, ImGuiKey_None, nullptr, "tour-06-refused"},
        {0, ImGuiKey_None, "123456", nullptr},
        {1500, ImGuiKey_None, nullptr, "tour-07-done"},
        {0, ImGuiKey_Enter, nullptr, nullptr},
        // YubiKey with touch
        {-1, ImGuiKey_None, nullptr, nullptr},
        {2000, ImGuiKey_Tab, nullptr, nullptr},
        {0, ImGuiKey_Tab, nullptr, "tour-08-second-option-focused"},
        {0, ImGuiKey_Enter, nullptr, "tour-09-yubikey-insert"},
        {4500, ImGuiKey_None, nullptr, "tour-10-yubikey-options"},
        {0, ImGuiKey_Tab, nullptr, nullptr},
        {0, ImGuiKey_Tab, nullptr, nullptr},
        {0, ImGuiKey_Tab, nullptr, nullptr},
        {0, ImGuiKey_Space, nullptr, "tour-11-touch-chosen"},
        {0, ImGuiKey_Tab, nullptr, nullptr},
        {0, ImGuiKey_Tab, nullptr, "tour-12-button-focused"},
        {0, ImGuiKey_Enter, nullptr, "tour-13-working"},
        {2000, ImGuiKey_None, nullptr, "tour-14-touch"},
        {5500, ImGuiKey_None, nullptr, "tour-15-done"},
        {0, ImGuiKey_Enter, nullptr, nullptr},
    };

    const auto frames = [this](int count) {
        for (int i = 0; i < count; i++) {
            m_windowManager->ProcessMessages();
            RenderFrame();
            m_renderSystem->Render();
        }
    };

    FileLogger& logger = FileLogger::GetInstance();
    ImGuiIO& io = ImGui::GetIO();
    m_uiManager->LeaveScenes();
    for (const Step& step : steps) {
        if (step.waitMs < 0) {
            logger.LogInfo(m_uiManager->GetOutcome() == Outcome::Desktop ? "Tour: first way ended on the desktop"
                                                                         : "Tour: FIRST WAY DID NOT END", "Preview");
            m_uiManager->LeaveScenes();
            continue;
        }
        const ULONGLONG until = GetTickCount64() + step.waitMs;
        while (GetTickCount64() < until) frames(1);

        if (step.key != ImGuiKey_None) {
            io.AddKeyEvent(step.key, true);
            frames(2);
            io.AddKeyEvent(step.key, false);
        }
        if (step.text) io.AddInputCharactersUTF8(step.text);
        frames(12);

        if (step.shot) {
            const std::string name = step.shot;
            const std::wstring path = directory + L"\\" + std::wstring(name.begin(), name.end()) +
                (Theme::IsDark() ? L"-dark.png" : L"-light.png");
            RenderFrame();
            m_renderSystem->SaveFrame(path.c_str());
            m_renderSystem->Render();
        }
    }
    logger.LogInfo(m_uiManager->GetOutcome() == Outcome::Desktop ? "Tour: second way ended on the desktop"
                                                                 : "Tour: SECOND WAY DID NOT END", "Preview");
}
#endif

void Application::Shutdown() {
    if (m_shutdown) {
        return; // Already shut down
    }
    m_shutdown = true;

    FileLogger& logger = FileLogger::GetInstance();
    logger.LogInfo("Application::Shutdown - Starting shutdown sequence", "Application");

    // How the screens ended decides what comes next
    const Outcome outcome = m_uiManager ? m_uiManager->GetOutcome() : Outcome::None;

    if (m_uiManager) {
        logger.LogInfo("Shutting down UIManager", "Application");
        m_uiManager->Shutdown();
        m_uiManager.reset();
    }

    if (m_renderSystem) {
        logger.LogInfo("Shutting down RenderSystem", "Application");
        g_currentRenderSystem = nullptr;
        m_renderSystem->Shutdown();
        m_renderSystem.reset();
    }

    if (m_windowManager) {
        logger.LogInfo("Shutting down WindowManager", "Application");
        m_windowManager->Shutdown();
        m_windowManager.reset();
    }

    if (Launch::AddMode()) {
        // Started on the desktop: there is nothing to start, and nobody to sign out
    } else if (outcome == Outcome::Desktop) {
        logger.LogInfo("Setup finished - launching explorer", "Application");
        launchexplorer();
    } else if (outcome == Outcome::SignOut) {
        RefuseAndSignOut();
    } else if (outcome == Outcome::Leave) {
        SignOut();
    }

    logger.LogInfo("Application shutdown complete", "Application");
    logger.Flush();
}
