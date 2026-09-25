#include "Application.h"
#include "ConfigService.h"
#include "NetworkService.h"
#include "FileLogger.h"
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
    // Initialize file logger
    FileLogger& logger = FileLogger::GetInstance();
    logger.Initialize();

    logger.LogInfo("Application::Initialize - Starting RegisterUI", "Application");

    // Validate configuration before showing any UI
    ConfigService& configService = ConfigService::GetInstance();
    if (!configService.ValidateConfiguration()) {
        logger.LogInfo("Configuration validation failed - required registry values not set. Exiting without UI.", "Application");
        logger.LogInfo("The credential provider should handle configuration. RegisterUI is only for 2FA setup.", "Application");
        // Launch explorer and exit immediately
        NotifyShellReady();
        launchexplorer();
        logger.Flush();
        return false;
    }

    logger.LogInfo("Configuration validation passed", "Application");

    // Get current username and domain
    char username[UNLEN + 1];
    DWORD usernameLen = UNLEN + 1;
    if (!GetUserNameA(username, &usernameLen)) {
        logger.LogError("Failed to get current username. Exiting without UI.", "Application");
        NotifyShellReady();
        launchexplorer();
        logger.Flush();
        return false;
    }

    // Get domain name (only if machine is domain-joined, otherwise empty for workgroup)
    char domainName[256] = "";
    PWSTR wideDomainName = nullptr;
    NETSETUP_JOIN_STATUS joinStatus;
    NET_API_STATUS status = NetGetJoinInformation(nullptr, &wideDomainName, &joinStatus);

    if (status == NERR_Success) {
        if (joinStatus == NetSetupDomainName && wideDomainName != nullptr) {
            // Machine is domain-joined - convert domain name to narrow string
            WideCharToMultiByte(CP_UTF8, 0, wideDomainName, -1, domainName, sizeof(domainName), nullptr, nullptr);
            logger.LogInfo("Machine is domain-joined: " + std::string(domainName), "Application");
        } else {
            // Machine is in workgroup - use empty domain
            strcpy_s(domainName, "");
            logger.LogInfo("Machine is in workgroup - using empty domain", "Application");
        }

        if (wideDomainName) {
            NetApiBufferFree(wideDomainName);
        }
    } else {
        // Failed to get join information - assume workgroup
        strcpy_s(domainName, "");
        logger.LogWarning("Failed to get join information - assuming workgroup", "Application");
    }

    logger.LogInfo("Current user: " + std::string(username) + "@" + std::string(domainName), "Application");

    // Check if user already has 2FA methods registered
    NetworkService& networkService = NetworkService::GetInstance();
    if (!networkService.Initialize()) {
        logger.LogWarning("Failed to initialize NetworkService - cannot check user status", "Application");
        // Continue to show UI anyway since we can't verify
    } else {
        UserStatusRequest statusRequest;
        statusRequest.machine_guid = configService.GetMachineGUID();
        statusRequest.username = username;
        statusRequest.domain = domainName;

        UserStatusResponse statusResponse;
        if (networkService.CheckUserStatus(statusRequest, statusResponse)) {
            if (statusResponse.success && (statusResponse.has_registered_method || !statusResponse.require_setup)) {
                // Enrolled, exempt, or no second factor required: nothing to do.
                logger.LogInfo("No enrollment needed. Exiting without UI.", "Application");
                NotifyShellReady();
                launchexplorer();
                logger.Flush();
                return false;
            } else if (statusResponse.success && !statusResponse.can_enroll) {
                // A second factor is required but may not be enrolled here. The credential
                // provider normally refuses this sign-in already; never hand out a desktop.
                logger.LogWarning("Second factor required but enrollment not allowed - signing out", "Application");
                logger.Flush();
                MessageBoxW(nullptr,
                    L"A second factor is required for this account. Contact your administrator to set one up.",
                    L"DoubleCheck", MB_OK | MB_ICONWARNING | MB_SYSTEMMODAL);
                ExitWindowsEx(EWX_LOGOFF, SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED);
                return false;
            } else if (statusResponse.success) {
                // Unknown accounts are created by the server when they enroll.
                logger.LogInfo("User needs a second factor - showing RegisterUI for setup", "Application");
            } else {
                logger.LogWarning("User status check succeeded but response invalid - showing UI anyway", "Application");
            }
        } else {
            logger.LogWarning("Failed to check user status - showing UI anyway", "Application");
        }
    }

    // Create and initialize window manager
    m_windowManager = std::make_unique<WindowManager>();
    if (!m_windowManager->Initialize(hInstance)) {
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

    if (!m_uiManager->Initialize()) {
        logger.LogError("Failed to initialize UIManager", "Application");
        return false;
    }
    logger.LogInfo("UIManager initialized successfully", "Application");

    NotifyShellReady();
    logger.LogInfo("Application initialization complete", "Application");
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

    FileLogger& logger = FileLogger::GetInstance();
    logger.LogInfo("Application::Shutdown - Starting shutdown sequence", "Application");

    // Check if setup was completed before shutting down UIManager
    bool setupComplete = m_uiManager && m_uiManager->IsSetupComplete();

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

    // Launch explorer if setup was completed
    if (setupComplete) {
        logger.LogInfo("Setup completed - launching explorer", "Application");
        launchexplorer();
    }

    logger.LogInfo("Application shutdown complete", "Application");
    logger.Flush();
}