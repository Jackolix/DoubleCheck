//
// CodePrompt.cpp - the window that asks for a YubiKey, for a 6-digit code in six
// boxes, for the machine's recovery code in one field, or for Microsoft's MFA.
//
// The window is transparent: only what it asks for and the text under it are
// seen, on the background of the sign-in screen. It is a layered window, and
// draws what its controls would show (Render).
//
// One invisible edit control holds the code: as in RegisterUI (UI::CodeInput),
// and a screen reader finds one field and not six.
//

#include "CodePrompt.h"
#include "ApplicationLogger.h"
#include "Dll.h"
#include "RecoveryCode.h"

#include <objidl.h>
#include <gdiplus.h>
#include <commctrl.h>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <algorithm>
#include <cmath>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "comctl32.lib")

namespace {

const wchar_t kClassName[] = L"DoubleCheckCodePrompt";
const wchar_t kTitle[] = L"Enter your code";

constexpr int kDigits = 6;
constexpr int kMaxRecovery = 32; // 20 letters and digits, and dashes or spaces between them
constexpr int kIdEdit = 100;
constexpr int kIdLink = 101; // and the next one
constexpr int kIdStatus = 102;
constexpr UINT_PTR kCaretTimer = 1;
constexpr UINT_PTR kIdleTimer = 2;
constexpr UINT_PTR kShowTimer = 3;
constexpr UINT_PTR kSpinnerTimer = 4;
constexpr UINT_PTR kAwakeTimer = 5;
constexpr UINT_PTR kMicrosoftTimer = 6;
constexpr UINT kMicrosoftMilliseconds = 1000; // between two questions to the server
constexpr UINT kIdleMilliseconds = 2 * 60 * 1000;
constexpr UINT kShowMilliseconds = 250; // LogonUI fades its progress out
constexpr UINT kMsgCheck = WM_APP + 1;  // the code is complete
constexpr UINT kMsgFinish = WM_APP + 2; // wParam: the Result
constexpr UINT kMsgKey = WM_APP + 3;    // the KeyJob has news

// Layout at 96 DPI. The boxes are together as wide as the password field of a
// tile, and begin where it begins.
constexpr int kWidth = 440, kHeight = 190, kPad = 4;
constexpr int kFieldWidth = 296, kFieldStep = 52; // from one field of a tile to the next
constexpr int kBoxWidth = 43, kBoxHeight = 44, kBoxGap = 6, kGroupGap = 14;
constexpr int kFieldHeight = 36, kFieldTextLeft = 10;
constexpr int kStatusTop = 58, kLinkWidth = 200, kLinkHeight = 30, kLinks = 3;
constexpr int kTallHeight = kHeight + kLinkHeight; // with a third link
constexpr int kQrSize = 195, kQrStatusTop = kPad + kQrSize + 10; // a QR code instead of the boxes

struct Colors {
    Gdiplus::ARGB fill, border, line, accent, fail, text;
};

// The colors of the password field on the sign-in screen, which is dark
// whatever theme the user has. With a high contrast theme, its colors.
Colors CurrentColors()
{
    HIGHCONTRASTW contrast = { sizeof(contrast) };
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) && (contrast.dwFlags & HCF_HIGHCONTRASTON))
    {
        const auto color = [](int index)
        {
            const COLORREF c = GetSysColor(index);
            return Gdiplus::Color::MakeARGB(255, GetRValue(c), GetGValue(c), GetBValue(c));
        };
        const Gdiplus::ARGB text = color(COLOR_WINDOWTEXT);
        return { color(COLOR_WINDOW), text, text, color(COLOR_HIGHLIGHT), text, text };
    }
    return { 0xB31E1E1E, 0x14FFFFFF, 0x8BFFFFFF, 0xFF0078D4, 0xFFFF99A4, 0xFFFFFFFF };
}

// Microsoft: waiting for the phone. MicrosoftCode: the boxes, for its code.
enum class Mode { Key, Code, Recovery, Microsoft, MicrosoftCode };

// Whether the window waits for something else than the keyboard
bool Waits(Mode mode) { return mode == Mode::Key || mode == Mode::Microsoft; }

// What the window says about the YubiKey
enum class Phase {
    Reading, // also while its code is checked
    Insert,
    Touch,
    Done,    // KeyJob only: read, with or without a code
    Failed   // Prompt only: the status says why
};

// One try to read the YubiKey, shared by the window and the thread that reads
struct KeyJob {
    SRWLOCK lock = SRWLOCK_INIT;
    HWND window = nullptr; // nullptr: nobody waits for the result any more
    Phase phase = Phase::Reading;
    std::wstring code;
    CodePrompt::KeyReader reader;

    // False if nobody waits any more
    bool Report(Phase now, const std::wstring& result = std::wstring())
    {
        AcquireSRWLockExclusive(&lock);
        const bool wanted = window != nullptr;
        if (wanted && (now != phase || now == Phase::Done))
        {
            phase = now;
            code = result;
            PostMessageW(window, kMsgKey, 0, 0);
        }
        ReleaseSRWLockExclusive(&lock);
        return wanted;
    }

    void Abandon()
    {
        AcquireSRWLockExclusive(&lock);
        window = nullptr;
        ReleaseSRWLockExclusive(&lock);
    }
};

enum class Action { None, UseCode, UseRecovery, UseKey, UseMicrosoft, TryAgain };

struct Link {
    HWND window = nullptr;
    Action action = Action::None;
    bool hovered = false;
};

struct Prompt {
    HWND window = nullptr;
    HWND parent = nullptr; // LogonUI's
    int field = 0;         // of the tile: the window begins where this one does
    HWND edit = nullptr;
    HWND status = nullptr;
    HWND name = nullptr;   // of the edit control, for screen readers
    Colors colors = {};
    Mode mode = Mode::Code;
    Phase phase = Phase::Reading;
    std::shared_ptr<KeyJob> job; // the reading that runs, if any
    bool microsoftStarted = false; // the server was asked to start
    bool microsoftFailed = false;  // the status says why
    std::wstring qr; // Mode::Microsoft: what to scan with the phone, if anything
    Link links[kLinks];
    int linkTop = 0; // at 96 DPI
    int linkCount = 0;
    UINT dpi = 96;
    bool caretOn = true;
    bool checking = false;
    bool accepted = false; // by a check or the server (MicrosoftNews), and nothing else
    bool failed = false;
    const void* owner = nullptr;
    CodePrompt::Request request;
    CodePrompt::Finished finished;
    ULONG_PTR gdiplus = 0;

    ~Prompt()
    {
        if (job)
        {
            job->Abandon();
        }
        if (gdiplus)
        {
            Gdiplus::GdiplusShutdown(gdiplus);
        }
    }

    // Under the boxes, the field or the symbol while there is nothing else to say
    const wchar_t* Hint() const
    {
        switch (mode)
        {
        case Mode::Key:
            return phase == Phase::Insert ? L"Insert your YubiKey"
                 : phase == Phase::Touch  ? L"Touch your YubiKey when it blinks"
                                          : L"Signing in with your YubiKey...";
        case Mode::Recovery:
            return L"Enter the recovery code from your administrator";
        case Mode::Microsoft:
            return ShowsQr() ? L"Scan this with your phone and sign in with Microsoft"
                             : L"Approve the sign-in in Microsoft Authenticator on your phone";
        case Mode::MicrosoftCode:
            return L"Enter the code from Microsoft Authenticator or your text message";
        default:
            return L"Enter the code from your authenticator app";
        }
    }
    bool HasMicrosoft() const { return static_cast<bool>(request.microsoft.start); }
    bool ShowsQr() const { return mode == Mode::Microsoft && !qr.empty(); }
    int StatusTop() const { return ShowsQr() ? kQrStatusTop : kStatusTop; }
    // With a QR code no higher than needed: small screens have little room
    int Height() const { return ShowsQr() ? linkTop + linkCount * kLinkHeight : HasMicrosoft() ? kTallHeight : kHeight; }
    int MaxLength() const { return mode == Mode::Recovery ? kMaxRecovery : kDigits; }

    int Px(int value) const { return MulDiv(value, static_cast<int>(dpi), 96); }

    // Posted, because the window must not go while a message of a control is handled
    void Finish(CodePrompt::Result result) const { PostMessageW(window, kMsgFinish, static_cast<WPARAM>(result), 0); }
};

// The open window. It deletes this when it is destroyed.
Prompt* g_prompt = nullptr;

bool IsTurnedOff()
{
    DWORD value = 1, size = sizeof(value);
    return RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\DoubleCheck\\2FA", L"CodeWindow",
                        RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS && value == 0;
}

// If this window crashes LogonUI, Windows starts LogonUI anew, and the window
// would crash it again: nobody could sign in. So each process notes here that
// it shows the window, until it has closed it: the value's name is the process
// ID, its data when the process started. A note that a dead process left makes
// the next one use the code field. The key is gone after a restart of Windows.
const wchar_t kOpenKey[] = L"SOFTWARE\\DoubleCheck\\2FA\\CodeWindowOpen";

// When the process started (FILETIME); 0 if there is no such process any more
ULONGLONG ProcessStart(DWORD id)
{
    ULONGLONG start = 0;
    if (const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id))
    {
        FILETIME created, exited, kernel, user;
        DWORD code = 0;
        if (GetProcessTimes(process, &created, &exited, &kernel, &user) && GetExitCodeProcess(process, &code) && code == STILL_ACTIVE)
        {
            start = (static_cast<ULONGLONG>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
        }
        CloseHandle(process);
    }
    return start;
}

void NoteOpen(bool open)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, kOpenKey, 0, nullptr, REG_OPTION_VOLATILE, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
    {
        return;
    }
    const std::wstring name = std::to_wstring(GetCurrentProcessId());
    if (open)
    {
        const ULONGLONG start = ProcessStart(GetCurrentProcessId());
        RegSetValueExW(key, name.c_str(), 0, REG_QWORD, reinterpret_cast<const BYTE*>(&start), sizeof(start));
    }
    else
    {
        RegDeleteValueW(key, name.c_str());
    }
    RegCloseKey(key);
}

// Whether a process ended while it showed the window. Deletes its note.
bool TakeCrash()
{
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kOpenKey, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &key) != ERROR_SUCCESS)
    {
        return false;
    }
    std::vector<std::wstring> dead;
    wchar_t name[32];
    for (DWORD i = 0;; i++)
    {
        ULONGLONG start = 0;
        DWORD length = ARRAYSIZE(name), size = sizeof(start);
        const LSTATUS result = RegEnumValueW(key, i, name, &length, nullptr, nullptr, reinterpret_cast<BYTE*>(&start), &size);
        if (result == ERROR_NO_MORE_ITEMS || (result != ERROR_SUCCESS && result != ERROR_MORE_DATA) || i >= 100)
        {
            break;
        }
        if (result != ERROR_SUCCESS || start == 0 || ProcessStart(wcstoul(name, nullptr, 10)) != start)
        {
            dead.push_back(name);
        }
    }
    for (const std::wstring& value : dead)
    {
        RegDeleteValueW(key, value.c_str());
    }
    RegCloseKey(key);
    if (!dead.empty())
    {
        ApplicationLogger::GetInstance().LogWarning(L"The sign-in screen ended while the code window was open - using the code field this time", L"CodePrompt");
    }
    return !dead.empty();
}

// Where something is in the window, from its place at 96 DPI
Gdiplus::RectF Area(const Prompt& p, int x, int y, int width, int height)
{
    return Gdiplus::RectF(static_cast<float>(p.Px(x)), static_cast<float>(p.Px(y)),
                          static_cast<float>(p.Px(x + width) - p.Px(x)), static_cast<float>(p.Px(y + height) - p.Px(y)));
}

void RoundedPath(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& r, float radius)
{
    const float d = 2 * radius;
    path.AddArc(r.X, r.Y, d, d, 180, 90);
    path.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
    path.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
    path.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
    path.CloseFigure();
}

void DrawLine(Gdiplus::Graphics& g, const wchar_t* text, int length, float size, int style, Gdiplus::ARGB color,
              const Gdiplus::RectF& area, Gdiplus::StringAlignment vertical, const wchar_t* face = L"Segoe UI")
{
    const Gdiplus::FontFamily family(face);
    const Gdiplus::Font font(&family, size, style, Gdiplus::UnitPixel);
    const Gdiplus::SolidBrush brush((Gdiplus::Color(color)));
    Gdiplus::StringFormat format;
    format.SetAlignment(Gdiplus::StringAlignmentCenter);
    format.SetLineAlignment(vertical);
    g.DrawString(text, length, &font, area, &format, &brush);
}

// A pane like the password field of Windows 11: dark, with a faint border and a
// line at the bottom, in the accent color where one types.
void DrawPane(Gdiplus::Graphics& g, const Prompt& p, const Gdiplus::RectF& box, bool current)
{
    const float edge = static_cast<float>(p.Px(2)), radius = static_cast<float>(p.Px(4));
    const Gdiplus::RectF inside(box.X + edge, box.Y + edge, box.Width - 2 * edge, box.Height - 2 * edge);
    Gdiplus::GraphicsPath outer, inner, ring;
    RoundedPath(outer, box, radius);
    RoundedPath(inner, inside, radius / 2);
    ring.AddPath(&outer, FALSE); // with the inner path, the fill mode leaves the border
    ring.AddPath(&inner, FALSE);

    const Gdiplus::SolidBrush fill((Gdiplus::Color(p.colors.fill)));
    const Gdiplus::SolidBrush border((Gdiplus::Color(p.failed ? p.colors.fail : p.colors.border)));
    g.FillPath(&fill, &inner);
    g.FillPath(&border, &ring);

    if (!p.failed || current)
    {
        // The bottom edge of the outer shape, which rounds its ends
        const Gdiplus::RectF bottom(box.X, box.GetBottom() - edge, box.Width, edge);
        const Gdiplus::SolidBrush line((Gdiplus::Color(current ? p.colors.accent : p.colors.line)));
        g.SetClip(bottom);
        g.FillPath(&line, &outer);
        g.ResetClip();
    }
}

void DrawCaret(Gdiplus::Graphics& g, const Prompt& p, const Gdiplus::RectF& box, float x)
{
    const Gdiplus::SolidBrush caret((Gdiplus::Color(p.colors.text)));
    const float height = static_cast<float>(p.Px(20)), width = static_cast<float>(p.Px(1));
    g.SetSmoothingMode(Gdiplus::SmoothingModeNone);
    g.FillRectangle(&caret, static_cast<float>(static_cast<int>(x)), box.Y + (box.Height - height) / 2, width, height);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
}

void DrawBox(Gdiplus::Graphics& g, const Prompt& p, int index, int length, const wchar_t* code)
{
    const int x = (kWidth - kFieldWidth) / 2 + index * (kBoxWidth + kBoxGap) + (index >= kDigits / 2 ? kGroupGap - kBoxGap : 0);
    const Gdiplus::RectF box = Area(p, x, kPad, kBoxWidth, kBoxHeight);
    const bool current = !p.checking && GetFocus() == p.edit && index == length;
    DrawPane(g, p, box, current);

    if (index < length)
    {
        DrawLine(g, code + index, 1, static_cast<float>(p.Px(20)), Gdiplus::FontStyleRegular, p.colors.text, box, Gdiplus::StringAlignmentCenter);
    }
    else if (current && p.caretOn)
    {
        DrawCaret(g, p, box, box.X + box.Width / 2);
    }
}

// The field for the recovery code: the size and the text of the password field
void DrawRecoveryField(Gdiplus::Graphics& g, const Prompt& p, const wchar_t* code, int length)
{
    const Gdiplus::RectF box = Area(p, (kWidth - kFieldWidth) / 2, kPad, kFieldWidth, kFieldHeight);
    const bool current = !p.checking && GetFocus() == p.edit;
    DrawPane(g, p, box, current);

    const Gdiplus::FontFamily family(L"Segoe UI");
    const Gdiplus::Font font(&family, static_cast<float>(p.Px(14)), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    // Not StringFormat::GenericTypographic(): GDI+ keeps that object for good,
    // and it is dead once GDI+ was shut down (~Prompt)
    Gdiplus::StringFormat format(Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
    format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    const float margin = static_cast<float>(p.Px(kFieldTextLeft));
    const float lead = font.GetSize() / 6; // GDI+ begins the text this much after the edge
    Gdiplus::RectF text(box.X + margin - lead, box.Y, box.Width - 2 * margin + lead, box.Height);

    DWORD caret = 0;
    SendMessageW(p.edit, EM_GETSEL, 0, reinterpret_cast<LPARAM>(&caret));
    float caretX = lead;
    if (length > 0 && caret > 0)
    {
        const Gdiplus::CharacterRange before(0, (std::min)(static_cast<int>(caret), length));
        format.SetMeasurableCharacterRanges(1, &before);
        Gdiplus::Region region;
        Gdiplus::RectF bounds;
        if (g.MeasureCharacterRanges(code, length, &font, Gdiplus::RectF(0, 0, 10000, box.Height), &format, 1, &region) == Gdiplus::Ok &&
            region.GetBounds(&bounds, &g) == Gdiplus::Ok)
        {
            caretX = bounds.GetRight();
        }
    }

    // A long text moves to the left, so that the caret stays in the field
    const float hidden = (std::max)(0.0f, caretX - text.Width);
    g.SetClip(text);
    text.X -= hidden;
    text.Width += hidden + box.Width;
    const Gdiplus::SolidBrush brush((Gdiplus::Color(p.colors.text)));
    g.DrawString(length > 0 ? code : L"Recovery code", -1, &font, text, &format, &brush);
    g.ResetClip();

    if (current && p.caretOn)
    {
        DrawCaret(g, p, box, text.X + caretX);
    }
}

// The ring of dots that LogonUI shows while it works
void DrawSpinner(Gdiplus::Graphics& g, const Prompt& p, const Gdiplus::RectF& area)
{
    constexpr double kTurn = 2 * 3.14159265358979, kPeriod = 1800;
    const Gdiplus::SolidBrush brush((Gdiplus::Color(p.colors.text)));
    const double radius = p.Px(14), size = p.Px(4);
    const double now = static_cast<double>(GetTickCount64() % static_cast<ULONGLONG>(kPeriod)) / kPeriod;
    for (int i = 0; i < 5; i++)
    {
        // The dots fall apart on the way down and catch up at the top
        double t = now - i * 0.06;
        t -= floor(t);
        const double angle = kTurn * (t - 0.35 * sin(kTurn * t) / kTurn);
        g.FillEllipse(&brush, static_cast<float>(area.X + area.Width / 2 + radius * sin(angle) - size / 2),
                      static_cast<float>(area.Y + area.Height / 2 - radius * cos(angle) - size / 2),
                      static_cast<float>(size), static_cast<float>(size));
    }
}

// The QR code, dark on white whatever the colors are: many phones read no other
void DrawQr(Gdiplus::Graphics& g, const Prompt& p)
{
    const int count = static_cast<int>(std::lround(std::sqrt(static_cast<double>(p.qr.size()))));
    const int size = p.Px(kQrSize), left = (p.Px(kWidth) - size) / 2, top = p.Px(kPad);
    const int square = size / (count + 6); // whole pixels, and three squares of white around
    if (square < 1 || static_cast<size_t>(count) * count != p.qr.size())
    {
        return; // not a QR code
    }
    const Gdiplus::SolidBrush white(Gdiplus::Color(255, 255, 255, 255)), black(Gdiplus::Color(255, 0, 0, 0));
    Gdiplus::GraphicsPath pane;
    RoundedPath(pane, Gdiplus::RectF(static_cast<float>(left), static_cast<float>(top), static_cast<float>(size), static_cast<float>(size)),
                static_cast<float>(p.Px(4)));
    g.FillPath(&white, &pane);

    const int margin = (size - count * square) / 2;
    g.SetSmoothingMode(Gdiplus::SmoothingModeNone);
    for (int i = 0; i < count * count; i++)
    {
        if (p.qr[i] == L'1')
        {
            g.FillRectangle(&black, left + margin + i % count * square, top + margin + i / count * square, square, square);
        }
    }
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
}

// The symbol for what to do with the YubiKey or the phone, from the symbols of Windows
void DrawWaitStep(Gdiplus::Graphics& g, const Prompt& p)
{
    if (p.ShowsQr())
    {
        DrawQr(g, p);
        return;
    }
    const Gdiplus::RectF area = Area(p, 0, kPad, kWidth, kBoxHeight);
    if (p.mode == Mode::Microsoft ? !p.microsoftFailed : p.phase == Phase::Reading)
    {
        DrawSpinner(g, p, area);
        return;
    }
    const wchar_t* face = L"Segoe Fluent Icons"; // Windows 11
    if (!Gdiplus::FontFamily(face).IsAvailable())
    {
        face = L"Segoe MDL2 Assets"; // Windows 10
    }
    if (Gdiplus::FontFamily(face).IsAvailable())
    {
        const wchar_t* symbol = p.mode == Mode::Microsoft ? L"\xE8EA" // a phone
                              : p.phase == Phase::Touch   ? L"\xE815" // a finger that taps
                                                          : L"\xE88E"; // a USB stick
        DrawLine(g, symbol, 1, static_cast<float>(p.Px(32)),
                 Gdiplus::FontStyleRegular, p.colors.text, area, Gdiplus::StringAlignmentCenter, face);
    }
}

void DrawAll(Gdiplus::Graphics& g, const Prompt& p)
{
    g.Clear(Gdiplus::Color(0, 0, 0, 0));
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit); // ClearType needs an opaque background

    wchar_t code[kMaxRecovery + 1] = {};
    const int length = GetWindowTextW(p.edit, code, ARRAYSIZE(code));
    if (Waits(p.mode))
    {
        DrawWaitStep(g, p);
    }
    else if (p.mode == Mode::Recovery)
    {
        DrawRecoveryField(g, p, code, length);
    }
    else
    {
        for (int i = 0; i < kDigits; i++)
        {
            DrawBox(g, p, i, length, code);
        }
    }
    SecureZeroMemory(code, sizeof(code));

    const float size = static_cast<float>(p.Px(14));
    wchar_t status[256] = {};
    GetWindowTextW(p.status, status, ARRAYSIZE(status));
    DrawLine(g, status, -1, size, Gdiplus::FontStyleRegular, p.failed ? p.colors.fail : p.colors.text,
             Area(p, 0, p.StatusTop(), kWidth, p.linkTop - p.StatusTop()), Gdiplus::StringAlignmentNear);

    for (int i = 0; i < kLinks; i++)
    {
        const Link& link = p.links[i];
        if (link.action == Action::None)
        {
            continue;
        }
        const Gdiplus::RectF area = Area(p, (kWidth - kLinkWidth) / 2, p.linkTop + i * kLinkHeight, kLinkWidth, kLinkHeight);
        const Gdiplus::SolidBrush touchable(Gdiplus::Color(1, 0, 0, 0)); // the mouse goes through where nothing is drawn
        g.FillRectangle(&touchable, area);
        if (GetFocus() == link.window)
        {
            Gdiplus::GraphicsPath path;
            const float width = static_cast<float>(p.Px(2));
            RoundedPath(path, Gdiplus::RectF(area.X + width / 2, area.Y + width / 2, area.Width - width, area.Height - width), static_cast<float>(p.Px(4)));
            const Gdiplus::Pen pen(Gdiplus::Color(p.colors.text), width);
            g.DrawPath(&pen, &path);
        }
        wchar_t text[64] = {};
        GetWindowTextW(link.window, text, ARRAYSIZE(text));
        DrawLine(g, text, -1, size, link.hovered ? Gdiplus::FontStyleUnderline : Gdiplus::FontStyleRegular, p.colors.text, area, Gdiplus::StringAlignmentCenter);
    }
}

// Draws the window anew. False if that did not work.
bool Render(const Prompt& p)
{
    if (!p.window)
    {
        return false;
    }
    SIZE size = { p.Px(kWidth), p.Px(p.Height()) };
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = size.cx;
    info.bmiHeader.biHeight = -size.cy; // top row first
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    const HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    const HDC dc = CreateCompatibleDC(nullptr);
    bool drawn = false;
    if (bitmap && dc)
    {
        {
            Gdiplus::Bitmap surface(size.cx, size.cy, size.cx * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits));
            Gdiplus::Graphics g(&surface);
            DrawAll(g, p);
            drawn = g.GetLastStatus() == Gdiplus::Ok;
        }
        const HGDIOBJ old = SelectObject(dc, bitmap);
        POINT origin = {};
        BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        drawn = UpdateLayeredWindow(p.window, nullptr, nullptr, &size, dc, &origin, 0, &blend, ULW_ALPHA) && drawn;
        SelectObject(dc, old);
        SecureZeroMemory(bits, static_cast<size_t>(size.cx) * size.cy * 4); // the code was in it
    }
    if (dc)
    {
        DeleteDC(dc);
    }
    if (bitmap)
    {
        DeleteObject(bitmap);
    }
    return drawn;
}

const wchar_t* LinkText(Action action)
{
    switch (action)
    {
    case Action::UseCode:
        return L"Use a code instead";
    case Action::UseRecovery:
        return L"Use a recovery code";
    case Action::UseKey:
        return L"Use your YubiKey";
    case Action::UseMicrosoft:
        return L"Sign in with Microsoft";
    case Action::TryAgain:
        return L"Try again";
    default:
        return L"";
    }
}

// Puts the links under the status, which can take several lines
void PlaceLinks(Prompt& p, const std::wstring& status)
{
    int lines = 1;
    if (const HDC screen = GetDC(nullptr))
    {
        Gdiplus::Graphics g(screen);
        const Gdiplus::FontFamily family(L"Segoe UI");
        const Gdiplus::Font font(&family, static_cast<float>(p.Px(14)), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        const Gdiplus::StringFormat format;
        Gdiplus::RectF bounds;
        int characters = 0;
        g.MeasureString(status.c_str(), -1, &font, Gdiplus::RectF(0, 0, static_cast<float>(p.Px(kWidth)), 1000), &format, &bounds, &characters, &lines);
        ReleaseDC(nullptr, screen);
    }
    lines = (std::max)(1, (std::min)(lines, 3));
    p.linkTop = p.StatusTop() + lines * 19 + 7;

    Action actions[kLinks] = {};
    int count = 0;
    const auto offer = [&](bool available, Action action)
    {
        if (available && count < kLinks)
        {
            actions[count++] = action;
        }
    };
    const bool hasKey = static_cast<bool>(p.request.key), hasCode = static_cast<bool>(p.request.checkCode);
    if (p.checking)
    {
        // Nothing to choose
    }
    else if (p.mode == Mode::Key)
    {
        offer(p.phase == Phase::Failed, Action::TryAgain);
        offer(hasCode, Action::UseCode);
        offer(p.HasMicrosoft(), Action::UseMicrosoft);
    }
    else if (p.mode == Mode::Microsoft || p.mode == Mode::MicrosoftCode)
    {
        offer(p.mode == Mode::MicrosoftCode || p.microsoftFailed, Action::TryAgain);
        offer(hasKey, Action::UseKey);
        offer(hasCode && !hasKey, Action::UseCode);
        offer(true, Action::UseRecovery);
    }
    else
    {
        offer(p.mode == Mode::Code, Action::UseRecovery);
        offer(p.mode == Mode::Recovery && hasCode, Action::UseCode);
        offer(hasKey, Action::UseKey);
        offer(p.HasMicrosoft(), Action::UseMicrosoft);
    }

    p.linkCount = count;
    for (int i = 0; i < kLinks; i++)
    {
        Link& link = p.links[i];
        if (actions[i] != link.action)
        {
            link.action = actions[i];
            link.hovered = false;
            // After the recovery code there is no "instead": the code is the usual way
            SetWindowTextW(link.window, p.mode == Mode::Recovery && link.action == Action::UseCode ? L"Use your authenticator app" : LinkText(link.action));
            if (link.action == Action::None && GetFocus() == link.window)
            {
                SetFocus(p.edit);
            }
            ShowWindow(link.window, link.action == Action::None ? SW_HIDE : SW_SHOWNA);
        }
        SetWindowPos(link.window, nullptr, p.Px((kWidth - kLinkWidth) / 2), p.Px(p.linkTop + i * kLinkHeight), 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void FollowScreen(Prompt& p);

void SetStatus(Prompt& p, const std::wstring& text, bool failed)
{
    p.failed = failed;
    SetWindowTextW(p.status, text.c_str());
    PlaceLinks(p, text);
    FollowScreen(p); // a QR code makes the window higher
    Render(p);
    if (failed || Waits(p.mode))
    {
        NotifyWinEvent(EVENT_SYSTEM_ALERT, p.status, OBJID_CLIENT, CHILDID_SELF); // a screen reader says it
    }
}

// The thread that waits for the YubiKey and reads it. A key that waits for a
// touch holds it up for a while, even after the window is gone.
DWORD WINAPI KeyThread(LPVOID parameter)
{
    {
        const std::unique_ptr<std::shared_ptr<KeyJob>> owned(static_cast<std::shared_ptr<KeyJob>*>(parameter));
        KeyJob& job = **owned;
        std::wstring code;
        try
        {
            while (!job.reader.isConnected())
            {
                if (!job.Report(Phase::Insert))
                {
                    break;
                }
                Sleep(250);
            }

            const Phase phase = job.reader.touch ? Phase::Touch : Phase::Reading;
            job.Report(phase);

            // One reading at a time: the last one may still wait for a touch
            static SRWLOCK reading = SRWLOCK_INIT;
            AcquireSRWLockExclusive(&reading);
            try
            {
                if (job.Report(phase))
                {
                    code = job.reader.read();
                }
            }
            catch (...)
            {
                ApplicationLogger::GetInstance().LogError(L"Exception while reading the YubiKey", L"CodePrompt");
            }
            ReleaseSRWLockExclusive(&reading);
        }
        catch (...)
        {
            ApplicationLogger::GetInstance().LogError(L"Exception while waiting for the YubiKey", L"CodePrompt");
        }
        job.Report(Phase::Done, code);
        if (!code.empty())
        {
            SecureZeroMemory(&code[0], code.size() * sizeof(wchar_t));
        }
    }
    FreeLibraryAndExitThread(g_hinst, 0); // see StartReading
}

void SetPhase(Prompt& p, Phase phase)
{
    p.phase = phase;
    if (p.mode != Mode::Key)
    {
        return;
    }
    if (phase == Phase::Reading)
    {
        SetTimer(p.window, kSpinnerTimer, 33, nullptr);
    }
    else
    {
        KillTimer(p.window, kSpinnerTimer);
    }
    SetWindowTextW(p.name, p.Hint());
    SetStatus(p, p.Hint(), false);
}

void KeyFailed(Prompt& p, const std::wstring& reason)
{
    p.phase = Phase::Failed;
    if (p.mode == Mode::Key)
    {
        KillTimer(p.window, kSpinnerTimer);
        SetTimer(p.window, kIdleTimer, kIdleMilliseconds, nullptr);
        SetStatus(p, reason, true);
    }
}

// Waits for the YubiKey and reads it, unless that is under way
void StartReading(Prompt& p)
{
    if (p.job)
    {
        SetPhase(p, p.phase);
        return;
    }

    auto job = std::make_shared<KeyJob>();
    job->window = p.window;
    job->reader = p.request.key();
    SetPhase(p, Phase::Reading);

    // The thread keeps this DLL loaded: LogonUI may be done with it earlier
    HMODULE self = nullptr;
    auto owned = std::make_unique<std::shared_ptr<KeyJob>>(job);
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&KeyThread), &self))
    {
        if (const HANDLE thread = CreateThread(nullptr, 0, KeyThread, owned.get(), 0, nullptr))
        {
            owned.release(); // the thread's now
            CloseHandle(thread);
            p.job = std::move(job);
            return;
        }
        FreeLibrary(self);
    }
    KeyFailed(p, L"The YubiKey could not be read.");
}

// Asks Microsoft anew. The first request goes out from the timer: this can run
// while LogonUI waits for the tile.
void StartMicrosoft(Prompt& p)
{
    p.microsoftStarted = p.microsoftFailed = false;
    p.qr.clear();
    KillTimer(p.window, kIdleTimer); // the server ends the waiting
    SetTimer(p.window, kSpinnerTimer, 33, nullptr);
    SetTimer(p.window, kMicrosoftTimer, 10, nullptr);
    SetWindowTextW(p.name, p.Hint());
    SetStatus(p, p.Hint(), false);
}

// Asks for another kind of second factor
void SetMode(Prompt& p, Mode mode)
{
    if (p.checking)
    {
        return;
    }
    SetWindowTextW(p.edit, L"");
    KillTimer(p.window, kMicrosoftTimer);
    p.qr.clear();
    p.mode = mode;
    // The touch keyboard shows digits or letters by this style
    const LONG_PTR style = GetWindowLongPtrW(p.edit, GWL_STYLE);
    SetWindowLongPtrW(p.edit, GWL_STYLE, mode == Mode::Recovery ? style & ~static_cast<LONG_PTR>(ES_NUMBER) : style | ES_NUMBER);
    SendMessageW(p.edit, EM_SETLIMITTEXT, p.MaxLength(), 0);
    p.caretOn = true;
    SetTimer(p.window, kIdleTimer, kIdleMilliseconds, nullptr);
    if (IsWindowVisible(p.window))
    {
        SetFocus(p.edit);
    }
    if (mode == Mode::Key)
    {
        // LogonUI goes back to the lock screen after 30 seconds without input:
        // too short to fetch a key. The idle timer still ends the waiting.
        SetTimer(p.window, kAwakeTimer, 10 * 1000, nullptr);
        StartReading(p);
        return;
    }
    KillTimer(p.window, kSpinnerTimer);
    if (mode == Mode::Microsoft || mode == Mode::MicrosoftCode)
    {
        SetTimer(p.window, kAwakeTimer, 10 * 1000, nullptr); // too short to fetch a phone, too
    }
    else
    {
        KillTimer(p.window, kAwakeTimer);
    }
    if (mode == Mode::Microsoft)
    {
        StartMicrosoft(p);
        return;
    }
    SetWindowTextW(p.name, p.Hint());
    SetStatus(p, p.Hint(), false);
}

void Do(Prompt& p, Action action)
{
    switch (action)
    {
    case Action::UseCode:
        SetMode(p, Mode::Code);
        break;
    case Action::UseRecovery:
        SetMode(p, Mode::Recovery);
        break;
    case Action::UseKey:
        SetMode(p, Mode::Key);
        break;
    case Action::UseMicrosoft:
        SetMode(p, Mode::Microsoft);
        break;
    case Action::TryAgain:
        SetMode(p, p.mode == Mode::Key ? Mode::Key : Mode::Microsoft);
        break;
    case Action::None:
        break;
    }
}

// Back from the recovery code to the boxes, from there to the YubiKey if the
// user has one, and then to the password. From Microsoft's MFA to what the
// window began with.
void GoBack(Prompt& p)
{
    const bool microsoft = p.mode == Mode::Microsoft || p.mode == Mode::MicrosoftCode;
    if (p.mode == Mode::Recovery)
    {
        SetMode(p, p.request.checkCode ? Mode::Code : Mode::Microsoft);
    }
    else if ((p.mode == Mode::Code || microsoft) && p.request.key)
    {
        SetMode(p, Mode::Key);
    }
    else if (microsoft && p.request.checkCode)
    {
        SetMode(p, Mode::Code);
    }
    else
    {
        p.Finish(CodePrompt::Result::Cancelled);
    }
}

// The next control that takes the focus, or the one before
void MoveFocus(Prompt& p, HWND from)
{
    const HWND next = GetNextDlgTabItem(p.window, from, GetKeyState(VK_SHIFT) < 0);
    SetFocus(next ? next : p.edit);
}

// Puts the digits of the clipboard's text in, so that "123 456" works as well
void PasteDigits(HWND edit)
{
    if (!OpenClipboard(edit))
    {
        return;
    }
    wchar_t digits[kDigits + 1] = {};
    int count = 0;
    if (const HANDLE data = GetClipboardData(CF_UNICODETEXT))
    {
        if (const wchar_t* text = static_cast<const wchar_t*>(GlobalLock(data)))
        {
            for (; *text && count < kDigits; text++)
            {
                if (*text >= L'0' && *text <= L'9')
                {
                    digits[count++] = *text;
                }
            }
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    if (count > 0)
    {
        SetWindowTextW(edit, digits);
        SendMessageW(edit, EM_SETSEL, count, count);
    }
    SecureZeroMemory(digits, sizeof(digits));
}

LRESULT CALLBACK EditProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    Prompt& p = *reinterpret_cast<Prompt*>(data);
    switch (message)
    {
    case WM_PASTE:
        if (p.mode == Mode::Recovery)
        {
            break;
        }
        if (!Waits(p.mode))
        {
            PasteDigits(hwnd);
        }
        return 0;
    case WM_CHAR:
        if (Waits(p.mode))
        {
            return 0;
        }
        // Only Backspace and Ctrl+V of the control keys; for six digits only
        // 0 to 9 (ES_NUMBER lets the digits of other scripts through)
        if (wParam == VK_BACK || wParam == 0x16)
        {
            break;
        }
        if (p.mode == Mode::Recovery ? wParam < L' ' || wParam == 0x7F : wParam < L'0' || wParam > L'9')
        {
            return 0;
        }
        break;
    case WM_KEYDOWN:
        switch (wParam)
        {
        case VK_TAB:
            MoveFocus(p, hwnd);
            return 0;
        case VK_ESCAPE:
            GoBack(p);
            return 0;
        case VK_RETURN:
            if (p.mode == Mode::Recovery && GetWindowTextLengthW(hwnd) > 0)
            {
                PostMessageW(p.window, kMsgCheck, 0, 0);
            }
            else if (p.mode == Mode::Key ? p.phase == Phase::Failed : p.mode == Mode::Microsoft && p.microsoftFailed)
            {
                Do(p, Action::TryAgain);
            }
            return 0;
        case VK_LEFT:
        case VK_RIGHT:
        case VK_UP:
        case VK_DOWN:
        case VK_HOME:
        case VK_END:
            // The boxes show no other place for new digits than the end, and
            // the field shows no selection
            if (p.mode == Mode::Recovery && GetKeyState(VK_SHIFT) >= 0)
            {
                const LRESULT result = DefSubclassProc(hwnd, message, wParam, lParam);
                p.caretOn = true;
                Render(p);
                return result;
            }
            return 0;
        }
        break;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
    {
        const LRESULT result = DefSubclassProc(hwnd, message, wParam, lParam);
        const int end = GetWindowTextLengthW(hwnd);
        SendMessageW(hwnd, EM_SETSEL, end, end); // tabbing back must not select all
        p.caretOn = true;
        Render(p);
        return result;
    }
    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, EditProc, id);
        break;
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

LRESULT CALLBACK LinkProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    Prompt& p = *reinterpret_cast<Prompt*>(data);
    Link& link = p.links[GetDlgCtrlID(hwnd) - kIdLink];
    switch (message)
    {
    case WM_MOUSEMOVE:
        if (!link.hovered)
        {
            link.hovered = true;
            TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&track);
            Render(p);
        }
        break;
    case WM_MOUSELEAVE:
        link.hovered = false;
        Render(p);
        break;
    case WM_KEYDOWN:
        switch (wParam)
        {
        case VK_TAB:
            MoveFocus(p, hwnd);
            return 0;
        case VK_ESCAPE:
            GoBack(p);
            return 0;
        case VK_RETURN:
            Do(p, link.action);
            return 0;
        }
        break;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
    {
        const LRESULT result = DefSubclassProc(hwnd, message, wParam, lParam);
        Render(p);
        return result;
    }
    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, LinkProc, id);
        break;
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

std::wstring TypedCode(const Prompt& p)
{
    wchar_t buffer[kMaxRecovery + 1] = {};
    GetWindowTextW(p.edit, buffer, ARRAYSIZE(buffer));
    std::wstring code(buffer);
    SecureZeroMemory(buffer, sizeof(buffer));
    return code;
}

// Where the window belongs: LogonUI centers the tile on the screen. Sets the
// DPI too. False if there is no screen.
bool FindPlace(Prompt& p, RECT& place)
{
    MONITORINFO monitor = { sizeof(monitor) };
    if (!GetMonitorInfoW(MonitorFromWindow(p.parent, MONITOR_DEFAULTTOPRIMARY), &monitor))
    {
        return false;
    }
    if (const UINT dpi = GetDpiForWindow(p.parent))
    {
        p.dpi = dpi;
    }
    const RECT& area = monitor.rcMonitor;
    const int width = p.Px(kWidth), height = p.Px(p.Height());
    place.left = (area.left + area.right - width) / 2;
    const int top = (area.top + area.bottom) / 2 + p.Px(42 + p.field * kFieldStep - kPad);
    place.top = (std::min)(top, static_cast<int>(area.bottom) - height);
    place.right = place.left + width;
    place.bottom = place.top + height;
    return true;
}

// Moves the window when the screen has changed. Remote Desktop does that a
// moment after the window has opened, when it takes over the session of the
// computer's own screen: that one's size is the first one.
void FollowScreen(Prompt& p)
{
    const UINT dpi = p.dpi;
    RECT place = {}, now = {};
    if (!FindPlace(p, place) || !GetWindowRect(p.window, &now) || (EqualRect(&place, &now) && p.dpi == dpi))
    {
        return;
    }
    SetWindowPos(p.window, nullptr, place.left, place.top, place.right - place.left, place.bottom - place.top, SWP_NOZORDER | SWP_NOACTIVATE);
    if (p.dpi != dpi)
    {
        for (const HWND text : { p.name, p.status })
        {
            SetWindowPos(text, nullptr, 0, p.Px(kStatusTop), p.Px(kWidth), p.Px(22), SWP_NOZORDER | SWP_NOACTIVATE);
        }
        for (const Link& link : p.links)
        {
            SetWindowPos(link.window, nullptr, 0, 0, p.Px(kLinkWidth), p.Px(kLinkHeight), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        wchar_t status[512] = {};
        GetWindowTextW(p.status, status, ARRAYSIZE(status));
        PlaceLinks(p, status);
    }
    Render(p);
}

void CheckCode(Prompt& p, CodePrompt::Check check, std::wstring code);
void KeyNews(Prompt& p);
void AskMicrosoft(Prompt& p, std::wstring code);

LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    Prompt* p = reinterpret_cast<Prompt*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!p)
    {
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    switch (message)
    {
    case WM_LBUTTONDOWN:
        SetFocus(p->edit);
        return 0;

    case WM_ACTIVATE:
        if (LOWORD(wParam) != WA_INACTIVE)
        {
            SetFocus(p->edit);
            return 0;
        }
        break;

    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
        FollowScreen(*p);
        return 0;

    case WM_TIMER:
        if (wParam == kCaretTimer)
        {
            FollowScreen(*p); // whatever LogonUI's window hears of, and when
            if (!Waits(p->mode))
            {
                p->caretOn = !p->caretOn;
                Render(*p);
            }
        }
        else if (wParam == kSpinnerTimer)
        {
            Render(*p);
        }
        else if (wParam == kAwakeTimer)
        {
            INPUT input = {};
            input.type = INPUT_MOUSE;
            input.mi.dwFlags = MOUSEEVENTF_MOVE; // by nothing
            SendInput(1, &input, sizeof(input));
        }
        else if (wParam == kMicrosoftTimer)
        {
            AskMicrosoft(*p, std::wstring());
        }
        else if (wParam == kIdleTimer)
        {
            p->Finish(CodePrompt::Result::Cancelled);
        }
        else if (wParam == kShowTimer)
        {
            KillTimer(hwnd, kShowTimer);
            FollowScreen(*p);
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
            SetFocus(p->edit);
        }
        return 0;

    case WM_COMMAND:
    {
        if (LOWORD(wParam) == kIdEdit && HIWORD(wParam) == EN_CHANGE && !p->checking)
        {
            const int length = GetWindowTextLengthW(p->edit);
            if (p->failed)
            {
                SetStatus(*p, p->Hint(), false);
            }
            p->caretOn = true;
            SetTimer(hwnd, kIdleTimer, kIdleMilliseconds, nullptr);
            Render(*p);
            if (p->mode == Mode::Recovery ? RecoveryCode::LooksLike(TypedCode(*p)) : length == kDigits)
            {
                PostMessageW(hwnd, kMsgCheck, 0, 0);
            }
        }
        else if (LOWORD(wParam) >= kIdLink && LOWORD(wParam) < kIdLink + kLinks && HIWORD(wParam) == BN_CLICKED)
        {
            Do(*p, p->links[LOWORD(wParam) - kIdLink].action);
        }
        return 0;
    }

    case WM_CLOSE:
        p->Finish(CodePrompt::Result::Cancelled);
        return 0;

    case kMsgCheck:
        if (p->checking || GetWindowTextLengthW(p->edit) == 0)
        {
            return 0;
        }
        if (p->mode == Mode::Recovery && !RecoveryCode::LooksLike(TypedCode(*p)))
        {
            SetStatus(*p, L"A recovery code has 20 letters and digits", true);
        }
        else if (p->mode == Mode::MicrosoftCode)
        {
            if (GetWindowTextLengthW(p->edit) == kDigits)
            {
                p->checking = true; // until the server says more (MicrosoftNews)
                KillTimer(hwnd, kIdleTimer);
                SetStatus(*p, L"Checking your code...", false);
                AskMicrosoft(*p, TypedCode(*p));
            }
        }
        else if (p->mode == Mode::Recovery || (p->mode == Mode::Code && GetWindowTextLengthW(p->edit) == kDigits))
        {
            CheckCode(*p, p->mode == Mode::Recovery ? p->request.checkRecovery : p->request.checkCode, TypedCode(*p));
        }
        return 0;

    case kMsgKey:
        KeyNews(*p);
        return 0;

    case kMsgFinish:
    {
        // A message can come from anywhere: it cannot say that a code is right
        const auto result = static_cast<CodePrompt::Result>(wParam);
        if ((result == CodePrompt::Result::Accepted) != p->accepted)
        {
            return 0;
        }
        const CodePrompt::Finished finished = std::move(p->finished);
        SetWindowTextW(p->edit, L"");
        DestroyWindow(hwnd); // and p with it
        if (finished)
        {
            finished(result);
        }
        return 0;
    }

    case WM_NCDESTROY:
        // Also when LogonUI takes its own window away, and this one with it
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        if (g_prompt == p)
        {
            g_prompt = nullptr;
        }
        delete p;
        NoteOpen(false);
        break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

// The controls are not seen: they are there for the keyboard and screen readers
HWND AddControl(const Prompt& p, const wchar_t* type, const wchar_t* text, DWORD style, int id, int x, int y, int width, int height)
{
    return CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | style, p.Px(x), p.Px(y), p.Px(width), p.Px(height),
                           p.window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_hinst, nullptr);
}

// Creates the window, hidden, with p as its data. If that fails, p is still the
// caller's unless p.window is set: then destroying the window deletes it.
bool CreatePrompt(Prompt& p, HWND parent, int field)
{
    WNDCLASSEXW windowClass = { sizeof(windowClass) };
    windowClass.lpfnWndProc = WindowProc;
    windowClass.hInstance = g_hinst;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        return false;
    }

    p.parent = parent;
    p.field = field;
    RECT place = {};
    if (!FindPlace(p, place))
    {
        return false;
    }
    p.colors = CurrentColors();
    p.window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_CONTROLPARENT, kClassName, kTitle, WS_POPUP,
                               place.left, place.top, place.right - place.left, place.bottom - place.top,
                               parent, nullptr, g_hinst, nullptr);
    if (!p.window)
    {
        return false;
    }
    SetWindowLongPtrW(p.window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&p));

    // A screen reader reads the text before the edit control as its name
    p.name = AddControl(p, L"STATIC", p.Hint(), SS_LEFT | SS_NOPREFIX, -1, 0, kStatusTop, kWidth, 22);
    p.edit = AddControl(p, L"EDIT", L"", WS_TABSTOP | ES_NUMBER | ES_AUTOHSCROLL, kIdEdit, -10, -10, 1, 1);
    p.status = AddControl(p, L"STATIC", p.Hint(), SS_LEFT | SS_NOPREFIX, kIdStatus, 0, kStatusTop, kWidth, 22);
    if (!p.name || !p.edit || !p.status)
    {
        return false;
    }
    const DWORD_PTR data = reinterpret_cast<DWORD_PTR>(&p);
    for (int i = 0; i < kLinks; i++)
    {
        p.links[i].window = AddControl(p, L"BUTTON", L"", WS_TABSTOP | BS_OWNERDRAW, kIdLink + i, 0, 0, kLinkWidth, kLinkHeight);
        if (!p.links[i].window || !SetWindowSubclass(p.links[i].window, LinkProc, 1, data))
        {
            return false;
        }
        ShowWindow(p.links[i].window, SW_HIDE); // until there is something to choose (PlaceLinks)
    }
    SendMessageW(p.edit, EM_SETLIMITTEXT, kDigits, 0);

    if (!SetWindowSubclass(p.edit, EditProc, 1, data))
    {
        return false;
    }
    PlaceLinks(p, p.Hint());
    return Render(p);
}

// Has a code checked. The window shows it meanwhile and takes no input.
void CheckCode(Prompt& p, CodePrompt::Check check, std::wstring code)
{
    p.checking = true;
    SetStatus(p, p.mode == Mode::Key ? p.Hint() : L"Checking your code...", false);

    std::wstring error;
    bool accepted = false;
    try
    {
        accepted = check(code, error);
    }
    catch (...)
    {
        ApplicationLogger::GetInstance().LogError(L"Exception while checking a code", L"CodePrompt");
        error = L"The code could not be checked. Try again.";
    }
    if (!code.empty())
    {
        SecureZeroMemory(&code[0], code.size() * sizeof(wchar_t));
    }

    if (g_prompt != &p)
    {
        return; // the tile was deselected meanwhile
    }
    if (accepted)
    {
        p.accepted = true;
        p.Finish(CodePrompt::Result::Accepted); // takes no more input until then
        return;
    }

    // What was typed during the check is not meant for the next code
    MSG message;
    while (PeekMessageW(&message, p.edit, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE))
    {
    }
    if (p.mode == Mode::Key)
    {
        p.checking = false;
        KeyFailed(p, error);
        return;
    }
    if (p.mode == Mode::Code)
    {
        SetWindowTextW(p.edit, L""); // a long code is corrected, not typed again
    }
    p.checking = false;
    SetTimer(p.window, kIdleTimer, kIdleMilliseconds, nullptr);
    SetStatus(p, error, true);
}

// What the server said about the sign-in with Microsoft's MFA
void MicrosoftNews(Prompt& p, const CodePrompt::MicrosoftState& state)
{
    using Step = CodePrompt::MicrosoftState::Step;
    switch (state.step)
    {
    case Step::Waiting:
        if (state.qr != p.qr && p.mode == Mode::Microsoft)
        {
            p.qr = state.qr;
            if (p.ShowsQr())
            {
                KillTimer(p.window, kSpinnerTimer); // the picture stands still
            }
            SetWindowTextW(p.name, p.Hint());
            SetStatus(p, p.Hint(), false);
        }
        SetTimer(p.window, kMicrosoftTimer, kMicrosoftMilliseconds, nullptr);
        return;
    case Step::Accepted:
        p.checking = true; // takes no more input until the window goes
        p.accepted = true;
        p.Finish(CodePrompt::Result::Accepted);
        return;
    case Step::Code:
        p.checking = false;
        SetMode(p, Mode::MicrosoftCode);
        if (!state.error.empty())
        {
            SetStatus(p, state.error, true);
        }
        return;
    case Step::Failed:
        break;
    }
    p.checking = false;
    SetWindowTextW(p.edit, L"");
    p.mode = Mode::Microsoft; // not SetMode, which would ask again
    p.microsoftFailed = true;
    p.qr.clear();
    KillTimer(p.window, kSpinnerTimer);
    KillTimer(p.window, kAwakeTimer);
    SetTimer(p.window, kIdleTimer, kIdleMilliseconds, nullptr);
    SetStatus(p, state.error.empty() ? L"Microsoft did not confirm the sign-in." : state.error, true);
}

// Starts the sign-in with Microsoft's MFA, asks how it goes, or hands in a code
void AskMicrosoft(Prompt& p, std::wstring code)
{
    KillTimer(p.window, kMicrosoftTimer);
    if (p.accepted || !p.HasMicrosoft())
    {
        return;
    }
    const bool start = !p.microsoftStarted;
    p.microsoftStarted = true;
    CodePrompt::MicrosoftState state;
    try
    {
        state = start ? p.request.microsoft.start() : p.request.microsoft.next(code);
    }
    catch (...)
    {
        ApplicationLogger::GetInstance().LogError(L"Exception while asking for Microsoft MFA", L"CodePrompt");
        state.error = L"Microsoft MFA is not available right now. Try again.";
    }
    if (!code.empty())
    {
        SecureZeroMemory(&code[0], code.size() * sizeof(wchar_t));
    }
    if (g_prompt == &p) // else the tile was deselected meanwhile
    {
        MicrosoftNews(p, state);
    }
}

// The thread that reads the YubiKey has something to say
void KeyNews(Prompt& p)
{
    if (!p.job || p.checking)
    {
        return;
    }
    AcquireSRWLockExclusive(&p.job->lock);
    const Phase phase = p.job->phase;
    std::wstring code;
    code.swap(p.job->code);
    ReleaseSRWLockExclusive(&p.job->lock);

    if (phase != Phase::Done)
    {
        SetPhase(p, phase);
        return;
    }

    const CodePrompt::KeyReader reader = p.job->reader;
    p.job->Abandon();
    p.job.reset();
    if (p.mode != Mode::Key)
    {
        return; // the user types a code by now; the key is read again if it is asked for
    }
    if (code.empty())
    {
        if (!reader.isConnected())
        {
            StartReading(p); // pulled out
            return;
        }
        ApplicationLogger::GetInstance().LogWarning(L"The YubiKey gave no code", L"CodePrompt");
        KeyFailed(p, reader.touch ? L"Your YubiKey gave no code. Touch it when it blinks, and use the one that is registered for your account."
                                  : L"Your YubiKey gave no code. Use the one that is registered for your account.");
        return;
    }
    SetPhase(p, Phase::Reading);
    CheckCode(p, p.request.checkKey, std::move(code));
}

} // namespace

bool CodePrompt::IsEnabled()
{
    // Once for this process: it uses the code field until it ends
    static const bool crashed = TakeCrash();
    return !crashed && !IsTurnedOff();
}

bool CodePrompt::Open(const void* owner, HWND parent, int field, Request request, Finished finished)
{
    if (g_prompt)
    {
        DestroyWindow(g_prompt->window); // of a tile that is not selected any more
    }
    if (!parent || !IsWindow(parent) || !IsEnabled())
    {
        return false;
    }

    NoteOpen(true); // until WM_NCDESTROY, or here if there is no window
    auto prompt = std::make_unique<Prompt>();
    const Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&prompt->gdiplus, &input, nullptr) != Gdiplus::Ok)
    {
        prompt->gdiplus = 0;
        NoteOpen(false);
        return false;
    }
    prompt->owner = owner;
    prompt->request = std::move(request);
    if (prompt->request.key)
    {
        prompt->mode = Mode::Key;
    }
    else if (!prompt->request.checkCode)
    {
        if (!prompt->HasMicrosoft())
        {
            NoteOpen(false);
            return false;
        }
        prompt->mode = Mode::Microsoft;
    }
    prompt->finished = std::move(finished);

    const bool created = CreatePrompt(*prompt, parent, field);
    const DWORD error = GetLastError();
    const HWND window = prompt->window;
    if (window)
    {
        g_prompt = prompt.release(); // the window's now
    }
    if (!created)
    {
        if (window)
        {
            DestroyWindow(window);
        }
        NoteOpen(false);
        ApplicationLogger::GetInstance().LogWarning(L"The code window could not be shown (error " +
            std::to_wstring(error) + L") - using the code field", L"CodePrompt");
        return false;
    }

    SetTimer(window, kCaretTimer, 530, nullptr);
    SetTimer(window, kIdleTimer, kIdleMilliseconds, nullptr);
    SetTimer(window, kShowTimer, kShowMilliseconds, nullptr);
    if (Waits(g_prompt->mode))
    {
        SetMode(*g_prompt, g_prompt->mode); // begins to read, or to ask
    }
    return true;
}

void CodePrompt::Close(const void* owner)
{
    if (g_prompt && g_prompt->owner == owner)
    {
        SetWindowTextW(g_prompt->edit, L"");
        DestroyWindow(g_prompt->window);
    }
}
