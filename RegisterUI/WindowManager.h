#pragma once
#include <windows.h>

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