package httpapi_test

import (
	"net/url"
	"strings"
	"testing"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
)

func TestSingleTenantFlow(t *testing.T) {
	for name, db := range databases(t) {
		t.Run(name, func(t *testing.T) { singleTenantFlow(t, newServer(t, db(t), config.ModeSingle)) })
	}
}

func singleTenantFlow(t *testing.T, s *testServer) {
	anon := s.browser()
	meta := anon.must(200, "GET", "/api/v1/meta", nil).m(t)
	if meta["setup_required"] != true || meta["mode"] != "single" {
		t.Fatalf("meta before setup: %v", meta)
	}
	if s.Setup == "" {
		t.Fatal("no setup token while no admin exists")
	}
	anon.must(403, "POST", "/api/v1/setup", map[string]any{"setup_token": "WRONG", "email": "x@example.com",
		"name": "X", "password": testPassword})

	owner := setupSingle(t, s)
	me := owner.must(200, "GET", "/api/v1/auth/me", nil).m(t)
	if me["tenant"].(map[string]any)["name"] != "Example Corp" {
		t.Fatalf("organization name not applied: %v", me)
	}
	anon.must(409, "POST", "/api/v1/setup", map[string]any{"setup_token": s.Setup, "email": "y@example.com",
		"name": "Y", "password": testPassword})

	// Policy: offline login allowed without TPM, lockout after 3 failures.
	settings := owner.must(200, "GET", "/api/v1/settings", nil).m(t)
	settings["offline_login"] = map[string]any{"enabled": true, "require_tpm": false, "max_days": 7}
	settings["lockout_threshold"] = 3
	owner.must(200, "PUT", "/api/v1/settings", settings)

	// Registration always needs a token.
	reg := s.machine("").must(200, "POST", "/api/v1/client/register",
		map[string]any{"machine_guid": "g-1", "hostname": "PC-1"}).m(t)
	if reg["success"] != false || reg["error"] != "TOKEN_REQUIRED" {
		t.Fatalf("tokenless registration: %v", reg)
	}
	pc := registerMachine(t, s, owner, "PC-1")

	// Unknown user: must enroll at first login.
	st := pc.must(200, "POST", "/api/v1/client/users/status", map[string]any{"username": "alice", "domain": "corp"}).m(t)
	if st["user_exists"] != false || st["require_setup"] != true || st["can_enroll"] != true {
		t.Fatalf("status of unknown user: %v", st)
	}

	// Enrollment: wrong code keeps it pending, right code activates.
	e := pc.must(200, "POST", "/api/v1/client/enroll/otp", map[string]any{"username": "alice", "domain": "corp",
		"device_name": "Phone"}).m(t)
	if !strings.HasPrefix(e["qr_code_image"].(string), "data:image/png;base64,") {
		t.Fatalf("enroll response lacks QR code: %v", e)
	}
	bad := pc.must(200, "POST", "/api/v1/client/enroll/verify", map[string]any{"username": "alice", "domain": "corp",
		"method_id": e["method_id"], "otp_code": "000000"}).m(t)
	if bad["success"] != false || bad["error"] != "INVALID_VERIFICATION_CODE" {
		t.Fatalf("wrong enrollment code: %v", bad)
	}
	secret := e["secret"].(string)
	ok := pc.must(200, "POST", "/api/v1/client/enroll/verify", map[string]any{"username": "ALICE", "domain": "CORP",
		"method_id": e["method_id"], "otp_code": totpNow(t, secret, s.Clock.Now())}).m(t)
	if ok["success"] != true {
		t.Fatalf("enrollment verify: %v", ok)
	}
	s.Clock.Advance(30 * time.Second)

	st = pc.must(200, "POST", "/api/v1/client/users/status", map[string]any{"username": "Alice", "domain": "Corp"}).m(t)
	if st["has_registered_method"] != true || st["require_setup"] != false || st["local_secret_allowed"] != true {
		t.Fatalf("status after enrollment: %v", st)
	}

	// Login with offline provisioning.
	code := totpNow(t, secret, s.Clock.Now())
	v := pc.must(200, "POST", "/api/v1/client/auth/verify", map[string]any{"username": "alice", "domain": "corp",
		"otp_code": code, "request_offline_secret": true}).m(t)
	if v["success"] != true || v["offline_secret"] != secret || v["offline_max_days"] != float64(7) {
		t.Fatalf("verify: %v", v)
	}
	// Replay of the same code is refused.
	replay := pc.must(200, "POST", "/api/v1/client/auth/verify", map[string]any{"username": "alice", "domain": "corp",
		"otp_code": code}).m(t)
	if replay["success"] != false || replay["error"] != "INVALID_CODE" {
		t.Fatalf("replay accepted: %v", replay)
	}

	// Lockout after the threshold, then unlock by an admin.
	var last map[string]any
	for range 3 {
		last = pc.must(200, "POST", "/api/v1/client/auth/verify", map[string]any{"username": "alice", "domain": "corp",
			"otp_code": "999999"}).m(t)
	}
	if last["error"] != "ACCOUNT_LOCKED" {
		t.Fatalf("no lockout: %v", last)
	}
	s.Clock.Advance(30 * time.Second)
	locked := pc.must(200, "POST", "/api/v1/client/auth/verify", map[string]any{"username": "alice", "domain": "corp",
		"otp_code": totpNow(t, secret, s.Clock.Now())}).m(t)
	if locked["error"] != "ACCOUNT_LOCKED" {
		t.Fatalf("locked user passed: %v", locked)
	}
	users := owner.must(200, "GET", "/api/v1/users?status=locked", nil).m(t)
	items := users["items"].([]any)
	if len(items) != 1 {
		t.Fatalf("locked users: %v", users)
	}
	alice := items[0].(map[string]any)
	owner.must(200, "POST", "/api/v1/users/"+alice["id"].(string)+"/unlock", nil)
	if r := pc.must(200, "POST", "/api/v1/client/auth/verify", map[string]any{"username": "alice", "domain": "corp",
		"otp_code": totpNow(t, secret, s.Clock.Now())}).m(t); r["success"] != true {
		t.Fatalf("verify after unlock: %v", r)
	}

	// A second factor from a workstation needs an enrollment code.
	add := pc.must(200, "POST", "/api/v1/client/enroll/otp", map[string]any{"username": "alice", "domain": "corp",
		"device_name": "Attacker phone"}).m(t)
	if add["success"] != false || add["error"] != "ENROLLMENT_CODE_REQUIRED" {
		t.Fatalf("second method without code: %v", add)
	}
	ec := owner.must(200, "POST", "/api/v1/users/"+alice["id"].(string)+"/enrollment-code", nil).m(t)
	add = pc.must(200, "POST", "/api/v1/client/enroll/otp", map[string]any{"username": "alice", "domain": "corp",
		"device_name": "New phone", "enrollment_code": strings.ToLower(ec["code"].(string))}).m(t)
	if add["success"] != true {
		t.Fatalf("enrollment with code: %v", add)
	}
	again := pc.must(200, "POST", "/api/v1/client/enroll/otp", map[string]any{"username": "alice", "domain": "corp",
		"device_name": "Again", "enrollment_code": ec["code"]}).m(t)
	if again["error"] != "INVALID_ENROLLMENT_CODE" {
		t.Fatalf("enrollment code reused: %v", again)
	}

	// The console shows the user with the offline grant, and revoking it
	// makes the machine delete its secret.
	detail := owner.must(200, "GET", "/api/v1/users/"+alice["id"].(string), nil).m(t)
	grants := detail["offline_grants"].([]any)
	if len(grants) != 1 || detail["enrolled"] != true {
		t.Fatalf("user detail: %v", detail)
	}
	owner.must(204, "DELETE", "/api/v1/users/"+alice["id"].(string)+"/offline-grants/"+grants[0].(map[string]any)["id"].(string), nil)
	st = pc.must(200, "POST", "/api/v1/client/users/status", map[string]any{"username": "alice", "domain": "corp"}).m(t)
	if st["local_secret_allowed"] != false {
		t.Fatalf("revoked grant still allowed: %v", st)
	}

	// Audit log and dashboard.
	audit := owner.must(200, "GET", "/api/v1/audit-events?type=auth.&outcome=failure", nil).m(t)
	if audit["total"].(float64) < 4 {
		t.Fatalf("expected failed logins in the audit log: %v", audit["total"])
	}
	// Searching the log finds names of users, machines and administrators, in
	// any case and combined with the other filters; wildcards are literal.
	search := func(q, more string) []any {
		return owner.must(200, "GET", "/api/v1/audit-events?page_size=200&q="+url.QueryEscape(q)+more, nil).m(t)["items"].([]any)
	}
	for q, field := range map[string]string{`corp\ALICE`: "user_name", "pc-1": "machine_name"} {
		found := search(q, "&type=auth.&outcome=failure")
		if len(found) != int(audit["total"].(float64)) {
			t.Fatalf("search for %q: %d events, want %v", q, len(found), audit["total"])
		}
		for _, e := range found {
			if name, _ := e.(map[string]any)[field].(string); !strings.EqualFold(name, q) {
				t.Fatalf("search for %q found %v", q, e)
			}
		}
	}
	byAdmin := owner.must(200, "GET", "/api/v1/audit-events?type=user.unlocked", nil).m(t)["items"].([]any)
	if len(byAdmin) != 1 || len(search(byAdmin[0].(map[string]any)["actor_name"].(string), "&type=user.unlocked")) != 1 {
		t.Fatalf("search by administrator: %v", byAdmin)
	}
	for _, q := range []string{"nobody", "%", "pc_1"} {
		if found := search(q, ""); len(found) != 0 {
			t.Fatalf("search for %q found %v", q, found)
		}
	}
	stats := owner.must(200, "GET", "/api/v1/stats", nil).m(t)
	if stats["users_total"] != float64(1) || stats["users_enrolled"] != float64(1) || len(stats["auth_daily"].([]any)) != 14 {
		t.Fatalf("stats: %v", stats)
	}

	// Removing the machine revokes its credential.
	machines := owner.must(200, "GET", "/api/v1/machines", nil).m(t)["items"].([]any)
	owner.must(204, "DELETE", "/api/v1/machines/"+machines[0].(map[string]any)["id"].(string), nil)
	pc.must(401, "POST", "/api/v1/client/config", nil)
}

func TestSecurityBoundaries(t *testing.T) {
	s := newServer(t, "sqlite://"+t.TempDir()+"/s.db", config.ModeSingle)
	owner := setupSingle(t, s)
	pc := registerMachine(t, s, owner, "PC-1")
	anon := s.browser()

	anon.must(401, "GET", "/api/v1/users", nil)
	pc.must(401, "GET", "/api/v1/users", nil)             // machine token is not an admin session
	owner.must(401, "POST", "/api/v1/client/config", nil) // admin cookie is not a machine token
	s.machine("dcm_00000000-0000-0000-0000-000000000000_x").must(401, "POST", "/api/v1/client/config", nil)

	noCSRF := *owner
	noCSRF.noCSRF = true
	noCSRF.must(403, "POST", "/api/v1/users", map[string]any{"username": "bob", "domain": "CORP"})
	noCSRF.must(200, "GET", "/api/v1/users", nil) // reads do not need the header

	owner.must(400, "POST", "/api/v1/users", map[string]any{"username": strings.Repeat("x", 300), "domain": "CORP"})
	owner.must(400, "PUT", "/api/v1/settings", map[string]any{"enforcement": "sometimes"})
	owner.must(404, "GET", "/api/v1/users/does-not-exist", nil)
	owner.must(404, "GET", "/api/v1/nope", nil)

	// Viewers cannot change anything.
	owner.must(201, "POST", "/api/v1/admins", map[string]any{"email": "viewer@example.com", "name": "V",
		"role": "viewer", "password": testPassword})
	viewer := s.browser()
	viewer.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "viewer@example.com", "password": testPassword})
	viewer.must(200, "GET", "/api/v1/users", nil)
	viewer.must(403, "POST", "/api/v1/users", map[string]any{"username": "bob", "domain": "CORP"})
	viewer.must(403, "POST", "/api/v1/admins", map[string]any{"email": "x@example.com", "name": "X", "role": "owner",
		"password": testPassword})

	// The last owner cannot lock themselves out.
	me := owner.must(200, "GET", "/api/v1/auth/me", nil).m(t)["admin"].(map[string]any)
	owner.must(400, "DELETE", "/api/v1/admins/"+me["id"].(string), nil)

	// Wrong passwords look the same for unknown and known accounts.
	a := anon.must(401, "POST", "/api/v1/auth/login", map[string]any{"email": "owner@example.com", "password": "wrong password!"}).m(t)
	b := anon.must(401, "POST", "/api/v1/auth/login", map[string]any{"email": "nobody@example.com", "password": "wrong password!"}).m(t)
	if a["error"].(map[string]any)["message"] != b["error"].(map[string]any)["message"] {
		t.Fatalf("login errors differ: %v vs %v", a, b)
	}

	// Logout invalidates the session server-side.
	owner.must(204, "POST", "/api/v1/auth/logout", nil)
	owner.must(401, "GET", "/api/v1/auth/me", nil)
}

func TestAdminTwoFactorLogin(t *testing.T) {
	s := newServer(t, "sqlite://"+t.TempDir()+"/s.db", config.ModeSingle)
	owner := setupSingle(t, s)
	setup := owner.must(200, "POST", "/api/v1/auth/mfa/setup", nil).m(t)
	secret := setup["secret"].(string)
	owner.must(400, "POST", "/api/v1/auth/mfa/enable", map[string]any{"code": "000000"})
	owner.must(204, "POST", "/api/v1/auth/mfa/enable", map[string]any{"code": totpNow(t, secret, s.Clock.Now())})
	s.Clock.Advance(30 * time.Second)

	b := s.browser()
	r := b.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "owner@example.com", "password": testPassword}).m(t)
	if r["status"] != "mfa_required" {
		t.Fatalf("login did not ask for MFA: %v", r)
	}
	b.must(401, "GET", "/api/v1/auth/me", nil) // half-signed-in sessions are not usable
	b.must(401, "POST", "/api/v1/auth/login/mfa", map[string]any{"code": "123456"})
	b.must(200, "POST", "/api/v1/auth/login/mfa", map[string]any{"code": totpNow(t, secret, s.Clock.Now())})
	b.must(200, "GET", "/api/v1/auth/me", nil)

	login := func() *client {
		t.Helper()
		c := s.browser()
		c.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "owner@example.com", "password": testPassword})
		return c
	}
	// The code just used is not accepted again.
	login().must(401, "POST", "/api/v1/auth/login/mfa", map[string]any{"code": totpNow(t, secret, s.Clock.Now())})

	// Wrong codes are counted per administrator, across sign-ins: after five,
	// even the right code is refused until the lock ends.
	s.Clock.Advance(30 * time.Second)
	for i := 0; i < 3; i++ {
		login().must(401, "POST", "/api/v1/auth/login/mfa", map[string]any{"code": "123456"})
	}
	c := login()
	c.must(401, "POST", "/api/v1/auth/login/mfa", map[string]any{"code": "123456"})
	c.must(401, "POST", "/api/v1/auth/login/mfa", map[string]any{"code": totpNow(t, secret, s.Clock.Now())})
	login().must(401, "POST", "/api/v1/auth/login/mfa", map[string]any{"code": totpNow(t, secret, s.Clock.Now())})
	s.Clock.Advance(15 * time.Minute)
	c = login()
	c.must(200, "POST", "/api/v1/auth/login/mfa", map[string]any{"code": totpNow(t, secret, s.Clock.Now())})
	c.must(200, "GET", "/api/v1/auth/me", nil)
}

func TestMultiTenantIsolation(t *testing.T) {
	for name, db := range databases(t) {
		t.Run(name, func(t *testing.T) { multiTenantIsolation(t, newServer(t, db(t), config.ModeMulti)) })
	}
}

func multiTenantIsolation(t *testing.T, s *testServer) {
	platform := s.browser()
	me := platform.must(201, "POST", "/api/v1/setup", map[string]any{"setup_token": s.Setup,
		"email": "ops@example.com", "name": "Ops", "password": testPassword}).m(t)
	if me["admin"].(map[string]any)["role"] != "platform_admin" {
		t.Fatalf("first admin in multi mode: %v", me)
	}
	platform.must(403, "GET", "/api/v1/users", nil) // platform admins do not see tenant data

	for _, slug := range []string{"acme", "globex"} {
		platform.must(201, "POST", "/api/v1/platform/tenants", map[string]any{"slug": slug, "name": slug,
			"owner_email": "owner@" + slug + ".com", "owner_name": "Owner", "owner_password": testPassword})
	}
	platform.must(409, "POST", "/api/v1/platform/tenants", map[string]any{"slug": "acme", "name": "dup",
		"owner_email": "x@x.com", "owner_name": "X", "owner_password": testPassword})
	platform.must(400, "POST", "/api/v1/platform/tenants", map[string]any{"slug": "platform", "name": "reserved",
		"owner_email": "x@x.com", "owner_name": "X", "owner_password": testPassword})

	// Everyone signs in at the same place; their only tenant opens. The
	// tenant's own subdomain works too.
	acme := s.browser()
	if m := acme.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "owner@acme.com", "password": testPassword}).m(t); m["me"].(map[string]any)["tenant"].(map[string]any)["slug"] != "acme" {
		t.Fatalf("only tenant not opened: %v", m)
	}
	globex := s.browser()
	globex.host = "globex.dc.test"
	if m := globex.must(200, "GET", "/api/v1/meta", nil).m(t); m["tenant"].(map[string]any)["slug"] != "globex" {
		t.Fatalf("tenant from host: %v", m)
	}
	globex.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "owner@globex.com", "password": testPassword})
	// An owner of one tenant cannot open another, by name or by its ID.
	other := s.browser()
	m := other.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "owner@acme.com", "password": testPassword, "tenant": "globex"}).m(t)
	if m["me"].(map[string]any)["tenant"].(map[string]any)["slug"] != "acme" {
		t.Fatalf("opened a tenant without access: %v", m)
	}
	globexID := globex.must(200, "GET", "/api/v1/auth/me", nil).m(t)["tenant"].(map[string]any)["id"].(string)
	other.must(404, "PUT", "/api/v1/auth/tenant", map[string]any{"tenant_id": globexID})

	acmePC := registerMachine(t, s, acme, "ACME-PC")
	globexPC := registerMachine(t, s, globex, "GLOBEX-PC")
	secret := enrollTOTP(t, s, acmePC, "alice", "ACME")

	acmeUsers := acme.must(200, "GET", "/api/v1/users", nil).m(t)["items"].([]any)
	if len(acmeUsers) != 1 {
		t.Fatalf("acme users: %v", acmeUsers)
	}
	aliceID := acmeUsers[0].(map[string]any)["id"].(string)
	if n := globex.must(200, "GET", "/api/v1/users", nil).m(t)["total"]; n != float64(0) {
		t.Fatalf("globex sees acme users: %v", n)
	}
	globex.must(404, "GET", "/api/v1/users/"+aliceID, nil)
	globex.must(404, "DELETE", "/api/v1/users/"+aliceID, nil)
	globex.must(404, "POST", "/api/v1/users/"+aliceID+"/enrollment-code", nil)

	// A Globex machine does not know Acme's users and cannot verify their codes.
	st := globexPC.must(200, "POST", "/api/v1/client/users/status", map[string]any{"username": "alice", "domain": "ACME"}).m(t)
	if st["user_exists"] != false {
		t.Fatalf("globex machine sees acme user: %v", st)
	}
	v := globexPC.must(200, "POST", "/api/v1/client/auth/verify", map[string]any{"username": "alice", "domain": "ACME",
		"otp_code": totpNow(t, secret, s.Clock.Now())}).m(t)
	if v["success"] != false {
		t.Fatalf("globex machine verified an acme code: %v", v)
	}
	if v := acmePC.must(200, "POST", "/api/v1/client/auth/verify", map[string]any{"username": "alice", "domain": "ACME",
		"otp_code": totpNow(t, secret, s.Clock.Now())}).m(t); v["success"] != true {
		t.Fatalf("acme verify: %v", v)
	}

	// Disabling a tenant locks out its admins and machines.
	tenants := platform.must(200, "GET", "/api/v1/platform/tenants", nil).json
	var list []map[string]any
	tenants(t, &list)
	for _, tn := range list {
		if tn["slug"] == "acme" {
			if tn["user_count"] != float64(1) || tn["machine_count"] != float64(1) {
				t.Fatalf("tenant counters: %v", tn)
			}
			platform.must(200, "PATCH", "/api/v1/platform/tenants/"+tn["id"].(string), map[string]any{"enabled": false})
		}
	}
	acme.must(403, "GET", "/api/v1/users", nil) // the suspended tenant was closed
	if m := acme.must(200, "GET", "/api/v1/auth/me", nil).m(t); m["tenant"].(map[string]any)["kind"] != "platform" {
		t.Fatalf("suspended tenant still open: %v", m)
	}
	acmePC.must(401, "POST", "/api/v1/client/config", nil)
	globex.must(200, "GET", "/api/v1/users", nil)
}

func TestYubicoOTPEnrollmentAndLogin(t *testing.T) {
	s := newServer(t, "sqlite://"+t.TempDir()+"/s.db", config.ModeSingle)
	owner := setupSingle(t, s)
	pc := registerMachine(t, s, owner, "PC-1")
	e := pc.must(200, "POST", "/api/v1/client/enroll/yubikey-otp", map[string]any{"username": "bob",
		"device_name": "YubiKey 5", "slot": 2}).m(t)
	if e["success"] != true || len(e["aes_key"].(string)) != 32 || len(e["private_id"].(string)) != 12 {
		t.Fatalf("enroll: %v", e)
	}
	key := yubikey(t, e["aes_key"].(string), e["private_id"].(string))
	pc.must(200, "POST", "/api/v1/client/enroll/verify", map[string]any{"username": "bob", "method_id": e["method_id"],
		"otp_code": key.press()})
	st := pc.must(200, "POST", "/api/v1/client/users/status", map[string]any{"username": "bob"}).m(t)
	if st["primary_method_type"] != "yubikey_otp" || st["seamless_auth"] != false || st["show_otp_field"] != true {
		t.Fatalf("status: %v", st)
	}
	tok := key.press()
	if v := pc.must(200, "POST", "/api/v1/client/auth/verify", map[string]any{"username": "bob", "otp_code": tok}).m(t); v["success"] != true {
		t.Fatalf("verify: %v", v)
	}
	if v := pc.must(200, "POST", "/api/v1/client/auth/verify", map[string]any{"username": "bob", "otp_code": tok}).m(t); v["success"] != false {
		t.Fatalf("replayed YubiKey OTP accepted: %v", v)
	}
}

func TestTLSAllowed(t *testing.T) {
	s := newServer(t, "sqlite://"+t.TempDir()+"/s.db", config.ModeMulti)
	platform := s.browser()
	platform.must(201, "POST", "/api/v1/setup", map[string]any{"setup_token": s.Setup, "email": "ops@example.com",
		"name": "Ops", "password": testPassword})
	platform.must(201, "POST", "/api/v1/platform/tenants", map[string]any{"slug": "acme", "name": "Acme",
		"owner_email": "o@acme.com", "owner_name": "O", "owner_password": testPassword})
	for domain, want := range map[string]int{"dc.test": 200, "acme.dc.test": 200, "ACME.dc.test.": 200,
		"evil.dc.test": 404, "acme.evil.test": 404, "": 404} {
		if got := s.browser().do("GET", "/tls-allowed?domain="+domain, nil).Status; got != want {
			t.Errorf("domain %q: %d, want %d", domain, got, want)
		}
	}
}
