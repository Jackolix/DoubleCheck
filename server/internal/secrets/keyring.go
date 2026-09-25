// Package secrets implements envelope encryption for secrets at rest.
//
// A 32-byte master key (from configuration) encrypts one random data key per
// tenant. Secret columns are encrypted with the tenant's data key using
// AES-256-GCM, with the row identity as additional authenticated data, so a
// ciphertext cannot be moved to another row, column or tenant.
package secrets

import (
	"crypto/aes"
	"crypto/cipher"
	"crypto/rand"
	"encoding/base64"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"sync"
)

const (
	keySize = 32
	version = "v1"
)

// ErrDecrypt is returned for ciphertexts that fail authentication.
var ErrDecrypt = errors.New("secrets: cannot decrypt value (wrong master key or tampered data)")

// Keyring holds the master key and caches unwrapped tenant data keys.
type Keyring struct {
	master cipher.AEAD
	mu     sync.RWMutex
	cache  map[string]cipher.AEAD // tenant ID -> data key AEAD
}

// NewKeyring creates a keyring from a 32-byte master key.
func NewKeyring(masterKey []byte) (*Keyring, error) {
	aead, err := newAEAD(masterKey)
	if err != nil {
		return nil, fmt.Errorf("master key: %w", err)
	}
	return &Keyring{master: aead, cache: map[string]cipher.AEAD{}}, nil
}

// GenerateKey returns a new random 32-byte key.
func GenerateKey() []byte {
	k := make([]byte, keySize)
	if _, err := rand.Read(k); err != nil {
		panic(err)
	}
	return k
}

// EncodeKey / DecodeKey convert keys to and from their base64 form.
func EncodeKey(k []byte) string { return base64.StdEncoding.EncodeToString(k) }

func DecodeKey(s string) ([]byte, error) {
	k, err := base64.StdEncoding.DecodeString(strings.TrimSpace(s))
	if err != nil {
		return nil, fmt.Errorf("master key must be base64: %w", err)
	}
	if len(k) != keySize {
		return nil, fmt.Errorf("master key must be %d bytes, got %d", keySize, len(k))
	}
	return k, nil
}

// LoadOrCreateKeyFile reads a base64 master key from path, creating the file
// with a new key (mode 0600) if it does not exist. created reports whether a
// new key was written.
func LoadOrCreateKeyFile(path string) (key []byte, created bool, err error) {
	data, err := os.ReadFile(path)
	if err == nil {
		k, err := DecodeKey(string(data))
		return k, false, err
	}
	if !errors.Is(err, os.ErrNotExist) {
		return nil, false, err
	}
	if err := os.MkdirAll(filepath.Dir(path), 0o700); err != nil {
		return nil, false, err
	}
	k := GenerateKey()
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0o600)
	if err != nil {
		return nil, false, err
	}
	defer f.Close()
	if _, err := f.WriteString(EncodeKey(k) + "\n"); err != nil {
		return nil, false, err
	}
	return k, true, nil
}

// NewTenantKey creates a data key for a new tenant and returns it wrapped
// with the master key, ready to store in tenants.data_key.
func (k *Keyring) NewTenantKey(tenantID string) (string, error) {
	return seal(k.master, GenerateKey(), "tenant-key:"+tenantID)
}

// Tenant returns a cipher for one tenant's secrets.
func (k *Keyring) Tenant(tenantID, wrappedKey string) (*TenantCipher, error) {
	k.mu.RLock()
	aead, ok := k.cache[tenantID]
	k.mu.RUnlock()
	if !ok {
		raw, err := open(k.master, wrappedKey, "tenant-key:"+tenantID)
		if err != nil {
			return nil, err
		}
		if aead, err = newAEAD(raw); err != nil {
			return nil, err
		}
		k.mu.Lock()
		k.cache[tenantID] = aead
		k.mu.Unlock()
	}
	return &TenantCipher{tenantID: tenantID, aead: aead}, nil
}

// Forget drops a cached tenant key (after the tenant is deleted).
func (k *Keyring) Forget(tenantID string) {
	k.mu.Lock()
	delete(k.cache, tenantID)
	k.mu.Unlock()
}

// TenantCipher encrypts values for one tenant.
type TenantCipher struct {
	tenantID string
	aead     cipher.AEAD
}

// Encrypt seals plaintext for the column identified by purpose and rowID
// (for example "method.secret" and the method ID).
func (c *TenantCipher) Encrypt(purpose, rowID string, plaintext []byte) (string, error) {
	return seal(c.aead, plaintext, c.ad(purpose, rowID))
}

// Decrypt reverses Encrypt; purpose and rowID must match.
func (c *TenantCipher) Decrypt(purpose, rowID, ciphertext string) ([]byte, error) {
	return open(c.aead, ciphertext, c.ad(purpose, rowID))
}

// EncryptString and DecryptString are string conveniences.
func (c *TenantCipher) EncryptString(purpose, rowID, plaintext string) (string, error) {
	return c.Encrypt(purpose, rowID, []byte(plaintext))
}

func (c *TenantCipher) DecryptString(purpose, rowID, ciphertext string) (string, error) {
	b, err := c.Decrypt(purpose, rowID, ciphertext)
	return string(b), err
}

func (c *TenantCipher) ad(purpose, rowID string) string {
	return c.tenantID + "|" + purpose + "|" + rowID
}

func newAEAD(key []byte) (cipher.AEAD, error) {
	if len(key) != keySize {
		return nil, fmt.Errorf("key must be %d bytes", keySize)
	}
	block, err := aes.NewCipher(key)
	if err != nil {
		return nil, err
	}
	return cipher.NewGCM(block)
}

func seal(aead cipher.AEAD, plaintext []byte, ad string) (string, error) {
	nonce := make([]byte, aead.NonceSize())
	if _, err := rand.Read(nonce); err != nil {
		return "", err
	}
	ct := aead.Seal(nonce, nonce, plaintext, []byte(ad))
	return version + ":" + base64.RawStdEncoding.EncodeToString(ct), nil
}

func open(aead cipher.AEAD, s, ad string) ([]byte, error) {
	enc, ok := strings.CutPrefix(s, version+":")
	if !ok {
		return nil, ErrDecrypt
	}
	raw, err := base64.RawStdEncoding.DecodeString(enc)
	if err != nil || len(raw) < aead.NonceSize() {
		return nil, ErrDecrypt
	}
	pt, err := aead.Open(nil, raw[:aead.NonceSize()], raw[aead.NonceSize():], []byte(ad))
	if err != nil {
		return nil, ErrDecrypt
	}
	return pt, nil
}
