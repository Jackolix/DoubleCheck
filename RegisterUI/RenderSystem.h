#pragma once
#include "external/imgui/imgui.h"
#include <d3d11.h>
#include <dxgi.h>
#include <windows.h>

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

    // What the window shows before and around the first frame
    void SetClearColor(const ImVec4& color);

#ifdef _DEBUG
    bool SaveFrame(const wchar_t* path);
#endif

    // Getters for D3D resources
    ID3D11Device* GetDevice() const { return m_pd3dDevice; }
    ID3D11DeviceContext* GetDeviceContext() const { return m_pd3dDeviceContext; }

private:
    ID3D11Device* m_pd3dDevice;
    ID3D11DeviceContext* m_pd3dDeviceContext;
    IDXGISwapChain* m_pSwapChain;
    ID3D11RenderTargetView* m_mainRenderTargetView;
    ImVec4 m_clearColor;
    bool m_initialized;

    bool CreateDeviceD3D(HWND hWnd);
    void CleanupDeviceD3D();
    void CreateRenderTarget();
    void CleanupRenderTarget();

    friend LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
};