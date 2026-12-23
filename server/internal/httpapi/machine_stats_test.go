package httpapi_test

import (
	"slices"
	"testing"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
)

// The overview counts machines that are out of contact, have a recovery code
// or can sign somebody in offline; the list shows the same machines.
func TestMachineStats(t *testing.T) {
	for name, db := range databases(t) {
		t.Run(name, func(t *testing.T) { machineStats(t, newServer(t, db(t), config.ModeSingle)) })
	}
}

func machineStats(t *testing.T, s *testServer) {
	owner := setupSingle(t, s)
	settings := owner.must(200, "GET", "/api/v1/settings", nil).m(t)
	settings["offline_login"] = map[string]any{"enabled": true, "require_tpm": false, "max_days": 0}
	owner.must(200, "PUT", "/api/v1/settings", settings)
	pc1 := registerMachine(t, s, owner, "PC-1")
	registerMachine(t, s, owner, "PC-2")

	list := func(status string) (names, ids []string) {
		t.Helper()
		page := owner.must(200, "GET", "/api/v1/machines?status="+status, nil).m(t)
		for _, i := range page["items"].([]any) {
			m := i.(map[string]any)
			names, ids = append(names, m["hostname"].(string)), append(ids, m["id"].(string))
		}
		if page["total"] != float64(len(names)) {
			t.Fatalf("%s: total %v, machines %v", status, page["total"], names)
		}
		return names, ids
	}
	expect := func(what string, blocked, seen int, inactive, noCode, offline []string) {
		t.Helper()
		st := owner.must(200, "GET", "/api/v1/stats", nil).m(t)
		usable := 2 - blocked
		for key, want := range map[string]int{"machines_total": 2, "machines_blocked": blocked, "machines_seen_24h": seen,
			"machines_inactive": len(inactive), "machines_with_recovery_code": usable - len(noCode),
			"machines_with_offline_sign_in": len(offline)} {
			if st[key] != float64(want) {
				t.Errorf("%s: %s is %v, want %d", what, key, st[key], want)
			}
		}
		for status, want := range map[string][]string{"inactive": inactive, "no_recovery_code": noCode, "offline_sign_in": offline} {
			if got, _ := list(status); !slices.Equal(got, want) {
				t.Errorf("%s: machines with status %s: %v, want %v", what, status, got, want)
			}
		}
	}
	login := func() {
		t.Helper()
		owner.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "owner@example.com", "password": testPassword})
	}
	both := []string{"PC-1", "PC-2"}
	expect("registered", 0, 2, nil, both, nil)

	(&recoveryPC{t: t, c: pc1}).sync()
	expect("recovery code confirmed", 0, 2, nil, []string{"PC-2"}, nil)

	secret := enrollTOTP(t, s, pc1, "alice", "CORP")
	v := pc1.must(200, "POST", "/api/v1/client/auth/verify", map[string]any{"username": "alice", "domain": "CORP",
		"otp_code": totpNow(t, secret, s.Clock.Now()), "request_offline_secret": true}).m(t)
	if v["offline_secret"] != secret {
		t.Fatalf("no offline secret: %v", v)
	}
	expect("offline secret", 0, 2, nil, []string{"PC-2"}, []string{"PC-1"})

	s.Clock.Advance(6 * 24 * time.Hour)
	login()
	expect("after 6 days", 0, 0, nil, []string{"PC-2"}, []string{"PC-1"})

	s.Clock.Advance(25 * time.Hour)
	login()
	expect("after 7 days", 0, 0, both, []string{"PC-2"}, []string{"PC-1"})

	pc1.must(200, "POST", "/api/v1/client/heartbeat", map[string]any{})
	expect("PC-1 is back", 0, 1, []string{"PC-2"}, []string{"PC-2"}, []string{"PC-1"})

	// Nobody expects anything of a blocked machine.
	_, ids := list("inactive")
	owner.must(200, "PATCH", "/api/v1/machines/"+ids[0], map[string]any{"enabled": false})
	expect("PC-2 blocked", 1, 1, nil, nil, []string{"PC-1"})

	// Revoked: the machine does not count any more.
	user := owner.must(200, "GET", "/api/v1/users", nil).m(t)["items"].([]any)[0].(map[string]any)["id"].(string)
	grant := owner.must(200, "GET", "/api/v1/users/"+user, nil).m(t)["offline_grants"].([]any)[0].(map[string]any)["id"].(string)
	owner.must(204, "DELETE", "/api/v1/users/"+user+"/offline-grants/"+grant, nil)
	expect("offline sign-in revoked", 1, 1, nil, nil, nil)

	owner.must(400, "GET", "/api/v1/machines?status=nonsense", nil)
}
