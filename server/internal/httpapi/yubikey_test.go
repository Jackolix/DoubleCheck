package httpapi_test

import (
	"crypto/aes"
	"encoding/binary"
	"encoding/hex"
	"testing"

	"github.com/Jackolix/DoubleCheck/server/internal/otp"
)

// fakeYubiKey emits Yubico OTPs like a programmed YubiKey slot.
type fakeYubiKey struct {
	t        *testing.T
	aesKey   []byte
	private  []byte
	publicID []byte
	usage    uint16
	session  byte
}

func yubikey(t *testing.T, aesHex, privateHex string) *fakeYubiKey {
	k, _ := hex.DecodeString(aesHex)
	p, _ := hex.DecodeString(privateHex)
	return &fakeYubiKey{t: t, aesKey: k, private: p, publicID: []byte{0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6}, usage: 1}
}

func (y *fakeYubiKey) press() string {
	pt := make([]byte, 16)
	copy(pt, y.private)
	binary.LittleEndian.PutUint16(pt[6:8], y.usage)
	pt[11] = y.session
	y.session++
	crc := uint16(0xffff)
	for _, b := range pt[:14] {
		crc ^= uint16(b)
		for range 8 {
			if crc&1 != 0 {
				crc = crc>>1 ^ 0x8408
			} else {
				crc >>= 1
			}
		}
	}
	binary.LittleEndian.PutUint16(pt[14:], ^crc)
	block, err := aes.NewCipher(y.aesKey)
	if err != nil {
		y.t.Fatal(err)
	}
	ct := make([]byte, 16)
	block.Encrypt(ct, pt)
	return otp.ModhexEncode(y.publicID) + otp.ModhexEncode(ct)
}
