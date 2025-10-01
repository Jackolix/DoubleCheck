#include "FileLogger.h"
#include <iostream>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <vector>
#include <algorithm>
#include <cctype>

const std::string FileLogger::REGISTRY_KEY_PATH = "SOFTWARE\\YourCompany\\2FA";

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
    if (!LoadConfigFromRegistry()) {
        // If registry read fails, create default configuration
        CreateDefaultRegistryConfig();
    }

    // Ensure log directory exists
    EnsureLogDirectoryExists();

    // Try to open log file (without mutex lock to avoid deadlock)
    logFile_.open(logFilePath_, std::ios::app);
    if (!logFile_.is_open()) {
        // If we can't open the file, just disable file logging
        fileOutputEnabled_ = false;
        std::cout << "[FileLogger] Warning: Could not open log file: " << logFilePath_ << std::endl;
    }

    initialized_ = true;

    // Log initialization (these calls will now work because initialized_ = true)
    LogInfo("FileLogger initialized", "FileLogger");
    LogInfo("Log level: " + LogLevelToString(minLogLevel_), "FileLogger");
    LogInfo("Log file: " + logFilePath_, "FileLogger");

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

bool FileLogger::LoadConfigFromRegistry() {
    HKEY hKey;
    LONG result = RegOpenKeyExA(HKEY_LOCAL_MACHINE, REGISTRY_KEY_PATH.c_str(), 0, KEY_READ, &hKey);

    if (result != ERROR_SUCCESS) {
        std::cout << "[FileLogger] Registry key not found: " << REGISTRY_KEY_PATH << std::endl;
        return false;
    }

    // Read log level
    std::string levelStr;
    if (ReadRegistryString(hKey, "LogLevel", levelStr, "info")) {
        minLogLevel_ = StringToLogLevel(levelStr);
    }

    // Read log file path
    ReadRegistryString(hKey, "LogFile", logFilePath_, "C:\\ProgramData\\YourCompany\\2FA\\logs\\registerui.log");

    RegCloseKey(hKey);

    std::cout << "[FileLogger] Configuration loaded from registry" << std::endl;
    std::cout << "[FileLogger] Log level: " << LogLevelToString(minLogLevel_) << std::endl;
    std::cout << "[FileLogger] Log file: " << logFilePath_ << std::endl;

    return true;
}

void FileLogger::CreateDefaultRegistryConfig() {
    HKEY hKey;
    DWORD disposition;
    LONG result = RegCreateKeyExA(HKEY_LOCAL_MACHINE, REGISTRY_KEY_PATH.c_str(), 0, nullptr,
                                 REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hKey, &disposition);

    if (result == ERROR_SUCCESS) {
        // Set default log level to "info"
        std::string defaultLevel = "info";
        RegSetValueExA(hKey, "LogLevel", 0, REG_SZ,
                      reinterpret_cast<const BYTE*>(defaultLevel.c_str()),
                      static_cast<DWORD>(defaultLevel.size() + 1));

        // Set default log file path
        std::string defaultPath = "C:\\ProgramData\\YourCompany\\2FA\\logs\\registerui.log";
        RegSetValueExA(hKey, "LogFile", 0, REG_SZ,
                      reinterpret_cast<const BYTE*>(defaultPath.c_str()),
                      static_cast<DWORD>(defaultPath.size() + 1));

        RegCloseKey(hKey);

        std::cout << "[FileLogger] Created default registry configuration" << std::endl;
    } else {
        std::cout << "[FileLogger] Failed to create registry configuration, using defaults" << std::endl;
    }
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
    // Extract directory path from log file path
    size_t lastSlash = logFilePath_.find_last_of("\\/");
    if (lastSlash == std::string::npos) {
        return; // No directory component
    }

    std::string logDir = logFilePath_.substr(0, lastSlash);

    // Use SHCreateDirectoryEx to create the full directory path
    std::wstring wideLogDir;
    int wideLen = MultiByteToWideChar(CP_UTF8, 0, logDir.c_str(), -1, nullptr, 0);
    if (wideLen > 0) {
        wideLogDir.resize(wideLen - 1);
        MultiByteToWideChar(CP_UTF8, 0, logDir.c_str(), -1, &wideLogDir[0], wideLen);

        // Create directory recursively
        DWORD attrs = GetFileAttributesW(wideLogDir.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            // Directory doesn't exist, try to create it
            if (SHCreateDirectoryExW(nullptr, wideLogDir.c_str(), nullptr) != ERROR_SUCCESS) {
                std::cout << "[FileLogger] Warning: Failed to create log directory: " << logDir << std::endl;
            }
        }
    }
}