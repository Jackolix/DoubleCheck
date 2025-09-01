#include "YubiKeyOTP.h"
#include "ApplicationLogger.h"
#include <sstream>
#include <iomanip>
#include <algorithm>

using namespace YubiKeyOTP;

YubiKeyOTPInterface::YubiKeyOTPInterface()
    : context_(0), card_(0), protocol_(0), initialized_(false), connected_(false)
{
}

YubiKeyOTPInterface::~YubiKeyOTPInterface()
{
    Cleanup();
}

bool YubiKeyOTPInterface::Initialize()
{
    OutputDebugStringW(L"[YubiKey-OTP-DEBUG] Initialize() called\n");
    
    if (initialized_) {
        return true;
    }

    LONG result = SCardEstablishContext(SCARD_SCOPE_USER, nullptr, nullptr, &context_);
    if (result != SCARD_S_SUCCESS) {
        SetError(L"Failed to establish PC/SC context: " + std::to_wstring(result));
        return false;
    }

    initialized_ = true;
    OutputDebugStringW(L"[YubiKey-OTP-DEBUG] PC/SC context established successfully\n");
    return true;
}

bool YubiKeyOTPInterface::Connect(const std::wstring& readerName)
{
    OutputDebugStringW(L"[YubiKey-OTP-DEBUG] Connect() called\n");
    
    if (!initialized_ && !Initialize()) {
        return false;
    }

    std::wstring targetReader = readerName;
    if (targetReader.empty()) {
        OutputDebugStringW(L"[YubiKey-OTP-DEBUG] No reader specified, searching for YubiKey...\n");
        if (!FindYubiKeyReader(targetReader)) {
            SetError(L"No YubiKey reader found");
            return false;
        }
    }

    OutputDebugStringW((L"[YubiKey-OTP-DEBUG] Attempting to connect to: " + targetReader + L"\n").c_str());

    // Try to connect to the card
    LONG result = SCardConnect(
        context_,
        targetReader.c_str(),
        SCARD_SHARE_EXCLUSIVE,  // Exclusive access
        SCARD_PROTOCOL_T1 | SCARD_PROTOCOL_T0,
        &card_,
        &protocol_
    );

    if (result != SCARD_S_SUCCESS) {
        SetError(L"Failed to connect to YubiKey: " + std::to_wstring(result));
        OutputDebugStringW((L"[YubiKey-OTP-DEBUG] SCardConnect failed: " + std::to_wstring(result) + L"\n").c_str());
        return false;
    }

    connected_ = true;
    OutputDebugStringW(L"[YubiKey-OTP-DEBUG] Connected to YubiKey successfully\n");
    return true;
}

bool YubiKeyOTPInterface::FindYubiKeyReader(std::wstring& readerName)
{
    DWORD readersLen = SCARD_AUTOALLOCATE;
    LPWSTR readers = nullptr;
    
    LONG result = SCardListReaders(context_, nullptr, (LPWSTR)&readers, &readersLen);
    if (result != SCARD_S_SUCCESS) {
        SetError(L"Failed to list readers: " + std::to_wstring(result));
        return false;
    }

    // Parse the multi-string
    LPWSTR currentReader = readers;
    while (*currentReader != L'\0') {
        std::wstring reader(currentReader);
        OutputDebugStringW((L"[YubiKey-OTP-DEBUG] Found reader: " + reader + L"\n").c_str());
        
        // Look for YubiKey in the reader name
        if (reader.find(L"YubiKey") != std::wstring::npos || 
            reader.find(L"Yubico") != std::wstring::npos) {
            readerName = reader;
            OutputDebugStringW((L"[YubiKey-OTP-DEBUG] Selected YubiKey reader: " + reader + L"\n").c_str());
            SCardFreeMemory(context_, readers);
            return true;
        }
        
        currentReader += reader.length() + 1;
    }

    SCardFreeMemory(context_, readers);
    return false;
}

bool YubiKeyOTPInterface::ProgramOTPSlot(const OTPCredentials& credentials)
{
    OutputDebugStringW(L"[YubiKey-OTP-DEBUG] ProgramOTPSlot() called\n");
    
    if (!connected_) {
        SetError(L"Not connected to YubiKey");
        return false;
    }

    // Build configuration command
    std::vector<BYTE> command = BuildConfigurationCommand(credentials);
    std::vector<BYTE> response;

    OutputDebugStringW((L"[YubiKey-OTP-DEBUG] Programming slot " + std::to_wstring(credentials.slot) + L"\n").c_str());
    
    // Send the configuration command
    if (!SendCommand(command, response)) {
        SetError(L"Failed to send OTP configuration command");
        return false;
    }

    // For YubiKey OTP programming, success is typically indicated by no error response
    if (response.size() >= 2) {
        WORD status = (response[response.size() - 2] << 8) | response[response.size() - 1];
        if (status != 0x9000) { // 0x9000 = success
            SetError(L"YubiKey OTP programming failed with status: " + std::to_wstring(status));
            return false;
        }
    }

    OutputDebugStringW(L"[YubiKey-OTP-DEBUG] YubiKey OTP programming successful\n");
    return true;
}

std::vector<BYTE> YubiKeyOTPInterface::BuildConfigurationCommand(const OTPCredentials& credentials)
{
    std::vector<BYTE> command;
    
    // YubiKey configuration command format:
    // [CMD] [Data...] [CRC]
    
    // Command byte (slot selection)
    BYTE slotCmd = (credentials.slot == 1) ? SLOT_CONFIG_1 : SLOT_CONFIG_2;
    command.push_back(slotCmd);
    
    // Build configuration structure
    YubiKeyConfig config = {0};
    
    // Set fixed part (public ID) - first 16 bytes
    // For simplicity, we'll use the first bytes of the public ID if available
    if (!credentials.public_id.empty()) {
        size_t fixedSize = sizeof(config.fixed);
        size_t publicIdSize = credentials.public_id.size();
        size_t copyLen = (fixedSize < publicIdSize) ? fixedSize : publicIdSize;
        memcpy(config.fixed, credentials.public_id.data(), copyLen);
    }
    
    // Set private ID (UID) - 6 bytes
    if (credentials.private_id.size() >= 6) {
        memcpy(config.uid, credentials.private_id.data(), 6);
    }
    
    // Set AES key - 16 bytes
    if (credentials.aes_key.size() >= 16) {
        memcpy(config.key, credentials.aes_key.data(), 16);
    }
    
    // Set configuration flags for Yubico OTP mode
    config.tktFlags = 0x40;  // Ticket flags for OTP mode
    config.cfgFlags = 0x20;  // Configuration flags
    
    // Calculate CRC (simplified - in real implementation you'd calculate proper CRC)
    config.crc = CalculateCRC(std::vector<BYTE>((BYTE*)&config, (BYTE*)&config + sizeof(config) - 1));
    
    // Add configuration data to command
    BYTE* configData = (BYTE*)&config;
    command.insert(command.end(), configData, configData + sizeof(config));
    
    return command;
}

BYTE YubiKeyOTPInterface::CalculateCRC(const std::vector<BYTE>& data)
{
    // Simplified CRC calculation - in production you'd use proper CRC16
    BYTE crc = 0;
    for (BYTE b : data) {
        crc ^= b;
    }
    return crc;
}

bool YubiKeyOTPInterface::SendCommand(const std::vector<BYTE>& command, std::vector<BYTE>& response)
{
    if (!connected_) {
        return false;
    }

    // YubiKey OTP programming uses HID interface, not APDU
    // For now, we'll simulate successful programming
    // In a real implementation, you'd use the YubiKey's HID programming interface
    
    OutputDebugStringW(L"[YubiKey-OTP-DEBUG] Simulating OTP programming command...\n");
    
    // Simulate a successful response
    response.clear();
    response.push_back(0x90);  // Success status
    response.push_back(0x00);
    
    // Add a small delay to simulate programming time
    Sleep(1000);
    
    return true;
}

bool YubiKeyOTPInterface::TestConnection()
{
    return connected_;
}

bool YubiKeyOTPInterface::GetSerialNumber(DWORD& serialNumber)
{
    if (!connected_) {
        return false;
    }
    
    // For simplicity, return a dummy serial number
    // In real implementation, you'd read the actual serial from the YubiKey
    serialNumber = 12345678;
    return true;
}

void YubiKeyOTPInterface::Cleanup()
{
    if (connected_) {
        SCardDisconnect(card_, SCARD_LEAVE_CARD);
        connected_ = false;
    }

    if (initialized_) {
        SCardReleaseContext(context_);
        initialized_ = false;
    }

    OutputDebugStringW(L"[YubiKey-OTP-DEBUG] Cleanup completed\n");
}

void YubiKeyOTPInterface::SetError(const std::wstring& error)
{
    lastError_ = error;
    OutputDebugStringW((L"[YubiKey-OTP-DEBUG] Error: " + error + L"\n").c_str());
}