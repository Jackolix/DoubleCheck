package entra

import (
	"context"
	"crypto/rand"
	"crypto/rsa"
	"encoding/base64"
	"errors"
	"net/url"
	"strings"
	"testing"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/entra/entratest"
)

const oid = "73d664e4-0886-4a73-b745-c694da45ddb4"

func TestVerify(t *testing.T) {
	s := entratest.New(t)
	now := time.Now()
	c := &Client{Base: s.URL, Now: func() time.Time { return now }}
	r := Request{TenantID: entratest.TenantID, ClientID: entratest.ClientID, Nonce: "n1"}
	with := func(change map[string]any) string {
		cl := entratest.Claims(oid, "jdoe@contoso.com", "n1", now.Unix())
		for k, v := range change {
			if v == nil {
				delete(cl, k)
			} else {
				cl[k] = v
			}
		}
		return s.Token(t, cl)
	}
	verify := func(token string) (*Identity, error) { return c.Verify(context.Background(), r, token) }

	id, err := verify(with(map[string]any{"onprem_sid": "s-1-5-21-1-2-3-4"}))
	if err != nil || id.ObjectID != oid || !id.MFA || !id.HasAMR || id.UPN != "jdoe@contoso.com" || id.OnPremSID != "S-1-5-21-1-2-3-4" {
		t.Fatalf("valid token: %+v, %v", id, err)
	}
	for name, tt := range map[string]struct {
		amr         any
		mfa, hasAMR bool
	}{"no claim": {nil, false, false}, "password only": {[]string{"pwd"}, false, true}, "a string": {"mfa", true, true}, "a prefix": {[]string{"ngcmfa"}, false, true}} {
		id, err := verify(with(map[string]any{"amr": tt.amr}))
		if err != nil || id.MFA != tt.mfa || id.HasAMR != tt.hasAMR {
			t.Errorf("%s: %+v, %v", name, id, err)
		}
	}

	other, err := rsa.GenerateKey(rand.Reader, 2048)
	if err != nil {
		t.Fatal(err)
	}
	valid := entratest.Claims(oid, "jdoe@contoso.com", "n1", now.Unix())
	good := with(nil)
	parts := strings.Split(good, ".")
	none := base64.RawURLEncoding.EncodeToString([]byte(`{"alg":"none","kid":"key1"}`))
	forged := strings.Split(with(map[string]any{"oid": "00000000-0000-0000-0000-000000000001"}), ".")
	for name, token := range map[string]string{
		"other tenant":        with(map[string]any{"tid": entratest.ClientID}),
		"other issuer":        with(map[string]any{"iss": "https://login.microsoftonline.com/" + entratest.ClientID + "/v2.0"}),
		"v1 issuer":           with(map[string]any{"iss": "https://sts.windows.net/" + entratest.TenantID + "/"}),
		"other app":           with(map[string]any{"aud": entratest.TenantID}),
		"other nonce":         with(map[string]any{"nonce": "n2"}),
		"no nonce":            with(map[string]any{"nonce": nil}),
		"expired":             with(map[string]any{"exp": now.Add(-6 * time.Minute).Unix()}),
		"no expiry":           with(map[string]any{"exp": nil}),
		"not yet valid":       with(map[string]any{"nbf": now.Add(6 * time.Minute).Unix()}),
		"no account":          with(map[string]any{"oid": nil}),
		"other key":           entratest.Sign(t, other, map[string]any{"alg": "RS256", "kid": "key1"}, valid),
		"unknown key":         entratest.Sign(t, other, map[string]any{"alg": "RS256", "kid": "key2"}, valid),
		"alg none":            none + "." + parts[1] + ".",
		"alg none, signature": none + "." + parts[1] + "." + parts[2],
		"HS256":               entratest.Sign(t, s.Key, map[string]any{"alg": "HS256", "kid": "key1"}, valid),
		"changed claims":      parts[0] + "." + forged[1] + "." + parts[2],
		"empty":               "",
		"garbage":             "a.b.c",
	} {
		if id, err := verify(token); !errors.Is(err, ErrToken) {
			t.Errorf("%s: %+v, %v", name, id, err)
		}
	}
	// A request without a nonce must not match a token without one.
	if _, err := c.Verify(context.Background(), Request{TenantID: r.TenantID, ClientID: r.ClientID}, with(map[string]any{"nonce": nil})); !errors.Is(err, ErrToken) {
		t.Errorf("no nonce at all: %v", err)
	}
}

func TestKeys(t *testing.T) {
	s := entratest.New(t)
	now := time.Now()
	c := &Client{Base: s.URL, Now: func() time.Time { return now }}
	r := Request{TenantID: entratest.TenantID, ClientID: entratest.ClientID, Nonce: "n"}
	verify := func() error {
		_, err := c.Verify(context.Background(), r, s.Token(t, entratest.Claims(oid, "x", "n", now.Unix())))
		return err
	}
	loads := func(want int32, err error) {
		t.Helper()
		if n := s.Loads.Load(); n != want || err != nil {
			t.Fatalf("%d loads, %v; want %d", n, err, want)
		}
	}
	loads(1, verify())
	loads(1, verify())
	// Microsoft uses a new key. Unknown keys must not make us ask every time.
	s.Kid.Store("key2")
	if err := verify(); !errors.Is(err, ErrToken) || s.Loads.Load() != 1 {
		t.Fatalf("refreshed at once: %v, %d", err, s.Loads.Load())
	}
	now = now.Add(2 * time.Minute)
	loads(2, verify())
	now = now.Add(25 * time.Hour)
	loads(3, verify())
	if err := c.Check(context.Background(), entratest.ClientID); err == nil || !strings.Contains(err.Error(), "tenant ID") {
		t.Errorf("unknown tenant: %v", err)
	}
}

func TestAuthorizeURL(t *testing.T) {
	r := Request{TenantID: "t", ClientID: "c", RedirectURI: "https://x/m/callback", State: "s", Nonce: "n", LoginHint: "a@b"}
	u, err := url.Parse((&Client{}).AuthorizeURL(r))
	if err != nil {
		t.Fatal(err)
	}
	q := u.Query()
	if u.Host != "login.microsoftonline.com" || u.Path != "/t/oauth2/v2.0/authorize" || q.Get("response_type") != "id_token" ||
		q.Get("response_mode") != "form_post" || q.Get("nonce") != "n" || q.Get("login_hint") != "a@b" || q.Has("prompt") {
		t.Errorf("%s", u)
	}
}
