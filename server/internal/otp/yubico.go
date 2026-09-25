package otp

import (
	"crypto/aes"
	"crypto/rand"
	"crypto/subtle"
	"encoding/binary"
	"encoding/hex"
	"errors"
	"strings"
)

const modhexAlphabet = "cbdefghijklnrtuv"

// Yubico OTP errors.
var (
	ErrYubicoFormat  = errors.New("not a Yubico OTP")
	ErrYubicoKey     = errors.New("OTP was not produced by this key")
	ErrYubicoReplay  = errors.New("OTP was already used")
	ErrYubicoKeySize = errors.New("AES key must be 16 bytes and private ID 6 bytes")
)

// YubicoCredentials are programmed into a YubiKey slot in Yubico OTP mode.
type YubicoCredentials struct {
	AESKey    []byte // 16 bytes
	PrivateID []byte // 6 bytes
}

// NewYubicoCredentials creates random credentials.
func NewYubicoCredentials() YubicoCredentials {
	c := YubicoCredentials{AESKey: make([]byte, 16), PrivateID: make([]byte, 6)}
	if _, err := rand.Read(c.AESKey); err != nil {
		panic(err)
	}
	if _, err := rand.Read(c.PrivateID); err != nil {
		panic(err)
	}
	return c
}

// YubicoResult is a verified Yubico OTP.
type YubicoResult struct {
	PublicID       string // modhex public ID (first 12 characters)
	UsageCounter   int64
	SessionCounter int64
}

// ModhexDecode converts modhex to bytes.
func ModhexDecode(s string) ([]byte, error) {
	var b strings.Builder
	for _, r := range strings.ToLower(s) {
		i := strings.IndexRune(modhexAlphabet, r)
		if i < 0 {
			return nil, ErrYubicoFormat
		}
		b.WriteByte("0123456789abcdef"[i])
	}
	return hex.DecodeString(b.String())
}

// ModhexEncode converts bytes to modhex.
func ModhexEncode(data []byte) string {
	h := hex.EncodeToString(data)
	var b strings.Builder
	for _, r := range h {
		b.WriteByte(modhexAlphabet[strings.IndexRune("0123456789abcdef", r)])
	}
	return b.String()
}

// VerifyYubico decrypts and checks a 44-character Yubico OTP. It rejects
// OTPs whose counters are not greater than (usage, session), and OTPs from a
// different public ID when expectedPublicID is set.
func VerifyYubico(otpStr string, creds YubicoCredentials, expectedPublicID string, usage, session int64) (*YubicoResult, error) {
	if len(creds.AESKey) != 16 || len(creds.PrivateID) != 6 {
		return nil, ErrYubicoKeySize
	}
	otpStr = strings.ToLower(strings.TrimSpace(otpStr))
	if len(otpStr) < 32+1 || len(otpStr) > 32+32 {
		return nil, ErrYubicoFormat
	}
	publicID := otpStr[:len(otpStr)-32]
	if expectedPublicID != "" && publicID != strings.ToLower(expectedPublicID) {
		return nil, ErrYubicoKey
	}
	ct, err := ModhexDecode(otpStr[len(otpStr)-32:])
	if err != nil || len(ct) != 16 {
		return nil, ErrYubicoFormat
	}
	block, err := aes.NewCipher(creds.AESKey)
	if err != nil {
		return nil, err
	}
	pt := make([]byte, 16)
	block.Decrypt(pt, ct)

	if crc16(pt) != 0xf0b8 {
		return nil, ErrYubicoKey
	}
	if subtle.ConstantTimeCompare(pt[0:6], creds.PrivateID) != 1 {
		return nil, ErrYubicoKey
	}
	res := &YubicoResult{
		PublicID:       publicID,
		UsageCounter:   int64(binary.LittleEndian.Uint16(pt[6:8])),
		SessionCounter: int64(pt[11]), // 8-bit session counter
	}
	if res.UsageCounter < usage || (res.UsageCounter == usage && res.SessionCounter <= session) {
		return nil, ErrYubicoReplay
	}
	return res, nil
}

// crc16 is the ISO 13239 CRC used by Yubico OTP; a valid block leaves the
// residue 0xf0b8.
func crc16(data []byte) uint16 {
	crc := uint16(0xffff)
	for _, b := range data {
		crc ^= uint16(b)
		for range 8 {
			if crc&1 != 0 {
				crc = (crc >> 1) ^ 0x8408
			} else {
				crc >>= 1
			}
		}
	}
	return crc
}
