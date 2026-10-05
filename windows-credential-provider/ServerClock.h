//
// ServerClock.h - the server's time, as learned from its answers.
//
// A YubiKey has no clock: the client gives it the time for a time-based code,
// and the server checks the code against its own clock. With the PC's time, a
// PC whose clock is off by more than about 30 seconds gets every code refused.
// So the client asks the key for the code at the server's time, which every
// API answer carries (X-Server-Time, Unix seconds).
//
// Codes that this machine checks itself while the server cannot be reached
// (offline sign-in, LocalSecretManager) keep the PC's clock. A YubiKey that
// signs in offline is therefore asked for the code at the PC's time
// (CalculateTOTPWithTime), whatever this process learned from the server.
//
// Shared by windows-credential-provider and RegisterUI; header-only.
//

#pragma once

#include <atomic>
#include <ctime>

namespace ServerClock {

// Above this many seconds the difference is worth a warning: a code is valid
// for 30 seconds, and the server also accepts the one before and after.
const long long ToleranceSeconds = 30;

namespace Detail {

inline std::atomic<long long>& Offset() {
    static std::atomic<long long> offset{0};
    return offset;
}

inline std::atomic<bool>& Known() {
    static std::atomic<bool> known{false};
    return known;
}

} // namespace Detail

// Called with X-Server-Time of an answer that just arrived.
inline void Learn(long long serverUnixSeconds) {
    Detail::Offset() = serverUnixSeconds - static_cast<long long>(std::time(nullptr));
    Detail::Known() = true;
}

// Whether the server has answered in this process.
inline bool Known() {
    return Detail::Known();
}

// Server clock minus PC clock in seconds: positive when the PC is behind.
inline long long OffsetSeconds() {
    return Detail::Offset();
}

// The server's current time; the PC's while the server has not answered.
inline time_t Now() {
    return std::time(nullptr) + static_cast<time_t>(Detail::Offset().load());
}

} // namespace ServerClock
