package services

import (
	"crypto/aes"
	"crypto/rand"
	"encoding/hex"
	"fmt"
	"log"
	"strings"
)

// YubiKeyOTPValidator handles YubiKey OTP validation with local AES keys
type YubiKeyOTPValidator struct{}

// NewYubiKeyOTPValidator creates a new YubiKey OTP validator
func NewYubiKeyOTPValidator() *YubiKeyOTPValidator {
	return &YubiKeyOTPValidator{}
}

// ModHexToHex converts YubiKey ModHex encoding to standard hex
func (v *YubiKeyOTPValidator) ModHexToHex(modhex string) (string, error) {
	// YubiKey ModHex alphabet: cbdefghijklnrtuv
	// Standard hex alphabet:   0123456789abcdef
	modHexMap := map[rune]rune{
		'c': '0', 'b': '1', 'd': '2', 'e': '3',
		'f': '4', 'g': '5', 'h': '6', 'i': '7',
		'j': '8', 'k': '9', 'l': 'a', 'n': 'b',
		'r': 'c', 't': 'd', 'u': 'e', 'v': 'f',
	}
	
	var result strings.Builder
	for _, ch := range strings.ToLower(modhex) {
		if hexChar, exists := modHexMap[ch]; exists {
			result.WriteRune(hexChar)
		} else {
			return "", fmt.Errorf("invalid ModHex character: %c", ch)
		}
	}
	
	return result.String(), nil
}

// HexToModHex converts standard hex to YubiKey ModHex encoding
func (v *YubiKeyOTPValidator) HexToModHex(hex string) (string, error) {
	// Standard hex alphabet:   0123456789abcdef
	// YubiKey ModHex alphabet: cbdefghijklnrtuv
	hexToModMap := map[rune]rune{
		'0': 'c', '1': 'b', '2': 'd', '3': 'e',
		'4': 'f', '5': 'g', '6': 'h', '7': 'i',
		'8': 'j', '9': 'k', 'a': 'l', 'b': 'n',
		'c': 'r', 'd': 't', 'e': 'u', 'f': 'v',
	}
	
	var result strings.Builder
	for _, ch := range strings.ToLower(hex) {
		if modHexChar, exists := hexToModMap[ch]; exists {
			result.WriteRune(modHexChar)
		} else {
			return "", fmt.Errorf("invalid hex character: %c", ch)
		}
	}
	
	return result.String(), nil
}

// ValidateOTP validates a YubiKey OTP against stored AES key and counters
func (v *YubiKeyOTPValidator) ValidateOTP(otp, aesKeyHex, privateIDHex string, usageCounter, sessionCounter int64) (*OTPValidationResult, error) {
	log.Printf("YubiKeyOTP: Validating OTP length=%d, aesKey length=%d, privateID length=%d", len(otp), len(aesKeyHex), len(privateIDHex))
	
	// YubiKey OTP should be 44 characters (12 char public ID + 32 char ciphertext)
	if len(otp) != 44 {
		return &OTPValidationResult{Valid: false, Error: "Invalid OTP length"}, nil
	}
	
	// Extract public ID (first 12 chars) and ciphertext (last 32 chars)
	publicIDModHex := otp[:12]
	ciphertextModHex := otp[12:]
	
	// Convert ciphertext from ModHex to hex
	ciphertextHex, err := v.ModHexToHex(ciphertextModHex)
	if err != nil {
		return &OTPValidationResult{Valid: false, Error: fmt.Sprintf("ModHex conversion failed: %v", err)}, nil
	}
	
	// Convert hex to bytes
	ciphertext, err := hex.DecodeString(ciphertextHex)
	if err != nil {
		return &OTPValidationResult{Valid: false, Error: fmt.Sprintf("Hex decode failed: %v", err)}, nil
	}
	
	// Decrypt with AES-128 ECB
	aesKey, err := hex.DecodeString(aesKeyHex)
	if err != nil {
		return &OTPValidationResult{Valid: false, Error: fmt.Sprintf("AES key decode failed: %v", err)}, nil
	}
	
	block, err := aes.NewCipher(aesKey)
	if err != nil {
		return &OTPValidationResult{Valid: false, Error: fmt.Sprintf("AES cipher creation failed: %v", err)}, nil
	}
	
	// AES ECB decryption (no IV)
	if len(ciphertext) != 16 {
		return &OTPValidationResult{Valid: false, Error: "Invalid ciphertext length"}, nil
	}
	
	plaintext := make([]byte, 16)
	block.Decrypt(plaintext, ciphertext)
	
	// Parse decrypted data
	// Bytes 0-5: Private ID (6 bytes)
	// Bytes 6-7: Usage counter (2 bytes, little-endian)
	// Bytes 8-9: Session counter (2 bytes, little-endian) 
	// Bytes 10-11: Timestamp (2 bytes, little-endian)
	// Bytes 12-13: Random (2 bytes)
	// Bytes 14-15: CRC16 (2 bytes, little-endian)
	
	decryptedPrivateID := hex.EncodeToString(plaintext[0:6])
	decryptedUsageCounter := int64(plaintext[6]) | (int64(plaintext[7]) << 8)
	decryptedSessionCounter := int64(plaintext[8]) | (int64(plaintext[9]) << 8)
	
	log.Printf("YubiKeyOTP: Decrypted - privateID=%s, usageCounter=%d, sessionCounter=%d", 
		decryptedPrivateID, decryptedUsageCounter, decryptedSessionCounter)
	
	// Validate private ID
	if decryptedPrivateID != strings.ToLower(privateIDHex) {
		return &OTPValidationResult{Valid: false, Error: "Private ID mismatch"}, nil
	}
	
	// Validate CRC16
	if !v.validateCRC16(plaintext) {
		return &OTPValidationResult{Valid: false, Error: "CRC validation failed"}, nil
	}
	
	// Validate counters (prevent replay attacks)
	if decryptedUsageCounter < usageCounter {
		return &OTPValidationResult{Valid: false, Error: "Usage counter too low"}, nil
	}
	
	if decryptedUsageCounter == usageCounter && decryptedSessionCounter <= sessionCounter {
		return &OTPValidationResult{Valid: false, Error: "Session counter too low"}, nil
	}
	
	log.Printf("YubiKeyOTP: Validation successful - updating counters to usage=%d, session=%d", 
		decryptedUsageCounter, decryptedSessionCounter)
	
	return &OTPValidationResult{
		Valid: true,
		NewUsageCounter: decryptedUsageCounter,
		NewSessionCounter: decryptedSessionCounter,
		PublicID: publicIDModHex,
	}, nil
}

// validateCRC16 validates the CRC16 checksum
func (v *YubiKeyOTPValidator) validateCRC16(data []byte) bool {
	// ISO13239 1st complement checksum
	// Checksum spans all bytes and should give fixed residual 0xf0b8
	crc := uint16(0xffff)
	
	for _, b := range data {
		crc ^= uint16(b)
		for i := 0; i < 8; i++ {
			if crc&0x0001 != 0 {
				crc = (crc >> 1) ^ 0x8408
			} else {
				crc = crc >> 1
			}
		}
	}
	
	return crc == 0xf0b8
}

// GenerateYubiKeyOTPCredentials generates AES key and private ID for YubiKey programming
func (v *YubiKeyOTPValidator) GenerateYubiKeyOTPCredentials() (*YubiKeyOTPCredentials, error) {
	// Generate random AES-128 key (16 bytes)
	aesKey := make([]byte, 16)
	if _, err := rand.Read(aesKey); err != nil {
		return nil, fmt.Errorf("failed to generate AES key: %v", err)
	}

	// Generate random private ID (6 bytes)
	privateID := make([]byte, 6)
	if _, err := rand.Read(privateID); err != nil {
		return nil, fmt.Errorf("failed to generate private ID: %v", err)
	}
	
	return &YubiKeyOTPCredentials{
		AESKey:    hex.EncodeToString(aesKey),
		PrivateID: hex.EncodeToString(privateID),
	}, nil
}

// OTPValidationResult represents the result of OTP validation
type OTPValidationResult struct {
	Valid             bool
	Error             string
	NewUsageCounter   int64
	NewSessionCounter int64
	PublicID          string
}

// YubiKeyOTPCredentials represents credentials for YubiKey OTP setup
type YubiKeyOTPCredentials struct {
	AESKey    string
	PrivateID string
	PublicID  string // Set after programming YubiKey
}