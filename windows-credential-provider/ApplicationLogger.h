//
// ApplicationLogger.h - General application logging for 2FA Credential Provider
//

#pragma once

#include <windows.h>
#include <string>
#include <memory>
#include <vector>

enum class LogLevel {
    Debug = 0,
    Info = 1,
    Warning = 2,
    Error = 3
};

class ApplicationLogger {
public:
    static ApplicationLogger& GetInstance();

    // Initialize logger with configuration
    bool Initialize();

    // Main logging methods
    void LogDebug(const std::wstring& message, const std::wstring& component = L"");
    void LogInfo(const std::wstring& message, const std::wstring& component = L"");
    void LogWarning(const std::wstring& message, const std::wstring& component = L"");
    void LogError(const std::wstring& message, const std::wstring& component = L"");

    // Generic log method with level
    void Log(LogLevel level, const std::wstring& message, const std::wstring& component = L"");

    // Set minimum log level (filters out messages below this level)
    void SetLogLevel(LogLevel level);

    // Enable/disable debug output
    void SetDebugOutput(bool enabled);

    // Enable/disable file output
    void SetFileOutput(bool enabled);

    // Set custom log file path
    void SetLogFilePath(const std::wstring& path);

    // Force flush any buffered log entries
    void Flush();
    
    // Remote logging methods
    void SendLogsToServer();
    void BufferLogForServer(LogLevel level, const std::wstring& message, const std::wstring& component);

private:
    ApplicationLogger() = default;
    ~ApplicationLogger() = default;
    ApplicationLogger(const ApplicationLogger&) = delete;
    ApplicationLogger& operator=(const ApplicationLogger&) = delete;

    bool WriteToFile(const std::wstring& message);
    void WriteToDebugOutput(const std::wstring& message);
    std::wstring FormatLogMessage(LogLevel level, const std::wstring& message, const std::wstring& component);
    std::wstring LogLevelToString(LogLevel level);
    void EnsureLogDirectoryExists();

    bool initialized_ = false;
    LogLevel minLogLevel_ = LogLevel::Info;
    bool debugOutputEnabled_ = true;
    bool fileOutputEnabled_ = true;
    std::wstring logFilePath_ = L"C:\\ProgramData\\YourCompany\\2FA\\logs\\application.log";
    
    // Remote logging buffer
    struct LogEntry {
        LogLevel level;
        std::wstring message;
        std::wstring component;
        std::wstring timestamp;
    };
    std::vector<LogEntry> logBuffer_;
    size_t maxBufferSize_ = 100;
};