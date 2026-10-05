#include "WindowManager.h"
#include "Preview.h"
#include "external/imgui/backends/imgui_impl_win32.h"

// Forward declaration for WndProc
LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

// What the largest screen needs at 100 % scaling: the card, the header above
// it and the line below it
const float kLayoutWidth = 860.0f;
const float kLayoutHeight = 700.0f;

} // namespace

WindowManager::WindowManager() : m_hwnd(nullptr), m_shouldClose(false) {
    ZeroMemory(&m_wc, sizeof(m_wc));
}

WindowManager::~WindowManager() {
    Shutdown();
}

bool WindowManager::Initialize(HINSTANCE hInstance, bool windowed, bool visible) {
    m_wc = { sizeof(m_wc), CS_CLASSDC, StaticWndProc, 0L, 0L, hInstance, nullptr, ::LoadCursor(nullptr, IDC_ARROW), nullptr, nullptr, L"DoubleCheckEnrollment", nullptr };

    if (!::RegisterClassExW(&m_wc)) {
        return false;
    }

    HMONITOR monitor = ::MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info = { sizeof(info) };
    if (!::GetMonitorInfoW(monitor, &info)) {
        ::SetRect(&info.rcMonitor, 0, 0, ::GetSystemMetrics(SM_CXSCREEN), ::GetSystemMetrics(SM_CYSCREEN));
        info.rcWork = info.rcMonitor;
    }

    DWORD style = WS_POPUP;
    RECT bounds = info.rcMonitor;
    if (windowed) {
        style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        float dpiScale = ImGui_ImplWin32_GetDpiScaleForMonitor(monitor);
        RECT client = { 0, 0, static_cast<LONG>(1180 * dpiScale), static_cast<LONG>(760 * dpiScale) };
#ifdef _DEBUG
        const Preview::Settings& preview = Preview::Get();
        if (preview.scale > 0.0f) {
            dpiScale = preview.scale;
            ::SetRect(&client, 0, 0, static_cast<LONG>(1180 * dpiScale), static_cast<LONG>(760 * dpiScale));
        }
        if (preview.width > 0 && preview.height > 0) ::SetRect(&client, 0, 0, preview.width, preview.height);
        if (!visible) style = WS_POPUP; // may be larger than the display
#endif
        ::AdjustWindowRect(&client, style, FALSE);
        const int width = client.right - client.left, height = client.bottom - client.top;
        bounds.left = info.rcWork.left + ((info.rcWork.right - info.rcWork.left) - width) / 2;
        bounds.top = info.rcWork.top + ((info.rcWork.bottom - info.rcWork.top) - height) / 2;
        bounds.right = bounds.left + width;
        bounds.bottom = bounds.top + height;
    }

    m_hwnd = ::CreateWindowW(m_wc.lpszClassName, L"DoubleCheck", style,
                           bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top,
                           nullptr, nullptr, m_wc.hInstance, this);

    if (!m_hwnd) {
        ::UnregisterClassW(m_wc.lpszClassName, m_wc.hInstance);
        return false;
    }

    if (visible) {
        ::ShowWindow(m_hwnd, SW_SHOWNORMAL);
        ::SetForegroundWindow(m_hwnd);
        ::SetActiveWindow(m_hwnd);
        ::UpdateWindow(m_hwnd);
    }

    return true;
}

float WindowManager::GetScale() const {
    RECT client = {};
    ::GetClientRect(m_hwnd, &client);
    float dpiScale = ImGui_ImplWin32_GetDpiScaleForHwnd(m_hwnd);
#ifdef _DEBUG
    if (Preview::Get().scale > 0.0f) dpiScale = Preview::Get().scale;
#endif
    const float fitX = client.right / kLayoutWidth, fitY = client.bottom / kLayoutHeight;
    float scale = dpiScale;
    if (scale > fitX) scale = fitX;
    if (scale > fitY) scale = fitY;
    return scale < 0.5f ? 0.5f : scale;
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
        m_wc.lpszClassName = nullptr;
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
