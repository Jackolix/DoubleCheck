package httpapi_test

import (
	"testing"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
)

func TestEnrollmentLimit(t *testing.T) {
	for name, dbURL := range databases(t) {
		t.Run(name, func(t *testing.T) { enrollmentLimit(t, newServer(t, dbURL(t), config.ModeSingle)) })
	}
}

// enrollmentLimit checks for how long users may put their enrollment off, and
// that nothing that happens to the user starts the time again.
func enrollmentLimit(t *testing.T, s *testServer) {
	owner := setupSingle(t, s)
	pc := registerMachine(t, s, owner, "PC01")
	pc2 := registerMachine(t, s, owner, "PC02")
	const aliceSID, bobSID, localSID = "S-1-5-21-1-2-3-1001", "S-1-5-21-1-2-3-1002", "S-1-5-21-9-9-9-500"
	account := func(name, sid string) map[string]any {
		return map[string]any{"username": name, "domain": "CORP", "account_type": "domain", "sid": sid}
	}
	local := map[string]any{"username": "admin", "domain": "PC01", "account_type": "local", "sid": localSID}
	// check: daysLeft nil means that no number of days is sent
	check := func(what string, m *client, acc map[string]any, canSkip bool, daysLeft any) {
		t.Helper()
		st := m.must(200, "POST", "/api/v1/client/users/status", acc).m(t)
		if st["require_setup"] != true || st["can_enroll"] != true || st["can_skip_setup"] != canSkip || st["setup_days_left"] != daysLeft {
			t.Fatalf("%s: want can_skip_setup %v, setup_days_left %v: %v", what, canSkip, daysLeft, st)
		}
	}
	setLimit := func(enabled bool, days int) {
		t.Helper()
		settings := owner.must(200, "GET", "/api/v1/settings", nil).m(t)
		settings["enrollment_limit"] = map[string]any{"enabled": enabled, "days": days}
		owner.must(200, "PUT", "/api/v1/settings", settings)
	}
	alice, bob := account("alice", aliceSID), account("bob", bobSID)

	// Without a limit, as before the setting existed. That time does not count.
	check("no limit", pc, alice, true, nil)
	s.Clock.Advance(100 * 24 * time.Hour)
	check("still no limit", pc, alice, true, nil)

	// Days pass: the console's session ends
	signIn := func() {
		t.Helper()
		owner = s.browser()
		owner.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "owner@example.com", "password": testPassword})
	}
	signIn()
	setLimit(true, 3)
	check("first time asked", pc, alice, true, float64(3))
	s.Clock.Advance(time.Hour)
	check("an hour later", pc, alice, true, float64(3))
	check("local account", pc, local, true, float64(3))
	s.Clock.Advance(47 * time.Hour)
	check("two days later, on another machine", pc2, alice, true, float64(1))
	check("bob is asked for the first time", pc, bob, true, float64(3))

	// The account becomes a user: the time goes on.
	signIn()
	u := owner.must(201, "POST", "/api/v1/users", map[string]any{"username": "alice", "domain": "CORP"}).m(t)
	check("alice as a user", pc, alice, true, float64(1))
	s.Clock.Advance(24 * time.Hour)
	check("the time is over", pc, alice, false, nil)
	check("the time is over on the other machine", pc2, alice, false, nil)
	check("bob's is not", pc, bob, true, float64(2))
	check("the local account's is not, for an hour", pc, local, true, float64(1))
	check("the same local account on another machine", pc2, local, true, float64(3))
	signIn()
	owner.must(204, "DELETE", "/api/v1/users/"+u["id"].(string), nil)
	check("deleting the user does not start it again", pc, alice, false, nil)

	// Enrolling still works, and an enrolled user is not asked.
	alice["device_name"] = "Phone"
	e := pc.must(200, "POST", "/api/v1/client/enroll/otp", alice).m(t)
	alice["method_id"], alice["otp_code"] = e["method_id"], totpNow(t, e["secret"].(string), s.Clock.Now())
	if v := pc.must(200, "POST", "/api/v1/client/enroll/verify", alice).m(t); v["success"] != true {
		t.Fatalf("enroll after the time was over: %v", v)
	}
	alice = account("alice", aliceSID)
	st := pc.must(200, "POST", "/api/v1/client/users/status", alice).m(t)
	if st["require_setup"] != false || st["can_skip_setup"] != false {
		t.Fatalf("enrolled: %v", st)
	}
	// Losing the factor does not give her new days.
	owner.must(204, "DELETE", "/api/v1/users/"+st["user_id"].(string)+"/methods/"+e["method_id"].(string), nil)
	check("the only factor was removed", pc, alice, false, nil)

	// Other numbers of days count from the same first time.
	setLimit(true, 10)
	check("a longer limit", pc, alice, true, float64(7))
	setLimit(true, 0)
	check("no days at all", pc, bob, false, nil)
	check("no days at all, never asked before", pc, account("carol", "S-1-5-21-1-2-3-1003"), false, nil)

	// Without a limit nobody's time runs; a new limit starts with all days.
	setLimit(false, 0)
	check("limit turned off", pc, alice, true, nil)
	setLimit(true, 5)
	check("limit turned on again", pc, alice, true, float64(5))

	// Where users may not enroll themselves there is nothing to put off.
	settings := owner.must(200, "GET", "/api/v1/settings", nil).m(t)
	settings["self_enrollment"] = false
	owner.must(200, "PUT", "/api/v1/settings", settings)
	if st := pc.must(200, "POST", "/api/v1/client/users/status", alice).m(t); st["require_setup"] != true || st["can_enroll"] != false || st["can_skip_setup"] != false {
		t.Fatalf("self-enrollment off: %v", st)
	}
	settings["enrollment_limit"] = map[string]any{"enabled": true, "days": 366}
	owner.must(400, "PUT", "/api/v1/settings", settings)
}
