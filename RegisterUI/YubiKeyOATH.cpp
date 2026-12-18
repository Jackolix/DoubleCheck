#include "YubiKeyOATH.h"
#include "../windows-credential-provider/ServerClock.h"
#include <sstream>
#include <iomanip>
#include <random>
#include <chrono>
#include <algorithm>
#include <cctype>
#include <winsvc.h>

#pragma comment(lib, "advapi32.lib")

using namespace YubiKeyOATH;

YubiKeyInterface::YubiKeyInterface() 
    : hContext(0), hCard(0), dwActiveProtocol(0), connected(false)
{
}

YubiKeyInterface::~YubiKeyInterface() {
    Cleanup();
}

std::string YubiKeyInterface::CheckSmartCardService() {
    SC_HANDLE hSCManager = OpenSCManager(NULL, NULL, SC_MANAGER_ENUMERATE_SERVICE);
    if (!hSCManager) {
        return "Cannot access Service Control Manager";
    }

    SC_HANDLE hService = OpenService(hSCManager, L"SCardSvr", SERVICE_QUERY_STATUS);
    if (!hService) {
        CloseServiceHandle(hSCManager);
        return "Smart Card service not found";
    }

    SERVICE_STATUS serviceStatus;
    if (!QueryServiceStatus(hService, &serviceStatus)) {
        CloseServiceHandle(hService);
        CloseServiceHandle(hSCManager);
        return "Cannot query Smart Card service status";
    }

    CloseServiceHandle(hService);
    CloseServiceHandle(hSCManager);

    switch (serviceStatus.dwCurrentState) {
    case SERVICE_RUNNING:
        return "Smart Card service is running";
    case SERVICE_STOPPED:
        return "Smart Card service is stopped";
    case SERVICE_START_PENDING:
        return "Smart Card service is starting";
    case SERVICE_STOP_PENDING:
        return "Smart Card service is stopping";
    case SERVICE_PAUSED:
        return "Smart Card service is paused";
    default:
        return "Smart Card service status unknown";
    }
}

bool YubiKeyInterface::Initialize() {
    LONG result = SCardEstablishContext(SCARD_SCOPE_USER, NULL, NULL, &hContext);
    if (result != SCARD_S_SUCCESS) {
        std::string errorMsg = "Failed to establish PC/SC context. Error code: " + std::to_string(result);

        // Add specific error descriptions
        switch (result) {
        case SCARD_E_NO_SERVICE:
            errorMsg += " (SCARD_E_NO_SERVICE: Smart Card Resource Manager not running)";
            errorMsg += "\nService Status: " + CheckSmartCardService();
            break;
        case SCARD_E_INVALID_PARAMETER:
            errorMsg += " (SCARD_E_INVALID_PARAMETER: Invalid parameter)";
            break;
        case SCARD_F_INTERNAL_ERROR:
            errorMsg += " (SCARD_F_INTERNAL_ERROR: Internal smart card error)";
            break;
        case SCARD_E_NO_MEMORY:
            errorMsg += " (SCARD_E_NO_MEMORY: Not enough memory)";
            break;
        default:
            errorMsg += " (Unknown PC/SC error)";
            errorMsg += "\nService Status: " + CheckSmartCardService();
            break;
        }

        SetLastError(errorMsg);
        return false;
    }
    return true;
}

void YubiKeyInterface::Cleanup() {
    if (connected) {
        Disconnect();
    }
    if (hContext) {
        SCardReleaseContext(hContext);
        hContext = 0;
    }
}

std::vector<std::string> YubiKeyInterface::ListReaders() {
    std::vector<std::string> readers;
    
    if (!hContext) {
        SetLastError("PC/SC context not initialized");
        return readers;
    }
    
    DWORD dwReaders = SCARD_AUTOALLOCATE;
    LPTSTR szReaders = NULL;
    
    LONG result = SCardListReaders(hContext, NULL, (LPTSTR)&szReaders, &dwReaders);
    if (result == SCARD_S_SUCCESS && szReaders) {
        LPTSTR pReader = szReaders;
        while (*pReader) {
            std::string readerName;
#ifdef UNICODE
            // Convert from wide string to multibyte
            int len = WideCharToMultiByte(CP_UTF8, 0, pReader, -1, NULL, 0, NULL, NULL);
            if (len > 0) {
                readerName.resize(len - 1);
                WideCharToMultiByte(CP_UTF8, 0, pReader, -1, &readerName[0], len, NULL, NULL);
            }
#else
            readerName = pReader;
#endif
            readers.push_back(readerName);
            pReader += lstrlen(pReader) + 1;
        }
        SCardFreeMemory(hContext, szReaders);
    } else {
        SetLastError("Failed to list readers: " + std::to_string(result));
    }
    
    return readers;
}

bool YubiKeyInterface::IsYubiKeyPresent() {
    OutputDebugStringA("[YubiKey-DEBUG] Checking for YubiKey presence\n");
    auto readers = ListReaders();
    
    OutputDebugStringA(("[YubiKey-DEBUG] Found " + std::to_string(readers.size()) + " readers\n").c_str());
    
    for (const auto& readerStr : readers) {
        OutputDebugStringA(("[YubiKey-DEBUG] Reader: " + readerStr + "\n").c_str());
        
        // Check if reader name contains "YubiKey" or "Yubikey"
        std::string lowerReader = readerStr;
        std::transform(lowerReader.begin(), lowerReader.end(), lowerReader.begin(), [](unsigned char c) { return std::tolower(c); });
        if (lowerReader.find("yubikey") != std::string::npos || 
            lowerReader.find("yubico") != std::string::npos) {
            OutputDebugStringA("[YubiKey-DEBUG] YubiKey found!\n");
            return true;
        }
    }
    OutputDebugStringA("[YubiKey-DEBUG] No YubiKey found in readers\n");
    return false;
}

bool YubiKeyInterface::Connect(const std::string& reader) {
    OutputDebugStringA("[YubiKey-DEBUG] Connect() called\n");
    
    if (!hContext) {
        OutputDebugStringA("[YubiKey-DEBUG] ERROR: PC/SC context not initialized\n");
        SetLastError("PC/SC context not initialized");
        return false;
    }
    
    std::string targetReader = reader;
    if (targetReader.empty()) {
        OutputDebugStringA("[YubiKey-DEBUG] No reader specified, searching for YubiKey...\n");
        // Find first YubiKey reader
        auto readers = ListReaders();
        for (const auto& r : readers) {
            std::string lowerReader = r;
            std::transform(lowerReader.begin(), lowerReader.end(), lowerReader.begin(), [](unsigned char c) { return std::tolower(c); });
            if (lowerReader.find("yubikey") != std::string::npos || 
                lowerReader.find("yubico") != std::string::npos) {
                targetReader = r;
                OutputDebugStringA(("[YubiKey-DEBUG] Found YubiKey reader: " + targetReader + "\n").c_str());
                break;
            }
        }
        if (targetReader.empty()) {
            OutputDebugStringA("[YubiKey-DEBUG] ERROR: No YubiKey found\n");
            SetLastError("No YubiKey found");
            return false;
        }
    } else {
        OutputDebugStringA(("[YubiKey-DEBUG] Using specified reader: " + targetReader + "\n").c_str());
    }
    
    // Convert to wide string if needed
#ifdef UNICODE
    int len = MultiByteToWideChar(CP_UTF8, 0, targetReader.c_str(), -1, NULL, 0);
    std::wstring wideReader(len, 0);
    MultiByteToWideChar(CP_UTF8, 0, targetReader.c_str(), -1, &wideReader[0], len);
    LPCWSTR readerPtr = wideReader.c_str();
#else
    LPCSTR readerPtr = targetReader.c_str();
#endif
     
    // Try to connect with timeout and retry logic
    LONG result = SCARD_F_INTERNAL_ERROR;
    int maxRetries = 3;
    
    for (int attempt = 0; attempt < maxRetries && result != SCARD_S_SUCCESS; attempt++) {
        OutputDebugStringA(("[YubiKey-DEBUG] Connection attempt " + std::to_string(attempt + 1) + "/" + std::to_string(maxRetries) + "\n").c_str());
        
        // Check reader status first
        SCARD_READERSTATE readerState;
        memset(&readerState, 0, sizeof(readerState));
        readerState.szReader = readerPtr;
        readerState.dwCurrentState = SCARD_STATE_UNAWARE;
        
        OutputDebugStringA("[YubiKey-DEBUG] Checking reader state...\n");
        LONG stateResult = SCardGetStatusChange(hContext, 1000, &readerState, 1);
        if (stateResult == SCARD_S_SUCCESS) {
            OutputDebugStringA(("[YubiKey-DEBUG] Reader state: " + std::to_string(readerState.dwEventState) + "\n").c_str());
            if (readerState.dwEventState & SCARD_STATE_EMPTY) {
                OutputDebugStringA("[YubiKey-DEBUG] WARNING: No card present in reader\n");
            }
            if (readerState.dwEventState & SCARD_STATE_PRESENT) {
                OutputDebugStringA("[YubiKey-DEBUG] Card present in reader\n");
            }
            if (readerState.dwEventState & SCARD_STATE_EXCLUSIVE) {
                OutputDebugStringA("[YubiKey-DEBUG] WARNING: Card in exclusive use\n");
            }
        } else {
            OutputDebugStringA(("[YubiKey-DEBUG] Reader state check failed: " + std::to_string(stateResult) + "\n").c_str());
        }
        
        // First, try to reset any existing connections to this reader
        if (attempt > 0) {
            OutputDebugStringA("[YubiKey-DEBUG] Attempting card reset before retry...\n");
            SCARDHANDLE tempHandle;
            DWORD tempProtocol;
            LONG resetResult = SCardConnect(hContext, readerPtr, SCARD_SHARE_EXCLUSIVE, 
                                          SCARD_PROTOCOL_T0 | SCARD_PROTOCOL_T1, 
                                          &tempHandle, &tempProtocol);
            if (resetResult == SCARD_S_SUCCESS) {
                SCardDisconnect(tempHandle, SCARD_RESET_CARD);
                OutputDebugStringA("[YubiKey-DEBUG] Card reset successful\n");
                Sleep(500); // Wait for card to stabilize
            } else {
                OutputDebugStringA(("[YubiKey-DEBUG] Card reset failed: " + std::to_string(resetResult) + "\n").c_str());
            }
        }
        
        // Try T1 protocol first (preferred by YubiKeys)
        OutputDebugStringA("[YubiKey-DEBUG] Trying EXCLUSIVE connection with T1 protocol...\n");
        result = SCardConnect(hContext, readerPtr, SCARD_SHARE_EXCLUSIVE, 
                             SCARD_PROTOCOL_T1, 
                             &hCard, &dwActiveProtocol);
        
        if (result == SCARD_S_SUCCESS) {
            OutputDebugStringA("[YubiKey-DEBUG] T1 EXCLUSIVE connection successful\n");
            break;
        }
        
        OutputDebugStringA(("[YubiKey-DEBUG] T1 EXCLUSIVE failed: " + std::to_string(result) + "\n").c_str());
        
        // Try T0 or T1 with exclusive
        OutputDebugStringA("[YubiKey-DEBUG] Trying EXCLUSIVE connection with T0|T1...\n");
        result = SCardConnect(hContext, readerPtr, SCARD_SHARE_EXCLUSIVE, 
                             SCARD_PROTOCOL_T0 | SCARD_PROTOCOL_T1, 
                             &hCard, &dwActiveProtocol);
        
        if (result == SCARD_S_SUCCESS) {
            OutputDebugStringA("[YubiKey-DEBUG] T0|T1 EXCLUSIVE connection successful\n");
            break;
        }
        
        OutputDebugStringA(("[YubiKey-DEBUG] T0|T1 EXCLUSIVE failed: " + std::to_string(result) + "\n").c_str());
        
        // Try shared connection with T1
        OutputDebugStringA("[YubiKey-DEBUG] Trying SHARED connection with T1...\n");
        result = SCardConnect(hContext, readerPtr, SCARD_SHARE_SHARED, 
                             SCARD_PROTOCOL_T1, 
                             &hCard, &dwActiveProtocol);
        
        if (result == SCARD_S_SUCCESS) {
            OutputDebugStringA("[YubiKey-DEBUG] T1 SHARED connection successful\n");
            break;
        }
        
        OutputDebugStringA(("[YubiKey-DEBUG] T1 SHARED failed: " + std::to_string(result) + "\n").c_str());
        
        // Finally try shared with both protocols
        OutputDebugStringA("[YubiKey-DEBUG] Trying SHARED connection with T0|T1...\n");
        result = SCardConnect(hContext, readerPtr, SCARD_SHARE_SHARED, 
                             SCARD_PROTOCOL_T0 | SCARD_PROTOCOL_T1, 
                             &hCard, &dwActiveProtocol);
        
        if (result == SCARD_S_SUCCESS) {
            OutputDebugStringA("[YubiKey-DEBUG] T0|T1 SHARED connection successful\n");
            break;
        }
        
        OutputDebugStringA(("[YubiKey-DEBUG] T0|T1 SHARED failed: " + std::to_string(result) + "\n").c_str());
        
        // Wait before retry (except on last attempt)
        if (attempt < maxRetries - 1) {
            OutputDebugStringA("[YubiKey-DEBUG] Waiting before retry...\n");
            Sleep(1000);
        }
    }
    
    OutputDebugStringA(("[YubiKey-DEBUG] Final SCardConnect result: " + std::to_string(result) + "\n").c_str());
    
    if (result != SCARD_S_SUCCESS) {
        std::string errorMsg = "Failed to connect to card. Result: " + std::to_string(result);
        switch (result) {
        case SCARD_E_NO_SMARTCARD:
            errorMsg += " (SCARD_E_NO_SMARTCARD: No smart card in reader)";
            break;
        case SCARD_E_CARD_UNSUPPORTED:
            errorMsg += " (SCARD_E_CARD_UNSUPPORTED: Card not supported)";
            break;
        case SCARD_E_SHARING_VIOLATION:
            errorMsg += " (SCARD_E_SHARING_VIOLATION: Card already in use)";
            break;
        case SCARD_E_PROTO_MISMATCH:
            errorMsg += " (SCARD_E_PROTO_MISMATCH: Protocol mismatch)";
            break;
        case SCARD_F_COMM_ERROR:
            errorMsg += " (SCARD_F_COMM_ERROR: Communication error)";
            break;
        default:
            errorMsg += " (Unknown error)";
            break;
        }
        SetLastError(errorMsg);
        return false;
    }
    
    connected = true;
    readerName = targetReader;
    
    // Select OATH application
    if (!SelectOATHApplication()) {
        Disconnect();
        return false;
    }
    
    return true;
}

bool YubiKeyInterface::Disconnect() {
    if (hCard) {
        SCardDisconnect(hCard, SCARD_LEAVE_CARD);
        hCard = 0;
    }
    connected = false;
    dwActiveProtocol = 0;
    readerName.clear();
    return true;
}

LONG YubiKeyInterface::SelectOATHApplication() {
    OutputDebugStringA("[YubiKey-DEBUG] Selecting OATH application...\n");
    
    BYTE selectCmd[] = { 0x00, INS_SELECT, 0x04, 0x00, OATH_AID_LEN };
    BYTE fullCmd[sizeof(selectCmd) + OATH_AID_LEN];
    
    memcpy(fullCmd, selectCmd, sizeof(selectCmd));
    memcpy(fullCmd + sizeof(selectCmd), OATH_AID, OATH_AID_LEN);
    
    // Debug - show SELECT command
    std::ostringstream selectDebug;
    selectDebug << "[YubiKey-DEBUG] SELECT APDU: ";
    for (size_t i = 0; i < sizeof(fullCmd); i++) {
        selectDebug << std::hex << std::uppercase << std::setfill('0') << std::setw(2) << (int)fullCmd[i] << " ";
    }
    selectDebug << "\n";
    OutputDebugStringA(selectDebug.str().c_str());
    
    BYTE response[256];
    DWORD responseLen = sizeof(response);
    
    LONG result = SendAPDU(fullCmd, sizeof(fullCmd), response, &responseLen);
    if (result == SCARD_S_SUCCESS && responseLen >= 2) {
        WORD sw = (response[responseLen - 2] << 8) | response[responseLen - 1];
        
        // Debug - show SELECT response
        std::ostringstream responseDebug;
        responseDebug << "[YubiKey-DEBUG] SELECT response (" << responseLen << " bytes): ";
        for (DWORD i = 0; i < responseLen; i++) {
            responseDebug << std::hex << std::uppercase << std::setfill('0') << std::setw(2) << (int)response[i] << " ";
        }
        responseDebug << "(SW: 0x" << std::hex << std::uppercase << sw << ")\n";
        OutputDebugStringA(responseDebug.str().c_str());
        
        if (sw != SW_SUCCESS) {
            std::ostringstream oss;
            oss << "OATH application not available: 0x" << std::hex << sw;
            SetLastError(oss.str());
            return false;
        }
    } else {
        SetLastError("Failed to select OATH application: " + std::to_string(result));
        return false;
    }
    
    return true;
}

LONG YubiKeyInterface::SendAPDU(const BYTE* command, DWORD cmdLen, BYTE* response, DWORD* respLen) {
    if (!connected || !hCard) {
        SetLastError("Not connected to card");
        return SCARD_E_NO_SMARTCARD;
    }
    
    SCARD_IO_REQUEST ioRequest;
    if (dwActiveProtocol == SCARD_PROTOCOL_T0) {
        ioRequest = *SCARD_PCI_T0;
    } else {
        ioRequest = *SCARD_PCI_T1;
    }
    
    return SCardTransmit(hCard, &ioRequest, command, cmdLen, NULL, response, respLen);
}

WORD YubiKeyInterface::GetStatusWord(const BYTE* response, DWORD respLen) {
    if (respLen < 2) {
        return 0x0000; // Invalid response
    }
    return (response[respLen - 2] << 8) | response[respLen - 1];
}

bool YubiKeyInterface::PutCredential(const OATHCredential& credential) {
    if (!connected) {
        SetLastError("Not connected to YubiKey");
        return false;
    }
    
    // Debug output - log credential details
    std::ostringstream credDebug;
    credDebug << "[YubiKey-DEBUG] Programming credential:\n";
    credDebug << "  Name: " << credential.name << "\n";
    credDebug << "  Type: 0x" << std::hex << std::uppercase << (int)credential.type << "\n";
    credDebug << "  Algorithm: 0x" << std::hex << std::uppercase << (int)credential.algorithm << "\n";
    credDebug << "  Digits: " << (int)credential.digits << "\n";
    credDebug << "  Counter: " << credential.counter << "\n";
    credDebug << "  Touch policy: " << credential.touch_policy << "\n";
    credDebug << "  Secret length: " << credential.secret.size() << " bytes\n";
    credDebug << "  Secret (hex): ";
    for (size_t i = 0; i < credential.secret.size(); i++) { // Show ALL bytes
        credDebug << std::hex << std::uppercase << std::setfill('0') << std::setw(2) << (int)credential.secret[i];
        if (i < credential.secret.size() - 1) credDebug << " ";
    }
    credDebug << "\n";
    OutputDebugStringA(credDebug.str().c_str());
    
    auto apdu = BuildPutAPDU(credential);
    BYTE response[256];
    DWORD responseLen = sizeof(response);
    
    LONG result = SendAPDU(apdu.data(), (DWORD)apdu.size(), response, &responseLen);
    
    // Debug - show PUT response
    std::ostringstream putResponseDebug;
    putResponseDebug << "[YubiKey-DEBUG] PUT response: SendAPDU result=" << result;
    if (result == SCARD_S_SUCCESS) {
        putResponseDebug << ", responseLen=" << responseLen;
        if (responseLen > 0) {
            putResponseDebug << ", data=";
            for (DWORD i = 0; i < responseLen; i++) {
                putResponseDebug << std::hex << std::uppercase << std::setfill('0') << std::setw(2) << (int)response[i] << " ";
            }
        }
        if (responseLen >= 2) {
            WORD sw = (response[responseLen - 2] << 8) | response[responseLen - 1];
            putResponseDebug << "(SW=0x" << std::hex << std::uppercase << sw << ")";
        }
    }
    putResponseDebug << "\n";
    OutputDebugStringA(putResponseDebug.str().c_str());
    
    if (result == SCARD_S_SUCCESS && responseLen >= 2) {
        WORD sw = (response[responseLen - 2] << 8) | response[responseLen - 1];
        if (sw == SW_SUCCESS) {
            OutputDebugStringA("[YubiKey-DEBUG] PUT credential successful!\n");
            return true;
        } else {
            std::ostringstream oss;
            oss << "Put credential failed. Status: 0x" << std::hex << std::uppercase << sw;
            std::string errorMsg = oss.str();
            switch (sw) {
            case SW_WRONG_DATA:
                errorMsg += " (WRONG_DATA: Invalid credential data format or parameters)";
                break;
            case SW_NOT_FOUND:
                errorMsg += " (NOT_FOUND: OATH application not selected)";
                break;
            case SW_NO_SPACE:
                errorMsg += " (NO_SPACE: YubiKey storage full)";
                break;
            default:
                errorMsg += " (Unknown OATH error)";
                break;
            }
            SetLastError(errorMsg);
            return false;
        }
    }
    
    SetLastError("Failed to send put credential command: " + std::to_string(result));
    return false;
}

std::vector<BYTE> YubiKeyInterface::BuildPutAPDU(const OATHCredential& cred) {
    std::vector<BYTE> apdu;
    
    // APDU header: CLA INS P1 P2
    apdu.push_back(0x00);      // CLA
    apdu.push_back(INS_PUT);   // INS
    apdu.push_back(0x00);      // P1
    apdu.push_back(0x00);      // P2
    
    // Build the data payload
    std::vector<BYTE> data;
    
    // Name TLV (0x71)
    size_t nameLen = cred.name.length();
    data.push_back(0x71);
    data.push_back((BYTE)nameLen);
    for (char c : cred.name) {
        data.push_back((BYTE)c);
    }
    
    // Key TLV (0x73) - algorithm/type byte + digits + key data
    size_t keyLen = cred.secret.size();
    data.push_back(0x73);
    data.push_back((BYTE)(keyLen + 2)); // +2 for algorithm and digits bytes
    
    // Algorithm/type byte: high 4 bits = type, low 4 bits = algorithm
    BYTE algType = 0;
    if (cred.type == OATH_TYPE_HOTP) {
        algType |= (OATH_TYPE_HOTP << 4); // HOTP type (1) in high nibble = 0x10
    } else if (cred.type == OATH_TYPE_TOTP) {
        algType |= (OATH_TYPE_TOTP << 4); // TOTP type (2) in high nibble = 0x20
    }
    algType |= (cred.algorithm & 0x0F); // Algorithm in low nibble
    data.push_back(algType);
    
    // Digits byte
    data.push_back(cred.digits);
    
    // Key data
    data.insert(data.end(), cred.secret.begin(), cred.secret.end());

    // Properties tag (0x78) - touch policy configuration
    // Per YKOATH Protocol: Property tag has IMPLICIT length (no length byte)
    // Format: Tag(0x78) Property-Value(0x02)
    // NEVER/Seamless = omit tag, ALWAYS = use 0x02
    if (cred.touch_policy == "ALWAYS") {
        data.push_back(0x78);  // Property tag
        data.push_back(0x02);  // PROPERTY_REQUIRE_TOUCH (length is implicit!)

        std::ostringstream touchLog;
        touchLog << "[YubiKey-OATH] Configuring touch policy: " << cred.touch_policy
                 << " (using property 0x78 0x02 - touch required)";
        OutputDebugStringA(touchLog.str().c_str());
    } else {
        std::ostringstream touchLog;
        touchLog << "[YubiKey-OATH] Touch policy: " << cred.touch_policy
                 << " (seamless - no touch required)";
        OutputDebugStringA(touchLog.str().c_str());
    }
    
    // For HOTP, add initial counter TLV (0x7A)
    if (cred.type == OATH_TYPE_HOTP) {
        data.push_back(0x7A);
        data.push_back(0x04);
        data.push_back((BYTE)((cred.counter >> 24) & 0xFF));
        data.push_back((BYTE)((cred.counter >> 16) & 0xFF));
        data.push_back((BYTE)((cred.counter >> 8) & 0xFF));
        data.push_back((BYTE)(cred.counter & 0xFF));
    }
    
    // Add data length
    apdu.push_back((BYTE)data.size());

    // Add data
    apdu.insert(apdu.end(), data.begin(), data.end());

    // NOTE: PUT command does NOT include Le byte (no response data expected)
    
    // Debug output - log the APDU being sent
    std::ostringstream debugMsg;
    debugMsg << "[YubiKey-DEBUG] PUT APDU (" << apdu.size() << " bytes): ";
    for (size_t i = 0; i < apdu.size(); i++) {
        debugMsg << std::hex << std::uppercase << std::setfill('0') << std::setw(2) << (int)apdu[i];
        if (i < apdu.size() - 1) debugMsg << " ";
    }
    debugMsg << "\n";
    OutputDebugStringA(debugMsg.str().c_str());
    
    return apdu;
}

std::string YubiKeyInterface::CalculateHOTP(const std::string& name) {
    if (!connected) {
        SetLastError("Not connected to YubiKey");
        return "";
    }
    
    auto apdu = BuildCalculateAPDU(name, nullptr, 0);
    BYTE response[256];
    DWORD responseLen = sizeof(response);
    
    LONG result = SendAPDU(apdu.data(), (DWORD)apdu.size(), response, &responseLen);
    if (result == SCARD_S_SUCCESS && responseLen >= 2) {
        WORD sw = (response[responseLen - 2] << 8) | response[responseLen - 1];
        if (sw == SW_SUCCESS) {
            std::string otpCode;
            if (ParseOATHResponse(response, responseLen - 2, otpCode)) {
                return otpCode;
            }
        } else {
            SetLastError("Calculate HOTP failed: " + std::to_string(sw));
        }
    } else {
        SetLastError("Failed to send calculate command: " + std::to_string(result));
    }
    
    return "";
}

std::vector<BYTE> YubiKeyInterface::BuildCalculateAPDU(const std::string& name, const BYTE* challenge, DWORD challengeLen) {
    std::vector<BYTE> apdu;
    
    // APDU header
    apdu.push_back(0x00);           // CLA
    apdu.push_back(INS_CALCULATE);  // INS  
    apdu.push_back(0x00);           // P1
    apdu.push_back(0x01);           // P2 (truncate)
    
    // Calculate data length
    size_t nameLen = name.length();
    size_t dataLen = 2 + nameLen;   // name TLV
    if (challenge && challengeLen > 0) {
        dataLen += 2 + challengeLen; // challenge TLV
    }
    
    apdu.push_back((BYTE)dataLen);  // Lc
    
    // Name TLV (0x71)
    apdu.push_back(0x71);
    apdu.push_back((BYTE)nameLen);
    for (char c : name) {
        apdu.push_back((BYTE)c);
    }
    
    // Challenge TLV (0x74) - for both HOTP and TOTP
    if (challenge && challengeLen > 0) {
        apdu.push_back(0x74);
        apdu.push_back((BYTE)challengeLen);
        for (DWORD i = 0; i < challengeLen; i++) {
            apdu.push_back(challenge[i]);
        }
    }
    
    return apdu;
}

bool YubiKeyInterface::ParseOATHResponse(const BYTE* response, DWORD respLen, std::string& result) {
    if (respLen < 7) return false; // Minimum: tag + len + 6-digit code

    if (response[0] == 0x76) { // Response tag
        BYTE len = response[1];
        if (len >= 5 && respLen >= (DWORD)(len + 2)) {
            BYTE digits = response[2];
            if (digits < 6 || digits > 8) {
                return false; // OATH codes have 6 to 8 digits; anything else is not a YubiKey answer
            }
            DWORD code = 0;
            
            // Extract OTP code (big endian)
            for (int i = 0; i < 4; i++) {
                code = (code << 8) | response[3 + i];
            }
            
            // Apply modulo based on digits
            DWORD modulo = 1;
            for (int i = 0; i < (int)digits; i++) {
                modulo *= 10;
            }
            code %= modulo;
            
            // Format with leading zeros
            std::ostringstream oss;
            oss << std::setfill('0') << std::setw(digits) << code;
            result = oss.str();
            
            return true;
        }
    }
    
    return false;
}

std::vector<BYTE> YubiKeyInterface::GenerateSecret(size_t length) {
    std::vector<BYTE> secret(length);
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> dis(0, 255);
    
    for (size_t i = 0; i < length; i++) {
        secret[i] = (BYTE)dis(gen);
    }
    
    return secret;
}

std::string YubiKeyInterface::Base32Encode(const std::vector<BYTE>& data) {
    const std::string chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    std::string result;
    
    for (size_t i = 0; i < data.size(); i += 5) {
        DWORD chunk = 0;
        int chunkSize = (std::min)(5, (int)(data.size() - i));
        
        for (int j = 0; j < chunkSize; j++) {
            chunk = (chunk << 8) | data[i + j];
        }
        chunk <<= (5 - chunkSize) * 8;
        
        for (int j = 0; j < (chunkSize * 8 + 4) / 5; j++) {
            result += chars[(chunk >> (35 - j * 5)) & 0x1F];
        }
    }
    
    return result;
}

std::vector<BYTE> YubiKeyInterface::Base32Decode(const std::string& encoded) {
    const std::string chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    std::vector<BYTE> result;
    
    if (encoded.empty()) {
        return result;
    }
    
    // Create lookup table
    int lookup[256];
    for (int i = 0; i < 256; i++) {
        lookup[i] = -1;
    }
    for (size_t i = 0; i < chars.size(); i++) {
        lookup[chars[i]] = (int)i;
        lookup[tolower(chars[i])] = (int)i; // Handle lowercase
    }
    
    // Remove padding and whitespace
    std::string cleaned;
    for (char c : encoded) {
        if (c != '=' && c != ' ' && c != '\t' && c != '\n' && c != '\r') {
            cleaned += c;
        }
    }
    
    // Decode 8 characters at a time to 5 bytes
    for (size_t i = 0; i < cleaned.size(); i += 8) {
        ULONGLONG chunk = 0;
        int validChars = 0;
        
        // Read up to 8 characters
        for (int j = 0; j < 8 && (i + j) < cleaned.size(); j++) {
            int val = lookup[(unsigned char)cleaned[i + j]];
            if (val >= 0) {
                chunk = (chunk << 5) | val;
                validChars++;
            }
        }
        
        // Pad chunk if necessary
        chunk <<= (8 - validChars) * 5;
        
        // Extract bytes (up to 5)
        int bytesToExtract = (validChars * 5) / 8;
        for (int j = bytesToExtract - 1; j >= 0; j--) {
            result.push_back((BYTE)((chunk >> (j * 8)) & 0xFF));
        }
    }
    
    return result;
}

std::string YubiKeyInterface::GetLastError() const {
    return lastError;
}

void YubiKeyInterface::SetLastError(const std::string& error) {
    lastError = error;
}

std::string YubiKeyInterface::GetYubiKeySerial() {
    // This would require additional APDU commands to get device info
    // For now, return a placeholder
    return "Unknown";
}

bool YubiKeyInterface::ResetOATH() {
    if (!connected) {
        SetLastError("Not connected to YubiKey");
        return false;
    }
    
    BYTE resetCmd[] = { 0x00, INS_RESET, 0xDE, 0xAD };
    BYTE response[256];
    DWORD responseLen = sizeof(response);
    
    LONG result = SendAPDU(resetCmd, sizeof(resetCmd), response, &responseLen);
    if (result == SCARD_S_SUCCESS && responseLen >= 2) {
        WORD sw = (response[responseLen - 2] << 8) | response[responseLen - 1];
        return sw == SW_SUCCESS;
    }
    
    return false;
}

std::vector<std::string> YubiKeyInterface::ListCredentials() {
    // Implementation would require LIST command
    return std::vector<std::string>();
}

bool YubiKeyInterface::GetCredentialType(const std::string& name, BYTE& type) {
    type = 0;
    if (!connected) {
        SetLastError("Not connected to YubiKey");
        return false;
    }

    // LIST answers one 0x72 entry per credential: the type in the high
    // nibble of the first byte (the algorithm in the low one), then the name.
    // A long list comes in parts (61xx, SEND REMAINING).
    std::vector<BYTE> list;
    BYTE command[] = { 0x00, INS_LIST, 0x00, 0x00 };
    BYTE response[1024];
    DWORD responseLen = sizeof(response);
    LONG result = SendAPDU(command, sizeof(command), response, &responseLen);
    for (int part = 0; part < 32; part++) {
        if (result != SCARD_S_SUCCESS || responseLen < 2) {
            SetLastError("List failed: " + std::to_string(result));
            return false;
        }
        const WORD sw = GetStatusWord(response, responseLen);
        list.insert(list.end(), response, response + responseLen - 2);
        if ((sw & 0xFF00) == SW_MORE_DATA) {
            BYTE more[] = { 0x00, INS_SEND_REMAINING, 0x00, 0x00 };
            responseLen = sizeof(response);
            result = SendAPDU(more, sizeof(more), response, &responseLen);
            continue;
        }
        if (sw != SW_SUCCESS) {
            SetLastError("List failed: " + std::to_string(sw));
            return false;
        }
        break;
    }

    for (size_t at = 0; at + 2 <= list.size();) {
        const BYTE tag = list[at], length = list[at + 1];
        if (at + 2 + length > list.size()) break;
        if (tag == 0x72 && length >= 1 &&
            std::string(reinterpret_cast<const char*>(&list[at + 3]), length - 1) == name) {
            type = static_cast<BYTE>(list[at + 2] >> 4);
            return true;
        }
        at += 2 + static_cast<size_t>(length);
    }
    return true;
}

bool YubiKeyInterface::DeleteCredential(const std::string& name) {
    // Implementation would require DELETE command  
    return false;
}

std::string YubiKeyInterface::CalculateOTP(const std::string& name) {
    // Try TOTP first (time-based), fallback to HOTP if needed
    std::string totpResult = CalculateTOTP(name);
    if (!totpResult.empty()) {
        return totpResult;
    }
    
    // Fallback to HOTP for counter-based credentials
    return CalculateHOTP(name);
}

std::string YubiKeyInterface::CalculateTOTP(const std::string& name) {
    // The server checks the code against its own clock, so the key gets the
    // server's time and not the PC's (see ServerClock.h)
    return CalculateTOTPWithTime(name, ServerClock::Now());
}

std::string YubiKeyInterface::CalculateTOTPWithTime(const std::string& name, time_t timestamp) {
    if (!connected) {
        SetLastError("Not connected to YubiKey");
        return "";
    }
    
    // Calculate TOTP challenge: timestamp / 30 (30-second period)
    uint64_t timeStep = (uint64_t)timestamp / 30;
    
    // Convert to 8-byte big-endian challenge
    BYTE challenge[8];
    for (int i = 0; i < 8; i++) {
        challenge[7 - i] = (BYTE)(timeStep & 0xFF);
        timeStep >>= 8;
    }
    
    // Build CALCULATE APDU with timestamp challenge
    auto apdu = BuildCalculateAPDU(name, challenge, 8);
    BYTE response[256];
    DWORD responseLen = sizeof(response);
    
    LONG result = SendAPDU(apdu.data(), (DWORD)apdu.size(), response, &responseLen);
    if (result == SCARD_S_SUCCESS && responseLen >= 2) {
        WORD sw = (response[responseLen - 2] << 8) | response[responseLen - 1];
        if (sw == SW_SUCCESS) {
            std::string otpCode;
            if (ParseOATHResponse(response, responseLen - 2, otpCode)) {
                return otpCode;
            }
        } else {
            SetLastError("Calculate TOTP failed: " + std::to_string(sw));
        }
    } else {
        SetLastError("Failed to send TOTP calculate command: " + std::to_string(result));
    }
    
    return "";
}

bool YubiKeyInterface::ValidateCode(const std::string& name, const std::string& code) {
    // Try both TOTP and HOTP validation
    std::string calculatedTOTP = CalculateTOTP(name);
    if (calculatedTOTP == code) {
        return true;
    }
    
    std::string calculatedHOTP = CalculateHOTP(name);
    return calculatedHOTP == code;
}

// YubiKey OTP Programming Methods (different from OATH)

bool YubiKeyInterface::ProgramOTPSlot(const OTPCredential& credential) {
    if (!connected) {
        SetLastError("Not connected to YubiKey");
        return false;
    }
    
    // YubiKey OTP programming uses different APDUs than OATH
    // This requires YubiKey OTP application (0xA0000005272001)
    
    // First select YubiKey OTP application
    std::vector<BYTE> selectCmd = { 0x00, 0xA4, 0x04, 0x00 };
    std::vector<BYTE> otpAID = { 0xA0, 0x00, 0x00, 0x05, 0x27, 0x20, 0x01 };
    selectCmd.push_back((BYTE)otpAID.size());
    selectCmd.insert(selectCmd.end(), otpAID.begin(), otpAID.end());
    
    BYTE response[256];
    DWORD responseLen = sizeof(response);
    
    LONG result = SCardTransmit(hCard, SCARD_PCI_T1, selectCmd.data(), 
        (DWORD)selectCmd.size(), nullptr, response, &responseLen);
    
    if (result != SCARD_S_SUCCESS) {
        SetLastError("Failed to select YubiKey OTP application: " + std::to_string(result));
        return false;
    }
    
    WORD sw = GetStatusWord(response, responseLen);
    if (sw != SW_SUCCESS) {
        SetLastError("YubiKey OTP application not available: " + std::to_string(sw));
        return false;
    }
    
    // Program the OTP slot with AES key and private ID
    // YubiKey OTP slot programming APDU format:
    // CLA INS P1 P2 Lc [Data] Le
    std::vector<BYTE> programCmd = { 0x00, 0x01, credential.slot, 0x00 };
    
    // Build OTP configuration data
    std::vector<BYTE> configData;
    
    // AES key (16 bytes)
    configData.insert(configData.end(), credential.aes_key.begin(), credential.aes_key.end());
    
    // Private ID (6 bytes)
    configData.insert(configData.end(), credential.private_id.begin(), credential.private_id.end());
    
    // Add configuration flags (enable OTP, etc.)
    configData.push_back(0x20); // Configuration flags
    configData.push_back(0x00); // Extended flags
    
    programCmd.push_back((BYTE)configData.size());
    programCmd.insert(programCmd.end(), configData.begin(), configData.end());
    
    result = SCardTransmit(hCard, SCARD_PCI_T1, programCmd.data(), 
        (DWORD)programCmd.size(), nullptr, response, &responseLen);
    
    if (result != SCARD_S_SUCCESS) {
        SetLastError("Failed to program YubiKey OTP slot: " + std::to_string(result));
        return false;
    }
    
    sw = GetStatusWord(response, responseLen);
    if (sw == SW_SUCCESS) {
        SetLastError("");
        return true;
    } else {
        SetLastError("Program OTP slot failed: " + std::to_string(sw));
        return false;
    }
}

std::string YubiKeyInterface::GetOTPPublicID(BYTE slot) {
    if (!connected) {
        SetLastError("Not connected to YubiKey");
        return "";
    }
    
    // Get public ID from specified slot
    std::vector<BYTE> getPublicIDCmd = { 0x00, 0x02, slot, 0x00, 0x00 };
    
    BYTE response[256];
    DWORD responseLen = sizeof(response);
    
    LONG result = SCardTransmit(hCard, SCARD_PCI_T1, getPublicIDCmd.data(), 
        (DWORD)getPublicIDCmd.size(), nullptr, response, &responseLen);
    
    if (result != SCARD_S_SUCCESS) {
        SetLastError("Failed to get public ID: " + std::to_string(result));
        return "";
    }
    
    WORD sw = GetStatusWord(response, responseLen);
    if (sw == SW_SUCCESS && responseLen >= 8) {
        // Convert 6-byte public ID to ModHex
        std::string hexID = "";
        for (DWORD i = 0; i < 6 && i < responseLen - 2; i++) {
            char buf[3];
            sprintf_s(buf, sizeof(buf), "%02x", response[i]);
            hexID += buf;
        }
        
        // Convert to ModHex (YubiKey format)
        // This is a simplified conversion - real implementation needs proper ModHex encoding
        return hexID; // For now, return hex - should be converted to ModHex
    }
    
    SetLastError("Get public ID failed: " + std::to_string(sw));
    return "";
}

bool YubiKeyInterface::DeleteOTPSlot(BYTE slot) {
    if (!connected) {
        SetLastError("Not connected to YubiKey");
        return false;
    }
    
    // Delete/clear the specified OTP slot
    std::vector<BYTE> deleteCmd = { 0x00, 0x03, slot, 0x00, 0x00 };
    
    BYTE response[256];
    DWORD responseLen = sizeof(response);
    
    LONG result = SCardTransmit(hCard, SCARD_PCI_T1, deleteCmd.data(), 
        (DWORD)deleteCmd.size(), nullptr, response, &responseLen);
    
    if (result != SCARD_S_SUCCESS) {
        SetLastError("Failed to delete OTP slot: " + std::to_string(result));
        return false;
    }
    
    WORD sw = GetStatusWord(response, responseLen);
    if (sw == SW_SUCCESS) {
        SetLastError("");
        return true;
    } else {
        SetLastError("Delete OTP slot failed: " + std::to_string(sw));
        return false;
    }
}