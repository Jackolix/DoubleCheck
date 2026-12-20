//
// SignInPlace.h - where somebody signs in: at the computer or over Remote Desktop.
//
// A policy can ask for the second factor at one of the two only, so a remote
// session that Windows reports as local would skip it. GetSystemMetrics
// (SM_REMOTESESSION) alone does that for Remote Desktop sessions with a virtual
// GPU. So a session only counts as "at the computer" when everything agrees,
// and one that is neither clearly here nor clearly remote is Unknown: the
// second factor is then needed if either place asks for it.
//
// "At the computer" is the machine's own screen: for a virtual machine, its
// console in Proxmox, Hyper-V or VMware. Programs that show and control that
// screen (TeamViewer, VNC) cannot be told apart from somebody sitting there.
//
// Shared by windows-credential-provider and RegisterUI; header-only.
//

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wtsapi32.h>

#pragma comment(lib, "wtsapi32.lib")

enum class SignInPlace { Unknown, Computer, RemoteDesktop };

constexpr USHORT kNoProtocol = 0xFFFF; // Windows did not say

// protocol: WTSClientProtocolType, 0 for the console, 2 for Remote Desktop, 1 for others.
constexpr SignInPlace SignInPlaceOf(USHORT protocol, bool remoteMetric, bool consoleSession)
{
    if (protocol == kNoProtocol) return SignInPlace::Unknown;
    if (protocol != 0) return SignInPlace::RemoteDesktop;
    return !remoteMetric && consoleSession ? SignInPlace::Computer : SignInPlace::Unknown;
}

static_assert(SignInPlaceOf(0, false, true) == SignInPlace::Computer, "the console");
static_assert(SignInPlaceOf(2, true, false) == SignInPlace::RemoteDesktop, "Remote Desktop");
static_assert(SignInPlaceOf(2, false, false) == SignInPlace::RemoteDesktop, "Remote Desktop with a virtual GPU");
static_assert(SignInPlaceOf(0, true, true) == SignInPlace::Unknown, "contradiction");
static_assert(SignInPlaceOf(0, false, false) == SignInPlace::Unknown, "not the session on the screen");
static_assert(SignInPlaceOf(kNoProtocol, false, true) == SignInPlace::Unknown, "Windows did not say");

// Where the session of this process is shown now. A session can move: ask at
// every sign-in and unlock, and do not keep the answer.
inline SignInPlace CurrentSignInPlace()
{
    USHORT protocol = kNoProtocol;
    LPWSTR buffer = nullptr;
    DWORD bytes = 0;
    if (WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSClientProtocolType, &buffer, &bytes) && buffer)
    {
        if (bytes >= sizeof(USHORT)) protocol = *reinterpret_cast<const USHORT*>(buffer);
        WTSFreeMemory(buffer);
    }
    DWORD session = 0;
    const bool console = ProcessIdToSessionId(GetCurrentProcessId(), &session) && session == WTSGetActiveConsoleSessionId();
    return SignInPlaceOf(protocol, GetSystemMetrics(SM_REMOTESESSION) != 0, console);
}

// The name of a place in requests (Place in api/openapi.yaml); empty if unknown.
inline const char* SignInPlaceName(SignInPlace place)
{
    switch (place)
    {
    case SignInPlace::Computer: return "computer";
    case SignInPlace::RemoteDesktop: return "remote_desktop";
    default: return "";
    }
}
