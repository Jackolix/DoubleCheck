#include "ConfigService.h"
#include <iostream>
#include <sstream>
#include <vector>
#include <regex>
#include <rpc.h>

#pragma comment(lib, "rpcrt4.lib")

const std::string ConfigService::REGISTRY_KEY_PATH = "SOFTWARE\\DoubleCheck\\2FA";

ConfigService& ConfigService::GetInstance() {
    static ConfigService instance;
    return instance;
}

bool ConfigService::Initialize() {
    if (initialized_) return true;

    // Try to load from registry first
    if (!LoadFromRegistry()) {
        // If registry read fails, use defaults
        CreateDefaultConfig();
    }

    // Generate machine GUID if not set
    if (config_.machine.guid.empty()) {
        config_.machine.guid = GenerateMachineGUID();
    }

    initialized_ = true;
    return true;
}

bool ConfigService::ValidateConfiguration() {
    return true; //TODO TESTING
    HKEY hKey;
    LONG result = RegOpenKeyExA(HKEY_LOCAL_MACHINE, REGISTRY_KEY_PATH.c_str(), 0, KEY_READ, &hKey);

    // Registry key must exist
    if (result != ERROR_SUCCESS) {
        std::cout << "[ConfigService] Validation failed: Registry key does not exist" << std::endl;
        return false;
    }

    // Check if ServerEndpoint exists and is not empty
    std::string serverEndpoint;
    DWORD dataSize = 0;
    DWORD type = REG_SZ;

    int wideLen = MultiByteToWideChar(CP_UTF8, 0, "ServerEndpoint", -1, nullptr, 0);
    if (wideLen <= 0) {
        RegCloseKey(hKey);
        return false;
    }

    std::vector<wchar_t> wideValueName(wideLen);
    MultiByteToWideChar(CP_UTF8, 0, "ServerEndpoint", -1, wideValueName.data(), wideLen);

    LONG queryResult = RegQueryValueExW(hKey, wideValueName.data(), nullptr, &type, nullptr, &dataSize);
    if (queryResult != ERROR_SUCCESS || type != REG_SZ || dataSize <= sizeof(wchar_t)) {
        std::cout << "[ConfigService] Validation failed: ServerEndpoint not set or empty" << std::endl;
        RegCloseKey(hKey);
        return false;
    }

    // Check if MachineClientSecret exists and is not empty
    wideLen = MultiByteToWideChar(CP_UTF8, 0, "MachineClientSecret", -1, nullptr, 0);
    if (wideLen <= 0) {
        RegCloseKey(hKey);
        return false;
    }

    wideValueName.resize(wideLen);
    MultiByteToWideChar(CP_UTF8, 0, "MachineClientSecret", -1, wideValueName.data(), wideLen);

    dataSize = 0;
    queryResult = RegQueryValueExW(hKey, wideValueName.data(), nullptr, &type, nullptr, &dataSize);
    if (queryResult != ERROR_SUCCESS || type != REG_SZ || dataSize <= sizeof(wchar_t)) {
        std::cout << "[ConfigService] Validation failed: MachineClientSecret (machine key) not set or empty" << std::endl;
        RegCloseKey(hKey);
        return false;
    }

    RegCloseKey(hKey);
    std::cout << "[ConfigService] Validation passed: All required configuration present" << std::endl;
    return true;
}

const RegisterUIConfig& ConfigService::GetConfig() const {
    return config_;
}

std::string ConfigService::GetServerHost() const {
    return config_.server.host;
}

int ConfigService::GetServerPort() const {
    return config_.server.port;
}

std::string ConfigService::GetServerPath() const {
    return config_.server.path;
}

bool ConfigService::UseHttps() const {
    return config_.server.useHttps;
}

int ConfigService::GetTimeoutMs() const {
    return config_.server.timeoutMs;
}

std::string ConfigService::GetMachineGUID() const {
    return config_.machine.guid;
}

std::string ConfigService::GetClientSecret() const {
    return config_.machine.clientSecret;
}

bool ConfigService::LoadFromRegistry() {
    HKEY hKey;
    LONG result = RegOpenKeyExA(HKEY_LOCAL_MACHINE, REGISTRY_KEY_PATH.c_str(), 0, KEY_READ, &hKey);

    if (result != ERROR_SUCCESS) {
        std::cout << "[ConfigService] Registry key not found, using defaults" << std::endl;
        return false;
    }

    // Read server endpoint
    std::string endpoint;
    if (ReadRegistryString(hKey, "ServerEndpoint", endpoint, "http://localhost:8080/api/v1")) {
        config_.server.endpoint = endpoint;
        ParseEndpoint(endpoint);
    }

    // Read timeout
    DWORD timeout;
    if (ReadRegistryDWORD(hKey, "TimeoutMs", timeout, 30000)) {
        config_.server.timeoutMs = static_cast<int>(timeout);
    }

    // Read machine identification
    ReadRegistryString(hKey, "MachineGUID", config_.machine.guid, "");
    ReadRegistryString(hKey, "MachineClientSecret", config_.machine.clientSecret, "");

    RegCloseKey(hKey);

    std::cout << "[ConfigService] Configuration loaded from registry" << std::endl;
    std::cout << "[ConfigService] Server: " << config_.server.host << ":" << config_.server.port << config_.server.path << std::endl;

    return true;
}

void ConfigService::CreateDefaultConfig() {
    config_.server.endpoint = "http://localhost:8080/api/v1";
    config_.server.host = "localhost";
    config_.server.port = 8080;
    config_.server.path = "/api/v1";
    config_.server.useHttps = false;
    config_.server.timeoutMs = 30000;

    // Machine identification will be generated on first use
    config_.machine.guid = "";
    config_.machine.hostname = "";
    config_.machine.clientSecret = "";

    std::cout << "[ConfigService] Using default configuration" << std::endl;
}

bool ConfigService::ReadRegistryString(HKEY hKey, const std::string& valueName, std::string& result, const std::string& defaultValue) {
    DWORD dataSize = 0;
    DWORD type = REG_SZ;

    // Convert value name to wide string
    int wideLen = MultiByteToWideChar(CP_UTF8, 0, valueName.c_str(), -1, nullptr, 0);
    if (wideLen <= 0) return false;

    std::vector<wchar_t> wideValueName(wideLen);
    MultiByteToWideChar(CP_UTF8, 0, valueName.c_str(), -1, wideValueName.data(), wideLen);

    // Get the size needed
    LONG queryResult = RegQueryValueExW(hKey, wideValueName.data(), nullptr, &type, nullptr, &dataSize);
    if (queryResult != ERROR_SUCCESS || type != REG_SZ) {
        result = defaultValue;
        return false;
    }

    // Read the actual value
    std::vector<wchar_t> wideBuffer(dataSize / sizeof(wchar_t));
    LONG readResult = RegQueryValueExW(hKey, wideValueName.data(), nullptr, &type,
                                      reinterpret_cast<LPBYTE>(wideBuffer.data()), &dataSize);

    if (readResult == ERROR_SUCCESS) {
        // Convert back to UTF-8
        int utf8Len = WideCharToMultiByte(CP_UTF8, 0, wideBuffer.data(), -1, nullptr, 0, nullptr, nullptr);
        if (utf8Len > 0) {
            std::vector<char> utf8Buffer(utf8Len);
            WideCharToMultiByte(CP_UTF8, 0, wideBuffer.data(), -1, utf8Buffer.data(), utf8Len, nullptr, nullptr);
            result = std::string(utf8Buffer.data());
            return true;
        }
    }

    result = defaultValue;
    return false;
}

bool ConfigService::ReadRegistryDWORD(HKEY hKey, const std::string& valueName, DWORD& result, DWORD defaultValue) {
    DWORD dataSize = sizeof(DWORD);
    DWORD type = REG_DWORD;

    // Convert value name to wide string
    int wideLen = MultiByteToWideChar(CP_UTF8, 0, valueName.c_str(), -1, nullptr, 0);
    if (wideLen <= 0) return false;

    std::vector<wchar_t> wideValueName(wideLen);
    MultiByteToWideChar(CP_UTF8, 0, valueName.c_str(), -1, wideValueName.data(), wideLen);

    LONG queryResult = RegQueryValueExW(hKey, wideValueName.data(), nullptr, &type,
                                       reinterpret_cast<LPBYTE>(&result), &dataSize);

    if (queryResult == ERROR_SUCCESS && type == REG_DWORD) {
        return true;
    }

    result = defaultValue;
    return false;
}

void ConfigService::ParseEndpoint(const std::string& endpoint) {
    // Simple URL parsing - extract protocol, host, port, and path
    try {
        std::regex urlRegex(R"(^(https?)://([^:/]+)(?::(\d+))?(/.*)?$)");
        std::smatch matches;

        if (std::regex_match(endpoint, matches, urlRegex)) {
            // Protocol
            config_.server.useHttps = (matches[1].str() == "https");

            // Host
            config_.server.host = matches[2].str();

            // Port
            if (matches[3].matched) {
                config_.server.port = std::stoi(matches[3].str());
            } else {
                config_.server.port = config_.server.useHttps ? 443 : 80;
            }

            // Path
            if (matches[4].matched) {
                config_.server.path = matches[4].str();
            } else {
                config_.server.path = "/";
            }

            std::cout << "[ConfigService] Parsed endpoint - Host: " << config_.server.host
                     << ", Port: " << config_.server.port
                     << ", Path: " << config_.server.path
                     << ", HTTPS: " << (config_.server.useHttps ? "true" : "false") << std::endl;
        } else {
            std::cout << "[ConfigService] Failed to parse endpoint URL: " << endpoint << std::endl;
            CreateDefaultConfig();
        }
    } catch (const std::exception& e) {
        std::cout << "[ConfigService] Exception parsing endpoint: " << e.what() << std::endl;
        CreateDefaultConfig();
    }
}

std::string ConfigService::GenerateMachineGUID() {
    UUID uuid;
    RPC_STATUS status = UuidCreate(&uuid);

    if (status == RPC_S_OK || status == RPC_S_UUID_LOCAL_ONLY) {
        RPC_CSTR uuidString;
        status = UuidToStringA(&uuid, &uuidString);

        if (status == RPC_S_OK) {
            std::string guidStr(reinterpret_cast<char*>(uuidString));
            RpcStringFreeA(&uuidString);

            std::cout << "[ConfigService] Generated new machine GUID: " << guidStr << std::endl;
            return guidStr;
        }
    }

    // Fallback to a simple timestamp-based ID
    std::string fallbackId = "registerui-" + std::to_string(GetTickCount64());
    std::cout << "[ConfigService] Using fallback machine ID: " << fallbackId << std::endl;
    return fallbackId;
}