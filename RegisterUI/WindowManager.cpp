#include "WindowManager.h"
#include "external/imgui/backends/imgui_impl_win32.h"

// Forward declaration for WndProc
LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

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