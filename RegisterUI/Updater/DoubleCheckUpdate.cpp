// DoubleCheckUpdate.exe keeps the client up to date. Task Scheduler runs it as
// SYSTEM (see Register below). It asks the DoubleCheck server whether this
// machine should install an update, downloads the MSI and installs it.
//
//   DoubleCheckUpdate.exe             check, unless the last check was just now
//   DoubleCheckUpdate.exe /now        check right away
//   DoubleCheckUpdate.exe /register   create the scheduled task  (the MSI)
//   DoubleCheckUpdate.exe /unregister delete it                  (the MSI)
//
// What is installed runs as SYSTEM on every machine, so the server is not
// trusted with it: the update comes with a manifest (version, size and SHA-256
// of the MSI) that is signed with a key only the maintainer has. The public
// keys are in this program (update-keys.pem). Older versions are refused here
// and by the MSI.
//
// Everything is kept in the Update folder next to this program, which only
// administrators can open: update.log, msi.log and the MSI itself.

#include <windows.h>
#include <winhttp.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <taskschd.h>
#include <stdio.h>
#include <string>
#include <vector>
#include "../../windows-credential-provider/version.h"

namespace {

const wchar_t kSettingsKey[] = L"SOFTWARE\\DoubleCheck\\2FA";
const wchar_t kUpdateKey[] = L"SOFTWARE\\DoubleCheck\\Update";
const wchar_t kProviderKey[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Authentication\\Credential Providers\\{5fd3d285-0dd9-4362-8855-e0abaacd4af6}";
const wchar_t kFilterKey[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Authentication\\Credential Provider Filters\\{ee577068-fb7d-4be2-9f2e-2153b13f415c}";
const wchar_t kTaskName[] = L"DoubleCheck Update";

const DWORD kTaskMinutes = 15;             // how often the task runs
const DWORD kMaxDelayMs = 2 * 60 * 1000;   // so that not all machines ask in the same second
const DWORD kMaxMsiBytes = 256 * 1024 * 1024;
const DWORD kMsiexecTimeoutMs = 60 * 60 * 1000;
const LONGLONG kMaxLogBytes = 1024 * 1024;

std::wstring g_folder;  // the Update folder, without a backslash at the end

// ------------------------------------------------------------------ helpers

std::string Utf8(const std::wstring& text)
{
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(length, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), length, nullptr, nullptr);
    return out;
}

void Log(const std::wstring& message)
{
    const std::wstring path = g_folder + L"\\update.log";
    HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;
    LARGE_INTEGER size = {};
    if (GetFileSizeEx(file, &size) && size.QuadPart > kMaxLogBytes)
    {
        CloseHandle(file);
        MoveFileExW(path.c_str(), (path + L".old").c_str(), MOVEFILE_REPLACE_EXISTING);
        file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return;
    }
    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t time[64];
    swprintf_s(time, L"%04d-%02d-%02d %02d:%02d:%02d ", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    const std::string line = Utf8(time + message + L"\r\n");
    DWORD written = 0;
    WriteFile(file, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
    CloseHandle(file);
}

std::wstring ErrorText(DWORD code)
{
    wchar_t text[512] = L"";
    DWORD length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code, 0, text, ARRAYSIZE(text), nullptr);
    while (length > 0 && text[length - 1] <= L' ')
        text[--length] = L'\0';
    return std::to_wstring(code) + (length ? L" (" + std::wstring(text) + L")" : L"");
}

std::wstring ReadString(const wchar_t* key, const wchar_t* name)
{
    wchar_t value[2048];
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, value, &size) != ERROR_SUCCESS)
        return L"";
    return value;
}

ULONGLONG ReadNumber(const wchar_t* key, const wchar_t* name, ULONGLONG fallback)
{
    ULONGLONG value = 0;
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_DWORD | RRF_RT_REG_QWORD | RRF_SUBKEY_WOW6464KEY, nullptr, &value, &size) != ERROR_SUCCESS)
        return fallback;
    return value;
}

void WriteNumber(const wchar_t* name, ULONGLONG value)
{
    RegSetKeyValueW(HKEY_LOCAL_MACHINE, kUpdateKey, name, REG_QWORD, &value, sizeof(value));
}

ULONGLONG NowSeconds()
{
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    return ((static_cast<ULONGLONG>(now.dwHighDateTime) << 32) | now.dwLowDateTime) / 10000000;
}

std::wstring OwnPath()
{
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    return length > 0 && length < ARRAYSIZE(path) ? path : L"";
}

std::wstring FolderOf(const std::wstring& path) { return path.substr(0, path.find_last_of(L'\\')); }

// One updater at a time: a file in the folder that only administrators can open
// is the lock. A named mutex would not do, because any user could hold it.
HANDLE TakeLock(DWORD waitMs)
{
    const std::wstring path = g_folder + L"\\update.lock";
    for (DWORD waited = 0;; waited += 500)
    {
        HANDLE lock = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (lock != INVALID_HANDLE_VALUE || GetLastError() != ERROR_SHARING_VIOLATION || waited >= waitMs)
            return lock;
        Sleep(500);
    }
}

// Starts a program with its full path.
bool Start(const std::wstring& path, const std::wstring& arguments, PROCESS_INFORMATION* process)
{
    std::wstring commandLine = L"\"" + path + L"\" " + arguments;
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    return CreateProcessW(path.c_str(), commandLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, process) != FALSE;
}

// ------------------------------------------------------------ the server

struct Server
{
    bool https = true;
    std::wstring host, path, credential;
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
};

bool ReadServer(Server& server)
{
    const std::wstring endpoint = ReadString(kSettingsKey, L"ServerEndpoint");
    server.credential = ReadString(kSettingsKey, L"MachineClientSecret");
    if (server.credential.empty())
        return false;  // not registered yet

    wchar_t host[256], path[1024];
    URL_COMPONENTSW url = {};
    url.dwStructSize = sizeof(url);
    url.lpszHostName = host;
    url.dwHostNameLength = ARRAYSIZE(host);
    url.lpszUrlPath = path;
    url.dwUrlPathLength = ARRAYSIZE(path);
    if (!WinHttpCrackUrl(endpoint.c_str(), 0, 0, &url))
    {
        Log(L"The server address is not valid: " + endpoint);
        return false;
    }
    server.https = url.nScheme == INTERNET_SCHEME_HTTPS;
    server.host = host;
    server.port = url.nPort;
    server.path = path;
    while (!server.path.empty() && server.path.back() == L'/')
        server.path.pop_back();
    if (server.path.empty())
        server.path = L"/api/v1";
    // As in NetworkService::Initialize: plain HTTP would show the machine credential
    if (!server.https && _wcsicmp(host, L"localhost") != 0 && wcscmp(host, L"[::1]") != 0 && wcsncmp(host, L"127.", 4) != 0)
    {
        Log(L"Refusing plain HTTP to " + server.host + L": the server address must start with https://");
        return false;
    }
    return true;
}

// Sends a request (GET without a body) and returns the HTTP status, or 0 with
// the reason in error.
DWORD Request(const Server& server, const wchar_t* path, const std::string* body, DWORD maxBytes, std::vector<BYTE>& answer, std::wstring& error)
{
    answer.clear();
    DWORD status = 0;
    HINTERNET session = WinHttpOpen(L"DoubleCheck-Update/" CLIENT_VERSION, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    HINTERNET connection = session ? WinHttpConnect(session, server.host.c_str(), server.port, 0) : nullptr;
    HINTERNET request = connection ? WinHttpOpenRequest(connection, body ? L"POST" : L"GET", (server.path + path).c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, server.https ? WINHTTP_FLAG_SECURE : 0) : nullptr;
    if (request)
    {
        WinHttpSetTimeouts(request, 10000, 10000, 30000, 60000);
        DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;  // the credential is for this server only
        WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never));
        const std::wstring headers = L"Authorization: Bearer " + server.credential + L"\r\nContent-Type: application/json\r\n";
        DWORD size = sizeof(status);
        const DWORD length = body ? static_cast<DWORD>(body->size()) : 0;
        if (WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(headers.size()), body ? const_cast<char*>(body->data()) : nullptr, length, length, 0) &&
            WinHttpReceiveResponse(request, nullptr) &&
            WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX))
        {
            for (;;)
            {
                BYTE buffer[64 * 1024];
                DWORD read = 0;
                if (!WinHttpReadData(request, buffer, sizeof(buffer), &read))
                {
                    status = 0;
                    break;
                }
                if (read == 0)
                    break;
                if (answer.size() + read > maxBytes)
                {
                    SetLastError(ERROR_FILE_TOO_LARGE);
                    status = 0;
                    break;
                }
                answer.insert(answer.end(), buffer, buffer + read);
            }
        }
        else
            status = 0;
    }
    if (status == 0)
        error = ErrorText(GetLastError());
    if (request) WinHttpCloseHandle(request);
    if (connection) WinHttpCloseHandle(connection);
    if (session) WinHttpCloseHandle(session);
    return status;
}

std::string JsonString(const std::wstring& text)
{
    std::string out = "\"";
    for (const char c : Utf8(text))
    {
        if (c == '"' || c == '\\')
            out += '\\';
        out += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
    }
    return out + "\"";
}

// The bytes of a base64 value in the server's answer. Base64 has no characters
// that JSON escapes.
std::string JsonBytes(const std::string& json, const char* name)
{
    const std::string start = "\"" + std::string(name) + "\":\"";
    const size_t from = json.find(start);
    if (from == std::string::npos)
        return "";
    const size_t begin = from + start.size(), end = json.find('"', begin);
    if (end == std::string::npos)
        return "";
    DWORD size = 0;
    if (!CryptStringToBinaryA(json.data() + begin, static_cast<DWORD>(end - begin), CRYPT_STRING_BASE64, nullptr, &size, nullptr, nullptr) || size == 0)
        return "";
    std::string out(size, '\0');
    if (!CryptStringToBinaryA(json.data() + begin, static_cast<DWORD>(end - begin), CRYPT_STRING_BASE64, reinterpret_cast<BYTE*>(out.data()), &size, nullptr, nullptr))
        return "";
    out.resize(size);
    return out;
}

int JsonNumber(const std::string& json, const char* name, int fallback)
{
    const std::string start = "\"" + std::string(name) + "\":";
    const size_t from = json.find(start);
    const int value = from == std::string::npos ? 0 : atoi(json.c_str() + from + start.size());
    return value > 0 ? value : fallback;
}

// Tells the server which client this machine has, and that an update failed if
// failedVersion is set. Returns the server's answer, or "" without one.
std::string CheckIn(const Server& server, const std::wstring& failedVersion, const std::wstring& failure)
{
    std::string body = "{\"client_version\":" + JsonString(CLIENT_VERSION);
    if (!failedVersion.empty())
        body += ",\"failed_version\":" + JsonString(failedVersion) + ",\"error\":" + JsonString(failure.substr(0, 400));
    body += "}";
    std::vector<BYTE> answer;
    std::wstring error;
    const DWORD status = Request(server, L"/client/update", &body, 1024 * 1024, answer, error);
    if (status != 200)
    {
        Log(L"The server did not answer the check: " + (status ? L"HTTP " + std::to_wstring(status) : error));
        return "";
    }
    return std::string(answer.begin(), answer.end());
}

// ---------------------------------------------------------- the signature

bool Sha256(const void* data, size_t size, BYTE (&hash)[32])
{
    return BCRYPT_SUCCESS(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, static_cast<BYTE*>(const_cast<void*>(data)), static_cast<ULONG>(size), hash, sizeof(hash)));
}

bool VerifyWith(const std::string& pem, BYTE (&hash)[32], const std::string& signature)
{
    BYTE der[2048];
    DWORD derSize = sizeof(der);
    if (!CryptStringToBinaryA(pem.data(), static_cast<DWORD>(pem.size()), CRYPT_STRING_BASE64HEADER, der, &derSize, nullptr, nullptr))
        return false;
    CERT_PUBLIC_KEY_INFO* info = nullptr;
    DWORD infoSize = 0;
    if (!CryptDecodeObjectEx(X509_ASN_ENCODING, X509_PUBLIC_KEY_INFO, der, derSize, CRYPT_DECODE_ALLOC_FLAG, nullptr, &info, &infoSize))
        return false;
    BCRYPT_KEY_HANDLE key = nullptr;
    bool valid = false;
    if (CryptImportPublicKeyInfoEx2(X509_ASN_ENCODING, info, 0, nullptr, &key))
    {
        BCRYPT_PKCS1_PADDING_INFO padding = { BCRYPT_SHA256_ALGORITHM };
        valid = BCRYPT_SUCCESS(BCryptVerifySignature(key, &padding, hash, sizeof(hash),
            reinterpret_cast<BYTE*>(const_cast<char*>(signature.data())), static_cast<ULONG>(signature.size()), BCRYPT_PAD_PKCS1));
        BCryptDestroyKey(key);
    }
    LocalFree(info);
    return valid;
}

// Whether one of the keys in update-keys.pem made the signature.
bool IsSigned(const std::string& manifest, const std::string& signature)
{
    HRSRC resource = FindResourceW(nullptr, L"UPDATE_KEYS", RT_RCDATA);
    HGLOBAL loaded = resource ? LoadResource(nullptr, resource) : nullptr;
    const char* data = loaded ? static_cast<const char*>(LockResource(loaded)) : nullptr;
    BYTE hash[32];
    if (!data || !Sha256(manifest.data(), manifest.size(), hash))
        return false;
    const std::string keys(data, SizeofResource(nullptr, resource));
    const std::string begin = "-----BEGIN PUBLIC KEY-----", end = "-----END PUBLIC KEY-----";
    for (size_t from = keys.find(begin); from != std::string::npos; from = keys.find(begin, from + 1))
    {
        const size_t to = keys.find(end, from);
        if (to != std::string::npos && VerifyWith(keys.substr(from, to + end.size() - from), hash, signature))
            return true;
    }
    return false;
}

struct Manifest
{
    unsigned version[3] = {};
    unsigned size = 0;
    std::string sha256;

    std::wstring Version() const
    {
        return std::to_wstring(version[0]) + L"." + std::to_wstring(version[1]) + L"." + std::to_wstring(version[2]);
    }
};

// Reads a manifest (server/internal/clientmsi): exactly this text, nothing else.
bool ParseManifest(const std::string& text, Manifest& manifest)
{
    char sha256[65] = "", exact[256];
    if (sscanf_s(text.c_str(), "DoubleCheck client update 1\nversion %u.%u.%u\nsize %u\nsha256 %64[0-9a-f]",
        &manifest.version[0], &manifest.version[1], &manifest.version[2], &manifest.size, sha256, static_cast<unsigned>(sizeof(sha256))) != 5)
        return false;
    manifest.sha256 = sha256;
    sprintf_s(exact, "DoubleCheck client update 1\nversion %u.%u.%u\nsize %u\nsha256 %s\n",
        manifest.version[0], manifest.version[1], manifest.version[2], manifest.size, sha256);
    return text == exact && manifest.sha256.size() == 64 && manifest.size > 0 && manifest.size <= kMaxMsiBytes;
}

bool IsNewer(const Manifest& manifest)
{
    const unsigned own[3] = { CLIENT_VERSION_MAJOR, CLIENT_VERSION_MINOR, CLIENT_VERSION_PATCH };
    for (int i = 0; i < 3; i++)
    {
        if (manifest.version[i] != own[i])
            return manifest.version[i] > own[i];
    }
    return false;
}

// ------------------------------------------------------------- installing

// An administrator took DoubleCheck out of the sign-in (disable-doublecheck.cmd).
// Installing the MSI would put it back, and lock everybody out again.
bool IsSwitchedOff()
{
    HKEY filter = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kFilterKey, 0, KEY_READ | KEY_WOW64_64KEY, &filter) != ERROR_SUCCESS)
        return true;
    RegCloseKey(filter);
    return ReadNumber(kProviderKey, L"Disabled", 0) != 0;
}

bool WriteMsi(const std::wstring& path, const std::vector<BYTE>& msi)
{
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD written = 0;
    const bool ok = WriteFile(file, msi.data(), static_cast<DWORD>(msi.size()), &written, nullptr) && written == msi.size();
    CloseHandle(file);
    return ok;
}

// Downloads the update and starts installing it. Returns the reason if it fails.
std::wstring StartUpdate(const Server& server, const Manifest& manifest)
{
    std::vector<BYTE> msi;
    std::wstring error;
    const DWORD status = Request(server, L"/client/update/msi", nullptr, manifest.size, msi, error);
    if (status != 200)
        return L"The download failed: " + (status ? L"HTTP " + std::to_wstring(status) : error);
    BYTE hash[32];
    char hex[65] = "";
    if (!Sha256(msi.data(), msi.size(), hash))
        return L"The download could not be checked";
    for (int i = 0; i < 32; i++)
        sprintf_s(hex + 2 * i, 3, "%02x", hash[i]);
    if (msi.size() != manifest.size || manifest.sha256 != hex)
        return L"The download is not the MSI that was signed";
    if (!WriteMsi(g_folder + L"\\DoubleCheck.msi", msi))
        return L"The MSI could not be saved: " + ErrorText(GetLastError());

    // The MSI replaces this program. Windows Installer would end it, as it does
    // with programs whose files are in use, so a copy does the rest.
    const std::wstring copy = g_folder + L"\\DoubleCheckInstall.exe";
    PROCESS_INFORMATION process = {};
    if (!CopyFileW(OwnPath().c_str(), copy.c_str(), FALSE) || !Start(copy, L"/install " + manifest.Version(), &process))
        return L"The installation did not start: " + ErrorText(GetLastError());
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return L"";
}

// The copy in the Update folder: runs msiexec and reports how it ended.
int Install(const std::wstring& version)
{
    HANDLE lock = TakeLock(60 * 1000);
    if (lock == INVALID_HANDLE_VALUE)
        return 1;
    const std::wstring msi = g_folder + L"\\DoubleCheck.msi";
    wchar_t system[MAX_PATH];
    GetSystemDirectoryW(system, ARRAYSIZE(system));
    Log(L"Installing " + version + L" over " CLIENT_VERSION);

    DWORD code = ERROR_INSTALL_FAILURE;
    PROCESS_INFORMATION process = {};
    if (Start(std::wstring(system) + L"\\msiexec.exe", L"/i \"" + msi + L"\" /qn /norestart /l*v \"" + g_folder + L"\\msi.log\"", &process))
    {
        if (WaitForSingleObject(process.hProcess, kMsiexecTimeoutMs) == WAIT_OBJECT_0)
            GetExitCodeProcess(process.hProcess, &code);
        else
            code = ERROR_TIMEOUT;  // it goes on by itself; a restart does not harm it
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
    else
        code = GetLastError();

    if (code == ERROR_SUCCESS || code == ERROR_SUCCESS_REBOOT_REQUIRED)
    {
        Log(L"Installed " + version + (code == ERROR_SUCCESS ? L"" : L"; a restart will remove files that are still in use"));
        DeleteFileW(msi.c_str());
        CloseHandle(lock);
        // The new version reports itself
        if (Start(FolderOf(g_folder) + L"\\DoubleCheckUpdate.exe", L"/now", &process))
        {
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
        }
        return 0;
    }
    if (code == ERROR_INSTALL_ALREADY_RUNNING)
        Log(L"Another installation is running; trying again at the next check");
    else
    {
        const std::wstring error = L"msiexec returned " + ErrorText(code);
        Log(L"The update to " + version + L" failed, " CLIENT_VERSION L" stays: " + error);
        Server server;
        if (ReadServer(server))
            CheckIn(server, version, error);
    }
    CloseHandle(lock);
    return 1;
}

int Check(bool now)
{
    HANDLE lock = TakeLock(now ? 60 * 1000 : 0);
    if (lock == INVALID_HANDLE_VALUE)
        return 0;  // an update is being installed
    DeleteFileW((g_folder + L"\\DoubleCheckInstall.exe").c_str());  // left by the last update
    Server server;
    if (!ReadServer(server))
    {
        CloseHandle(lock);
        return 0;
    }
    if (!now)
    {
        const ULONGLONG last = ReadNumber(kUpdateKey, L"LastCheck", 0), seconds = NowSeconds();
        const ULONGLONG wait = ReadNumber(kUpdateKey, L"CheckMinutes", kTaskMinutes) * 60;
        // The task's own interval counts, give or take the random delay
        if (last <= seconds && seconds - last + kTaskMinutes * 60 / 2 < wait)
        {
            CloseHandle(lock);
            return 0;
        }
        DWORD random = 0;
        BCryptGenRandom(nullptr, reinterpret_cast<BYTE*>(&random), sizeof(random), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
        Sleep(random % kMaxDelayMs);
    }

    const std::string answer = CheckIn(server, L"", L"");
    int result = answer.empty() ? 1 : 0;
    if (!answer.empty())
    {
        WriteNumber(L"LastCheck", NowSeconds());
        WriteNumber(L"CheckMinutes", JsonNumber(answer, "check_minutes", kTaskMinutes));
    }
    const std::string text = JsonBytes(answer, "manifest");
    if (!text.empty())
    {
        Manifest manifest;
        std::wstring error, version = L"unknown";
        if (!IsSigned(text, JsonBytes(answer, "signature")))
            error = L"The update does not have a valid signature";
        else if (!ParseManifest(text, manifest))
            error = L"This client does not understand the update; install the MSI there once";
        else
        {
            version = manifest.Version();
            if (!IsNewer(manifest))
                error = L"The update is not newer than " CLIENT_VERSION;
            else if (IsSwitchedOff())
                error = L"DoubleCheck is switched off on this machine (disable-doublecheck.cmd); an update would switch it on";
            else
                error = StartUpdate(server, manifest);
        }
        if (!error.empty())
        {
            Log(L"No update to " + version + L": " + error);
            CheckIn(server, version, error);
            result = 1;
        }
    }
    CloseHandle(lock);
    return result;
}

// --------------------------------------------------------- the scheduled task

std::wstring XmlText(const std::wstring& text)
{
    std::wstring out;
    for (const wchar_t c : text)
    {
        if (c == L'&') out += L"&amp;";
        else if (c == L'<') out += L"&lt;";
        else if (c == L'>') out += L"&gt;";
        else out += c;
    }
    return out;
}

std::wstring TaskXml()
{
    // Runs on battery too. StartWhenAvailable: after the PC was off.
    return L"<?xml version=\"1.0\"?>"
        L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">"
        L"<RegistrationInfo><Author>DoubleCheck</Author><Description>Keeps the DoubleCheck client up to date with the DoubleCheck server.</Description></RegistrationInfo>"
        L"<Triggers>"
        L"<BootTrigger><Delay>PT2M</Delay></BootTrigger>"
        L"<TimeTrigger><Repetition><Interval>PT" + std::to_wstring(kTaskMinutes) + L"M</Interval></Repetition><StartBoundary>2026-01-01T00:00:00</StartBoundary></TimeTrigger>"
        L"</Triggers>"
        L"<Principals><Principal id=\"System\"><UserId>S-1-5-18</UserId><RunLevel>HighestAvailable</RunLevel></Principal></Principals>"
        L"<Settings>"
        L"<MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>"
        L"<DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries><StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>"
        L"<StartWhenAvailable>true</StartWhenAvailable><ExecutionTimeLimit>PT2H</ExecutionTimeLimit>"
        L"</Settings>"
        L"<Actions Context=\"System\"><Exec><Command>\"" + XmlText(OwnPath()) + L"\"</Command></Exec></Actions>"
        L"</Task>";
}

HRESULT ChangeTask(bool create)
{
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr))
        return hr;
    ITaskService* service = nullptr;
    ITaskFolder* folder = nullptr;
    VARIANT none;
    VariantInit(&none);
    BSTR root = SysAllocString(L"\\"), name = SysAllocString(kTaskName);
    hr = CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&service));
    if (SUCCEEDED(hr))
        hr = service->Connect(none, none, none, none);
    if (SUCCEEDED(hr))
        hr = service->GetFolder(root, &folder);
    if (SUCCEEDED(hr) && create)
    {
        BSTR xml = SysAllocString(TaskXml().c_str());
        IRegisteredTask* task = nullptr;
        hr = folder->RegisterTask(name, xml, TASK_CREATE_OR_UPDATE, none, none, TASK_LOGON_SERVICE_ACCOUNT, none, &task);
        if (task)
            task->Release();
        SysFreeString(xml);
    }
    else if (SUCCEEDED(hr))
        hr = folder->DeleteTask(name, 0);
    if (folder) folder->Release();
    if (service) service->Release();
    SysFreeString(root);
    SysFreeString(name);
    CoUninitialize();
    return hr;
}

}  // namespace

int WINAPI wWinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ LPWSTR, _In_ int)
{
    const std::wstring command = __argc > 1 ? __wargv[1] : L"";
    const std::wstring folder = FolderOf(OwnPath());
    if (command == L"/install")
    {
        g_folder = folder;  // the copy is in the Update folder
        return __argc > 2 ? Install(__wargv[2]) : 1;
    }
    g_folder = folder + L"\\Update";
    if (command == L"/register" || command == L"/unregister")
    {
        const HRESULT hr = ChangeTask(command == L"/register");
        if (FAILED(hr))
            Log(L"The scheduled task could not be changed (" + command + L"): " + ErrorText(static_cast<DWORD>(hr)));
        return FAILED(hr) ? 1 : 0;
    }
    return Check(command == L"/now");
}
