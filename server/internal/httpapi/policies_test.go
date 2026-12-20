package httpapi_test

import (
	"context"
	"errors"
	"reflect"
	"slices"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/directory"
)

// fakeDirectory is an Entra ID tenant with users and groups.
type fakeDirectory struct {
	mu     sync.Mutex
	users  []directory.User
	groups map[string][]string // group ID -> ExternalIDs of its members
}

func (f *fakeDirectory) FetchLDAP(context.Context, directory.LDAPConfig) ([]directory.User, error) {
	return nil, errors.New("not an Active Directory")
}

func (f *fakeDirectory) FetchEntra(context.Context, directory.EntraConfig) ([]directory.User, error) {
	f.mu.Lock()
	defer f.mu.Unlock()
	return slices.Clone(f.users), nil
}

func (f *fakeDirectory) SearchEntraGroups(_ context.Context, _ directory.EntraConfig, q string) ([]directory.Group, error) {
	f.mu.Lock()
	defer f.mu.Unlock()
	var out []directory.Group
	for id := range f.groups {
		if strings.HasPrefix(id, q) {
			out = append(out, directory.Group{ID: id, DisplayName: strings.ToUpper(id)})
		}
	}
	return out, nil
}

func (f *fakeDirectory) SearchLDAPGroups(context.Context, directory.LDAPConfig, string) ([]directory.Group, error) {
	return nil, errors.New("not an Active Directory")
}

func (f *fakeDirectory) FetchLDAPGroupMembers(context.Context, directory.LDAPConfig, string) ([]string, error) {
	return nil, errors.New("not an Active Directory")
}

func (f *fakeDirectory) FetchEntraGroupMembers(_ context.Context, _ directory.EntraConfig, id string) ([]string, error) {
	f.mu.Lock()
	defer f.mu.Unlock()
	members, ok := f.groups[strings.ToLower(id)] // directories compare IDs without case
	if !ok {
		return nil, errors.New("group not found")
	}
	return slices.Clone(members), nil
}

func (f *fakeDirectory) setMembers(group string, members ...string) {
	f.mu.Lock()
	f.groups[group] = members
	f.mu.Unlock()
}

// syncDirectory runs a directory sync and waits for it (and for one that a
// settings change started) to finish.
func syncDirectory(t *testing.T, admin *client) {
	t.Helper()
	wait := func() {
		t.Helper()
		for i := 0; i < 500; i++ {
			var runs []map[string]any
			admin.must(200, "GET", "/api/v1/directory/runs?limit=5", nil).json(t, &runs)
			if !slices.ContainsFunc(runs, func(r map[string]any) bool { return r["status"] == "running" }) {
				return
			}
			time.Sleep(10 * time.Millisecond)
		}
		t.Fatal("directory sync did not finish")
	}
	wait()
	admin.s.Clock.Advance(time.Second) // runs are listed by their start time
	// A run that just finished may still hold the sync lock for a moment.
	for i := 0; ; i++ {
		r := admin.do("POST", "/api/v1/directory/sync", nil)
		if r.Status == 202 {
			break
		}
		if r.Status != 409 || i > 500 {
			t.Fatalf("start directory sync: status %d: %s", r.Status, r.Body)
		}
		time.Sleep(10 * time.Millisecond)
	}
	wait()
	var runs []map[string]any
	admin.must(200, "GET", "/api/v1/directory/runs?limit=1", nil).json(t, &runs)
	if runs[0]["status"] != "success" || len(runs[0]["errors"].([]any)) != 0 {
		t.Fatalf("directory sync: %v", runs[0])
	}
}

func TestPolicies(t *testing.T) {
	for name, dbURL := range databases(t) {
		t.Run(name, func(t *testing.T) { policies(t, newServer(t, dbURL(t), config.ModeSingle)) })
	}
}

// policies checks that directory groups get their own policy, that the first
// matching one wins, and that everyone else follows the default policy.
func policies(t *testing.T, s *testServer) {
	owner := setupSingle(t, s)
	pc := registerMachine(t, s, owner, "PC01")
	dir := &fakeDirectory{
		users: []directory.User{
			{ExternalID: "id-alice", Username: "alice", Domain: "CORP", SID: "S-1-5-21-1-2-3-1001", Enabled: true},
			{ExternalID: "id-bob", Username: "bob", Domain: "CORP", SID: "S-1-5-21-1-2-3-1002", Enabled: true},
			{ExternalID: "id-carol", Username: "carol", Domain: "CORP", SID: "S-1-5-21-1-2-3-1003", Enabled: true},
		},
		groups: map[string][]string{"g-admins": {"id-alice", "id-outside-the-sync"}, "g-lab": {"id-bob"}},
	}
	s.App.SetDirectoryConnector(dir)

	// Policies need the groups of a directory.
	owner.must(400, "GET", "/api/v1/directory/groups?q=g-", nil)
	owner.must(200, "PUT", "/api/v1/directory", map[string]any{"provider": "entra", "enabled": true, "interval_minutes": 60,
		"disable_missing": false, "secret": "s3cret",
		"entra": map[string]any{"tenant_id": "t", "client_id": "c", "group_ids": []string{}, "domain": ""}})
	var found []map[string]any
	owner.must(200, "GET", "/api/v1/directory/groups?q=g-a", nil).json(t, &found)
	if len(found) != 1 || found[0]["id"] != "g-admins" || found[0]["display_name"] != "G-ADMINS" {
		t.Fatalf("group search: %v", found)
	}
	syncDirectory(t, owner)

	policy := func(name string, groups []string, extra map[string]any) map[string]any {
		p := map[string]any{"id": "", "name": name, "enforcement": "all_users", "allowed_methods": []string{"totp"},
			"offline_login": map[string]any{"enabled": false, "require_tpm": true, "max_days": 14},
			"at_computer":   ask(true, "always", 15), "over_rdp": ask(true, "always", 15), "machines": []any{}}
		gs := []map[string]any{}
		for _, g := range groups {
			gs = append(gs, map[string]any{"id": strings.ToUpper(g), "name": g}) // IDs are compared without case
		}
		p["groups"] = gs
		for k, v := range extra {
			p[k] = v
		}
		return p
	}
	settings := owner.must(200, "GET", "/api/v1/settings", nil).m(t)
	if len(settings["policies"].([]any)) != 0 || !reflect.DeepEqual(settings["at_computer"], ask(true, "always", 15)) ||
		!reflect.DeepEqual(settings["over_rdp"], ask(true, "always", 15)) {
		t.Fatalf("default settings: %v", settings)
	}
	save := func(status int, policies ...map[string]any) map[string]any {
		t.Helper()
		settings["policies"] = policies
		return owner.must(status, "PUT", "/api/v1/settings", settings).m(t)
	}

	// The default policy: only enrolled users are asked, an unlock within half an hour does not ask again.
	settings["enforcement"] = "enrolled_only"
	settings["at_computer"] = ask(true, "after_minutes", 30)
	settings["over_rdp"] = ask(true, "after_minutes", 30)
	admins := policy("Admins", []string{"g-admins"}, nil)
	lab := policy("Lab", []string{"g-lab"}, map[string]any{"enforcement": "disabled"})

	save(400, policy("Admins", nil, nil))                                                                     // no group, no machine
	save(400, admins, policy("admins", []string{"g-lab"}, nil))                                               // same name
	save(400, policy("default", []string{"g-lab"}, nil))                                                      // reserved name
	save(400, policy("Lab", []string{"g-lab"}, map[string]any{"at_computer": ask(true, "after_minutes", 0)})) // no time
	save(400, policy("Lab", []string{"g-lab"}, map[string]any{"allowed_methods": []string{}}))
	save(400, policy("Lab", []string{"g-lab"}, map[string]any{"over_rdp": ask(true, "sometimes", 15)}))

	saved := save(200, admins, lab)
	syncDirectory(t, owner) // the save started a sync for the new groups
	saved = owner.must(200, "GET", "/api/v1/settings", nil).m(t)
	ps := saved["policies"].([]any)
	if len(ps) != 2 || ps[0].(map[string]any)["id"] == "" || ps[0].(map[string]any)["id"] == ps[1].(map[string]any)["id"] {
		t.Fatalf("saved policies: %v", ps)
	}
	if g := ps[0].(map[string]any)["groups"].([]any)[0].(map[string]any); g["member_count"] != float64(1) {
		t.Fatalf("members of the admins group (one of two is a synced user): %v", g)
	}
	settings = saved

	status := func(name, sid string) map[string]any {
		t.Helper()
		return pc.must(200, "POST", "/api/v1/client/users/status", map[string]any{"username": name, "domain": "CORP",
			"account_type": "domain", "sid": sid}).m(t)
	}
	check := func(what string, st map[string]any, want map[string]any) {
		t.Helper()
		for k, v := range want {
			if st[k] != v {
				t.Fatalf("%s: %s = %v, want %v (%v)", what, k, st[k], v, st)
			}
		}
	}
	check("member of the admins group", status("alice", "S-1-5-21-1-2-3-1001"), map[string]any{"policy_name": "Admins",
		"twofa_enabled": true, "require_setup": true, "unlock_mode": "always", "rdp_unlock_mode": "always"})
	check("member of the lab group", status("bob", "S-1-5-21-1-2-3-1002"), map[string]any{"policy_name": "Lab",
		"twofa_enabled": false, "enforcement_mode": "disabled"})
	check("member of no group", status("carol", "S-1-5-21-1-2-3-1003"), map[string]any{"policy_name": "Default",
		"twofa_enabled": false, "enforcement_mode": "enrolled_only", "unlock_mode": "after_minutes", "unlock_minutes": float64(30)})
	check("unknown account", status("dave", "S-1-5-21-1-2-3-1004"), map[string]any{"policy_name": "Default", "twofa_enabled": false})

	// The policy decides which second factors a user may enroll and use.
	alice := map[string]any{"username": "alice", "domain": "CORP", "account_type": "domain", "sid": "S-1-5-21-1-2-3-1001",
		"device_name": "Key", "method_type": "yubikey_hotp"}
	if r := pc.must(200, "POST", "/api/v1/client/enroll/otp", alice).m(t); r["error"] != "METHOD_NOT_ALLOWED" {
		t.Fatalf("enrolling a method the policy does not allow: %v", r)
	}
	carol := map[string]any{"username": "carol", "domain": "CORP", "account_type": "domain", "sid": "S-1-5-21-1-2-3-1003",
		"device_name": "Key", "method_type": "yubikey_hotp"}
	if r := pc.must(200, "POST", "/api/v1/client/enroll/otp", carol).m(t); r["success"] != true {
		t.Fatalf("enrolling under the default policy: %v", r)
	}
	alice["method_type"] = "totp"
	e := pc.must(200, "POST", "/api/v1/client/enroll/otp", alice).m(t)
	if e["success"] != true {
		t.Fatalf("enroll: %v", e)
	}
	secret := e["secret"].(string)
	alice["method_id"], alice["otp_code"] = e["method_id"], totpNow(t, secret, s.Clock.Now())
	if v := pc.must(200, "POST", "/api/v1/client/enroll/verify", alice).m(t); v["success"] != true {
		t.Fatalf("enroll verify: %v", v)
	}
	s.Clock.Advance(30 * time.Second)
	aliceID := status("alice", "S-1-5-21-1-2-3-1001")["user_id"].(string)
	if d := owner.must(200, "GET", "/api/v1/users/"+aliceID, nil).m(t); d["policy"].(map[string]any)["name"] != "Admins" {
		t.Fatalf("policy on the user page: %v", d["policy"])
	}
	owner.must(400, "POST", "/api/v1/users/"+aliceID+"/methods", map[string]any{"type": "yubikey_totp", "name": "Key"})

	// Offline sign-in follows the policy: the default allows it, the admins' policy does not.
	settings["offline_login"] = map[string]any{"enabled": true, "require_tpm": false, "max_days": 7}
	owner.must(200, "PUT", "/api/v1/settings", settings)
	alice["request_offline_secret"] = true
	alice["otp_code"] = totpNow(t, secret, s.Clock.Now())
	if v := pc.must(200, "POST", "/api/v1/client/auth/verify", alice).m(t); v["success"] != true || v["offline_secret"] != nil {
		t.Fatalf("sign-in under a policy without offline sign-in: %v", v)
	}
	s.Clock.Advance(30 * time.Second)

	// Alice joins the lab group too: the first policy in the list still wins.
	dir.setMembers("g-lab", "id-bob", "id-alice")
	syncDirectory(t, owner)
	check("member of both groups", status("alice", "S-1-5-21-1-2-3-1001"), map[string]any{"policy_name": "Admins"})
	settings["policies"] = []any{ps[1], ps[0]}
	owner.must(200, "PUT", "/api/v1/settings", settings)
	check("member of both groups, lab first", status("alice", "S-1-5-21-1-2-3-1001"),
		map[string]any{"policy_name": "Lab", "twofa_enabled": false})

	// Without policies everybody follows the default again, and the next sync
	// forgets the members of the groups.
	settings["policies"] = []any{}
	owner.must(200, "PUT", "/api/v1/settings", settings)
	check("after removing the policies", status("alice", "S-1-5-21-1-2-3-1001"),
		map[string]any{"policy_name": "Default", "twofa_enabled": true, "local_secret_allowed": true})
	syncDirectory(t, owner)
	if n, err := s.App.Store.CountGroupMembers(context.Background(), s.tenantID(t)); err != nil || len(n) != 0 {
		t.Fatalf("group members after removing the policies: %v, %v", n, err)
	}
}

func TestLAPSAccounts(t *testing.T) {
	for name, dbURL := range databases(t) {
		t.Run(name, func(t *testing.T) { lapsAccounts(t, newServer(t, dbURL(t), config.ModeSingle)) })
	}
}

// lapsAccounts checks the two ways to treat the account that Windows LAPS
// manages: its password alone, or the second factor of the technician using it.
func lapsAccounts(t *testing.T, s *testServer) {
	owner := setupSingle(t, s)
	pc := registerMachine(t, s, owner, "PC01")
	laps := func(extra map[string]any) map[string]any {
		m := map[string]any{"username": "Administrator", "account_type": "local", "sid": "S-1-5-21-7-8-9-500", "laps_managed": true}
		for k, v := range extra {
			m[k] = v
		}
		return m
	}
	lapsStatus := func() map[string]any {
		t.Helper()
		return pc.must(200, "POST", "/api/v1/client/users/status", laps(nil)).m(t)
	}

	// By default the LAPS password is enough, while other local accounts need a second factor.
	settings := owner.must(200, "GET", "/api/v1/settings", nil).m(t)
	if settings["laps_accounts"] != "password_only" {
		t.Fatalf("default LAPS policy: %v", settings["laps_accounts"])
	}
	if st := lapsStatus(); st["twofa_enabled"] != false || st["technician_required"] != false || st["can_enroll"] != false {
		t.Fatalf("LAPS account with password only: %v", st)
	}
	if st := pc.must(200, "POST", "/api/v1/client/users/status", laps(map[string]any{"laps_managed": false})).m(t); st["twofa_enabled"] != true || st["require_setup"] != true {
		t.Fatalf("other local account: %v", st)
	}
	// Only a local account can be LAPS-managed.
	if st := pc.must(200, "POST", "/api/v1/client/users/status", map[string]any{"username": "Administrator", "domain": "CORP",
		"account_type": "domain", "laps_managed": true}).m(t); st["twofa_enabled"] != true {
		t.Fatalf("domain account that claims to be LAPS-managed: %v", st)
	}
	if r := pc.must(200, "POST", "/api/v1/client/enroll/otp", laps(map[string]any{"device_name": "Phone"})).m(t); r["error"] != "METHOD_NOT_ALLOWED" {
		t.Fatalf("enrolling the LAPS account: %v", r)
	}

	// Technician's code: the person signing in confirms with their own second factor.
	settings["laps_accounts"] = "sometimes"
	owner.must(400, "PUT", "/api/v1/settings", settings)
	settings["laps_accounts"] = "technician_code"
	settings["lockout_threshold"] = 3
	owner.must(200, "PUT", "/api/v1/settings", settings)
	if st := lapsStatus(); st["twofa_enabled"] != true || st["technician_required"] != true || st["require_setup"] != false ||
		st["has_registered_method"] != false || st["show_otp_field"] != true {
		t.Fatalf("LAPS account with technician's code: %v", st)
	}
	if r := pc.must(200, "POST", "/api/v1/client/enroll/otp", laps(map[string]any{"device_name": "Phone"})).m(t); r["error"] != "METHOD_NOT_ALLOWED" {
		t.Fatalf("enrolling the LAPS account: %v", r)
	}

	secret := enrollTOTP(t, s, pc, "jsmith", "CORP")
	owner.must(201, "POST", "/api/v1/users", map[string]any{"username": "nofactor", "domain": "CORP"})
	verify := func(technician, code string) map[string]any {
		t.Helper()
		body := laps(map[string]any{"otp_code": code, "request_offline_secret": true})
		if technician != "" {
			body["technician"] = technician
		}
		defer s.Clock.Advance(30 * time.Second)
		return pc.must(200, "POST", "/api/v1/client/auth/verify", body).m(t)
	}
	code := func() string { return totpNow(t, secret, s.Clock.Now()) }
	for technician, want := range map[string]string{"": "TECHNICIAN_REQUIRED", "nobody": "TECHNICIAN_NOT_FOUND",
		`CORP\nofactor`: "METHOD_NOT_REGISTERED", `OTHER\jsmith`: "TECHNICIAN_NOT_FOUND", `PC01\Administrator`: "TECHNICIAN_NOT_FOUND"} {
		if v := verify(technician, code()); v["success"] != false || v["error"] != want {
			t.Fatalf("technician %q: %v, want %s", technician, v, want)
		}
	}
	for _, technician := range []string{`CORP\jsmith`, "jsmith", "JSmith@corp.example.com", `corp\JSMITH`} {
		if v := verify(technician, code()); v["success"] != true || v["offline_secret"] != nil {
			t.Fatalf("technician %q: %v", technician, v)
		}
	}
	events := owner.must(200, "GET", "/api/v1/audit-events?type=auth.verify&outcome=success&page_size=1", nil).m(t)["items"].([]any)
	if ev := events[0].(map[string]any); ev["message"] != `PC01\Administrator used by CORP\jsmith` || ev["user_name"] != `CORP\jsmith` ||
		ev["details"].(map[string]any)["laps_account"] != `PC01\Administrator` {
		t.Fatalf("activity of a LAPS sign-in: %v", ev)
	}

	// Wrong codes count against the technician, not the shared account.
	for i := 0; i < 2; i++ {
		if v := verify("jsmith", "000000"); v["error"] != "INVALID_CODE" {
			t.Fatalf("wrong code: %v", v)
		}
	}
	if v := verify("jsmith", "000000"); v["error"] != "ACCOUNT_LOCKED" {
		t.Fatalf("third wrong code: %v", v)
	}
	if v := verify("jsmith", code()); v["error"] != "ACCOUNT_LOCKED" {
		t.Fatalf("locked technician: %v", v)
	}
	if st := pc.must(200, "POST", "/api/v1/client/users/status", map[string]any{"username": "jsmith", "domain": "CORP"}).m(t); st["is_locked"] != true {
		t.Fatalf("technician after wrong codes: %v", st)
	}
	s.Clock.Advance(16 * time.Minute)

	// A second jsmith in another domain: the bare name no longer says who it is.
	enrollTOTP(t, s, pc, "jsmith", "LAB")
	if v := verify("jsmith", code()); v["error"] != "ACCOUNT_AMBIGUOUS" {
		t.Fatalf("ambiguous technician: %v", v)
	}
	if v := verify(`CORP\jsmith`, code()); v["success"] != true {
		t.Fatalf("technician with domain: %v", v)
	}
}

// ask is when the second factor is asked at one place.
func ask(signIn bool, unlock string, minutes int) map[string]any {
	return map[string]any{"sign_in": signIn, "unlock": map[string]any{"mode": unlock, "minutes": float64(minutes)}}
}

func TestMachinePolicies(t *testing.T) {
	for name, dbURL := range databases(t) {
		t.Run(name, func(t *testing.T) { machinePolicies(t, newServer(t, dbURL(t), config.ModeSingle)) })
	}
}

// machinePolicies checks terminal servers that ask over Remote Desktop only:
// a policy for machines, and rules that differ by place.
func machinePolicies(t *testing.T, s *testServer) {
	owner := setupSingle(t, s)
	ts, pc := registerMachine(t, s, owner, "TS01"), registerMachine(t, s, owner, "PC01")
	ids := map[string]string{}
	for _, m := range owner.must(200, "GET", "/api/v1/machines", nil).m(t)["items"].([]any) {
		ids[m.(map[string]any)["hostname"].(string)] = m.(map[string]any)["id"].(string)
	}
	status := func(m *client, body map[string]any, place string) map[string]any {
		t.Helper()
		b := map[string]any{"username": "alice", "domain": "CORP"}
		for k, v := range body {
			b[k] = v
		}
		if place != "" {
			b["place"] = place
		}
		return m.must(200, "POST", "/api/v1/client/users/status", b).m(t)
	}
	check := func(what string, st map[string]any, want map[string]any) {
		t.Helper()
		for k, v := range want {
			if st[k] != v {
				t.Fatalf("%s: %s = %v, want %v (%v)", what, k, st[k], v, st)
			}
		}
	}
	machineConfig := func(m *client) map[string]any {
		return m.must(200, "POST", "/api/v1/client/config", nil).m(t)["server_config"].(map[string]any)
	}
	check("config without policies", machineConfig(ts), map[string]any{"computer_sign_in": true, "rdp_sign_in": true})

	settings := owner.must(200, "GET", "/api/v1/settings", nil).m(t)
	policy := map[string]any{"id": "", "name": "Terminal servers", "groups": []any{},
		"machines":    []any{map[string]any{"id": ids["TS01"], "hostname": "old name"}},
		"enforcement": "all_users", "allowed_methods": []string{"totp"},
		"offline_login": settings["offline_login"], "at_computer": ask(false, "always", 15), "over_rdp": ask(true, "after_minutes", 20)}
	settings["policies"] = []any{policy}
	settings["laps_accounts"] = "technician_code"
	saved := owner.must(200, "PUT", "/api/v1/settings", settings).m(t)
	m := saved["policies"].([]any)[0].(map[string]any)["machines"].([]any)[0].(map[string]any)
	if m["hostname"] != "TS01" || m["removed"] != nil {
		t.Fatalf("machine of the policy: %v", m)
	}

	// An account DoubleCheck does not know yet enrolls over Remote Desktop only.
	for place, asked := range map[string]bool{"computer": false, "remote_desktop": true, "": true} {
		check("unknown account at TS01, place "+place, status(ts, nil, place), map[string]any{"policy_name": "Terminal servers",
			"twofa_enabled": asked, "require_setup": asked, "can_enroll": asked})
		check("unknown account at PC01, place "+place, status(pc, nil, place), map[string]any{"policy_name": "Default", "twofa_enabled": true, "require_setup": true})
	}
	// Both rules reach the client, which keeps them for while it is offline.
	check("rules for the client", status(ts, nil, "computer"), map[string]any{"computer_sign_in": false, "rdp_sign_in": true,
		"rdp_unlock_mode": "after_minutes", "rdp_unlock_minutes": float64(20)})
	check("config of TS01", machineConfig(ts), map[string]any{"computer_sign_in": false, "rdp_sign_in": true})
	check("config of PC01", machineConfig(pc), map[string]any{"computer_sign_in": true, "rdp_sign_in": true})

	// The same for a user with a second factor, and a technician at the LAPS account.
	enrollTOTP(t, s, pc, "alice", "CORP")
	check("enrolled user at the console", status(ts, nil, "computer"), map[string]any{"twofa_enabled": false, "require_setup": false})
	check("enrolled user over Remote Desktop", status(ts, nil, "remote_desktop"), map[string]any{"twofa_enabled": true, "require_setup": false})
	laps := map[string]any{"username": "Administrator", "domain": "", "account_type": "local", "sid": "S-1-5-21-7-8-9-500", "laps_managed": true}
	check("LAPS account at the console", status(ts, laps, "computer"), map[string]any{"twofa_enabled": false, "technician_required": false})
	check("LAPS account over Remote Desktop", status(ts, laps, "remote_desktop"), map[string]any{"twofa_enabled": true, "technician_required": true})

	// Wrong codes over Remote Desktop do not lock the console; disabling the user does.
	for i := 0; i < 5; i++ {
		ts.must(200, "POST", "/api/v1/client/auth/verify", map[string]any{"username": "alice", "domain": "CORP", "otp_code": "000000"})
	}
	check("locked over Remote Desktop", status(ts, nil, "remote_desktop"), map[string]any{"is_locked": true})
	check("locked, at the console", status(ts, nil, "computer"), map[string]any{"is_locked": false, "twofa_enabled": false})
	alice := status(pc, nil, "")["user_id"].(string)
	d := owner.must(200, "GET", "/api/v1/users/"+alice, nil).m(t)
	if mp := d["machine_policies"].([]any); d["policy"].(map[string]any)["name"] != "Default" || len(mp) != 1 || mp[0].(map[string]any)["name"] != "Terminal servers" {
		t.Fatalf("policies on the user page: %v, %v", d["policy"], mp)
	}
	owner.must(200, "PATCH", "/api/v1/users/"+alice, map[string]any{"enabled": false})
	check("disabled, at the console", status(ts, nil, "computer"), map[string]any{"is_locked": true, "twofa_enabled": true})

	// A place nobody else knows is refused.
	ts.must(400, "POST", "/api/v1/client/users/status", map[string]any{"username": "alice", "domain": "CORP", "place": "moon"})

	// A removed machine stays in the policy, which must not spread to other machines.
	owner.must(204, "DELETE", "/api/v1/machines/"+ids["TS01"], nil)
	saved = owner.must(200, "GET", "/api/v1/settings", nil).m(t)
	owner.must(200, "PUT", "/api/v1/settings", saved)
	m = owner.must(200, "GET", "/api/v1/settings", nil).m(t)["policies"].([]any)[0].(map[string]any)["machines"].([]any)[0].(map[string]any)
	if m["hostname"] != "TS01" || m["removed"] != true {
		t.Fatalf("removed machine of the policy: %v", m)
	}
	check("other machine after the removal", status(pc, map[string]any{"username": "bob"}, "computer"), map[string]any{"policy_name": "Default", "twofa_enabled": true})
}
