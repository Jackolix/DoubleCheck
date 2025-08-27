//
// Quick registry test utility to diagnose registry access issues
//

#include <windows.h>
#include <iostream>
#include <string>

int main() {
    std::wcout << L"Testing registry access for 2FA credential provider..." << std::endl;
    
    // Test 1: Registry permissions
    std::wcout << L"\n=== Test 1: Registry Access ===" << std::endl;
    const std::wstring registryPath = L"SOFTWARE\\YourCompany\\2FA";
    
    HKEY hKey;
    LONG result = RegOpenKeyExW(HKEY_LOCAL_MACHINE, registryPath.c_str(), 0, KEY_READ, &hKey);
    
    if (result != ERROR_SUCCESS) {
        std::wcout << L"FAILED: Cannot open registry key HKLM\\" << registryPath << std::endl;
        std::wcout << L"Error code: " << result << std::endl;
        
        if (result == ERROR_ACCESS_DENIED) {
            std::wcout << L"Reason: Access denied - need elevated privileges" << std::endl;
        } else if (result == ERROR_FILE_NOT_FOUND) {
            std::wcout << L"Reason: Registry key does not exist" << std::endl;
        }
        
        // Test with 32-bit registry view
        std::wcout << L"\nTrying with 32-bit registry view..." << std::endl;
        result = RegOpenKeyExW(HKEY_LOCAL_MACHINE, registryPath.c_str(), 0, KEY_READ | KEY_WOW64_32KEY, &hKey);
        if (result == ERROR_SUCCESS) {
            std::wcout << L"SUCCESS: Found in 32-bit registry view!" << std::endl;
            RegCloseKey(hKey);
        } else {
            std::wcout << L"FAILED: Not in 32-bit view either. Error: " << result << std::endl;
        }
        
        return 1;
    }
    
    std::wcout << L"SUCCESS: Registry key opened successfully" << std::endl;
    
    // Test 2: Read ServerEndpoint value
    std::wcout << L"\n=== Test 2: ServerEndpoint Value ===" << std::endl;
    
    DWORD dataSize = 0;
    LONG regResult = RegQueryValueExW(hKey, L"ServerEndpoint", NULL, NULL, NULL, &dataSize);
    
    if (regResult != ERROR_SUCCESS) {
        std::wcout << L"FAILED: ServerEndpoint value does not exist or cannot be read" << std::endl;
        std::wcout << L"Error code: " << regResult << std::endl;
    } else if (dataSize == 0) {
        std::wcout << L"WARNING: ServerEndpoint value exists but is empty" << std::endl;
    } else {
        // Read the actual value
        std::wstring buffer(dataSize / sizeof(WCHAR), L'\0');
        regResult = RegQueryValueExW(hKey, L"ServerEndpoint", NULL, NULL, (LPBYTE)buffer.data(), &dataSize);
        
        if (regResult == ERROR_SUCCESS) {
            // Remove null terminator if present
            if (!buffer.empty() && buffer.back() == L'\0') {
                buffer.pop_back();
            }
            std::wcout << L"SUCCESS: ServerEndpoint = \"" << buffer << L"\"" << std::endl;
        } else {
            std::wcout << L"FAILED: Could not read ServerEndpoint value. Error: " << regResult << std::endl;
        }
    }
    
    // Test 3: Check architecture
    std::wcout << L"\n=== Test 3: Process Architecture ===" << std::endl;
    #ifdef _WIN64
        std::wcout << L"Process: 64-bit" << std::endl;
    #else
        std::wcout << L"Process: 32-bit" << std::endl;
    #endif
    
    BOOL isWow64 = FALSE;
    if (IsWow64Process(GetCurrentProcess(), &isWow64)) {
        if (isWow64) {
            std::wcout << L"Running under WOW64 (32-bit process on 64-bit Windows)" << std::endl;
        } else {
            std::wcout << L"Native process (not under WOW64)" << std::endl;
        }
    }
    
    RegCloseKey(hKey);
    
    std::wcout << L"\n=== Registry Test Complete ===" << std::endl;
    std::wcout << L"Press Enter to continue..." << std::endl;
    std::cin.get();
    
    return 0;
}