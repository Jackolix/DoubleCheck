// DoubleCheckLogon.exe is Winlogon's Userinit on a machine with DoubleCheck.
// It runs RegisterUI, which sets up a second factor where one is missing, and
// then starts the desktop (userinit.exe).
//
// It exists because Windows starts no desktop unless something starts
// userinit.exe. RegisterUI draws with Direct3D, talks to the server and to
// YubiKeys; if it is missing, crashes or hangs, nobody could work on the
// machine, administrators included. So this program:
//
//   - starts the desktop however RegisterUI ended, unless RegisterUI said that
//     it is signing the user out (Launch::kExitSignedOut),
//     or the sign-in screen said that the account must set up a second factor
//     before it gets a desktop (SetupRequired.h); then it signs the user out,
//   - ends a RegisterUI that hangs,
//   - does not start RegisterUI in Safe Mode, the way in when things are broken.
//
// Keep it small: no exceptions, no heap, no library besides Windows' own.
// Nothing here decides about the second factor. The sign-in screen has done
// that before this program starts, with the server's answer.

#include <windows.h>
#include <stdio.h>
#include "../Launch.h"
#include "../../windows-credential-provider/SetupRequired.h"

namespace {

const wchar_t kLogDirectory[] = L"C:\\ProgramData\\DoubleCheck\\logs";
const wchar_t kSettingsKey[] = L"SOFTWARE\\DoubleCheck\\2FA";
const LONGLONG kMaxLogBytes = 256 * 1024;

const DWORD kPollMs = 1000;
// RegisterUI shows its window after 1.5 seconds, or goes on. Without a window
// it may still wait for the server's answer, for as long as its timeouts.
const int kMaxPollsWithoutWindow = 120;
// Its window answers all the time: requests and YubiKeys have their own threads.
const int kMaxPollsHung = 60;

// One line per sign-in, in a file of the signed-in account (the folder's
// permissions let users add files and change only their own).
void Log(const wchar_t* message, DWORD code)
{
    wchar_t domain[256] = L"", user[257] = L"";
    GetEnvironmentVariableW(L"USERDOMAIN", domain, ARRAYSIZE(domain));
    GetEnvironmentVariableW(L"USERNAME", user, ARRAYSIZE(user));

    wchar_t path[MAX_PATH * 3];
    if (_snwprintf_s(path, ARRAYSIZE(path), _TRUNCATE, L"%ls\\logon-%ls_%ls.log", kLogDirectory, domain, user) < 0)
        return;
    HANDLE file = CreateFileW(path, FILE_APPEND_DATA | FILE_READ_ATTRIBUTES, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;
    LARGE_INTEGER size = {};
    if (GetFileSizeEx(file, &size) && size.QuadPart > kMaxLogBytes)
    {
        CloseHandle(file);
        file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return;
    }

    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t line[512];
    _snwprintf_s(line, ARRAYSIZE(line), _TRUNCATE, L"%04d-%02d-%02d %02d:%02d:%02d %ls (0x%08lX)\r\n",
        now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, message, code);
    char utf8[1536];
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, line, -1, utf8, sizeof(utf8), nullptr, nullptr);
    DWORD written = 0;
    if (bytes > 1)
        WriteFile(file, utf8, static_cast<DWORD>(bytes - 1), &written, nullptr);
    CloseHandle(file);
}

// Starts a program by its full path, with optional arguments.
bool Start(const wchar_t* path, const wchar_t* arguments, PROCESS_INFORMATION* process)
{
    wchar_t commandLine[MAX_PATH * 2];
    if (_snwprintf_s(commandLine, ARRAYSIZE(commandLine), _TRUNCATE, L"\"%ls\"%ls", path, arguments) < 0)
    {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return false;
    }
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    return CreateProcessW(path, commandLine, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, process) != FALSE;
}

int StartDesktop()
{
    wchar_t path[MAX_PATH + 32];
    PROCESS_INFORMATION process = {};

    UINT length = GetSystemDirectoryW(path, MAX_PATH);
    bool started = length > 0 && length < MAX_PATH &&
        wcscat_s(path, ARRAYSIZE(path), L"\\userinit.exe") == 0 && Start(path, L"", &process);
    if (!started)
    {
        // Without logon scripts and the like, but a desktop to repair things on
        Log(L"userinit.exe did not start, starting explorer.exe", GetLastError());
        length = GetWindowsDirectoryW(path, MAX_PATH);
        started = length > 0 && length < MAX_PATH &&
            wcscat_s(path, ARRAYSIZE(path), L"\\explorer.exe") == 0 && Start(path, L"", &process);
    }
    if (!started)
    {
        Log(L"No desktop: explorer.exe did not start either", GetLastError());
        return 1;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 0;
}

// Safe Mode, unless this machine protects it too (SafeModeBreakGlass = 0).
bool IsSafeModeBreakGlass()
{
    if (GetSystemMetrics(SM_CLEANBOOT) == 0)
        return false;
    DWORD value = 1, size = sizeof(value);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, kSettingsKey, L"SafeModeBreakGlass", RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
        return true;
    return value != 0;
}

struct WindowSearch
{
    DWORD processId;
    bool found;
    bool hung;
};

BOOL CALLBACK LookAtWindow(HWND window, LPARAM parameter)
{
    WindowSearch* search = reinterpret_cast<WindowSearch*>(parameter);
    DWORD processId = 0;
    GetWindowThreadProcessId(window, &processId);
    if (processId == search->processId && IsWindowVisible(window))
    {
        search->found = true;
        if (IsHungAppWindow(window))
            search->hung = true;
    }
    return TRUE;
}

// True when RegisterUI ended by itself. Polls are counted instead of time, so
// that a machine that sleeps during the enrollment does not count as a hang.
bool WaitForEnd(const PROCESS_INFORMATION& process)
{
    int withoutWindow = 0, hung = 0;
    while (WaitForSingleObject(process.hProcess, kPollMs) == WAIT_TIMEOUT)
    {
        WindowSearch search = { process.dwProcessId, false, false };
        EnumWindows(LookAtWindow, reinterpret_cast<LPARAM>(&search));
        withoutWindow = search.found ? 0 : withoutWindow + 1;
        hung = search.hung ? hung + 1 : 0;
        if (withoutWindow >= kMaxPollsWithoutWindow || hung >= kMaxPollsHung)
            return false;
    }
    return true;
}

enum class Next
{
    Desktop,
    SignedOut, // RegisterUI is signing the user out
    Unknown    // RegisterUI did not run to its end
};

Next RunRegisterUI()
{
    wchar_t path[MAX_PATH + 32];
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    wchar_t* name = length > 0 && length < MAX_PATH ? wcsrchr(path, L'\\') : nullptr;
    if (name == nullptr)
    {
        Log(L"RegisterUI not started: own path unknown", GetLastError());
        return Next::Unknown;
    }
    name[1] = L'\0';
    wcscat_s(path, ARRAYSIZE(path), L"RegisterUI.exe");

    // No message box that waits for a click when a DLL is missing. RegisterUI
    // inherits this; the desktop must not, so it is put back.
    const UINT errorMode = SetErrorMode(SEM_FAILCRITICALERRORS);
    PROCESS_INFORMATION process = {};
    const bool started = Start(path, L" --sign-in", &process);
    const DWORD error = GetLastError();
    SetErrorMode(errorMode);
    if (!started)
    {
        Log(L"RegisterUI did not start", error);
        return Next::Unknown;
    }

    Next next = Next::Unknown;
    if (!WaitForEnd(process))
    {
        Log(L"RegisterUI does not respond, ending it", 0);
        TerminateProcess(process.hProcess, 1);
        WaitForSingleObject(process.hProcess, 5000);
    }
    else
    {
        DWORD exitCode = 0;
        GetExitCodeProcess(process.hProcess, &exitCode);
        if (exitCode == static_cast<DWORD>(Launch::kExitSignedOut))
            next = Next::SignedOut;
        else if (exitCode == static_cast<DWORD>(Launch::kExitDesktop))
            next = Next::Desktop;
        Log(next == Next::SignedOut ? L"RegisterUI signs the user out, no desktop"
            : next == Next::Desktop ? L"RegisterUI ended, starting the desktop" : L"RegisterUI ended unexpectedly", exitCode);
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return next;
}

// RegisterUI did not get to its end, and the account must not have a desktop
// before it has a second factor. It can try again, here or on another machine.
int SignOut()
{
    Log(L"A second factor has to be set up first, signing the user out", 0);
    MessageBoxW(nullptr,
        L"Your account needs a second factor before you can use this PC, and the setup ended before it was finished.\n\n"
        L"You will be signed out. Sign in again to set it up, or contact your administrator.",
        L"DoubleCheck", MB_OK | MB_ICONWARNING | MB_SYSTEMMODAL);
    if (!ExitWindowsEx(EWX_LOGOFF, SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED))
        Log(L"Signing out failed", GetLastError());
    return 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    if (IsSafeModeBreakGlass())
    {
        Log(L"Safe Mode, starting the desktop without RegisterUI", 0);
        return StartDesktop();
    }
    const bool setupRequired = SetupRequired::InThisSession();
    switch (RunRegisterUI())
    {
    case Next::SignedOut:
        return 0;
    case Next::Unknown:
        if (setupRequired)
            return SignOut();
        Log(L"Starting the desktop without RegisterUI", 0);
        break;
    case Next::Desktop:
        break;
    }
    return StartDesktop();
}
