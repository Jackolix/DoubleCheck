#pragma once
#include <windows.h>

class WindowManager {
public:
    WindowManager();
    ~WindowManager();

    // The enrollment screens fill the primary display: they come before the
    // desktop, and there is nothing else to look at. windowed is for the
    // preview (Preview.h).
    bool Initialize(HINSTANCE hInstance, bool windowed = false, bool visible = true);
    void Shutdown();
    HWND GetHandle() const { return m_hwnd; }
    bool ShouldClose() const { return m_shouldClose; }
    void ProcessMessages();

    // Pixels per layout unit: the display's scaling, or less on a display
    // that is too small for the screens at that scaling.
    float GetScale() const;

private:
    HWND m_hwnd;
    WNDCLASSEXW m_wc;
    bool m_shouldClose;

    static LRESULT WINAPI StaticWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
};
