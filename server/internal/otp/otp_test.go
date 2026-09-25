package otp

import (
	"crypto/aes"
	"encoding/binary"
	"encoding/hex"
	"errors"
	"strings"
	"testing"
	"time"
)

var rfcKey = []byte("12345678901234567890")

func TestHOTPRFC4226(t *testing.T) {
	want := []string{"755224", "287082", "359152", "969429", "338314", "254676", "287922", "162583", "399871", "520489"}
	for c, w := range want {
		if got := HOTP(rfcKey, uint64(c)); got != w {
			t.Errorf("counter %d: got %s want %s", c, got, w)
		}
	}
}

func TestTOTPRFC6238(t *testing.T) {
	// RFC 6238 SHA-1 vectors, last six digits.
	for unix, want := range map[int64]string{
		59: "287082", 1111111109: "081804", 1111111111: "050471",
		1234567890: "005924", 2000000000: "279037", 20000000000: "353130",
	} {
		if got := TOTP(rfcKey, time.Unix(unix, 0)); got != want {
			t.Errorf("t=%d: got %s want %s", unix, got, want)
		}
	}
}

func TestVerifyTOTPSkewAndReplay(t *testing.T) {
	now := time.Unix(1234567890, 0)
	cur := Step(now)
	prev := HOTP(rfcKey, uint64(cur-1))

	step, ok := VerifyTOTP(rfcKey, prev, now, 0, 1)
	if !ok || step != cur-1 {
		t.Fatalf("previous step not accepted: %d %v", step, ok)
	}
	if _, ok := VerifyTOTP(rfcKey, prev, now, step, 1); ok {
		t.Fatal("replayed code accepted")
	}
	if _, ok := VerifyTOTP(rfcKey, HOTP(rfcKey, uint64(cur-2)), now, 0, 1); ok {
		t.Fatal("code outside the skew window accepted")
	}
	if _, ok := VerifyTOTP(rfcKey, "12345", now, 0, 1); ok {
		t.Fatal("short code accepted")
	}
	if _, ok := VerifyTOTP(rfcKey, " "+TOTP(rfcKey, now)[:3]+" "+TOTP(rfcKey, now)[3:], now, 0, 1); !ok {
		t.Fatal("code with spaces rejected")
	}
}

func TestVerifyHOTPWindow(t *testing.T) {
	next, ok := VerifyHOTP(rfcKey, "969429", 0, 10) // counter 3
	if !ok || next != 4 {
		t.Fatalf("got next=%d ok=%v", next, ok)
	}
	if _, ok := VerifyHOTP(rfcKey, "969429", next, 10); ok {
		t.Fatal("reused HOTP code accepted")
	}
	if _, ok := VerifyHOTP(rfcKey, "520489", 0, 5); ok { // counter 9 outside window
		t.Fatal("code beyond the look-ahead window accepted")
	}
}

func TestSecretRoundTrip(t *testing.T) {
	s := GenerateSecret(20)
	if len(s) != 32 {
		t.Fatalf("20-byte secret should be 32 base32 chars, got %d", len(s))
	}
	k, err := DecodeSecret(strings.ToLower(s[:4]) + " " + s[4:])
	if err != nil || len(k) != 20 {
		t.Fatalf("decode: %v len=%d", err, len(k))
	}
}

func TestKeyURI(t *testing.T) {
	u := KeyURI("totp", "DoubleCheck", `CORP\alice`, "JBSWY3DPEHPK3PXP", 0)
	for _, part := range []string{"otpauth://totp/DoubleCheck:CORP%5Calice?", "secret=JBSWY3DPEHPK3PXP", "issuer=DoubleCheck", "period=30"} {
		if !strings.Contains(u, part) {
			t.Errorf("%s missing %q", u, part)
		}
	}
}

// yubicoToken builds a Yubico OTP the way a YubiKey does.
func yubicoToken(t *testing.T, creds YubicoCredentials, publicID []byte, usage uint16, session byte) string {
	t.Helper()
	pt := make([]byte, 16)
	copy(pt[0:6], creds.PrivateID)
	binary.LittleEndian.PutUint16(pt[6:8], usage)
	pt[8], pt[9], pt[10] = 0x30, 0xc2, 0x00 // timestamp
	pt[11] = session
	pt[12], pt[13] = 0x80, 0xbf // random
	binary.LittleEndian.PutUint16(pt[14:16], ^crc16(pt[:14]))
	block, err := aes.NewCipher(creds.AESKey)
	if err != nil {
		t.Fatal(err)
	}
	ct := make([]byte, 16)
	block.Encrypt(ct, pt)
	return ModhexEncode(publicID) + ModhexEncode(ct)
}

func TestVerifyYubico(t *testing.T) {
	creds := NewYubicoCredentials()
	pub := []byte{1, 2, 3, 4, 5, 6}
	tok := yubicoToken(t, creds, pub, 5, 0)
	if len(tok) != 44 {
		t.Fatalf("token length %d", len(tok))
	}

	res, err := VerifyYubico(tok, creds, "", 0, 0)
	if err != nil {
		t.Fatalf("valid token rejected: %v", err)
	}
	if res.UsageCounter != 5 || res.SessionCounter != 0 || res.PublicID != ModhexEncode(pub) {
		t.Fatalf("unexpected result %+v", res)
	}

	if _, err := VerifyYubico(tok, creds, "", res.UsageCounter, res.SessionCounter); !errors.Is(err, ErrYubicoReplay) {
		t.Fatalf("replay: got %v", err)
	}
	next := yubicoToken(t, creds, pub, 5, 1)
	if _, err := VerifyYubico(next, creds, res.PublicID, res.UsageCounter, res.SessionCounter); err != nil {
		t.Fatalf("next session token rejected: %v", err)
	}
	if _, err := VerifyYubico(tok, creds, ModhexEncode([]byte{9, 9, 9, 9, 9, 9}), 0, 0); !errors.Is(err, ErrYubicoKey) {
		t.Fatalf("foreign public ID: got %v", err)
	}
	other := NewYubicoCredentials()
	if _, err := VerifyYubico(tok, other, "", 0, 0); !errors.Is(err, ErrYubicoKey) {
		t.Fatalf("wrong key: got %v", err)
	}
	if _, err := VerifyYubico("not-a-token", creds, "", 0, 0); !errors.Is(err, ErrYubicoFormat) {
		t.Fatalf("garbage: got %v", err)
	}
}

func TestModhex(t *testing.T) {
	b, _ := hex.DecodeString("0123456789abcdef")
	if got := ModhexEncode(b); got != "cbdefghijklnrtuv" {
		t.Fatalf("encode: %s", got)
	}
	back, err := ModhexDecode("CBDEFGHIJKLNRTUV")
	if err != nil || hex.EncodeToString(back) != "0123456789abcdef" {
		t.Fatalf("decode: %x %v", back, err)
	}
}
