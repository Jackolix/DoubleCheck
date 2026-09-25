// Package otp implements HOTP (RFC 4226), TOTP (RFC 6238) and Yubico OTP
// verification, plus helpers for provisioning authenticator apps.
package otp

import (
	"crypto/hmac"
	"crypto/rand"
	"crypto/sha1"
	"crypto/subtle"
	"encoding/base32"
	"encoding/binary"
	"fmt"
	"net/url"
	"strings"
	"time"
)

const (
	Digits = 6
	Period = 30 // seconds per TOTP step
)

var b32 = base32.StdEncoding.WithPadding(base32.NoPadding)

// GenerateSecret returns a random base32 secret of size bytes (20 for
// YubiKey OATH compatibility, 20-32 for apps).
func GenerateSecret(size int) string {
	b := make([]byte, size)
	if _, err := rand.Read(b); err != nil {
		panic(err)
	}
	return b32.EncodeToString(b)
}

// DecodeSecret parses a base32 secret, tolerating lowercase, spaces and padding.
func DecodeSecret(secret string) ([]byte, error) {
	s := strings.ToUpper(strings.NewReplacer(" ", "", "-", "", "=", "").Replace(secret))
	key, err := b32.DecodeString(s)
	if err != nil {
		return nil, fmt.Errorf("invalid base32 secret: %w", err)
	}
	return key, nil
}

// HOTP computes the code for counter (RFC 4226, SHA-1, 6 digits).
func HOTP(key []byte, counter uint64) string {
	var msg [8]byte
	binary.BigEndian.PutUint64(msg[:], counter)
	mac := hmac.New(sha1.New, key)
	mac.Write(msg[:])
	sum := mac.Sum(nil)
	off := sum[len(sum)-1] & 0x0f
	bin := binary.BigEndian.Uint32(sum[off:off+4]) & 0x7fffffff
	return fmt.Sprintf("%0*d", Digits, bin%1_000_000)
}

// Step returns the TOTP time step for t.
func Step(t time.Time) int64 { return t.Unix() / Period }

// TOTP computes the code for time t.
func TOTP(key []byte, t time.Time) string { return HOTP(key, uint64(Step(t))) }

// NormalizeCode strips spaces from user input.
func NormalizeCode(code string) string {
	return strings.ReplaceAll(strings.TrimSpace(code), " ", "")
}

func equal(a, b string) bool { return subtle.ConstantTimeCompare([]byte(a), []byte(b)) == 1 }

// VerifyTOTP checks code against steps now-skew..now+skew and rejects steps
// at or before lastStep (replay protection). It returns the matched step.
func VerifyTOTP(key []byte, code string, now time.Time, lastStep int64, skew int64) (step int64, ok bool) {
	code = NormalizeCode(code)
	if len(code) != Digits {
		return 0, false
	}
	cur := Step(now)
	for s := cur - skew; s <= cur+skew; s++ {
		if s <= lastStep {
			continue
		}
		if equal(HOTP(key, uint64(s)), code) {
			return s, true
		}
	}
	return 0, false
}

// VerifyHOTP checks code against counters next..next+window and returns the
// counter to expect next time.
func VerifyHOTP(key []byte, code string, next uint64, window uint64) (newNext uint64, ok bool) {
	code = NormalizeCode(code)
	if len(code) != Digits {
		return next, false
	}
	for c := next; c <= next+window; c++ {
		if equal(HOTP(key, c), code) {
			return c + 1, true
		}
	}
	return next, false
}

// KeyURI builds an otpauth:// URI for authenticator apps.
func KeyURI(kind, issuer, account, secret string, counter uint64) string {
	label := url.PathEscape(issuer) + ":" + url.PathEscape(account)
	v := url.Values{}
	v.Set("secret", secret)
	v.Set("issuer", issuer)
	v.Set("algorithm", "SHA1")
	v.Set("digits", fmt.Sprint(Digits))
	if kind == "hotp" {
		v.Set("counter", fmt.Sprint(counter))
	} else {
		kind = "totp"
		v.Set("period", fmt.Sprint(Period))
	}
	return "otpauth://" + kind + "/" + label + "?" + v.Encode()
}
