#pragma once
#include "WindowManager.h"
#include "RenderSystem.h"
#include "UIManager.h"
#include <memory>
#include <windows.h>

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
    bool m_shutdown;
};