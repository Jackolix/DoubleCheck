package httpapi_test

import (
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/radius/radiustest"
)

const npsSecret = "nps shared secret"

// fakeNPS answers like a Network Policy Server with Microsoft's extension.
type fakeNPS struct {
	*radiustest.Server
	mu       sync.Mutex
	open     bool // no extension: accepts every name
	invented int  // requests for users that do not exist
	asked    map[string]int
}

func newFakeNPS(t *testing.T) *fakeNPS {
	n := &fakeNPS{asked: map[string]int{}}
	n.Server = radiustest.New(t, npsSecret, func(r radiustest.Request) radiustest.Answer {
		n.mu.Lock()
		n.asked[r.User]++
		if strings.Contains(r.User, "doublecheck-test-") {
			n.invented++
		}
		open := n.open
		n.mu.Unlock()
		if open {
			return radiustest.Answer{Code: 2}
		}
		challenge := radiustest.Answer{Code: 11, Message: "Enter Your Microsoft verification code", State: []byte("st")}
		switch r.User {
		case `CORP\push`:
			time.Sleep(60 * time.Millisecond) // the user reaches for the phone
			return radiustest.Answer{Code: 2}
		case `CORP\code`, `CORP\again`:
			if string(r.State) != "st" {
				return challenge
			}
			if r.Password == "123456" {
				return radiustest.Answer{Code: 2}
			}
			if r.User == `CORP\again` {
				return challenge
			}
		case `CORP\decline`:
			time.Sleep(200 * time.Millisecond) // the user presses "Deny"
			return radiustest.Answer{Code: 3}
		case `CORP\silent`:
			return radiustest.Answer{}
		}
		return radiustest.Answer{Code: 3}
	})
	return n
}

func (n *fakeNPS) setOpen(v bool) { n.mu.Lock(); n.open = v; n.mu.Unlock() }

func (n *fakeNPS) count(user string) int { n.mu.Lock(); defer n.mu.Unlock(); return n.asked[user] }

type microsoftEnv struct {
	*testServer
	t     *testing.T
	nps   *fakeNPS
	admin *client
	pc    *client
}

func setupMicrosoft(t *testing.T, dbURL string, methods ...string) *microsoftEnv {
	t.Helper()
	s := newServer(t, dbURL, config.ModeSingle)
	s.App.SetMicrosoftMinApproval(30 * time.Millisecond)
	e := &microsoftEnv{testServer: s, t: t, nps: newFakeNPS(t), admin: setupSingle(t, s)}
	e.pc = registerMachine(t, s, e.admin, "pc1")
	e.admin.must(200, "PUT", "/api/v1/microsoft-mfa", e.config(nil))
	e.allow(200, methods...)
	return e
}

func (e *microsoftEnv) config(change map[string]any) map[string]any {
	c := map[string]any{"enabled": true, "mode": "nps", "entra_tenant_id": "", "client_id": "", "server": e.nps.Addr, "timeout_seconds": 30, "allow_unsigned": false, "secret": npsSecret}
	for k, v := range change {
		if v == nil {
			delete(c, k)
		} else {
			c[k] = v
		}
	}
	return c
}

func (e *microsoftEnv) allow(status int, methods ...string) {
	e.t.Helper()
	set := e.admin.must(200, "GET", "/api/v1/settings", nil).m(e.t)
	set["allowed_methods"] = methods
	e.admin.must(status, "PUT", "/api/v1/settings", set)
}

func who(user string) map[string]any { return map[string]any{"username": user, "domain": "CORP"} }

func (e *microsoftEnv) status(user string, knows bool) map[string]any {
	e.t.Helper()
	b := who(user)
	if knows {
		b["microsoft_mfa"] = true
	}
	return e.pc.must(200, "POST", "/api/v1/client/users/status", b).m(e.t)
}

// wait polls until the sign-in no longer waits.
func (e *microsoftEnv) wait(pc *client, r map[string]any) map[string]any {
	e.t.Helper()
	for i := 0; i < 200 && r["status"] == "waiting"; i++ {
		time.Sleep(25 * time.Millisecond)
		r = pc.must(200, "POST", "/api/v1/client/auth/microsoft/continue", map[string]any{"transaction_id": r["transaction_id"]}).m(e.t)
		if r["error"] == "rate_limited" {
			e.t.Fatal("rate limited")
		}
	}
	return r
}

func (e *microsoftEnv) start(user string) map[string]any {
	e.t.Helper()
	return e.pc.must(200, "POST", "/api/v1/client/auth/microsoft/start", who(user)).m(e.t)
}

func (e *microsoftEnv) signIn(user string) map[string]any {
	e.t.Helper()
	return e.wait(e.pc, e.start(user))
}

func (e *microsoftEnv) code(r map[string]any, code string) map[string]any {
	e.t.Helper()
	return e.wait(e.pc, e.pc.must(200, "POST", "/api/v1/client/auth/microsoft/continue",
		map[string]any{"transaction_id": r["transaction_id"], "otp_code": code}).m(e.t))
}

func check(t *testing.T, what string, r map[string]any, status string, errCode any) {
	t.Helper()
	if r["status"] != status || r["error"] != errCode {
		t.Fatalf("%s: got %v, want status %s, error %v", what, r, status, errCode)
	}
}

func eachDB(t *testing.T, f func(t *testing.T, dbURL string)) {
	for name, db := range databases(t) {
		t.Run(name, func(t *testing.T) { f(t, db(t)) })
	}
}

func TestMicrosoftSignIn(t *testing.T) {
	eachDB(t, func(t *testing.T, db string) {
		e := setupMicrosoft(t, db, "microsoft")

		// A client that knows Microsoft MFA goes on; an older one refuses.
		st := e.status("push", true)
		if st["twofa_enabled"] != true || st["microsoft_mfa"] != true || st["require_setup"] != false {
			t.Fatalf("status: %v", st)
		}
		st = e.status("push", false)
		if st["twofa_enabled"] != true || st["microsoft_mfa"] != nil || st["require_setup"] != true || st["can_enroll"] != false {
			t.Fatalf("status for an old client: %v", st)
		}

		check(t, "push", e.signIn("push"), "accepted", nil)

		r := e.signIn("code")
		check(t, "asks for a code", r, "code", nil)
		check(t, "right code", e.code(r, "123 456"), "accepted", nil)

		r = e.signIn("code")
		check(t, "wrong code, refused", e.code(r, "000000"), "rejected", "INVALID_CODE")

		r = e.code(e.signIn("again"), "000000")
		check(t, "wrong code, asked again", r, "code", "INVALID_CODE")
		check(t, "then the right one", e.code(r, "123456"), "accepted", nil)

		check(t, "declined", e.signIn("nobody"), "rejected", "MICROSOFT_REJECTED")
		if n := e.nps.invented; n != 1 {
			t.Errorf("%d guard checks within ten minutes, want 1", n)
		}

		events := string(e.admin.must(200, "GET", "/api/v1/audit-events?type=auth.verify", nil).Body)
		if !strings.Contains(events, "Second factor accepted") || !strings.Contains(events, "INVALID_CODE") {
			t.Errorf("audit: %s", events)
		}
	})
}

// A server that accepts everyone must never let anyone in.
func TestMicrosoftUnprotected(t *testing.T) {
	eachDB(t, func(t *testing.T, db string) {
		e := setupMicrosoft(t, db, "microsoft")
		e.nps.setOpen(true)
		check(t, "at once", e.signIn("push"), "rejected", "MICROSOFT_UNPROTECTED")
		e.App.SetMicrosoftMinApproval(0)
		check(t, "invented user accepted", e.signIn("push"), "rejected", "MICROSOFT_UNPROTECTED")
		r := e.admin.must(200, "POST", "/api/v1/microsoft-mfa/test", e.config(nil)).m(t)
		if r["ok"] != false || !strings.Contains(r["message"].(string), "Not safe") {
			t.Errorf("test: %v", r)
		}
		e.nps.setOpen(false)
		check(t, "repaired", e.signIn("push"), "accepted", nil)
		// The passed check counts for a while only.
		e.nps.setOpen(true)
		e.Clock.Advance(11 * time.Minute)
		check(t, "broken again", e.signIn("push"), "rejected", "MICROSOFT_UNPROTECTED")
	})
}

func TestMicrosoftLockout(t *testing.T) {
	eachDB(t, func(t *testing.T, db string) {
		e := setupMicrosoft(t, db, "microsoft")
		r := e.signIn("again")
		for i := 0; i < 4; i++ {
			r = e.code(r, "000000")
			check(t, "wrong code", r, "code", "INVALID_CODE")
		}
		r = e.code(r, "000000")
		check(t, "fifth wrong code", r, "rejected", "ACCOUNT_LOCKED")
		if r["locked_until"] == nil {
			t.Errorf("no locked_until: %v", r)
		}
		check(t, "no code after the lock", e.code(r, "123456"), "rejected", "ACCOUNT_LOCKED")
		asked := e.nps.count(`CORP\again`)
		check(t, "locked", e.start("again"), "rejected", "ACCOUNT_LOCKED")
		if e.nps.count(`CORP\again`) != asked {
			t.Error("a locked account still reaches Microsoft")
		}
	})
}

// Starting over before the user declines must not hide the refusal: someone who
// knows the password could make the phone ask again and again.
func TestMicrosoftRestartCountsRefusals(t *testing.T) {
	eachDB(t, func(t *testing.T, dbURL string) {
		e := setupMicrosoft(t, dbURL, "totp", "microsoft")
		set := e.admin.must(200, "GET", "/api/v1/settings", nil).m(t)
		set["lockout_threshold"] = 3
		e.admin.must(200, "PUT", "/api/v1/settings", set)
		for range 3 {
			check(t, "start", e.start("decline"), "waiting", nil)
			time.Sleep(50 * time.Millisecond) // the request is out, the answer is not there
		}
		time.Sleep(400 * time.Millisecond)
		check(t, "after three refusals", e.start("decline"), "rejected", "ACCOUNT_LOCKED")
	})
}

func TestMicrosoftBoundToMachine(t *testing.T) {
	eachDB(t, func(t *testing.T, db string) {
		e := setupMicrosoft(t, db, "microsoft")
		pc2 := registerMachine(t, e.testServer, e.admin, "pc2")
		r := e.signIn("code")
		body := map[string]any{"transaction_id": r["transaction_id"], "otp_code": "123456"}
		check(t, "from another machine", pc2.must(200, "POST", "/api/v1/client/auth/microsoft/continue", body).m(t), "rejected", "MICROSOFT_EXPIRED")
		check(t, "one at a time", pc2.must(200, "POST", "/api/v1/client/auth/microsoft/start", who("code")).m(t), "rejected", "MICROSOFT_BUSY")
		// The user tries again at the first machine: the old sign-in is void.
		r2 := e.signIn("code")
		check(t, "replaced", e.code(r, "123456"), "rejected", "MICROSOFT_EXPIRED")
		check(t, "the new one", e.code(r2, "123456"), "accepted", nil)
		// The first machine went away.
		e.signIn("code")
		e.Clock.Advance(11 * time.Second)
		r = pc2.must(200, "POST", "/api/v1/client/auth/microsoft/start", who("code")).m(t)
		check(t, "abandoned", e.wait(pc2, r), "code", nil)
		e.Clock.Advance(10 * time.Minute)
		check(t, "expired", pc2.must(200, "POST", "/api/v1/client/auth/microsoft/continue",
			map[string]any{"transaction_id": r["transaction_id"]}).m(t), "rejected", "MICROSOFT_EXPIRED")
	})
}

// Whoever knows only the password must not get in by adding a factor of
// their own next to Microsoft's.
func TestMicrosoftEnrollment(t *testing.T) {
	eachDB(t, func(t *testing.T, db string) {
		e := setupMicrosoft(t, db, "microsoft", "totp")
		enroll := func(user string) map[string]any {
			b := who(user)
			b["device_name"], b["method_type"] = "Phone", "totp"
			return e.pc.must(200, "POST", "/api/v1/client/enroll/otp", b).m(t)
		}
		if r := enroll("push"); r["success"] != false || r["error"] != "ENROLLMENT_CODE_REQUIRED" {
			t.Fatalf("unknown account: %v", r)
		}
		check(t, "push", e.signIn("push"), "accepted", nil)
		if r := enroll("push"); r["success"] != false || r["error"] != "ENROLLMENT_CODE_REQUIRED" {
			t.Fatalf("known account: %v", r)
		}
		if st := e.status("push", false); st["can_enroll"] != false {
			t.Fatalf("an old client may enroll: %v", st)
		}
		// Entra ID and local accounts are not for the extension.
		b := map[string]any{"username": "cloud", "domain": "example.com", "account_type": "entra", "microsoft_mfa": true}
		if st := e.pc.must(200, "POST", "/api/v1/client/users/status", b).m(t); st["microsoft_mfa"] != nil || st["can_enroll"] != true {
			t.Fatalf("Entra ID account: %v", st)
		}
		delete(b, "microsoft_mfa")
		check(t, "Entra ID account", e.pc.must(200, "POST", "/api/v1/client/auth/microsoft/start", b).m(t), "rejected", "METHOD_NOT_ALLOWED")
	})
}

func TestMicrosoftConfig(t *testing.T) {
	eachDB(t, func(t *testing.T, db string) {
		s := newServer(t, db, config.ModeSingle)
		e := &microsoftEnv{testServer: s, t: t, nps: newFakeNPS(t), admin: setupSingle(t, s)}
		e.allow(400, "microsoft", "totp") // not set up yet
		e.admin.must(400, "PUT", "/api/v1/microsoft-mfa", e.config(map[string]any{"secret": nil}))
		e.admin.must(400, "PUT", "/api/v1/microsoft-mfa", e.config(map[string]any{"server": "http://x/"}))
		r := e.admin.must(200, "PUT", "/api/v1/microsoft-mfa", e.config(nil))
		if strings.Contains(string(r.Body), npsSecret) || r.m(t)["has_secret"] != true {
			t.Fatalf("saved: %s", r.Body)
		}
		if c := e.admin.must(200, "PUT", "/api/v1/microsoft-mfa", e.config(map[string]any{"secret": nil})).m(t); c["has_secret"] != true {
			t.Fatalf("secret lost: %v", c)
		}
		// The stored secret goes to the server it was entered for only.
		other := e.config(map[string]any{"secret": nil, "server": "127.0.0.1:9"})
		e.admin.must(400, "PUT", "/api/v1/microsoft-mfa", other)
		e.admin.must(400, "POST", "/api/v1/microsoft-mfa/test", other)

		if r := e.admin.must(200, "POST", "/api/v1/microsoft-mfa/test", e.config(map[string]any{"secret": nil})).m(t); r["ok"] != true {
			t.Errorf("test: %v", r)
		}
		if r := e.admin.must(200, "POST", "/api/v1/microsoft-mfa/test", e.config(map[string]any{"username": `CORP\code`})).m(t); r["ok"] != true {
			t.Errorf("test with a user: %v", r)
		}
		if r := e.admin.must(200, "POST", "/api/v1/microsoft-mfa/test", e.config(map[string]any{"username": `CORP\nobody`})).m(t); r["ok"] != false {
			t.Errorf("test with a refused user: %v", r)
		}
		e.allow(200, "microsoft", "totp")
		e.admin.must(409, "PUT", "/api/v1/microsoft-mfa", e.config(map[string]any{"enabled": false}))
		e.allow(200, "totp")
		e.admin.must(200, "PUT", "/api/v1/microsoft-mfa", e.config(map[string]any{"enabled": false}))

		viewer := s.browser()
		e.admin.must(201, "POST", "/api/v1/admins", map[string]any{"email": "v@example.com", "name": "V", "role": "viewer", "password": testPassword})
		viewer.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "v@example.com", "password": testPassword})
		viewer.must(403, "PUT", "/api/v1/microsoft-mfa", e.config(nil))
		viewer.must(403, "POST", "/api/v1/microsoft-mfa/test", e.config(nil))
	})
}
