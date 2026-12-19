#include "Application.h"
#include "BackgroundTask.h"
#include "Launch.h"
#include "Preview.h"
#include "external/imgui/backends/imgui_impl_win32.h"
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>

// Forward declarations
#include "RenderSystem.h"
extern RenderSystem* g_currentRenderSystem;

// WndProc function
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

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
    case WM_CLOSE:
        // Alt+F4 would end RegisterUI without starting the desktop, and leave
        // an empty screen. The screens have their own ways out. Adding a
        // factor from the Start menu is an ordinary window.
        if (!Preview::Enabled() && !Launch::AddMode())
            return 0;
        break;
    case WM_DESTROY:
        ::PostQuitMessage(0);
        return 0;
    }
    return ::DefWindowProcW(hWnd, msg, wParam, lParam);
}

// --sign-in and --add, see Launch.h
static void ReadLaunchArguments()
{
    int count = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!arguments)
        return;
    for (int i = 1; i < count; i++)
    {
        if (std::wstring(arguments[i]) == L"--add")
            Launch::AddModeFlag() = true;
        else if (std::wstring(arguments[i]) == L"--sign-in")
            Launch::LauncherWaitsFlag() = true;
    }
    LocalFree(arguments);
}

#ifdef _DEBUG
// --preview [--dark|--light] [--shots <directory>], see Preview.h
static void ReadPreviewArguments()
{
    int count = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!arguments)
        return;

    Preview::Settings& preview = Preview::Get();
    for (int i = 1; i < count; i++)
    {
        const std::wstring argument = arguments[i];
        if (argument == L"--preview")
            preview.enabled = true;
        else if (argument == L"--dark" || argument == L"--light")
        {
            preview.themeGiven = true;
            preview.dark = argument == L"--dark";
        }
        else if (argument == L"--scale" && i + 1 < count)
            preview.scale = static_cast<float>(_wtof(arguments[++i]));
        else if (argument == L"--size" && i + 1 < count)
            swscanf_s(arguments[++i], L"%dx%d", &preview.width, &preview.height);
        else if (argument == L"--shots" && i + 1 < count)
            preview.shotsDirectory = arguments[++i];
    }
    if (!preview.enabled)
        preview = Preview::Settings();
    LocalFree(arguments);
}
#endif

int APIENTRY WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
{
    ReadLaunchArguments();
#ifdef _DEBUG
    ReadPreviewArguments();
#endif

    // Sharp text on scaled displays, and WIC for the QR code
    ImGui_ImplWin32_EnableDpiAwareness();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    int result = 1;
    {
        Application app;
        if (app.Initialize(hInstance)) {
            app.Run();
            app.Shutdown();
            result = 0;
        }
    }

    if (Launch::DesktopFlag())
        result = Launch::kExitDesktop;
    if (Launch::SignedOutFlag())
        result = Launch::kExitSignedOut;

    // A request that is still on its way must not hold up the desktop, and
    // must not find the services it uses torn down under it (BackgroundTask.h)
    if (BackgroundWork::Active() > 0)
        ExitProcess(result);

    CoUninitialize();
    return result;
}
