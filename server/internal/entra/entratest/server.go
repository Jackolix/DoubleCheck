// Package entratest is a stand-in for Microsoft's sign-in service in tests.
package entratest

import (
	"crypto"
	"crypto/rand"
	"crypto/rsa"
	"crypto/sha256"
	"encoding/base64"
	"encoding/json"
	"math/big"
	"net/http"
	"net/http/httptest"
	"sync/atomic"
	"testing"
)

const (
	TenantID = "11111111-2222-3333-4444-555555555555"
	ClientID = "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee"
)

// Server hands out the public key and signs tokens.
type Server struct {
	*httptest.Server
	Key   *rsa.PrivateKey
	Kid   atomic.Value // string
	Loads atomic.Int32 // how often the keys were fetched
}

func New(t testing.TB) *Server {
	t.Helper()
	key, err := rsa.GenerateKey(rand.Reader, 2048)
	if err != nil {
		t.Fatal(err)
	}
	s := &Server{Key: key}
	s.Kid.Store("key1")
	s.Server = httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.URL.Path != "/"+TenantID+"/discovery/v2.0/keys" {
			http.Error(w, `{"error":"invalid_tenant"}`, http.StatusBadRequest)
			return
		}
		s.Loads.Add(1)
		_ = json.NewEncoder(w).Encode(map[string]any{"keys": []map[string]string{{"kty": "RSA", "use": "sig", "kid": s.Kid.Load().(string),
			"n": b64(key.N.Bytes()), "e": b64(big.NewInt(int64(key.E)).Bytes())}}})
	}))
	t.Cleanup(s.Close)
	return s
}

func b64(b []byte) string { return base64.RawURLEncoding.EncodeToString(b) }

// Token signs an ID token with these claims.
func (s *Server) Token(t testing.TB, claims map[string]any) string {
	t.Helper()
	return Sign(t, s.Key, map[string]any{"alg": "RS256", "typ": "JWT", "kid": s.Kid.Load()}, claims)
}

// Sign makes an RS256 token with any header.
func Sign(t testing.TB, key *rsa.PrivateKey, head, claims map[string]any) string {
	t.Helper()
	h, _ := json.Marshal(head)
	c, err := json.Marshal(claims)
	if err != nil {
		t.Fatal(err)
	}
	signed := b64(h) + "." + b64(c)
	sum := sha256.Sum256([]byte(signed))
	sig, err := rsa.SignPKCS1v15(rand.Reader, key, crypto.SHA256, sum[:])
	if err != nil {
		t.Fatal(err)
	}
	return signed + "." + b64(sig)
}

// Claims are those of a valid token.
func Claims(oid, upn, nonce string, now int64) map[string]any {
	return map[string]any{"iss": "https://login.microsoftonline.com/" + TenantID + "/v2.0", "aud": ClientID, "tid": TenantID,
		"oid": oid, "preferred_username": upn, "nonce": nonce, "nbf": now - 300, "exp": now + 3600, "amr": []string{"pwd", "mfa"}}
}
