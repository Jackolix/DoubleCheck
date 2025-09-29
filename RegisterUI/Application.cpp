#include "Application.h"
#include <shellapi.h>

// External functions
void launchexplorer();
void NotifyShellReady();

// Static pointer to current RenderSystem for window proc callback
RenderSystem* g_currentRenderSystem = nullptr;

void launchexplorer()
{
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

Application::Application() : m_running(false), m_shutdown(false) {
}

Application::~Application() {
    Shutdown();
}

bool Application::Initialize(HINSTANCE hInstance) {
    // Create and initialize window manager
    m_windowManager = std::make_unique<WindowManager>();
    if (!m_windowManager->Initialize(hInstance)) {
        return false;
    }

    // Create and initialize render system
    m_renderSystem = std::make_unique<RenderSystem>();
    if (!m_renderSystem->Initialize(m_windowManager->GetHandle())) {
        return false;
    }

    // Set global pointer for window proc
    g_currentRenderSystem = m_renderSystem.get();

    // Create and initialize UI manager
    m_uiManager = std::make_unique<UIManager>();
    if (!m_uiManager->Initialize()) {
        return false;
    }

    NotifyShellReady();
    m_running = true;
    return true;
}

void Application::Run() {
    while (m_running && !m_windowManager->ShouldClose()) {
        m_windowManager->ProcessMessages();

        if (m_windowManager->ShouldClose()) {
            break;
        }

        m_renderSystem->BeginFrame();

        // Update UI
        m_uiManager->Update(ImGui::GetIO().DeltaTime);

        // Check if setup is complete
        if (m_uiManager->IsSetupComplete()) {
            m_running = false;
            break;
        }

        // Render UI
        m_uiManager->Render();

        m_renderSystem->EndFrame();
        m_renderSystem->Render();
    }
}

void Application::Shutdown() {
    if (m_shutdown) {
        return; // Already shut down
    }
    m_shutdown = true;

    // Check if setup was completed before shutting down UIManager
    bool setupComplete = m_uiManager && m_uiManager->IsSetupComplete();

    if (m_uiManager) {
        m_uiManager->Shutdown();
        m_uiManager.reset();
    }

    if (m_renderSystem) {
        g_currentRenderSystem = nullptr;
        m_renderSystem->Shutdown();
        m_renderSystem.reset();
    }

    if (m_windowManager) {
        m_windowManager->Shutdown();
        m_windowManager.reset();
    }

    // Launch explorer if setup was completed
    if (setupComplete) {
        launchexplorer();
    }
}