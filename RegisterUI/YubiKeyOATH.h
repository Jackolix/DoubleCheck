#pragma once

#include <windows.h>
#include <winscard.h>
#include <string>
#include <vector>
#include <memory>

#pragma comment(lib, "winscard.lib")

// OATH APDU Commands for YubiKey
namespace YubiKeyOATH {
    
    // OATH Application ID
    const BYTE OATH_AID[] = { 0xA0, 0x00, 0x00, 0x05, 0x27, 0x21, 0x01 };
    const DWORD OATH_AID_LEN = sizeof(OATH_AID);
    
    // OATH Instruction codes for YubiKey
    const BYTE INS_SELECT = 0xA4;      // Standard SELECT
    const BYTE INS_LIST = 0xA1;        // List credentials
    const BYTE INS_PUT = 0x01;         // Put/store credential  
    const BYTE INS_DELETE = 0x02;      // Delete credential
    const BYTE INS_SET_CODE = 0x03;    // Set access code
    const BYTE INS_RESET = 0x04;       // Reset OATH application
    const BYTE INS_CALCULATE = 0xA2;   // Calculate response for one credential
    const BYTE INS_VALIDATE = 0xA3;    // Validate access code
    const BYTE INS_CALCULATE_ALL = 0xA4; // Calculate all responses
    const BYTE INS_SEND_REMAINING = 0xA5; // Get remaining data
    
    // OATH Types for YubiKey (used in algorithm/type byte)
    const BYTE OATH_TYPE_HOTP = 0x01;  // HOTP type (high nibble = 1)
    const BYTE OATH_TYPE_TOTP = 0x02;  // TOTP type (high nibble = 2)
    
    // OATH Algorithm (used in Key TLV)
    const BYTE OATH_ALG_SHA1 = 0x01;   // HMAC-SHA1
    const BYTE OATH_ALG_SHA256 = 0x02; // HMAC-SHA256
    
    // Response codes
    const WORD SW_SUCCESS = 0x9000;
    const WORD SW_MORE_DATA = 0x6100;
    const WORD SW_WRONG_DATA = 0x6A80;
    const WORD SW_NOT_FOUND = 0x6A82;
    const WORD SW_NO_SPACE = 0x6A84;
    
    struct OATHCredential {
        std::string name;
        std::vector<BYTE> secret;
        BYTE type;          // OATH_TYPE_HOTP or OATH_TYPE_TOTP
        BYTE algorithm;     // OATH_ALG_SHA1 or OATH_ALG_SHA256
        BYTE digits;        // 6 or 8
        DWORD period;       // For TOTP (usually 30)
        DWORD counter;      // For HOTP
        std::string touch_policy; // "NEVER" or "ALWAYS"
    };

    // YubiKey OTP Configuration (different from OATH)
    struct OTPCredential {
        std::vector<BYTE> aes_key;      // 16-byte AES-128 key
        std::vector<BYTE> private_id;   // 6-byte private ID
        std::string public_id;          // 6-byte public ID (ModHex encoded)
        BYTE slot;                      // YubiKey slot (1 or 2)
        bool short_press;               // Short press vs long press
    };
    
    class YubiKeyInterface {
    private:
        SCARDCONTEXT hContext;
        SCARDHANDLE hCard;
        DWORD dwActiveProtocol;
        bool connected;
        std::string readerName;
        
        // Internal helper methods
        LONG SendAPDU(const BYTE* command, DWORD cmdLen, BYTE* response, DWORD* respLen);
        LONG SelectOATHApplication();
        std::vector<BYTE> BuildPutAPDU(const OATHCredential& cred);
        std::vector<BYTE> BuildCalculateAPDU(const std::string& name, const BYTE* challenge = nullptr, DWORD challengeLen = 0);
        bool ParseOATHResponse(const BYTE* response, DWORD respLen, std::string& result);
        WORD GetStatusWord(const BYTE* response, DWORD respLen);
        
    public:
        YubiKeyInterface();
        ~YubiKeyInterface();
        
        // Connection management
        bool Initialize();
        bool Connect(const std::string& reader = "");
        bool Disconnect();
        void Cleanup();
        
        // YubiKey detection and enumeration
        std::vector<std::string> ListReaders();
        bool IsYubiKeyPresent();
        std::string GetYubiKeySerial();
        
        // OATH operations
        bool ResetOATH();
        bool PutCredential(const OATHCredential& credential);
        bool DeleteCredential(const std::string& name);
        std::vector<std::string> ListCredentials();
        // The kind of the credential of this name (LIST): OATH_TYPE_HOTP,
        // OATH_TYPE_TOTP, or 0 when the key has none. False if the key didn't
        // answer the list.
        bool GetCredentialType(const std::string& name, BYTE& type);
        std::string CalculateOTP(const std::string& name);
        std::string CalculateHOTP(const std::string& name);
        std::string CalculateTOTP(const std::string& name);
        std::string CalculateTOTPWithTime(const std::string& name, time_t timestamp);
        bool ValidateCode(const std::string& name, const std::string& code);

        // YubiKey OTP operations (different from OATH)
        bool ProgramOTPSlot(const OTPCredential& credential);
        std::string GetOTPPublicID(BYTE slot);
        bool DeleteOTPSlot(BYTE slot);
        
        // Utility methods
        static std::vector<BYTE> GenerateSecret(size_t length = 20);
        static std::string Base32Encode(const std::vector<BYTE>& data);
        static std::vector<BYTE> Base32Decode(const std::string& encoded);
        
        // Error handling
        std::string GetLastError() const;
        
    private:
        std::string lastError;
        void SetLastError(const std::string& error);
        std::string CheckSmartCardService();
    };
}