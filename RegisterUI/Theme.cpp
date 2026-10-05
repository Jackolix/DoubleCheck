#include "Theme.h"
#include <windows.h>
#include <cmath>
#include <string>

namespace {

ImU32 Hex(unsigned int rgb) {
    return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 255);
}

Palette LightPalette() {
    Palette p;
    p.backdrop = Hex(0x12403C);
    p.backdropMark = Hex(0x164944);
    p.onBackdrop = Hex(0xF3F5F4);
    p.onBackdropMuted = Hex(0x8FB0A9);
    p.card = Hex(0xFFFFFF);
    p.text = Hex(0x16211F);
    p.muted = Hex(0x5B6763);
    p.line = Hex(0xDCE2DF);
    p.surface = Hex(0xE9EEEC);
    p.surfaceText = Hex(0x12403C);
    p.field = Hex(0xFFFFFF);
    p.fieldBorder = Hex(0xCFD7D3);
    p.primary = Hex(0x12403C);
    p.primaryHover = Hex(0x1B4F4A);
    p.onPrimary = Hex(0xF3F5F4);
    p.markTile = Hex(0x12403C);
    p.onMarkTile = Hex(0xF3F5F4);
    p.brass = Hex(0xD9A62E);
    p.brassSoft = Hex(0xF4E6C2);
    p.ok = Hex(0x1E7F4F);
    p.okSoft = Hex(0xDCEFE5);
    p.fail = Hex(0xC23B32);
    p.failSoft = Hex(0xF6DEDB);
    return p;
}

Palette DarkPalette() {
    Palette p;
    p.backdrop = Hex(0x0B2624);
    p.backdropMark = Hex(0x0F2F2C);
    p.onBackdrop = Hex(0xC9DCD7);
    p.onBackdropMuted = Hex(0x7A9993);
    p.card = Hex(0x151F1C);
    p.text = Hex(0xE3EBE8);
    p.muted = Hex(0x95A4A0);
    p.line = Hex(0x25332F);
    p.surface = Hex(0x1F2E2A);
    p.surfaceText = Hex(0xCFE7E1);
    p.field = Hex(0x0F1614);
    p.fieldBorder = Hex(0x2E3E3A);
    p.primary = Hex(0x8FD0C4);
    p.primaryHover = Hex(0xA6DCD2);
    p.onPrimary = Hex(0x0F1614);
    p.markTile = Hex(0x1B4F4A);
    p.onMarkTile = Hex(0xF3F5F4);
    p.brass = Hex(0xE2B54A);
    p.brassSoft = Hex(0x3A2F16);
    p.ok = Hex(0x4CB883);
    p.okSoft = Hex(0x173327);
    p.fail = Hex(0xE0675D);
    p.failSoft = Hex(0x3A1C1A);
    return p;
}

Palette g_palette = LightPalette();
bool g_dark = false;
float g_scale = 1.0f;
ImFont* g_regular = nullptr;
ImFont* g_semibold = nullptr;
ImFont* g_mono = nullptr;

// The first of these Windows fonts that is installed.
ImFont* LoadFont(const char* const* fileNames, int count) {
    char windows[MAX_PATH] = {};
    if (!GetWindowsDirectoryA(windows, MAX_PATH)) return nullptr;

    for (int i = 0; i < count; i++) {
        const std::string path = std::string(windows) + "\\Fonts\\" + fileNames[i];
        if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        if (ImFont* font = ImGui::GetIO().Fonts->AddFontFromFileTTF(path.c_str(), Theme::TextBody)) return font;
    }
    return nullptr;
}

} // namespace

namespace Theme {

void Apply(float scale, bool dark) {
    g_scale = scale;
    g_dark = dark;
    g_palette = dark ? DarkPalette() : LightPalette();

    // Segoe UI: the screen sits between the Windows sign-in and the desktop
    ImGuiIO& io = ImGui::GetIO();
    const char* const regular[] = {"segoeui.ttf", "arial.ttf"};
    const char* const semibold[] = {"seguisb.ttf", "segoeuib.ttf", "arialbd.ttf"};
    const char* const mono[] = {"CascadiaMono.ttf", "consola.ttf"};
    g_regular = LoadFont(regular, IM_ARRAYSIZE(regular));
    if (!g_regular) g_regular = io.Fonts->AddFontDefault();
    g_semibold = LoadFont(semibold, IM_ARRAYSIZE(semibold));
    if (!g_semibold) g_semibold = g_regular;
    g_mono = LoadFont(mono, IM_ARRAYSIZE(mono));
    if (!g_mono) g_mono = g_regular;
    io.FontDefault = g_regular;

    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle();
    style.WindowPadding = ImVec2(0, 0);
    style.WindowBorderSize = 0;
    style.WindowRounding = 0;
    style.ChildBorderSize = 0;
    style.FramePadding = ImVec2(12, 10);
    style.FrameRounding = 8;
    style.FrameBorderSize = 1;
    style.ItemSpacing = ImVec2(12, 10);
    style.ItemInnerSpacing = ImVec2(8, 6);
    style.CircleTessellationMaxError = 0.15f;
    style.DisabledAlpha = 0.45f;
    style.ScaleAllSizes(scale);
    style.FontSizeBase = TextBody;
    style.FontScaleDpi = scale;

    const Palette& p = g_palette;
    ImVec4* colors = style.Colors;
    const ImVec4 none(0, 0, 0, 0);
    colors[ImGuiCol_Text] = ImGui::ColorConvertU32ToFloat4(p.text);
    colors[ImGuiCol_TextDisabled] = ImGui::ColorConvertU32ToFloat4(p.muted);
    colors[ImGuiCol_WindowBg] = ImGui::ColorConvertU32ToFloat4(p.backdrop);
    colors[ImGuiCol_ChildBg] = none;
    colors[ImGuiCol_Border] = ImGui::ColorConvertU32ToFloat4(p.fieldBorder);
    colors[ImGuiCol_BorderShadow] = none;
    colors[ImGuiCol_FrameBg] = ImGui::ColorConvertU32ToFloat4(p.field);
    colors[ImGuiCol_FrameBgHovered] = ImGui::ColorConvertU32ToFloat4(p.field);
    colors[ImGuiCol_FrameBgActive] = ImGui::ColorConvertU32ToFloat4(p.field);
    colors[ImGuiCol_TextSelectedBg] = ImGui::ColorConvertU32ToFloat4((p.primary & 0x00FFFFFF) | 0x40000000);
    colors[ImGuiCol_InputTextCursor] = ImGui::ColorConvertU32ToFloat4(p.text);
    colors[ImGuiCol_NavCursor] = ImGui::ColorConvertU32ToFloat4(p.primary);
}

bool WindowsUsesDarkMode() {
    DWORD light = 1;
    DWORD size = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light == 0;
}

const Palette& Colors() { return g_palette; }
bool IsDark() { return g_dark; }
float Scale() { return g_scale; }
float Px(float units) { return std::floor(units * g_scale + 0.5f); }

ImFont* Regular() { return g_regular; }
ImFont* Semibold() { return g_semibold; }
ImFont* Mono() { return g_mono; }

} // namespace Theme
