package httpapi_test

import (
	"testing"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
)

func TestLocalAccounts(t *testing.T) {
	for name, dbURL := range databases(t) {
		t.Run(name, func(t *testing.T) { localAccounts(t, newServer(t, dbURL(t), config.ModeSingle)) })
	}
}

// localAccounts checks that a local Windows account is a user of its machine
// only: it never maps to a domain account of the same name, and the same name
// (or even the same SID, on cloned machines) elsewhere is a different user.
func localAccounts(t *testing.T, s *testServer) {
	owner := setupSingle(t, s)
	pc1 := registerMachine(t, s, owner, "PC01")
	pc2 := registerMachine(t, s, owner, "PC02")

	// A break-glass domain account, exempt from the second factor.
	owner.must(201, "POST", "/api/v1/users", map[string]any{"username": "admin", "domain": "CORP", "mfa_exempt": true})

	// Local accounts cannot be added by hand: neither without a domain nor with
	// the name of a machine as the domain.
	for _, body := range []map[string]any{
		{"username": "kiosk"},
		{"username": "kiosk", "domain": ""},
		{"username": "kiosk", "domain": "  "},
		{"username": "kiosk", "domain": "."},
		{"username": "kiosk", "domain": "pc01"},
	} {
		owner.must(400, "POST", "/api/v1/users", body)
	}

	const sid1, sid2 = "S-1-5-21-1111-2222-3333-500", "S-1-5-21-4444-5555-6666-500"
	// The client claims the domain's name for a local account on purpose: the
	// server names local accounts after the machine and ignores it.
	local := func(sid string, extra map[string]any) map[string]any {
		m := map[string]any{"username": "admin", "domain": "CORP", "account_type": "local", "sid": sid}
		for k, v := range extra {
			m[k] = v
		}
		return m
	}

	st := pc1.must(200, "POST", "/api/v1/client/users/status", local(sid1, nil)).m(t)
	if st["user_exists"] != false || st["twofa_enabled"] != true || st["require_setup"] != true {
		t.Fatalf("local admin inherited the domain admin's exemption: %v", st)
	}

	// Enroll the local admin of PC01.
	e := pc1.must(200, "POST", "/api/v1/client/enroll/otp", local(sid1, map[string]any{"device_name": "Phone"})).m(t)
	if e["success"] != true {
		t.Fatalf("enroll local account: %v", e)
	}
	secret := e["secret"].(string)
	if v := pc1.must(200, "POST", "/api/v1/client/enroll/verify", local(sid1, map[string]any{"method_id": e["method_id"],
		"otp_code": totpNow(t, secret, s.Clock.Now())})).m(t); v["success"] != true {
		t.Fatalf("enroll verify: %v", v)
	}
	s.Clock.Advance(30 * time.Second)

	// PC02's admin is another user, even with the same SID (a cloned disk).
	for _, sid := range []string{sid2, sid1} {
		st = pc2.must(200, "POST", "/api/v1/client/users/status", local(sid, nil)).m(t)
		if st["user_exists"] != false || st["require_setup"] != true {
			t.Fatalf("PC02 sees PC01's local account (sid %s): %v", sid, st)
		}
	}
	v := pc2.must(200, "POST", "/api/v1/client/auth/verify", local(sid1, map[string]any{"otp_code": totpNow(t, secret, s.Clock.Now())})).m(t)
	if v["success"] != false || v["error"] != "USER_NOT_FOUND" {
		t.Fatalf("PC01's code accepted on PC02: %v", v)
	}
	v = pc1.must(200, "POST", "/api/v1/client/auth/verify", local(sid1, map[string]any{"otp_code": totpNow(t, secret, s.Clock.Now())})).m(t)
	if v["success"] != true {
		t.Fatalf("local account sign-in: %v", v)
	}

	// The console lists both admins apart.
	items := owner.must(200, "GET", "/api/v1/users?q=admin", nil).m(t)["items"].([]any)
	byKey := map[string]map[string]any{}
	for _, it := range items {
		u := it.(map[string]any)
		byKey[u["domain"].(string)+`\`+u["username"].(string)] = u
	}
	if u := byKey[`PC01\admin`]; u == nil || u["account_type"] != "local" || u["machine_id"] == nil || u["enrolled"] != true {
		t.Fatalf("local account in the console: %v", items)
	}
	if u := byKey[`CORP\admin`]; u == nil || u["account_type"] != "domain" || u["mfa_exempt"] != true || u["enrolled"] != false {
		t.Fatalf("domain account in the console: %v", items)
	}
	detail := owner.must(200, "GET", "/api/v1/users/"+byKey[`PC01\admin`]["id"].(string), nil).m(t)
	if detail["account_type"] != "local" || detail["machine_id"] != byKey[`PC01\admin`]["machine_id"] {
		t.Fatalf("local account detail: %v", detail)
	}

	// Local accounts without a SID, or with an unknown type, are refused.
	if r := pc1.must(200, "POST", "/api/v1/client/users/status", map[string]any{"username": "admin", "account_type": "local"}).m(t); r["success"] != false || r["error"] != "INVALID_REQUEST" {
		t.Fatalf("local account without SID: %v", r)
	}

	// Accepting unknown accounts is about domain and Entra ID accounts: local
	// ones cannot be added in advance, so they enroll all the same.
	settings := owner.must(200, "GET", "/api/v1/settings", nil).m(t)
	settings["auto_create_users"] = false
	owner.must(200, "PUT", "/api/v1/settings", settings)
	for typ, sid := range map[string]string{"domain": "S-1-5-21-7-7-7-1001", "entra": "S-1-12-1-7-7-7-7"} {
		acc := map[string]any{"username": "eve", "domain": "CORP", "account_type": typ, "sid": sid, "device_name": "Phone"}
		if st := pc2.must(200, "POST", "/api/v1/client/users/status", acc).m(t); st["require_setup"] != true || st["can_enroll"] != false {
			t.Fatalf("unknown %s account: %v", typ, st)
		}
		if r := pc2.must(200, "POST", "/api/v1/client/enroll/otp", acc).m(t); r["success"] != false || r["error"] != "USER_NOT_FOUND" {
			t.Fatalf("enrollment of an unknown %s account: %v", typ, r)
		}
	}
	const sid3 = "S-1-5-21-4444-5555-6666-1001"
	other := func() map[string]any {
		return map[string]any{"username": "kiosk", "account_type": "local", "sid": sid3, "device_name": "Phone"}
	}
	// Without self-enrollment nobody enrolls at the sign-in, local or not.
	settings["self_enrollment"] = false
	owner.must(200, "PUT", "/api/v1/settings", settings)
	if st := pc2.must(200, "POST", "/api/v1/client/users/status", other()).m(t); st["require_setup"] != true || st["can_enroll"] != false {
		t.Fatalf("unknown local account without self-enrollment: %v", st)
	}
	if r := pc2.must(200, "POST", "/api/v1/client/enroll/otp", other()).m(t); r["success"] != false || r["error"] != "USER_NOT_FOUND" {
		t.Fatalf("enrollment of an unknown local account without self-enrollment: %v", r)
	}
	settings["self_enrollment"] = true
	owner.must(200, "PUT", "/api/v1/settings", settings)
	if st := pc2.must(200, "POST", "/api/v1/client/users/status", other()).m(t); st["require_setup"] != true || st["can_enroll"] != true {
		t.Fatalf("unknown local account: %v", st)
	}
	if r := pc2.must(200, "POST", "/api/v1/client/enroll/otp", other()).m(t); r["success"] != true {
		t.Fatalf("enrollment of an unknown local account: %v", r)
	}

	// Password only for local accounts; domain accounts are unaffected.
	settings = owner.must(200, "GET", "/api/v1/settings", nil).m(t)
	if settings["local_accounts"] != "included" {
		t.Fatalf("default local account policy: %v", settings["local_accounts"])
	}
	settings["local_accounts"] = "password_only"
	owner.must(200, "PUT", "/api/v1/settings", settings)
	st = pc2.must(200, "POST", "/api/v1/client/users/status", local(sid2, nil)).m(t)
	if st["twofa_enabled"] != false || st["require_setup"] != false || st["can_enroll"] != false {
		t.Fatalf("password-only local account: %v", st)
	}
	if r := pc2.must(200, "POST", "/api/v1/client/enroll/otp", local(sid2, map[string]any{"device_name": "Phone"})).m(t); r["success"] != false || r["error"] != "METHOD_NOT_ALLOWED" {
		t.Fatalf("enrollment of a password-only local account: %v", r)
	}
	st = pc2.must(200, "POST", "/api/v1/client/users/status", map[string]any{"username": "bob", "domain": "CORP", "account_type": "domain"}).m(t)
	if st["twofa_enabled"] != true {
		t.Fatalf("domain account after local password-only: %v", st)
	}
	settings["local_accounts"] = "sometimes"
	owner.must(400, "PUT", "/api/v1/settings", settings)

	// Removing a machine removes its local accounts.
	for _, it := range owner.must(200, "GET", "/api/v1/machines", nil).m(t)["items"].([]any) {
		if m := it.(map[string]any); m["hostname"] == "PC01" {
			owner.must(204, "DELETE", "/api/v1/machines/"+m["id"].(string), nil)
		}
	}
	items = owner.must(200, "GET", "/api/v1/users?q=admin", nil).m(t)["items"].([]any)
	if len(items) != 1 || items[0].(map[string]any)["domain"] != "CORP" {
		t.Fatalf("users after removing PC01: %v", items)
	}
}

func TestDomainAccountsBySID(t *testing.T) {
	for name, dbURL := range databases(t) {
		t.Run(name, func(t *testing.T) { domainAccountsBySID(t, newServer(t, dbURL(t), config.ModeSingle)) })
	}
}

// domainAccountsBySID checks that domain and Entra ID accounts are recognized
// by SID: a user added by hand is linked at the first sign-in, a new account
// that reuses a name does not inherit the old account's second factor, and
// renames keep the user.
func domainAccountsBySID(t *testing.T, s *testServer) {
	owner := setupSingle(t, s)
	pc := registerMachine(t, s, owner, "PC01")
	const sidA, sidB = "S-1-5-21-10-20-30-1104", "S-1-5-21-10-20-30-2208"
	account := func(name, sid string, extra map[string]any) map[string]any {
		m := map[string]any{"username": name, "domain": "CORP", "account_type": "domain", "sid": sid}
		for k, v := range extra {
			m[k] = v
		}
		return m
	}
	enroll := func(acc func(extra map[string]any) map[string]any) string {
		t.Helper()
		e := pc.must(200, "POST", "/api/v1/client/enroll/otp", acc(map[string]any{"device_name": "Phone"})).m(t)
		if e["success"] != true {
			t.Fatalf("enroll: %v", e)
		}
		secret := e["secret"].(string)
		if v := pc.must(200, "POST", "/api/v1/client/enroll/verify", acc(map[string]any{"method_id": e["method_id"],
			"otp_code": totpNow(t, secret, s.Clock.Now())})).m(t); v["success"] != true {
			t.Fatalf("enroll verify: %v", v)
		}
		s.Clock.Advance(30 * time.Second)
		return secret
	}
	userByID := func(id string) map[string]any { return owner.must(200, "GET", "/api/v1/users/"+id, nil).m(t) }

	// A user added by hand is found by name, and linked to the account's SID
	// only once the account proved itself with a code (here: enrolling).
	jdoe := owner.must(201, "POST", "/api/v1/users", map[string]any{"username": "jdoe", "domain": "CORP"}).m(t)["id"].(string)
	if st := pc.must(200, "POST", "/api/v1/client/users/status", account("jdoe", sidA, nil)).m(t); st["user_exists"] != true || st["user_id"] != jdoe {
		t.Fatalf("status of the hand-added user: %v", st)
	}
	if u := userByID(jdoe); u["sid"] != "" {
		t.Fatalf("SID linked by the status check, without a code: %v", u)
	}
	secret := enroll(func(extra map[string]any) map[string]any { return account("jdoe", sidA, extra) })
	if u := userByID(jdoe); u["sid"] != sidA {
		t.Fatalf("SID not linked after enrolling: %v", u)
	}

	// jdoe leaves; a new employee gets the name jdoe (another SID). That is a
	// new user who has to enroll and cannot use the old second factor.
	st := pc.must(200, "POST", "/api/v1/client/users/status", account("jdoe", sidB, nil)).m(t)
	if st["user_exists"] != false || st["require_setup"] != true {
		t.Fatalf("new account with a reused name: %v", st)
	}
	if v := pc.must(200, "POST", "/api/v1/client/auth/verify", account("jdoe", sidB, map[string]any{"otp_code": totpNow(t, secret, s.Clock.Now())})).m(t); v["success"] != false || v["error"] != "USER_NOT_FOUND" {
		t.Fatalf("old second factor accepted for the new account: %v", v)
	}
	enroll(func(extra map[string]any) map[string]any { return account("jdoe", sidB, extra) })
	items := owner.must(200, "GET", "/api/v1/users?q=jdoe", nil).m(t)["items"].([]any)
	if len(items) != 2 || items[0].(map[string]any)["sid"] == items[1].(map[string]any)["sid"] {
		t.Fatalf("users named jdoe: %v", items)
	}

	// Clients that send no SID cannot tell the two apart; adding the name by hand is refused.
	old := map[string]any{"username": "jdoe", "domain": "CORP"}
	if r := pc.must(200, "POST", "/api/v1/client/users/status", old).m(t); r["success"] != false || r["error"] != "ACCOUNT_AMBIGUOUS" {
		t.Fatalf("ambiguous name without SID: %v", r)
	}
	old["otp_code"] = totpNow(t, secret, s.Clock.Now())
	if r := pc.must(200, "POST", "/api/v1/client/auth/verify", old).m(t); r["success"] != false || r["error"] != "ACCOUNT_AMBIGUOUS" {
		t.Fatalf("verify with an ambiguous name: %v", r)
	}
	owner.must(409, "POST", "/api/v1/users", map[string]any{"username": "jdoe", "domain": "CORP"})

	// The first jdoe is renamed in Active Directory: same SID, same user, same second factor.
	st = pc.must(200, "POST", "/api/v1/client/users/status", account("john.doe", sidA, nil)).m(t)
	if st["user_id"] != jdoe || st["has_registered_method"] != true {
		t.Fatalf("renamed account: %v", st)
	}
	if v := pc.must(200, "POST", "/api/v1/client/auth/verify", account("john.doe", sidA, map[string]any{"otp_code": totpNow(t, secret, s.Clock.Now())})).m(t); v["success"] != true {
		t.Fatalf("renamed account sign-in: %v", v)
	}
	if u := userByID(jdoe); u["username"] != "john.doe" {
		t.Fatalf("name not followed: %v", u)
	}

	// An Entra ID account keeps its cloud SID separately.
	const cloudSID = "S-1-12-1-1943430372-1249052806-2496021943-3034400218"
	alice := func(extra map[string]any) map[string]any {
		m := map[string]any{"username": "alice", "domain": "contoso.com", "account_type": "entra", "sid": cloudSID}
		for k, v := range extra {
			m[k] = v
		}
		return m
	}
	enroll(alice)
	st = pc.must(200, "POST", "/api/v1/client/users/status", alice(nil)).m(t)
	if u := userByID(st["user_id"].(string)); u["account_type"] != "entra" || u["entra_sid"] != cloudSID || u["sid"] != "" {
		t.Fatalf("Entra ID user: %v", u)
	}

	if r := pc.must(200, "POST", "/api/v1/client/users/status", account("jdoe", "not-a-sid", nil)).m(t); r["error"] != "INVALID_REQUEST" {
		t.Fatalf("malformed SID: %v", r)
	}

	// An enrolled user without a SID yet (enrolled by a client that sent none).
	// Whoever holds the machine credential asks for its status with an
	// invented SID: that must not tie the SID to the user, or the real account
	// no longer finds its user and, with "enrolled users only", needs no code.
	settings := owner.must(200, "GET", "/api/v1/settings", nil).m(t)
	settings["enforcement"] = "enrolled_only"
	owner.must(200, "PUT", "/api/v1/settings", settings)
	bobNoSID := func(extra map[string]any) map[string]any {
		m := map[string]any{"username": "bob", "domain": "CORP", "account_type": "domain"}
		for k, v := range extra {
			m[k] = v
		}
		return m
	}
	bobSecret := enroll(bobNoSID)
	const sidBob, sidForged = "S-1-5-21-10-20-30-3001", "S-1-5-21-9-9-9-1"
	st = pc.must(200, "POST", "/api/v1/client/users/status", account("bob", sidForged, nil)).m(t)
	bob := st["user_id"].(string)
	if u := userByID(bob); u["sid"] != "" {
		t.Fatalf("status check linked an invented SID: %v", u)
	}
	st = pc.must(200, "POST", "/api/v1/client/users/status", account("bob", sidBob, nil)).m(t)
	if st["user_id"] != bob || st["twofa_enabled"] != true {
		t.Fatalf("real account after a status check with an invented SID: %v", st)
	}
	// A wrong code does not link either; the right one does.
	if v := pc.must(200, "POST", "/api/v1/client/auth/verify", account("bob", sidForged, map[string]any{"otp_code": "000000"})).m(t); v["success"] != false {
		t.Fatalf("wrong code accepted: %v", v)
	}
	if u := userByID(bob); u["sid"] != "" {
		t.Fatalf("wrong code linked the SID: %v", u)
	}
	if v := pc.must(200, "POST", "/api/v1/client/auth/verify", account("bob", sidBob, map[string]any{"otp_code": totpNow(t, bobSecret, s.Clock.Now())})).m(t); v["success"] != true {
		t.Fatalf("real account sign-in: %v", v)
	}
	if u := userByID(bob); u["sid"] != sidBob {
		t.Fatalf("SID not linked after a correct code: %v", u)
	}
}

func TestMoveMethods(t *testing.T) {
	for name, dbURL := range databases(t) {
		t.Run(name, func(t *testing.T) { moveMethods(t, newServer(t, dbURL(t), config.ModeSingle)) })
	}
}

// moveMethods checks that an administrator can give the second factors of a
// recreated account's old user to the new one.
func moveMethods(t *testing.T, s *testServer) {
	owner := setupSingle(t, s)
	settings := owner.must(200, "GET", "/api/v1/settings", nil).m(t)
	settings["offline_login"] = map[string]any{"enabled": true, "require_tpm": false, "max_days": 7}
	owner.must(200, "PUT", "/api/v1/settings", settings)
	pc := registerMachine(t, s, owner, "PC01")
	const oldSID, newSID = "S-1-5-21-10-20-30-1104", "S-1-5-21-10-20-30-2208"
	account := func(sid string, extra map[string]any) map[string]any {
		m := map[string]any{"username": "jdoe", "domain": "CORP", "account_type": "domain", "sid": sid}
		for k, v := range extra {
			m[k] = v
		}
		return m
	}
	enroll := func(sid string) string {
		t.Helper()
		e := pc.must(200, "POST", "/api/v1/client/enroll/otp", account(sid, map[string]any{"device_name": "Phone"})).m(t)
		if e["success"] != true {
			t.Fatalf("enroll: %v", e)
		}
		secret := e["secret"].(string)
		if v := pc.must(200, "POST", "/api/v1/client/enroll/verify", account(sid, map[string]any{"method_id": e["method_id"],
			"otp_code": totpNow(t, secret, s.Clock.Now())})).m(t); v["success"] != true {
			t.Fatalf("enroll verify: %v", v)
		}
		s.Clock.Advance(30 * time.Second)
		return secret
	}
	signIn := func(sid, secret string) map[string]any {
		t.Helper()
		defer s.Clock.Advance(30 * time.Second)
		return pc.must(200, "POST", "/api/v1/client/auth/verify", account(sid, map[string]any{
			"otp_code": totpNow(t, secret, s.Clock.Now()), "request_offline_secret": true})).m(t)
	}
	userID := func(sid string) string {
		t.Helper()
		st := pc.must(200, "POST", "/api/v1/client/users/status", account(sid, nil)).m(t)
		id, _ := st["user_id"].(string)
		return id
	}
	move := func(status int, from, to string) response {
		t.Helper()
		return owner.must(status, "POST", "/api/v1/users/"+from+"/move-methods", map[string]any{"target_user_id": to})
	}

	// The old account enrolls and gets offline sign-in on PC01.
	secret := enroll(oldSID)
	oldID := userID(oldSID)
	if v := signIn(oldSID, secret); v["success"] != true || v["offline_secret"] != secret {
		t.Fatalf("sign-in of the old account: %v", v)
	}

	// The account is recreated: the new user is added by hand and has no second factor.
	newID := owner.must(201, "POST", "/api/v1/users", map[string]any{"username": "jdoe2", "domain": "CORP"}).m(t)["id"].(string)
	move(400, newID, oldID) // nothing to move
	move(400, oldID, oldID)
	const nobody = "00000000-0000-7000-8000-000000000000"
	move(400, oldID, nobody)
	move(404, nobody, newID)

	moved := move(200, oldID, newID).m(t)
	if moved["id"] != newID || moved["enrolled"] != true || moved["method_count"] != float64(1) {
		t.Fatalf("user after the move: %v", moved)
	}
	old := owner.must(200, "GET", "/api/v1/users/"+oldID, nil).m(t)
	if old["enrolled"] != false || len(old["methods"].([]any)) != 0 || len(old["offline_grants"].([]any)) != 0 {
		t.Fatalf("old user after the move: %v", old)
	}
	detail := owner.must(200, "GET", "/api/v1/users/"+newID, nil).m(t)
	if ms := detail["methods"].([]any); len(ms) != 1 || ms[0].(map[string]any)["primary"] != true {
		t.Fatalf("moved method: %v", detail["methods"])
	}

	// The old account can no longer use the code; the new one can, and its
	// machine gets the offline secret again.
	if v := signIn(oldSID, secret); v["success"] != false || v["error"] != "METHOD_NOT_REGISTERED" {
		t.Fatalf("old account after the move: %v", v)
	}
	owner.must(200, "PATCH", "/api/v1/users/"+newID, map[string]any{"display_name": "John Doe"})
	jdoe2 := map[string]any{"username": "jdoe2", "domain": "CORP", "account_type": "domain", "sid": newSID,
		"otp_code": totpNow(t, secret, s.Clock.Now()), "request_offline_secret": true}
	if v := pc.must(200, "POST", "/api/v1/client/auth/verify", jdoe2).m(t); v["success"] != true || v["offline_secret"] != secret {
		t.Fatalf("new account with the moved second factor: %v", v)
	}
	s.Clock.Advance(30 * time.Second)

	// Moving to a user that has a second factor keeps that user's primary one.
	other := enroll(oldSID)
	if got := move(200, oldID, newID).m(t); got["method_count"] != float64(2) {
		t.Fatalf("second move: %v", got)
	}
	primaries := 0
	for _, m := range owner.must(200, "GET", "/api/v1/users/"+newID, nil).m(t)["methods"].([]any) {
		if m.(map[string]any)["primary"] == true {
			primaries++
		}
	}
	if primaries != 1 {
		t.Fatalf("%d primary methods after the second move", primaries)
	}
	jdoe2["otp_code"] = totpNow(t, other, s.Clock.Now())
	if v := pc.must(200, "POST", "/api/v1/client/auth/verify", jdoe2).m(t); v["success"] != true {
		t.Fatalf("sign-in with the second moved factor: %v", v)
	}

	events := owner.must(200, "GET", "/api/v1/audit-events?type=user.methods_moved", nil).m(t)
	if events["total"] != float64(4) {
		t.Fatalf("audit events for the moves: %v", events["total"])
	}
}
