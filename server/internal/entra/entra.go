// Package entra signs a user in with Microsoft Entra ID in a browser (OpenID
// Connect) and checks the ID token that comes back.
//
// The token comes through the browser with response_mode=form_post. That needs
// no client secret, which would expire and lock everybody out, and nothing but
// the token's signature is trusted.
package entra

import (
	"context"
	"crypto"
	"crypto/rsa"
	"crypto/sha256"
	"crypto/subtle"
	"encoding/base64"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"math/big"
	"net/http"
	"net/url"
	"slices"
	"strings"
	"sync"
	"time"
)

// LoginBase is Microsoft's sign-in service (public cloud).
const LoginBase = "https://login.microsoftonline.com"

const (
	leeway     = 5 * time.Minute // clocks differ
	keysMaxAge = 24 * time.Hour  // Microsoft replaces its keys now and then
	keysRetry  = time.Minute     // at most one early refresh for an unknown key
)

// ErrToken: the ID token is not valid for this sign-in.
var ErrToken = errors.New("Microsoft's answer is not valid")

// Client talks to Microsoft's sign-in service. Its zero value works.
type Client struct {
	HTTP *http.Client
	Base string // for tests; LoginBase if empty
	Now  func() time.Time

	mu   sync.Mutex
	keys map[string]*keySet // by tenant ID
}

type keySet struct {
	at   time.Time
	keys map[string]*rsa.PublicKey
}

// Request is one sign-in.
type Request struct {
	TenantID, ClientID string // of the app registration
	RedirectURI        string
	State, Nonce       string
	LoginHint          string // the account to sign in with; may be empty
	SelectAccount      bool   // let the user pick another account
}

// Identity is who signed in.
type Identity struct {
	ObjectID  string // in the tenant; never changes
	UPN       string
	OnPremSID string // needs the optional claim onprem_sid; "" for cloud-only users
	// MFA is whether Microsoft asked for a second factor, now or earlier in
	// this browser's session. It needs the optional claim amr; HasAMR tells
	// that the claim is there.
	MFA, HasAMR bool
}

func (c *Client) base() string {
	if c.Base != "" {
		return c.Base
	}
	return LoginBase
}

func (c *Client) now() time.Time {
	if c.Now != nil {
		return c.Now()
	}
	return time.Now()
}

// AuthorizeURL is where the browser signs in.
func (c *Client) AuthorizeURL(r Request) string {
	q := url.Values{
		"client_id":     {r.ClientID},
		"response_type": {"id_token"},
		"response_mode": {"form_post"},
		"redirect_uri":  {r.RedirectURI},
		"scope":         {"openid profile"},
		"state":         {r.State},
		"nonce":         {r.Nonce},
		// Asks for MFA in this sign-in. Verify checks that it happened.
		"claims": {`{"id_token":{"amr":{"essential":true,"values":["mfa"]}}}`},
	}
	if r.SelectAccount {
		q.Set("prompt", "select_account")
	} else if r.LoginHint != "" {
		q.Set("login_hint", r.LoginHint)
	}
	return c.base() + "/" + url.PathEscape(r.TenantID) + "/oauth2/v2.0/authorize?" + q.Encode()
}

type claims struct {
	Issuer    string          `json:"iss"`
	Audience  string          `json:"aud"`
	Expires   int64           `json:"exp"`
	NotBefore int64           `json:"nbf"`
	Nonce     string          `json:"nonce"`
	TenantID  string          `json:"tid"`
	ObjectID  string          `json:"oid"`
	UPN       string          `json:"preferred_username"`
	OnPremSID string          `json:"onprem_sid"`
	AMR       json.RawMessage `json:"amr"`
}

// Verify checks an ID token that belongs to a request and returns who it is about.
func (c *Client) Verify(ctx context.Context, r Request, token string) (*Identity, error) {
	invalid := func(why string) (*Identity, error) { return nil, fmt.Errorf("%w: %s", ErrToken, why) }
	parts := strings.Split(token, ".")
	if len(parts) != 3 || len(token) > 64<<10 {
		return invalid("not a token")
	}
	var head struct {
		Alg, Kid string
	}
	var cl claims
	sig, err := base64.RawURLEncoding.DecodeString(parts[2])
	if err != nil || !decode(parts[0], &head) || !decode(parts[1], &cl) {
		return invalid("not a token")
	}
	// Fixed, never chosen by the token: "none" and HMAC would forge it.
	if head.Alg != "RS256" {
		return invalid("signed with " + head.Alg)
	}
	key, err := c.key(ctx, r.TenantID, head.Kid)
	if err != nil {
		return nil, err
	}
	sum := sha256.Sum256([]byte(parts[0] + "." + parts[1]))
	if key == nil || rsa.VerifyPKCS1v15(key, crypto.SHA256, sum[:], sig) != nil {
		return invalid("wrong signature")
	}

	now := c.now()
	switch {
	case !strings.EqualFold(cl.TenantID, r.TenantID) || !strings.EqualFold(cl.Issuer, LoginBase+"/"+r.TenantID+"/v2.0"):
		return invalid("from another tenant")
	case !strings.EqualFold(cl.Audience, r.ClientID):
		return invalid("for another app")
	case r.Nonce == "" || subtle.ConstantTimeCompare([]byte(cl.Nonce), []byte(r.Nonce)) != 1:
		return invalid("for another sign-in")
	case now.After(time.Unix(cl.Expires, 0).Add(leeway)) || now.Before(time.Unix(cl.NotBefore, 0).Add(-leeway)):
		return invalid("expired, or the server's clock is wrong")
	case cl.ObjectID == "":
		return invalid("without an account")
	}
	id := &Identity{ObjectID: cl.ObjectID, UPN: cl.UPN, OnPremSID: strings.ToUpper(cl.OnPremSID)}
	var amr []string
	if json.Unmarshal(cl.AMR, &amr) != nil {
		var one string
		if json.Unmarshal(cl.AMR, &one) == nil && one != "" {
			amr = []string{one}
		}
	}
	id.HasAMR, id.MFA = len(amr) > 0, slices.Contains(amr, "mfa")
	return id, nil
}

func decode(part string, v any) bool {
	b, err := base64.RawURLEncoding.DecodeString(part)
	return err == nil && json.Unmarshal(b, v) == nil
}

// Check loads the tenant's keys: the tenant exists and Microsoft can be reached.
func (c *Client) Check(ctx context.Context, tenantID string) error {
	_, err := c.load(ctx, tenantID)
	return err
}

// key returns the public key with an ID, or nil when the tenant has none.
func (c *Client) key(ctx context.Context, tenantID, kid string) (*rsa.PublicKey, error) {
	c.mu.Lock()
	set := c.keys[tenantID]
	c.mu.Unlock()
	if set != nil {
		age := c.now().Sub(set.at)
		if k := set.keys[kid]; (k != nil && age < keysMaxAge) || (k == nil && age < keysRetry) {
			return k, nil
		}
	}
	set, err := c.load(ctx, tenantID)
	if err != nil {
		return nil, err
	}
	return set.keys[kid], nil
}

func (c *Client) load(ctx context.Context, tenantID string) (*keySet, error) {
	ctx, cancel := context.WithTimeout(ctx, 15*time.Second)
	defer cancel()
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, c.base()+"/"+url.PathEscape(tenantID)+"/discovery/v2.0/keys", nil)
	if err != nil {
		return nil, err
	}
	hc := c.HTTP
	if hc == nil {
		hc = http.DefaultClient
	}
	resp, err := hc.Do(req)
	if err != nil {
		return nil, fmt.Errorf("Microsoft cannot be reached: %w", err)
	}
	defer resp.Body.Close()
	if resp.StatusCode == http.StatusBadRequest || resp.StatusCode == http.StatusNotFound {
		return nil, errors.New("Microsoft does not know this tenant ID")
	}
	if resp.StatusCode != http.StatusOK {
		return nil, fmt.Errorf("Microsoft answered %s for the tenant's keys", resp.Status)
	}
	var doc struct {
		Keys []struct {
			Kty, Use, Kid, N, E string
		}
	}
	if err := json.NewDecoder(io.LimitReader(resp.Body, 1<<20)).Decode(&doc); err != nil {
		return nil, fmt.Errorf("Microsoft's keys: %w", err)
	}
	set := &keySet{at: c.now(), keys: map[string]*rsa.PublicKey{}}
	for _, k := range doc.Keys {
		n, err1 := base64.RawURLEncoding.DecodeString(k.N)
		e, err2 := base64.RawURLEncoding.DecodeString(k.E)
		if k.Kty != "RSA" || (k.Use != "" && k.Use != "sig") || k.Kid == "" || err1 != nil || err2 != nil || len(n) < 256 || len(e) > 4 {
			continue
		}
		set.keys[k.Kid] = &rsa.PublicKey{N: new(big.Int).SetBytes(n), E: int(new(big.Int).SetBytes(e).Int64())}
	}
	if len(set.keys) == 0 {
		return nil, errors.New("Microsoft sent no usable keys for this tenant")
	}
	c.mu.Lock()
	defer c.mu.Unlock()
	if c.keys == nil {
		c.keys = map[string]*keySet{}
	}
	c.keys[tenantID] = set
	return set, nil
}
