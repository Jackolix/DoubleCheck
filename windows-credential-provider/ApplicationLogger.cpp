//
// ApplicationLogger.cpp - Application logging implementation
//

#include "ApplicationLogger.h"
#include "ConfigService.h"
#include "NetworkService.h"
#include <shlobj.h>
#include <iomanip>
#include <sstream>
#include <fstream>

ApplicationLogger& ApplicationLogger::GetInstance() {
    static ApplicationLogger instance;
    return instance;
}

bool ApplicationLogger::Initialize() {
    if (initialized_) return true;

    try {
        // Get configuration from ConfigService if available
        ConfigService& config = ConfigService::GetInstance();
        const TwoFAConfig& cfg = config.GetConfig();

        // Set log level based on config
        if (cfg.logging.level == L"debug") {
            minLogLevel_ = LogLevel::Debug;
        } else if (cfg.logging.level == L"info") {
            minLogLevel_ = LogLevel::Info;
        } else if (cfg.logging.level == L"warn") {
            minLogLevel_ = LogLevel::Warning;
        } else if (cfg.logging.level == L"error") {
            minLogLevel_ = LogLevel::Error;
        }

        // Use separate application log file
        std::wstring baseLogPath = cfg.logging.local_file;
        size_t lastSlash = baseLogPath.find_last_of(L'\\');
        if (lastSlash != std::wstring::npos) {
            std::wstring directory = baseLogPath.substr(0, lastSlash);
            logFilePath_ = directory + L"\\application.log";
        }

        EnsureLogDirectoryExists();
        initialized_ = true;

        // Log initialization
        LogInfo(L"ApplicationLogger initialized", L"Logger");
        return true;
    }
    catch (...) {
        // Fallback to default settings
        EnsureLogDirectoryExists();
        initialized_ = true;
        LogWarning(L"ApplicationLogger initialized with default settings", L"Logger");
        return true;
    }
}

void ApplicationLogger::LogDebug(const std::wstring& message, const std::wstring& component) {
    Log(LogLevel::Debug, message, component);
}

void ApplicationLogger::LogInfo(const std::wstring& message, const std::wstring& component) {
    Log(LogLevel::Info, message, component);
}

void ApplicationLogger::LogWarning(const std::wstring& message, const std::wstring& component) {
    Log(LogLevel::Warning, message, component);
}

void ApplicationLogger::LogError(const std::wstring& message, const std::wstring& component) {
    Log(LogLevel::Error, message, component);
}

void ApplicationLogger::Log(LogLevel level, const std::wstring& message, const std::wstring& component) {
    // Filter based on minimum log level
    if (level < minLogLevel_) {
        return;
    }

    try {
        std::wstring formattedMessage = FormatLogMessage(level, message, component);

        if (debugOutputEnabled_) {
            WriteToDebugOutput(formattedMessage);
        }

        if (fileOutputEnabled_) {
            WriteToFile(formattedMessage);
        }
        
        // Buffer for remote logging if enabled
        ConfigService& config = ConfigService::GetInstance();
        if (config.GetConfig().logging.send_to_server) {
            BufferLogForServer(level, message, component);
        }
    }
    catch (...) {
        // Failsafe: at least try to write to debug output
        OutputDebugStringW(L"[APP-LOG] Logging failed for message\n");
    }
}

void ApplicationLogger::SetLogLevel(LogLevel level) {
    minLogLevel_ = level;
}

void ApplicationLogger::SetDebugOutput(bool enabled) {
    debugOutputEnabled_ = enabled;
}

void ApplicationLogger::SetFileOutput(bool enabled) {
    fileOutputEnabled_ = enabled;
}

void ApplicationLogger::SetLogFilePath(const std::wstring& path) {
    logFilePath_ = path;
    EnsureLogDirectoryExists();
}

void ApplicationLogger::Flush() {
    // For future use if we implement buffering
}

bool ApplicationLogger::WriteToFile(const std::wstring& message) {
    if (logFilePath_.empty()) return false;

    try {
        std::wofstream logFile(logFilePath_.c_str(), std::ios::app);
        if (logFile.is_open()) {
            logFile << message << L"\n";
            logFile.close();
            return true;
        }
    }
    catch (...) {
        // Failed to write to file
    }
    return false;
}

void ApplicationLogger::WriteToDebugOutput(const std::wstring& message) {
    std::wstring debugMessage = L"[APP] " + message + L"\n";
    OutputDebugStringW(debugMessage.c_str());
}

std::wstring ApplicationLogger::FormatLogMessage(LogLevel level, const std::wstring& message, const std::wstring& component) {
    // Get current timestamp
    SYSTEMTIME st;
    GetLocalTime(&st);

    std::wstringstream formattedMessage;
    formattedMessage << L"["
        << std::setfill(L'0') << std::setw(4) << st.wYear << L"-"
        << std::setfill(L'0') << std::setw(2) << st.wMonth << L"-"
        << std::setfill(L'0') << std::setw(2) << st.wDay << L" "
        << std::setfill(L'0') << std::setw(2) << st.wHour << L":"
        << std::setfill(L'0') << std::setw(2) << st.wMinute << L":"
        << std::setfill(L'0') << std::setw(2) << st.wSecond << L"] ";

    formattedMessage << L"[" << LogLevelToString(level) << L"] ";

    if (!component.empty()) {
        formattedMessage << L"[" << component << L"] ";
    }

    formattedMessage << message;

    return formattedMessage.str();
}

std::wstring ApplicationLogger::LogLevelToString(LogLevel level) {
    switch (level) {
        case LogLevel::Debug:   return L"DEBUG";
        case LogLevel::Info:    return L"INFO";
        case LogLevel::Warning: return L"WARN";
        case LogLevel::Error:   return L"ERROR";
        default:                return L"UNKNOWN";
    }
}

void ApplicationLogger::EnsureLogDirectoryExists() {
    if (logFilePath_.empty()) return;

    std::wstring logPath = logFilePath_;
    size_t lastSlash = logPath.find_last_of(L'\\');
    if (lastSlash != std::wstring::npos) {
        std::wstring directory = logPath.substr(0, lastSlash);
        SHCreateDirectoryExW(NULL, directory.c_str(), NULL);
    }
}

void ApplicationLogger::BufferLogForServer(LogLevel level, const std::wstring& message, const std::wstring& component) {
    try {
        // Get current timestamp
        SYSTEMTIME st;
        GetLocalTime(&st);
        
        std::wstringstream timestampStream;
        timestampStream << std::setfill(L'0') << std::setw(4) << st.wYear << L"-"
            << std::setfill(L'0') << std::setw(2) << st.wMonth << L"-"
            << std::setfill(L'0') << std::setw(2) << st.wDay << L"T"
            << std::setfill(L'0') << std::setw(2) << st.wHour << L":"
            << std::setfill(L'0') << std::setw(2) << st.wMinute << L":"
            << std::setfill(L'0') << std::setw(2) << st.wSecond << L"Z";

        LogEntry entry;
        entry.level = level;
        entry.message = message;
        entry.component = component;
        entry.timestamp = timestampStream.str();

        // Add to buffer
        logBuffer_.push_back(entry);

        // Check buffer size and send if needed
        ConfigService& config = ConfigService::GetInstance();
        if (logBuffer_.size() >= config.GetConfig().logging.buffer_size) {
            SendLogsToServer();
        }
    }
    catch (...) {
        // Silent failure for remote logging buffer
    }
}

void ApplicationLogger::SendLogsToServer() {
    if (logBuffer_.empty()) {
        return;
    }

    try {
        // Check if we have network connectivity
        ConfigService& config = ConfigService::GetInstance();
        if (!config.IsNetworkConfigAvailable()) {
            // Network not available, keep logs in buffer
            return;
        }

        // Build JSON payload for logs
        std::wstringstream jsonPayload;
        auto escape = [](const std::wstring& in) {
            std::wstring out;
            for (wchar_t c : in) {
                switch (c) {
                    case L'"': out += L"\\\""; break;
                    case L'\\': out += L"\\\\"; break;
                    case L'\n': out += L"\\n"; break;
                    case L'\r': out += L"\\r"; break;
                    case L'\t': out += L"\\t"; break;
                    default:
                        if (c < 0x20) { wchar_t buf[8]; swprintf_s(buf, L"\\u%04X", (unsigned)c); out += buf; }
                        else out += c;
                }
            }
            return out;
        };
        jsonPayload << L"{\"entries\":[";

        for (size_t i = 0; i < logBuffer_.size() && i < 500; ++i) {
            if (i > 0) jsonPayload << L",";

            const LogEntry& entry = logBuffer_[i];
            jsonPayload << L"{"
                       << L"\"at\":\"" << escape(entry.timestamp) << L"\","
                       << L"\"level\":\"" << escape(LogLevelToString(entry.level)) << L"\","
                       << L"\"message\":\"" << escape(L"[" + entry.component + L"] " + entry.message).substr(0, 3900) << L"\""
                       << L"}";
        }

        jsonPayload << L"]}";

        // Send to server via NetworkService
        NetworkService& networkService = NetworkService::GetInstance();
        if (networkService.SendLogsToServer(jsonPayload.str())) {
            // Successfully sent logs, clear buffer
            logBuffer_.clear();
            OutputDebugStringW(L"[APP-LOG] Logs sent to server successfully\n");
        } else {
            OutputDebugStringW(L"[APP-LOG] Failed to send logs to server\n");
        }
    }
    catch (...) {
        OutputDebugStringW(L"[APP-LOG] Exception while sending logs to server\n");
    }
}