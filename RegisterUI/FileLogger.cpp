#ifndef SECURITY_WIN32
#define SECURITY_WIN32
#endif
#include "FileLogger.h"
#include <security.h>
#include <iostream>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <vector>
#include <algorithm>
#include <cctype>

#pragma comment(lib, "secur32.lib")

const std::string FileLogger::REGISTRY_KEY_PATH = "SOFTWARE\\DoubleCheck\\2FA";

namespace {

const wchar_t* const kLogDirectory = L"C:\\ProgramData\\DoubleCheck\\logs";

std::string Utf8(const std::wstring& w) {
    if (w.empty()) return std::string();
    const int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], len, nullptr, nullptr);
    return s;
}

// The account this process runs as, as part of a file name: DOMAIN_name.
std::wstring AccountFileNamePart() {
    wchar_t name[512] = {};
    ULONG len = ARRAYSIZE(name);
    if (!GetUserNameExW(NameSamCompatible, name, &len)) {
        DWORD size = ARRAYSIZE(name);
        if (!GetUserNameW(name, &size)) return L"unknown";
    }
    std::wstring part(name);
    for (wchar_t& c : part) {
        if (c < 32 || wcschr(L"\\/:*?\"<>|", c)) c = L'_';
    }
    return part.empty() ? L"unknown" : part;
}

} // namespace

FileLogger& FileLogger::GetInstance() {
    static FileLogger instance;
    return instance;
}

FileLogger::~FileLogger() {
    if (logFile_.is_open()) {
        logFile_.close();
    }
}

bool FileLogger::Initialize() {
    if (initialized_) return true;

    // Load configuration from registry
    LoadConfigFromRegistry();

    // One file per Windows account: a log file can only be written by the
    // account that created it (and by administrators), so a shared file would
    // log the first user of the PC and nobody else.
    logFilePath_ = std::wstring(kLogDirectory) + L"\\registerui-" + AccountFileNamePart() + L".log";

    // Ensure log directory exists
    EnsureLogDirectoryExists();

    // Try to open log file (without mutex lock to avoid deadlock)
    logFile_.open(logFilePath_, std::ios::app);
    if (!logFile_.is_open()) {
        // If we can't open the file, just disable file logging
        fileOutputEnabled_ = false;
        const std::string warning = "[FileLogger] Warning: Could not open log file: " + Utf8(logFilePath_);
        std::cout << warning << std::endl;
        OutputDebugStringA((warning + "\n").c_str());
    }

    initialized_ = true;

    // Log initialization (these calls will now work because initialized_ = true)
    LogInfo("FileLogger initialized", "FileLogger");
    LogInfo("Log level: " + LogLevelToString(minLogLevel_), "FileLogger");
    LogInfo("Log file: " + Utf8(logFilePath_), "FileLogger");

    return true;
}

void FileLogger::LogDebug(const std::string& message, const std::string& component) {
    Log(LogLevel::Debug, message, component);
}

void FileLogger::LogInfo(const std::string& message, const std::string& component) {
    Log(LogLevel::Info, message, component);
}

void FileLogger::LogWarning(const std::string& message, const std::string& component) {
    Log(LogLevel::Warning, message, component);
}

void FileLogger::LogError(const std::string& message, const std::string& component) {
    Log(LogLevel::Error, message, component);
}

void FileLogger::Log(LogLevel level, const std::string& message, const std::string& component) {
    if (!initialized_ || !IsLevelEnabled(level)) return;

    try {
        std::string logMessage = FormatLogMessage(level, message, component);

        // Write to file if enabled
        if (fileOutputEnabled_) {
            WriteToFile(logMessage);
        }

        // Also output to console for immediate feedback (only in debug builds)
#ifdef _DEBUG
        std::cout << logMessage << std::endl;
#endif
    } catch (const std::exception&) {
        // Silently ignore logging errors to prevent cascading failures
    }
}

bool FileLogger::IsLevelEnabled(LogLevel level) const {
    return level >= minLogLevel_;
}

void FileLogger::Flush() {
    if (!initialized_ || !fileOutputEnabled_) return;

    try {
        std::lock_guard<std::mutex> lock(logMutex_);
        if (logFile_.is_open() && logFile_.good()) {
            logFile_.flush();
        }
    } catch (const std::exception&) {
        // Silently ignore flush errors
    }
}

void FileLogger::LoadConfigFromRegistry() {
    HKEY hKey;
    LONG result = RegOpenKeyExA(HKEY_LOCAL_MACHINE, REGISTRY_KEY_PATH.c_str(), 0, KEY_READ, &hKey);

    if (result != ERROR_SUCCESS) {
        std::cout << "[FileLogger] Registry key not found: " << REGISTRY_KEY_PATH << std::endl;
        return;
    }

    // The level the installer sets (LOGGING_LEVEL); the credential provider reads the same value
    std::string levelStr;
    if (ReadRegistryString(hKey, "LoggingLevel", levelStr, "info")) {
        minLogLevel_ = StringToLogLevel(levelStr);
    }

    RegCloseKey(hKey);

    std::cout << "[FileLogger] Configuration loaded from registry" << std::endl;
    std::cout << "[FileLogger] Log level: " << LogLevelToString(minLogLevel_) << std::endl;
}

bool FileLogger::ReadRegistryString(HKEY hKey, const std::string& valueName, std::string& result, const std::string& defaultValue) {
    DWORD dataSize = 0;
    DWORD type = REG_SZ;

    // Get the size needed
    LONG queryResult = RegQueryValueExA(hKey, valueName.c_str(), nullptr, &type, nullptr, &dataSize);
    if (queryResult != ERROR_SUCCESS || type != REG_SZ) {
        result = defaultValue;
        return false;
    }

    // Read the actual value
    std::vector<char> buffer(dataSize);
    LONG readResult = RegQueryValueExA(hKey, valueName.c_str(), nullptr, &type,
                                      reinterpret_cast<LPBYTE>(buffer.data()), &dataSize);

    if (readResult == ERROR_SUCCESS) {
        result = std::string(buffer.data());
        return true;
    }

    result = defaultValue;
    return false;
}

LogLevel FileLogger::StringToLogLevel(const std::string& levelStr) {
    std::string lower = levelStr;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);

    if (lower == "debug") return LogLevel::Debug;
    if (lower == "info") return LogLevel::Info;
    if (lower == "warning" || lower == "warn") return LogLevel::Warning;
    if (lower == "error") return LogLevel::Error;

    return LogLevel::Info; // Default
}

std::string FileLogger::LogLevelToString(LogLevel level) {
    switch (level) {
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info: return "INFO";
        case LogLevel::Warning: return "WARN";
        case LogLevel::Error: return "ERROR";
        default: return "INFO";
    }
}

bool FileLogger::WriteToFile(const std::string& message) {
    if (!fileOutputEnabled_ || !initialized_) return false;

    try {
        std::lock_guard<std::mutex> lock(logMutex_);
        if (logFile_.is_open() && logFile_.good()) {
            logFile_ << message << std::endl;
            logFile_.flush(); // Immediate flush for debugging
            return true;
        }
    } catch (const std::exception&) {
        // If there's any exception in file writing, disable file output to prevent further issues
        fileOutputEnabled_ = false;
    }
    return false;
}

std::string FileLogger::FormatLogMessage(LogLevel level, const std::string& message, const std::string& component) {
    std::ostringstream oss;
    oss << "[" << GetTimestamp() << "] ";
    oss << "[" << LogLevelToString(level) << "] ";

    if (!component.empty()) {
        oss << "[" << component << "] ";
    }

    oss << message;

    return oss.str();
}

std::string FileLogger::GetTimestamp() {
    auto now = std::chrono::system_clock::now();
    auto time_t = std::chrono::system_clock::to_time_t(now);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()) % 1000;

    // Use localtime_s for thread safety
    struct tm timeinfo;
    localtime_s(&timeinfo, &time_t);

    std::ostringstream oss;
    oss << std::put_time(&timeinfo, "%Y-%m-%d %H:%M:%S");
    oss << '.' << std::setfill('0') << std::setw(3) << ms.count();

    return oss.str();
}

void FileLogger::EnsureLogDirectoryExists() {
    // Create directory recursively
    DWORD attrs = GetFileAttributesW(kLogDirectory);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        // Directory doesn't exist, try to create it
        if (SHCreateDirectoryExW(nullptr, kLogDirectory, nullptr) != ERROR_SUCCESS) {
            std::cout << "[FileLogger] Warning: Failed to create log directory: " << Utf8(kLogDirectory) << std::endl;
        }
    }
}