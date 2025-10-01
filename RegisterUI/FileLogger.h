#pragma once

#include <windows.h>
#include <shlobj.h>
#include <string>
#include <fstream>
#include <mutex>

#pragma comment(lib, "shell32.lib")

enum class LogLevel {
    Debug = 0,
    Info = 1,
    Warning = 2,
    Error = 3
};

class FileLogger {
public:
    static FileLogger& GetInstance();

    // Initialize logger with configuration from registry
    bool Initialize();

    // Main logging methods
    void LogDebug(const std::string& message, const std::string& component = "");
    void LogInfo(const std::string& message, const std::string& component = "");
    void LogWarning(const std::string& message, const std::string& component = "");
    void LogError(const std::string& message, const std::string& component = "");

    // Generic log method with level
    void Log(LogLevel level, const std::string& message, const std::string& component = "");

    // Check if logging is enabled for this level
    bool IsLevelEnabled(LogLevel level) const;

    // Force flush any buffered log entries
    void Flush();

private:
    FileLogger() = default;
    ~FileLogger();
    FileLogger(const FileLogger&) = delete;
    FileLogger& operator=(const FileLogger&) = delete;

    // Configuration loading
    bool LoadConfigFromRegistry();
    void CreateDefaultRegistryConfig();
    bool ReadRegistryString(HKEY hKey, const std::string& valueName, std::string& result, const std::string& defaultValue = "");
    LogLevel StringToLogLevel(const std::string& levelStr);
    std::string LogLevelToString(LogLevel level);

    // File operations
    bool WriteToFile(const std::string& message);
    std::string FormatLogMessage(LogLevel level, const std::string& message, const std::string& component);
    std::string GetTimestamp();
    void EnsureLogDirectoryExists();

    // Configuration
    bool initialized_ = false;
    LogLevel minLogLevel_ = LogLevel::Info;
    bool fileOutputEnabled_ = true;
    std::string logFilePath_ = "C:\\ProgramData\\YourCompany\\2FA\\logs\\registerui.log";

    // Thread safety
    std::mutex logMutex_;
    std::ofstream logFile_;

    static const std::string REGISTRY_KEY_PATH;
};