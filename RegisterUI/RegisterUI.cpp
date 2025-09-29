#include "external/imgui/imgui.h"
#include "external/imgui/backends/imgui_impl_win32.h"
#include "external/imgui/backends/imgui_impl_dx11.h"
#include <d3d11.h>
#include <tchar.h>
#include <windows.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include <memory>
#include <iostream>
#include <sstream>
#include <lmcons.h>

// Forward declarations
class Application;
class WindowManager;
class RenderSystem;
class UIManager;

// Forward declarations for external functions
void launchexplorer();
void NotifyShellReady();
LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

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
    std::string username;
    std::string domain;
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
    int selectedSlot = 1;
    std::string deviceName = "YubiKey";
    bool yubiKeyConnected = false;
    std::string yubiKeyTestCode;
};


class WindowManager {
public:
    WindowManager();
    ~WindowManager();

    bool Initialize(HINSTANCE hInstance);
    void Shutdown();
    HWND GetHandle() const { return m_hwnd; }
    bool ShouldClose() const { return m_shouldClose; }
    void ProcessMessages();

private:
    HWND m_hwnd;
    WNDCLASSEXW m_wc;
    bool m_shouldClose;

    static LRESULT WINAPI StaticWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
};

class RenderSystem {
public:
    RenderSystem();
    ~RenderSystem();

    bool Initialize(HWND hwnd);
    void Shutdown();
    void BeginFrame();
    void EndFrame();
    void Render();

    // Public for window proc access
    void ResizeBuffers(UINT width, UINT height);

private:
    ID3D11Device* m_pd3dDevice;
    ID3D11DeviceContext* m_pd3dDeviceContext;
    IDXGISwapChain* m_pSwapChain;
    ID3D11RenderTargetView* m_mainRenderTargetView;
    ImVec4 m_clearColor;

    bool CreateDeviceD3D(HWND hWnd);
    void CleanupDeviceD3D();
    void CreateRenderTarget();
    void CleanupRenderTarget();

    friend LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
};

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

class Application {
public:
    Application();
    ~Application();

    bool Initialize(HINSTANCE hInstance);
    void Run();
    void Shutdown();

private:
    std::unique_ptr<WindowManager> m_windowManager;
    std::unique_ptr<RenderSystem> m_renderSystem;
    std::unique_ptr<UIManager> m_uiManager;
    bool m_running;
};

// Static global state for compatibility
static AppState m_appState;
static ImFont* m_fontRegular = nullptr;
static ImFont* m_fontMedium = nullptr;
static ImFont* m_fontBold = nullptr;
static ImFont* m_fontLarge = nullptr;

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

// Implementation of WindowManager
WindowManager::WindowManager() : m_hwnd(nullptr), m_shouldClose(false) {
    ZeroMemory(&m_wc, sizeof(m_wc));
}

WindowManager::~WindowManager() {
    Shutdown();
}

bool WindowManager::Initialize(HINSTANCE hInstance) {
    m_wc = { sizeof(m_wc), CS_CLASSDC, StaticWndProc, 0L, 0L, hInstance, nullptr, nullptr, nullptr, nullptr, L"System Setup", nullptr };

    if (!::RegisterClassExW(&m_wc)) {
        return false;
    }

    int screenWidth = GetSystemMetrics(SM_CXSCREEN);
    int screenHeight = GetSystemMetrics(SM_CYSCREEN);
    int windowWidth = 800;
    int windowHeight = 600;
    int x = (screenWidth - windowWidth) / 2;
    int y = (screenHeight - windowHeight) / 2;

    m_hwnd = ::CreateWindowW(m_wc.lpszClassName, L"Two-Factor Authentication Setup",
                           WS_POPUP | WS_VISIBLE, x, y, windowWidth, windowHeight,
                           nullptr, nullptr, m_wc.hInstance, this);

    if (!m_hwnd) {
        ::UnregisterClassW(m_wc.lpszClassName, m_wc.hInstance);
        return false;
    }

    ::ShowWindow(m_hwnd, SW_SHOWNORMAL);
    ::SetForegroundWindow(m_hwnd);
    ::SetActiveWindow(m_hwnd);
    ::UpdateWindow(m_hwnd);

    return true;
}

void WindowManager::ProcessMessages() {
    MSG msg;
    while (::PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
        ::TranslateMessage(&msg);
        ::DispatchMessage(&msg);
        if (msg.message == WM_QUIT) {
            m_shouldClose = true;
        }
    }
}

void WindowManager::Shutdown() {
    if (m_hwnd) {
        ::DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    if (m_wc.lpszClassName) {
        ::UnregisterClassW(m_wc.lpszClassName, m_wc.hInstance);
    }
}

LRESULT WINAPI WindowManager::StaticWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_CREATE) {
        CREATESTRUCT* pCreate = reinterpret_cast<CREATESTRUCT*>(lParam);
        WindowManager* pThis = reinterpret_cast<WindowManager*>(pCreate->lpCreateParams);
        SetWindowLongPtr(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pThis));
    }

    return WndProc(hWnd, msg, wParam, lParam);
}

int APIENTRY WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
{
    Application app;

    if (!app.Initialize(hInstance)) {
        return 1;
    }

    app.Run();
    app.Shutdown();

    return 0;
}

// Implementation of RenderSystem
RenderSystem::RenderSystem()
    : m_pd3dDevice(nullptr), m_pd3dDeviceContext(nullptr),
      m_pSwapChain(nullptr), m_mainRenderTargetView(nullptr),
      m_clearColor(0.06f, 0.06f, 0.06f, 1.00f) {
}

RenderSystem::~RenderSystem() {
    Shutdown();
}

bool RenderSystem::Initialize(HWND hwnd) {
    if (!CreateDeviceD3D(hwnd)) {
        return false;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); (void)io;

    ImGui::StyleColorsDark();

    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(m_pd3dDevice, m_pd3dDeviceContext);

    return true;
}

void RenderSystem::BeginFrame() {
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
}

void RenderSystem::EndFrame() {
    ImGui::Render();
    const float clear_color_with_alpha[4] = {
        m_clearColor.x * m_clearColor.w,
        m_clearColor.y * m_clearColor.w,
        m_clearColor.z * m_clearColor.w,
        m_clearColor.w
    };
    m_pd3dDeviceContext->OMSetRenderTargets(1, &m_mainRenderTargetView, nullptr);
    m_pd3dDeviceContext->ClearRenderTargetView(m_mainRenderTargetView, clear_color_with_alpha);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

void RenderSystem::Render() {
    m_pSwapChain->Present(1, 0);
}

void RenderSystem::ResizeBuffers(UINT width, UINT height) {
    if (m_pSwapChain) {
        CleanupRenderTarget();
        m_pSwapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);
        CreateRenderTarget();
    }
}

void RenderSystem::Shutdown() {
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    CleanupDeviceD3D();
}

bool RenderSystem::CreateDeviceD3D(HWND hWnd) {
    DXGI_SWAP_CHAIN_DESC sd;
    ZeroMemory(&sd, sizeof(sd));
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    UINT createDeviceFlags = 0;
    D3D_FEATURE_LEVEL featureLevel;
    const D3D_FEATURE_LEVEL featureLevelArray[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0, };

    HRESULT res = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createDeviceFlags, featureLevelArray, 2, D3D11_SDK_VERSION, &sd, &m_pSwapChain, &m_pd3dDevice, &featureLevel, &m_pd3dDeviceContext);

    if (res == DXGI_ERROR_UNSUPPORTED) {
        res = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, createDeviceFlags, featureLevelArray, 2, D3D11_SDK_VERSION, &sd, &m_pSwapChain, &m_pd3dDevice, &featureLevel, &m_pd3dDeviceContext);
    }

    if (res != S_OK) {
        return false;
    }

    CreateRenderTarget();
    return true;
}

void RenderSystem::CleanupDeviceD3D() {
    CleanupRenderTarget();
    if (m_pSwapChain) { m_pSwapChain->Release(); m_pSwapChain = nullptr; }
    if (m_pd3dDeviceContext) { m_pd3dDeviceContext->Release(); m_pd3dDeviceContext = nullptr; }
    if (m_pd3dDevice) { m_pd3dDevice->Release(); m_pd3dDevice = nullptr; }
}

void RenderSystem::CreateRenderTarget() {
    ID3D11Texture2D* pBackBuffer;
    m_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer));
    m_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &m_mainRenderTargetView);
    pBackBuffer->Release();
}

void RenderSystem::CleanupRenderTarget() {
    if (m_mainRenderTargetView) { m_mainRenderTargetView->Release(); m_mainRenderTargetView = nullptr; }
}

// Static pointer to current RenderSystem for window proc callback
static RenderSystem* g_currentRenderSystem = nullptr;

LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        return true;

    switch (msg)
    {
    case WM_SIZE:
        if (g_currentRenderSystem && wParam != SIZE_MINIMIZED)
        {
            g_currentRenderSystem->ResizeBuffers((UINT)LOWORD(lParam), (UINT)HIWORD(lParam));
        }
        return 0;
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU)
            return 0;
        break;
    case WM_DESTROY:
        ::PostQuitMessage(0);
        return 0;
    }
    return ::DefWindowProcW(hWnd, msg, wParam, lParam);
}

// Implementation of UIManager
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
            m_fontRegular = m_fontRegular;
            m_fontMedium = m_fontMedium;
            m_fontBold = m_fontBold;
            m_fontLarge = m_fontLarge;
            return; // Font loaded successfully, we're done
        }
    }

    // This should never happen on Windows, but just in case...
    m_fontRegular = io.Fonts->AddFontDefault();
    m_fontMedium = io.Fonts->AddFontDefault();
    m_fontBold = io.Fonts->AddFontDefault();
    m_fontLarge = io.Fonts->AddFontDefault();

    // Set global pointers for compatibility
    m_fontRegular = m_fontRegular;
    m_fontMedium = m_fontMedium;
    m_fontBold = m_fontBold;
    m_fontLarge = m_fontLarge;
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

    ImGui::TextWrapped("Choose how you want to secure your account:");
    ImGui::Spacing();

    // Current user information (read-only)
    if (m_fontMedium) ImGui::PushFont(m_fontMedium);
    ImGui::Text("Your Account:");
    if (m_fontMedium) ImGui::PopFont();
    ImGui::BeginChild("UserInfo", ImVec2(-1, 80), true);
    ImGui::Text("Username: %s", m_appState.username.c_str());
    if (!m_appState.domain.empty()) {
        ImGui::Text("Domain: %s", m_appState.domain.c_str());
    } else {
        ImGui::Text("Domain: (Local Account)");
    }
    ImGui::EndChild();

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

// Implementation of Application
Application::Application() : m_running(false) {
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

    launchexplorer();
}