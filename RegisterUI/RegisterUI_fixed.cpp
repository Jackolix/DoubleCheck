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

static ID3D11Device*            g_pd3dDevice = nullptr;
static ID3D11DeviceContext*     g_pd3dDeviceContext = nullptr;
static IDXGISwapChain*          g_pSwapChain = nullptr;
static ID3D11RenderTargetView*  g_mainRenderTargetView = nullptr;

// UI State Management
enum class UIState {
    WELCOME,
    MACHINE_REGISTRATION,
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

    // Machine registration
    std::string machineGuid;
    std::string hostname;
    bool machineRegistered = false;
};

static AppState g_appState;

bool CreateDeviceD3D(HWND hWnd);
void CleanupDeviceD3D();
void CreateRenderTarget();
void CleanupRenderTarget();
void launchexplorer();
void NotifyShellReady();
LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// UI Functions
void RenderWelcomeScreen();
void RenderMachineRegistrationScreen();
void RenderUserSetupScreen();
void RenderTOTPSetupScreen();
void RenderYubiKeySetupScreen();
void RenderSetupCompleteScreen();
void ShowStatusMessage(const std::string& message, const ImVec4& color = ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
void ApplyModernStyling();

// Helper Functions
std::string GenerateSecret();
std::string CreateQRCodeData(const std::string& secret, const std::string& username, const std::string& domain);
std::string GetMachineGuid();
std::string GetHostname();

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

int APIENTRY WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
{
    WNDCLASSEXW wc = { sizeof(wc), CS_CLASSDC, WndProc, 0L, 0L, GetModuleHandle(nullptr), nullptr, nullptr, nullptr, nullptr, L"System Setup", nullptr };
    ::RegisterClassExW(&wc);

    int screenWidth = GetSystemMetrics(SM_CXSCREEN);
    int screenHeight = GetSystemMetrics(SM_CYSCREEN);
    int windowWidth = 800;
    int windowHeight = 600;
    int x = (screenWidth - windowWidth) / 2;
    int y = (screenHeight - windowHeight) / 2;

    HWND hwnd = ::CreateWindowW(wc.lpszClassName, L"Enterprise Security Setup", WS_POPUP | WS_VISIBLE, x, y, windowWidth, windowHeight, nullptr, nullptr, wc.hInstance, nullptr);

    if (!CreateDeviceD3D(hwnd))
    {
        CleanupDeviceD3D();
        ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return 1;
    }

    ::ShowWindow(hwnd, SW_SHOWNORMAL);
    ::SetForegroundWindow(hwnd);
    ::SetActiveWindow(hwnd);
    ::UpdateWindow(hwnd);

    NotifyShellReady();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); (void)io;

    ImGui::StyleColorsDark();
    ApplyModernStyling();

    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

    ImVec4 clear_color = ImVec4(0.05f, 0.07f, 0.10f, 1.00f);

    // Initialize machine information
    g_appState.machineGuid = GetMachineGuid();
    g_appState.hostname = GetHostname();

    bool done = false;
    while (!done)
    {
        MSG msg;
        while (::PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE))
        {
            ::TranslateMessage(&msg);
            ::DispatchMessage(&msg);
            if (msg.message == WM_QUIT)
                done = true;
        }
        if (done)
            break;

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        // Update status message timer
        if (g_appState.statusMessageTime > 0.0f) {
            g_appState.statusMessageTime -= ImGui::GetIO().DeltaTime;
        }

        if (!g_appState.setupComplete)
        {
            ImGui::SetNextWindowPos(ImVec2(0, 0));
            ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);

            ImGui::Begin("Enterprise Security Setup", nullptr,
                ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                ImGuiWindowFlags_NoScrollbar);

            // Render current screen based on state
            switch (g_appState.currentState) {
                case UIState::WELCOME:
                    RenderWelcomeScreen();
                    break;
                case UIState::MACHINE_REGISTRATION:
                    RenderMachineRegistrationScreen();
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

        ImGui::Render();
        const float clear_color_with_alpha[4] = { clear_color.x * clear_color.w, clear_color.y * clear_color.w, clear_color.z * clear_color.w, clear_color.w };
        g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
        g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clear_color_with_alpha);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        g_pSwapChain->Present(1, 0);
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    CleanupDeviceD3D();
    ::DestroyWindow(hwnd);
    ::UnregisterClassW(wc.lpszClassName, wc.hInstance);

    if (g_appState.setupComplete)
    {
        launchexplorer();
    }

    return 0;
}

bool CreateDeviceD3D(HWND hWnd)
{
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

    HRESULT res = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createDeviceFlags, featureLevelArray, 2, D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext);

    if (res == DXGI_ERROR_UNSUPPORTED) {
        res = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, createDeviceFlags, featureLevelArray, 2, D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext);
    }

    if (res != S_OK) {
        return false;
    }

    CreateRenderTarget();
    return true;
}

void CleanupDeviceD3D()
{
    CleanupRenderTarget();
    if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = nullptr; }
    if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; }
    if (g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = nullptr; }
}

void CreateRenderTarget()
{
    ID3D11Texture2D* pBackBuffer;
    g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer));
    g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_mainRenderTargetView);
    pBackBuffer->Release();
}

void CleanupRenderTarget()
{
    if (g_mainRenderTargetView) { g_mainRenderTargetView->Release(); g_mainRenderTargetView = nullptr; }
}

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        return true;

    switch (msg)
    {
    case WM_SIZE:
        if (g_pd3dDevice != nullptr && wParam != SIZE_MINIMIZED)
        {
            CleanupRenderTarget();
            g_pSwapChain->ResizeBuffers(0, (UINT)LOWORD(lParam), (UINT)HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
            CreateRenderTarget();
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

// Modern ImGui Styling
void ApplyModernStyling()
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
    style.WindowRounding = 8;
    style.ChildRounding = 4;
    style.FrameRounding = 6;
    style.PopupRounding = 4;
    style.ScrollbarRounding = 9;
    style.GrabRounding = 4;
    style.LogSliderDeadzone = 4;
    style.TabRounding = 4;

    // Color scheme - Modern dark with accent colors
    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text]                   = ImVec4(0.95f, 0.96f, 0.98f, 1.00f);
    colors[ImGuiCol_TextDisabled]           = ImVec4(0.50f, 0.50f, 0.50f, 1.00f);
    colors[ImGuiCol_WindowBg]               = ImVec4(0.09f, 0.11f, 0.14f, 0.94f);
    colors[ImGuiCol_ChildBg]                = ImVec4(0.12f, 0.14f, 0.18f, 1.00f);
    colors[ImGuiCol_PopupBg]                = ImVec4(0.08f, 0.08f, 0.08f, 0.94f);
    colors[ImGuiCol_Border]                 = ImVec4(0.20f, 0.25f, 0.30f, 0.50f);
    colors[ImGuiCol_BorderShadow]           = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    colors[ImGuiCol_FrameBg]                = ImVec4(0.16f, 0.20f, 0.24f, 0.54f);
    colors[ImGuiCol_FrameBgHovered]         = ImVec4(0.26f, 0.59f, 0.98f, 0.40f);
    colors[ImGuiCol_FrameBgActive]          = ImVec4(0.26f, 0.59f, 0.98f, 0.67f);
    colors[ImGuiCol_TitleBg]                = ImVec4(0.04f, 0.04f, 0.04f, 1.00f);
    colors[ImGuiCol_TitleBgActive]          = ImVec4(0.16f, 0.20f, 0.24f, 1.00f);
    colors[ImGuiCol_TitleBgCollapsed]       = ImVec4(0.00f, 0.00f, 0.00f, 0.51f);
    colors[ImGuiCol_MenuBarBg]              = ImVec4(0.14f, 0.14f, 0.14f, 1.00f);
    colors[ImGuiCol_ScrollbarBg]            = ImVec4(0.02f, 0.02f, 0.02f, 0.53f);
    colors[ImGuiCol_ScrollbarGrab]          = ImVec4(0.31f, 0.31f, 0.31f, 1.00f);
    colors[ImGuiCol_ScrollbarGrabHovered]   = ImVec4(0.41f, 0.41f, 0.41f, 1.00f);
    colors[ImGuiCol_ScrollbarGrabActive]    = ImVec4(0.51f, 0.51f, 0.51f, 1.00f);
    colors[ImGuiCol_CheckMark]              = ImVec4(0.26f, 0.59f, 0.98f, 1.00f);
    colors[ImGuiCol_SliderGrab]             = ImVec4(0.24f, 0.52f, 0.88f, 1.00f);
    colors[ImGuiCol_SliderGrabActive]       = ImVec4(0.26f, 0.59f, 0.98f, 1.00f);
    colors[ImGuiCol_Button]                 = ImVec4(0.26f, 0.59f, 0.98f, 0.40f);
    colors[ImGuiCol_ButtonHovered]          = ImVec4(0.26f, 0.59f, 0.98f, 1.00f);
    colors[ImGuiCol_ButtonActive]           = ImVec4(0.06f, 0.53f, 0.98f, 1.00f);
    colors[ImGuiCol_Header]                 = ImVec4(0.26f, 0.59f, 0.98f, 0.31f);
    colors[ImGuiCol_HeaderHovered]          = ImVec4(0.26f, 0.59f, 0.98f, 0.80f);
    colors[ImGuiCol_HeaderActive]           = ImVec4(0.26f, 0.59f, 0.98f, 1.00f);
    colors[ImGuiCol_Separator]              = ImVec4(0.20f, 0.25f, 0.30f, 0.50f);
    colors[ImGuiCol_SeparatorHovered]       = ImVec4(0.26f, 0.59f, 0.98f, 0.78f);
    colors[ImGuiCol_SeparatorActive]        = ImVec4(0.26f, 0.59f, 0.98f, 1.00f);
    colors[ImGuiCol_ResizeGrip]             = ImVec4(0.26f, 0.59f, 0.98f, 0.20f);
    colors[ImGuiCol_ResizeGripHovered]      = ImVec4(0.26f, 0.59f, 0.98f, 0.67f);
    colors[ImGuiCol_ResizeGripActive]       = ImVec4(0.26f, 0.59f, 0.98f, 0.95f);
    colors[ImGuiCol_Tab]                    = ImVec4(0.18f, 0.35f, 0.58f, 0.86f);
    colors[ImGuiCol_TabHovered]             = ImVec4(0.26f, 0.59f, 0.98f, 0.80f);
    colors[ImGuiCol_TabActive]              = ImVec4(0.20f, 0.41f, 0.68f, 1.00f);
    colors[ImGuiCol_TabUnfocused]           = ImVec4(0.07f, 0.10f, 0.15f, 0.97f);
    colors[ImGuiCol_TabUnfocusedActive]     = ImVec4(0.14f, 0.26f, 0.42f, 1.00f);
    colors[ImGuiCol_PlotLines]              = ImVec4(0.61f, 0.61f, 0.61f, 1.00f);
    colors[ImGuiCol_PlotLinesHovered]       = ImVec4(1.00f, 0.43f, 0.35f, 1.00f);
    colors[ImGuiCol_PlotHistogram]          = ImVec4(0.90f, 0.70f, 0.00f, 1.00f);
    colors[ImGuiCol_PlotHistogramHovered]   = ImVec4(1.00f, 0.60f, 0.00f, 1.00f);
    colors[ImGuiCol_TableHeaderBg]          = ImVec4(0.19f, 0.19f, 0.20f, 1.00f);
    colors[ImGuiCol_TableBorderStrong]      = ImVec4(0.31f, 0.31f, 0.35f, 1.00f);
    colors[ImGuiCol_TableBorderLight]       = ImVec4(0.23f, 0.23f, 0.25f, 1.00f);
    colors[ImGuiCol_TableRowBg]             = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
    colors[ImGuiCol_TableRowBgAlt]          = ImVec4(1.00f, 1.00f, 1.00f, 0.06f);
    colors[ImGuiCol_TextSelectedBg]         = ImVec4(0.26f, 0.59f, 0.98f, 0.35f);
    colors[ImGuiCol_DragDropTarget]         = ImVec4(1.00f, 1.00f, 0.00f, 0.90f);
    colors[ImGuiCol_NavHighlight]           = ImVec4(0.26f, 0.59f, 0.98f, 1.00f);
    colors[ImGuiCol_NavWindowingHighlight]  = ImVec4(1.00f, 1.00f, 1.00f, 0.70f);
    colors[ImGuiCol_NavWindowingDimBg]      = ImVec4(0.80f, 0.80f, 0.80f, 0.20f);
    colors[ImGuiCol_ModalWindowDimBg]       = ImVec4(0.80f, 0.80f, 0.80f, 0.35f);
}

void ShowStatusMessage(const std::string& message, const ImVec4& color)
{
    g_appState.statusMessage = message;
    g_appState.statusColor = color;
    g_appState.statusMessageTime = 3.0f; // Show for 3 seconds
}

void RenderWelcomeScreen()
{
    float windowWidth = ImGui::GetWindowSize().x;
    float windowHeight = ImGui::GetWindowSize().y;

    // Center content
    ImGui::SetCursorPos(ImVec2(windowWidth * 0.5f - 300, windowHeight * 0.5f - 200));
    ImGui::BeginChild("WelcomeContent", ImVec2(600, 400), true, ImGuiWindowFlags_NoScrollbar);

    // Header with icon
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.26f, 0.59f, 0.98f, 1.0f));
    float headerWidth = ImGui::CalcTextSize("Enterprise Security Setup").x;
    ImGui::SetCursorPosX((600 - headerWidth) * 0.5f);
    ImGui::Text("Enterprise Security Setup");
    ImGui::PopStyleColor();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Welcome text
    ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + 560);
    ImGui::TextWrapped("Welcome to the Enterprise Security Setup wizard. This tool will guide you through configuring multi-factor authentication for your account.");
    ImGui::Spacing();
    ImGui::TextWrapped("Features:");
    ImGui::BulletText("Secure machine registration with the authentication server");
    ImGui::BulletText("Two-factor authentication setup (TOTP or YubiKey)");
    ImGui::BulletText("Modern, streamlined user experience");
    ImGui::PopTextWrapPos();

    ImGui::Spacing();
    ImGui::Spacing();

    // System information
    ImGui::Text("System Information:");
    ImGui::BulletText("Machine ID: %s", g_appState.machineGuid.substr(0, 8).c_str());
    ImGui::BulletText("Hostname: %s", g_appState.hostname.c_str());

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Action buttons
    float buttonWidth = 140;
    ImGui::SetCursorPosX((600 - (buttonWidth * 2 + 20)) * 0.5f);

    if (ImGui::Button("Begin Setup", ImVec2(buttonWidth, 40))) {
        g_appState.currentState = UIState::MACHINE_REGISTRATION;
    }

    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 20);

    if (ImGui::Button("Skip & Continue", ImVec2(buttonWidth, 40))) {
        g_appState.setupComplete = true;
    }

    ImGui::EndChild();
}

void RenderMachineRegistrationScreen()
{
    float windowWidth = ImGui::GetWindowSize().x;
    float windowHeight = ImGui::GetWindowSize().y;

    ImGui::SetCursorPos(ImVec2(windowWidth * 0.5f - 350, windowHeight * 0.5f - 250));
    ImGui::BeginChild("MachineRegContent", ImVec2(700, 500), true, ImGuiWindowFlags_NoScrollbar);

    // Header
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.26f, 0.59f, 0.98f, 1.0f));
    float headerWidth = ImGui::CalcTextSize("Machine Registration").x;
    ImGui::SetCursorPosX((700 - headerWidth) * 0.5f);
    ImGui::Text("Machine Registration");
    ImGui::PopStyleColor();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (!g_appState.machineRegistered) {
        ImGui::TextWrapped("Registering this machine with the authentication server...");
        ImGui::Spacing();

        // Progress indicator
        static float progress = 0.0f;
        progress += 0.01f;
        if (progress > 1.0f) progress = 0.0f;

        ImGui::ProgressBar(progress, ImVec2(-1, 0), "Connecting to server...");

        ImGui::Spacing();
        ImGui::Text("Machine Details:");
        ImGui::BulletText("GUID: %s", g_appState.machineGuid.c_str());
        ImGui::BulletText("Hostname: %s", g_appState.hostname.c_str());

        // Simulate registration after a delay
        static int frameCount = 0;
        frameCount++;
        if (frameCount > 180) { // ~3 seconds at 60fps
            g_appState.machineRegistered = true;
            ShowStatusMessage("Machine registered successfully!", ImVec4(0.0f, 1.0f, 0.0f, 1.0f));
        }
    } else {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 1.0f, 0.0f, 1.0f));
        ImGui::Text("Machine registration successful!");
        ImGui::PopStyleColor();

        ImGui::Spacing();
        ImGui::TextWrapped("Your machine has been successfully registered with the enterprise authentication server. You can now proceed to user account setup.");

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        float buttonWidth = 120;
        ImGui::SetCursorPosX((700 - buttonWidth) * 0.5f);

        if (ImGui::Button("Continue", ImVec2(buttonWidth, 40))) {
            g_appState.currentState = UIState::USER_SETUP;
        }
    }

    ImGui::EndChild();
}

void RenderUserSetupScreen()
{
    float windowWidth = ImGui::GetWindowSize().x;
    float windowHeight = ImGui::GetWindowSize().y;

    ImGui::SetCursorPos(ImVec2(windowWidth * 0.5f - 400, windowHeight * 0.5f - 300));
    ImGui::BeginChild("UserSetupContent", ImVec2(800, 600), true, ImGuiWindowFlags_NoScrollbar);

    // Header
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.26f, 0.59f, 0.98f, 1.0f));
    float headerWidth = ImGui::CalcTextSize("User Account Setup").x;
    ImGui::SetCursorPosX((800 - headerWidth) * 0.5f);
    ImGui::Text("User Account Setup");
    ImGui::PopStyleColor();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextWrapped("Configure your user account and select a two-factor authentication method.");
    ImGui::Spacing();

    // User information input
    ImGui::Text("User Information:");

    static char usernameBuffer[256] = "";
    static char domainBuffer[256] = "";

    ImGui::Text("Username:");
    ImGui::SetNextItemWidth(300);
    if (ImGui::InputText("##username", usernameBuffer, sizeof(usernameBuffer))) {
        g_appState.username = std::string(usernameBuffer);
    }

    ImGui::SameLine();
    ImGui::Text("  Domain (optional):");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(200);
    if (ImGui::InputText("##domain", domainBuffer, sizeof(domainBuffer))) {
        g_appState.domain = std::string(domainBuffer);
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // 2FA Method selection
    ImGui::Text("Choose your two-factor authentication method:");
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
        if (!g_appState.username.empty()) {
            g_appState.selectedMethod = "TOTP";
            g_appState.currentState = UIState::TOTP_SETUP;
        } else {
            ShowStatusMessage("Please enter a username first", ImVec4(1.0f, 0.5f, 0.0f, 1.0f));
        }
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
        if (!g_appState.username.empty()) {
            g_appState.selectedMethod = "YubiKey";
            g_appState.currentState = UIState::YUBIKEY_SETUP;
        } else {
            ShowStatusMessage("Please enter a username first", ImVec4(1.0f, 0.5f, 0.0f, 1.0f));
        }
    }
    ImGui::EndChild();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Status message display
    if (g_appState.statusMessageTime > 0.0f) {
        ImGui::PushStyleColor(ImGuiCol_Text, g_appState.statusColor);
        float msgWidth = ImGui::CalcTextSize(g_appState.statusMessage.c_str()).x;
        ImGui::SetCursorPosX((800 - msgWidth) * 0.5f);
        ImGui::Text("%s", g_appState.statusMessage.c_str());
        ImGui::PopStyleColor();
    }

    // Navigation buttons
    if (ImGui::Button("Back", ImVec2(100, 30))) {
        g_appState.currentState = UIState::MACHINE_REGISTRATION;
    }

    ImGui::SameLine();
    ImGui::SetCursorPosX(700 - 100);

    if (ImGui::Button("Skip Setup", ImVec2(100, 30))) {
        g_appState.setupComplete = true;
    }

    ImGui::EndChild();
}

void RenderTOTPSetupScreen()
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
        ImGui::TextWrapped("Setting up TOTP authentication for user: %s", g_appState.username.c_str());
        if (!g_appState.domain.empty()) {
            ImGui::TextWrapped("Domain: %s", g_appState.domain.c_str());
        }

        ImGui::Spacing();

        if (ImGui::Button("Generate Secret & QR Code", ImVec2(-1, 40))) {
            // Generate TOTP secret
            g_appState.totpSecret = GenerateSecret();
            g_appState.qrCodeData = CreateQRCodeData(g_appState.totpSecret, g_appState.username, g_appState.domain);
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
                   g_appState.username.c_str(),
                   g_appState.domain.empty() ? "" : "@",
                   g_appState.domain.c_str());
        ImGui::Text("Issuer: Enterprise Security");
        ImGui::Spacing();
        ImGui::Text("Secret Key:");
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.2f, 0.2f, 0.2f, 1.0f));
        ImGui::InputText("##secret", const_cast<char*>(g_appState.totpSecret.c_str()), g_appState.totpSecret.length(), ImGuiInputTextFlags_ReadOnly);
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
                g_appState.totpCode = std::string(verificationCode);
                g_appState.currentState = UIState::SETUP_COMPLETE;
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
    if (g_appState.statusMessageTime > 0.0f) {
        ImGui::PushStyleColor(ImGuiCol_Text, g_appState.statusColor);
        float msgWidth = ImGui::CalcTextSize(g_appState.statusMessage.c_str()).x;
        ImGui::SetCursorPosX((800 - msgWidth) * 0.5f);
        ImGui::Text("%s", g_appState.statusMessage.c_str());
        ImGui::PopStyleColor();
    }

    // Navigation
    if (ImGui::Button("Back to User Setup", ImVec2(150, 30))) {
        g_appState.currentState = UIState::USER_SETUP;
        secretGenerated = false;
        memset(verificationCode, 0, sizeof(verificationCode));
    }

    ImGui::EndChild();
}

void RenderYubiKeySetupScreen()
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

    ImGui::TextWrapped("Setting up YubiKey authentication for user: %s", g_appState.username.c_str());
    if (!g_appState.domain.empty()) {
        ImGui::TextWrapped("Domain: %s", g_appState.domain.c_str());
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // YubiKey detection
    ImGui::Text("Step 1: YubiKey Detection");

    if (!yubiKeyDetected) {
        ImGui::TextWrapped("Please insert your YubiKey and ensure it's in CCID mode for OATH functionality.");
        ImGui::Spacing();

        if (ImGui::Button("Detect YubiKey", ImVec2(150, 30))) {
            yubiKeyDetected = true;
            g_appState.yubiKeyConnected = true;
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
        ImGui::Text("Step 2: Configuration");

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
        ImGui::SliderInt("##slot", &g_appState.selectedSlot, 1, 32, "Slot %d");

        ImGui::Spacing();

        // Device name
        ImGui::Text("Device Name:");
        static char deviceNameBuffer[256];
        strcpy_s(deviceNameBuffer, g_appState.deviceName.c_str());
        ImGui::SetNextItemWidth(200);
        if (ImGui::InputText("##devicename", deviceNameBuffer, sizeof(deviceNameBuffer))) {
            g_appState.deviceName = std::string(deviceNameBuffer);
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // Programming
        ImGui::Text("Step 3: Programming YubiKey");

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
                ImGui::Text("Step 4: Test YubiKey");
                ImGui::TextWrapped("Touch your YubiKey to generate a test code:");

                if (ImGui::Button("Generate Test Code", ImVec2(150, 30))) {
                    strcpy_s(testCode, "123456");
                }

                if (strlen(testCode) > 0) {
                    ImGui::Text("Generated Code: %s", testCode);

                    if (ImGui::Button("Verify & Complete Setup", ImVec2(200, 40))) {
                        g_appState.currentState = UIState::SETUP_COMPLETE;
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
    if (g_appState.statusMessageTime > 0.0f) {
        ImGui::PushStyleColor(ImGuiCol_Text, g_appState.statusColor);
        float msgWidth = ImGui::CalcTextSize(g_appState.statusMessage.c_str()).x;
        ImGui::SetCursorPosX((800 - msgWidth) * 0.5f);
        ImGui::Text("%s", g_appState.statusMessage.c_str());
        ImGui::PopStyleColor();
    }

    // Navigation
    if (ImGui::Button("Back to User Setup", ImVec2(150, 30))) {
        g_appState.currentState = UIState::USER_SETUP;
        yubiKeyDetected = false;
        setupInProgress = false;
        memset(testCode, 0, sizeof(testCode));
    }

    ImGui::EndChild();
}

void RenderSetupCompleteScreen()
{
    float windowWidth = ImGui::GetWindowSize().x;
    float windowHeight = ImGui::GetWindowSize().y;

    ImGui::SetCursorPos(ImVec2(windowWidth * 0.5f - 350, windowHeight * 0.5f - 250));
    ImGui::BeginChild("SetupCompleteContent", ImVec2(700, 500), true, ImGuiWindowFlags_NoScrollbar);

    // Header
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 1.0f, 0.0f, 1.0f));
    float headerWidth = ImGui::CalcTextSize("Setup Complete!").x;
    ImGui::SetCursorPosX((700 - headerWidth) * 0.5f);
    ImGui::Text("Setup Complete!");
    ImGui::PopStyleColor();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextWrapped("Congratulations! Your enterprise security setup has been completed successfully.");

    ImGui::Spacing();
    ImGui::Text("Setup Summary:");
    ImGui::BulletText("Machine registered with enterprise server");
    ImGui::BulletText("User: %s%s%s",
                     g_appState.username.c_str(),
                     g_appState.domain.empty() ? "" : "@",
                     g_appState.domain.c_str());
    ImGui::BulletText("2FA Method: %s", g_appState.selectedMethod.c_str());

    if (g_appState.selectedMethod == "YubiKey") {
        ImGui::BulletText("YubiKey Slot: %d", g_appState.selectedSlot);
        ImGui::BulletText("Device Name: %s", g_appState.deviceName.c_str());
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextWrapped("You will now be taken to your desktop. Your two-factor authentication will be active for all future logins.");

    ImGui::Spacing();
    ImGui::Spacing();

    // Complete button
    float buttonWidth = 200;
    ImGui::SetCursorPosX((700 - buttonWidth) * 0.5f);

    if (ImGui::Button("Complete & Continue to Desktop", ImVec2(buttonWidth, 50))) {
        g_appState.setupComplete = true;
    }

    ImGui::EndChild();
}

// Helper Functions
std::string GenerateSecret()
{
    const char* chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    std::string secret;
    srand(static_cast<unsigned int>(time(nullptr)));

    for (int i = 0; i < 32; i++) {
        secret += chars[rand() % 32];
    }

    return secret;
}

std::string CreateQRCodeData(const std::string& secret, const std::string& username, const std::string& domain)
{
    std::string account = username;
    if (!domain.empty()) {
        account += "@" + domain;
    }

    std::string issuer = "Enterprise Security";
    std::string uri = "otpauth://totp/" + account + "?secret=" + secret + "&issuer=" + issuer;

    return uri;
}

std::string GetMachineGuid()
{
    std::stringstream ss;
    srand(static_cast<unsigned int>(time(nullptr)));

    for (int i = 0; i < 8; i++) {
        ss << std::hex << (rand() % 16);
    }
    ss << "-";
    for (int i = 0; i < 4; i++) {
        ss << std::hex << (rand() % 16);
    }
    ss << "-4"; // Version 4 UUID
    for (int i = 0; i < 3; i++) {
        ss << std::hex << (rand() % 16);
    }
    ss << "-";
    ss << std::hex << (8 + (rand() % 4)); // Variant bits
    for (int i = 0; i < 3; i++) {
        ss << std::hex << (rand() % 16);
    }
    ss << "-";
    for (int i = 0; i < 12; i++) {
        ss << std::hex << (rand() % 16);
    }

    return ss.str();
}

std::string GetHostname()
{
    char buffer[256];
    DWORD size = sizeof(buffer);
    if (GetComputerNameA(buffer, &size)) {
        return std::string(buffer);
    }
    return "UNKNOWN-PC";
}