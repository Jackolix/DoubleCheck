package httpapi_test

import (
	"io"
	"net/http"
	"net/url"
	"regexp"
	"strings"
	"testing"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/directory"
	"github.com/Jackolix/DoubleCheck/server/internal/entra/entratest"
)

const (
	aliceOID = "73d664e4-0886-4a73-b745-c694da45ddb4"
	bobOID   = "0a0b0c0d-1111-4222-8333-444455556666"
	aliceAD  = "S-1-5-21-1-2-3-1104"
)

type phoneEnv struct {
	*microsoftEnv
	ms *entratest.Server
}

func phoneConfig() map[string]any {
	return map[string]any{"enabled": true, "mode": "phone", "entra_tenant_id": entratest.TenantID, "client_id": entratest.ClientID,
		"server": "", "timeout_seconds": 75, "allow_unsigned": false}
}

func setupPhone(t *testing.T, db string) *phoneEnv {
	t.Helper()
	s := newServer(t, db, config.ModeSingle)
	s.App.Cfg.PublicURL = "https://2fa.example.com"
	e := &phoneEnv{microsoftEnv: &microsoftEnv{testServer: s, t: t, admin: setupSingle(t, s)}, ms: entratest.New(t)}
	s.App.Entra.Base = e.ms.URL
	e.pc = registerMachine(t, s, e.admin, "pc1")
	e.admin.must(200, "PUT", "/api/v1/microsoft-mfa", phoneConfig())
	e.allow(200, "microsoft")
	return e
}

func cloud(user, oid string) map[string]any {
	return map[string]any{"username": user, "domain": "contoso.com", "account_type": "entra", "sid": directory.EntraSID(oid)}
}

func (e *phoneEnv) begin(who map[string]any) map[string]any {
	e.t.Helper()
	r := e.pc.must(200, "POST", "/api/v1/client/auth/microsoft/start", who).m(e.t)
	check(e.t, "start", r, "waiting", nil)
	if n := len(r["qr"].(string)); n < 21*21 {
		e.t.Fatalf("QR code of %d squares", n)
	}
	return r
}

func (e *phoneEnv) poll(r map[string]any) map[string]any {
	e.t.Helper()
	return e.pc.must(200, "POST", "/api/v1/client/auth/microsoft/continue", map[string]any{"transaction_id": r["transaction_id"]}).m(e.t)
}

// token finds the link of the sign-in, which only the QR code carries.
func (e *phoneEnv) token(r map[string]any) string {
	e.t.Helper()
	u := e.App.MicrosoftPhoneURL(r["transaction_id"].(string))
	tok, ok := strings.CutPrefix(u, "https://2fa.example.com/m/")
	if !ok {
		e.t.Fatalf("link %q", u)
	}
	return tok
}

// phone is a browser without automatic cookies and redirects.
type phone struct {
	e      *phoneEnv
	cookie string
	state  string
	nonce  string
	query  url.Values
}

func (p *phone) send(method, path string, form url.Values, head map[string]string) (*http.Response, string) {
	p.e.t.Helper()
	req, err := http.NewRequest(method, p.e.URL+path, strings.NewReader(form.Encode()))
	if err != nil {
		p.e.t.Fatal(err)
	}
	if method == "POST" {
		req.Header.Set("Content-Type", "application/x-www-form-urlencoded")
	}
	for k, v := range head {
		req.Header.Set(k, v)
	}
	c := http.Client{CheckRedirect: func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse }}
	resp, err := c.Do(req)
	if err != nil {
		p.e.t.Fatal(err)
	}
	defer resp.Body.Close()
	b, _ := io.ReadAll(resp.Body)
	return resp, string(b)
}

var own = map[string]string{"Sec-Fetch-Site": "same-origin"}

// press opens the page and presses its button.
func (p *phone) press(token string, form url.Values) {
	t := p.e.t
	t.Helper()
	resp, _ := p.send("POST", "/m/"+token, form, own)
	loc, err := resp.Location()
	if err != nil || resp.StatusCode != http.StatusSeeOther {
		t.Fatalf("button: %s, %v", resp.Status, err)
	}
	p.query = loc.Query()
	p.state, p.nonce = p.query.Get("state"), p.query.Get("nonce")
	if len(resp.Cookies()) != 1 {
		t.Fatalf("cookies: %v", resp.Cookies())
	}
	c := resp.Cookies()[0]
	if !c.Secure || !c.HttpOnly || c.SameSite != http.SameSiteNoneMode {
		t.Errorf("cookie: %v", c)
	}
	p.cookie = c.Name + "=" + c.Value
}

// answer is Microsoft sending the browser back.
func (p *phone) answer(oid, upn string, change map[string]any) string {
	p.e.t.Helper()
	cl := entratest.Claims(oid, upn, p.nonce, p.e.Clock.Now().Unix())
	for k, v := range change {
		if v == nil {
			delete(cl, k)
		} else {
			cl[k] = v
		}
	}
	return p.post(url.Values{"state": {p.state}, "id_token": {p.e.ms.Token(p.e.t, cl)}})
}

func (p *phone) post(form url.Values) string {
	p.e.t.Helper()
	resp, body := p.send("POST", "/microsoft/callback", form, map[string]string{"Cookie": p.cookie, "Sec-Fetch-Site": "cross-site"})
	if resp.StatusCode != 200 {
		p.e.t.Fatalf("callback: %s", resp.Status)
	}
	return body
}

func says(t *testing.T, what, body, want string) {
	t.Helper()
	if !strings.Contains(body, want) {
		t.Fatalf("%s: want %q in\n%s", what, want, regexp.MustCompile(`(?s)<style>.*</style>`).ReplaceAllString(body, ""))
	}
}

func TestMicrosoftPhoneSignIn(t *testing.T) {
	eachDB(t, func(t *testing.T, db string) {
		e := setupPhone(t, db)
		alice := cloud("alice", aliceOID)
		b := cloud("alice", aliceOID)
		b["microsoft_mfa"] = true
		if st := e.pc.must(200, "POST", "/api/v1/client/users/status", b).m(t); st["microsoft_mfa"] != true || st["require_setup"] != false {
			t.Fatalf("status: %v", st)
		}
		r := e.begin(alice)
		tok, p := e.token(r), &phone{e: e}
		resp, body := p.send("GET", "/m/"+tok, nil, nil)
		says(t, "first page", body, "Sign in to pc1?")
		says(t, "first page", body, "alice")
		if resp.Header.Get("Cache-Control") != "no-store" || !strings.Contains(resp.Header.Get("Content-Security-Policy"), "frame-ancestors 'none'") {
			t.Errorf("headers: %v", resp.Header)
		}
		check(t, "opening the page is not enough", e.poll(r), "waiting", nil)
		p.press(tok, nil)
		if p.query.Get("redirect_uri") != "https://2fa.example.com/microsoft/callback" || p.query.Get("login_hint") != "alice@contoso.com" {
			t.Errorf("Microsoft's page: %v", p.query)
		}
		says(t, "answer", p.answer(aliceOID, "alice@contoso.com", nil), "Signed in")
		check(t, "accepted", e.poll(r), "accepted", nil)
		if q := e.poll(r)["qr"]; q != nil {
			t.Error("still sends the QR code")
		}
		_, body = p.send("GET", "/m/"+tok, nil, nil)
		says(t, "afterwards", body, "is over")
		events := string(e.admin.must(200, "GET", "/api/v1/audit-events?type=auth.verify", nil).Body)
		if !strings.Contains(events, "Second factor accepted") || strings.Contains(events, tok) {
			t.Errorf("audit: %s", events)
		}
	})
}

func TestMicrosoftPhoneRefusals(t *testing.T) {
	eachDB(t, func(t *testing.T, db string) {
		e := setupPhone(t, db)
		r := e.begin(cloud("alice", aliceOID))
		tok, p := e.token(r), &phone{e: e}
		still := func(what string) { t.Helper(); check(t, what, e.poll(r), "waiting", nil) }

		p.press(tok, nil)
		says(t, "another account", p.answer(bobOID, "bob@contoso.com", nil), "Wrong account")
		still("another account")
		// The name does not count, only the ID.
		p.press(tok, url.Values{"other": {"1"}})
		if p.query.Get("prompt") != "select_account" {
			t.Errorf("another account: %v", p.query)
		}
		says(t, "same name", p.answer(bobOID, "alice@contoso.com", nil), "Wrong account")
		p.press(tok, nil)
		says(t, "password only", p.answer(aliceOID, "alice@contoso.com", map[string]any{"amr": []string{"pwd"}}), "No second factor")
		p.press(tok, nil)
		says(t, "no amr", p.answer(aliceOID, "alice@contoso.com", map[string]any{"amr": nil}), "No second factor")
		p.press(tok, nil)
		says(t, "old answer", p.answer(aliceOID, "alice@contoso.com", map[string]any{"nonce": "x"}), "could not be checked")
		p.press(tok, nil)
		says(t, "canceled", p.post(url.Values{"state": {p.state}, "error": {"access_denied"}, "error_description": {"AADSTS1 <b>x"}}), "AADSTS1 &lt;b&gt;x")
		still("refused answers")

		// Microsoft's address sent straight to the user, past the page that
		// names the computer: that browser has no cookie.
		p.press(tok, nil)
		victim := *p
		victim.cookie = ""
		says(t, "no cookie", victim.answer(aliceOID, "alice@contoso.com", nil), "is over")
		victim.cookie = "dc_microsoft=guess"
		says(t, "wrong cookie", victim.answer(aliceOID, "alice@contoso.com", nil), "is over")
		// Another site presses the button for the user.
		for _, head := range []map[string]string{nil, {"Sec-Fetch-Site": "cross-site"}, {"Origin": "https://evil.example"}, {"Origin": "null"}} {
			if resp, _ := p.send("POST", "/m/"+tok, nil, head); resp.StatusCode != 403 || len(resp.Cookies()) != 0 {
				t.Errorf("button pressed by %v: %s", head, resp.Status)
			}
		}
		still("attacks")

		// An answer counts once, and for the last press of the button only.
		old := *p
		p.press(tok, nil)
		says(t, "older press", old.answer(aliceOID, "alice@contoso.com", nil), "is over")
		says(t, "at last", p.answer(aliceOID, "alice@contoso.com", nil), "Signed in")
		says(t, "used twice", p.answer(aliceOID, "alice@contoso.com", nil), "is over")
		check(t, "accepted", e.poll(r), "accepted", nil)

		events := string(e.admin.must(200, "GET", "/api/v1/audit-events?type=auth.verify", nil).Body)
		for _, want := range []string{"MICROSOFT_WRONG_ACCOUNT", "MICROSOFT_NO_MFA"} {
			if !strings.Contains(events, want) {
				t.Errorf("audit lacks %s", want)
			}
		}
	})
}

// The link works only while the computer waits.
func TestMicrosoftPhoneTime(t *testing.T) {
	eachDB(t, func(t *testing.T, db string) {
		e := setupPhone(t, db)
		p := &phone{e: e}
		r := e.begin(cloud("alice", aliceOID))
		p.press(e.token(r), nil)
		e.Clock.Advance(15 * time.Second)
		says(t, "computer gone", p.answer(aliceOID, "alice@contoso.com", nil), "is over")

		r = e.begin(cloud("alice", aliceOID))
		tok := e.token(r)
		p.press(tok, nil)
		for i := 0; i < 21; i++ {
			e.Clock.Advance(9 * time.Second)
			r = e.poll(map[string]any{"transaction_id": r["transaction_id"]})
			if i < 19 {
				check(t, "waits", r, "waiting", nil)
				r["transaction_id"] = e.lastID(t, r)
			} else {
				break
			}
		}
		_, body := p.send("GET", "/m/"+tok, nil, nil)
		e.Clock.Advance(time.Minute)
		_, body = p.send("GET", "/m/"+tok, nil, nil)
		says(t, "too late", body, "is over")

		// A new sign-in voids the link of the last one; a disabled user stays out.
		r = e.begin(cloud("alice", aliceOID))
		first := e.token(r)
		r = e.begin(cloud("alice", aliceOID))
		_, body = p.send("GET", "/m/"+first, nil, nil)
		says(t, "replaced", body, "is over")
		p.press(e.token(r), nil)
		users := e.admin.must(200, "GET", "/api/v1/users", nil).m(t)["items"].([]any)
		e.admin.must(200, "PATCH", "/api/v1/users/"+users[0].(map[string]any)["id"].(string), map[string]any{"enabled": false})
		says(t, "disabled", p.answer(aliceOID, "alice@contoso.com", nil), "is over")
		check(t, "disabled", e.poll(r), "waiting", nil)
	})
}

func (e *phoneEnv) lastID(t *testing.T, r map[string]any) any {
	t.Helper()
	if r["transaction_id"] == nil {
		t.Fatalf("no transaction: %v", r)
	}
	return r["transaction_id"]
}

// Which Microsoft account belongs to which Windows account.
func TestMicrosoftPhoneAccounts(t *testing.T) {
	eachDB(t, func(t *testing.T, db string) {
		e := setupPhone(t, db)
		add := func(u map[string]any) { t.Helper(); e.admin.must(201, "POST", "/api/v1/users", u) }
		add(map[string]any{"username": "carol", "domain": "contoso.com", "account_type": "entra"})
		add(map[string]any{"username": "dave", "domain": "CORP", "account_type": "domain"})
		add(map[string]any{"username": "erin", "domain": "CORP", "account_type": "domain"})
		domain := func(user, sid string) map[string]any {
			return map[string]any{"username": user, "domain": "CORP", "account_type": "domain", "sid": sid}
		}
		for _, tt := range []struct {
			name, oid, upn string
			who, claims    map[string]any
			ok             bool
		}{
			{"domain account, known by its SID", aliceOID, "a.smith@contoso.com", domain("asmith", aliceAD), map[string]any{"onprem_sid": aliceAD}, true},
			{"domain account, another SID", aliceOID, "asmith@contoso.com", domain("asmith", aliceAD), map[string]any{"onprem_sid": "S-1-5-21-1-2-3-9"}, false},
			{"domain account, no SID in the token", aliceOID, "asmith@contoso.com", domain("asmith", aliceAD), nil, false},
			// Added by hand. A computer that names another SID must not take the user over.
			{"added by hand, another name", bobOID, "mallory@contoso.com", cloud("carol", bobOID), nil, false},
			{"added by hand, another domain", bobOID, "carol@evil.example", cloud("carol", bobOID), nil, false},
			{"added by hand, another ID", bobOID, "carol@contoso.com", cloud("carol", aliceOID), nil, false},
			{"added by hand", bobOID, "carol@contoso.com", cloud("carol", bobOID), nil, true},
			{"and then linked", aliceOID, "carol@contoso.com", cloud("carol", bobOID), nil, false},
			{"domain, by hand, another name", bobOID, "mallory@contoso.com", domain("dave", aliceAD+"5"), map[string]any{"onprem_sid": aliceAD + "5"}, false},
			{"domain, by hand", bobOID, "dave@contoso.com", domain("dave", aliceAD+"5"), map[string]any{"onprem_sid": aliceAD + "5"}, true},
			{"domain, by hand, client without SID", bobOID, "erin@contoso.com", map[string]any{"username": "erin", "domain": "CORP"}, nil, false},
		} {
			r := e.begin(tt.who)
			p := &phone{e: e}
			p.press(e.token(r), nil)
			body := p.answer(tt.oid, tt.upn, tt.claims)
			want, status := "Wrong account", "waiting"
			if tt.ok {
				want, status = "Signed in", "accepted"
			}
			says(t, tt.name, body, want)
			check(t, tt.name, e.poll(r), status, nil)
			e.Clock.Advance(20 * time.Second)
		}
		local := map[string]any{"username": "admin", "domain": "PC1", "account_type": "local", "sid": "S-1-5-21-9-9-9-500"}
		check(t, "local account", e.pc.must(200, "POST", "/api/v1/client/auth/microsoft/start", local).m(t), "rejected", "METHOD_NOT_ALLOWED")
	})
}

func TestMicrosoftPhoneConfig(t *testing.T) {
	eachDB(t, func(t *testing.T, db string) {
		e := setupPhone(t, db)
		with := func(k string, v any) map[string]any { c := phoneConfig(); c[k] = v; return c }
		c := e.admin.must(200, "GET", "/api/v1/microsoft-mfa", nil).m(t)
		if c["mode"] != "phone" || c["redirect_uri"] != "https://2fa.example.com/microsoft/callback" {
			t.Errorf("config: %v", c)
		}
		e.admin.must(400, "PUT", "/api/v1/microsoft-mfa", with("client_id", ""))
		e.admin.must(400, "PUT", "/api/v1/microsoft-mfa", with("entra_tenant_id", "contoso.com"))
		e.admin.must(400, "PUT", "/api/v1/microsoft-mfa", with("mode", "sms"))

		if r := e.admin.must(200, "POST", "/api/v1/microsoft-mfa/test", with("entra_tenant_id", entratest.ClientID)).m(t); r["ok"] != false {
			t.Errorf("unknown tenant: %v", r)
		}
		test := func(claims map[string]any, want string) {
			t.Helper()
			r := e.admin.must(200, "POST", "/api/v1/microsoft-mfa/test", phoneConfig()).m(t)
			tok, ok := strings.CutPrefix(r["url"].(string), "https://2fa.example.com/m/")
			if r["ok"] != true || !ok {
				t.Fatalf("test: %v", r)
			}
			p := &phone{e: e}
			_, body := p.send("GET", "/m/"+tok, nil, nil)
			says(t, "test page", body, "Test Microsoft MFA")
			p.press(tok, nil)
			says(t, "test", p.answer(aliceOID, "alice@contoso.com", claims), want)
		}
		test(nil, "It works")
		test(map[string]any{"amr": nil}, "optional claim amr")
		test(map[string]any{"amr": []string{"pwd"}}, "without a second factor")

		e.App.Cfg.PublicURL = "http://2fa.example.com"
		e.admin.must(400, "PUT", "/api/v1/microsoft-mfa", phoneConfig())
		if c := e.admin.must(200, "GET", "/api/v1/microsoft-mfa", nil).m(t); c["redirect_uri"] != "" {
			t.Errorf("config: %v", c)
		}
		check(t, "no https", e.pc.must(200, "POST", "/api/v1/client/auth/microsoft/start", cloud("alice", aliceOID)).m(t), "rejected", "MICROSOFT_UNAVAILABLE")
	})
}
