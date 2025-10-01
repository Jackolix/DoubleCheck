#pragma once

#include <windows.h>
#include <winscard.h>
#include <string>
#include <vector>

#pragma comment(lib, "winscard.lib")

// YubiKey OTP Programming Interface
// This is for programming the traditional YubiKey OTP (44-character codes), not OATH
namespace YubiKeyOTP {

    // YubiKey OTP Configuration Slot Commands
    const BYTE SLOT_CONFIG_1 = 0x01;    // Configure slot 1 (short press)
    const BYTE SLOT_CONFIG_2 = 0x03;    // Configure slot 2 (long press)
    
    // YubiKey Configuration Structure (for Yubico OTP mode)
    struct YubiKeyConfig {
        BYTE fixed[16];          // Fixed part (public ID)
        BYTE uid[6];             // Private ID
        BYTE key[16];            // AES-128 key
        BYTE accCode[6];         // Access code for configuration
        BYTE extFlags;           // Extended flags
        BYTE tktFlags;           // Ticket flags
        BYTE cfgFlags;           // Configuration flags
        BYTE crc;                // CRC
    };

    // YubiKey OTP credentials for programming
    struct OTPCredentials {
        std::vector<BYTE> aes_key;      // 16-byte AES-128 key
        std::vector<BYTE> private_id;   // 6-byte private ID
        std::vector<BYTE> public_id;    // Variable length public ID (ModHex encoded)
        int slot;                       // Slot number (1 or 2)
    };

    class YubiKeyOTPInterface {
    public:
        YubiKeyOTPInterface();
        ~YubiKeyOTPInterface();

        // Initialize the PC/SC context
        bool Initialize();
        
        // Connect to YubiKey
        bool Connect(const std::wstring& readerName = L"");
        
        // Program YubiKey OTP slot with given credentials
        bool ProgramOTPSlot(const OTPCredentials& credentials);
        
        // Test if YubiKey is responding
        bool TestConnection();
        
        // Get YubiKey serial number
        bool GetSerialNumber(DWORD& serialNumber);
        
        // Cleanup resources
        void Cleanup();
        
        // Get last error message
        std::wstring GetLastError() const { return lastError_; }

    private:
        SCARDCONTEXT context_;
        SCARDHANDLE card_;
        DWORD protocol_;
        bool initialized_;
        bool connected_;
        std::wstring lastError_;

        // Helper methods
        bool SendCommand(const std::vector<BYTE>& command, std::vector<BYTE>& response);
        bool FindYubiKeyReader(std::wstring& readerName);
        void SetError(const std::wstring& error);
        std::vector<BYTE> BuildConfigurationCommand(const OTPCredentials& credentials);
        BYTE CalculateCRC(const std::vector<BYTE>& data);
    };
}