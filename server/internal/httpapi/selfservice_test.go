package httpapi_test

import (
	"testing"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
)

func TestSelfServiceMethods(t *testing.T) {
	for name, db := range databases(t) {
		t.Run(name, func(t *testing.T) { selfServiceMethods(t, newServer(t, db(t), config.ModeSingle)) })
	}
}

// selfServiceMethods checks that a user adds another second factor at a
// workstation only when the organization allows it, and only after a code of
// one they already have, checked like a sign-in.
func selfServiceMethods(t *testing.T, s *testServer) {
	owner := setupSingle(t, s)
	pc := registerMachine(t, s, owner, "PC-1")
	alice := func(extra map[string]any) map[string]any {
		m := map[string]any{"username": "alice", "domain": "corp"}
		for k, v := range extra {
			m[k] = v
		}
		return m
	}
	confirm := func(code string) map[string]any {
		return pc.must(200, "POST", "/api/v1/client/enroll/confirm", alice(map[string]any{"otp_code": code})).m(t)
	}
	secret := enrollTOTP(t, s, pc, "alice", "corp")

	// Off by default: a correct code does not open the way.
	if st := pc.must(200, "POST", "/api/v1/client/users/status", alice(nil)).m(t); st["can_add_methods"] != false {
		t.Fatalf("can add methods while self-service is off: %v", st)
	}
	if r := confirm(totpNow(t, secret, s.Clock.Now())); r["success"] != false || r["error"] != "SELF_SERVICE_DISABLED" {
		t.Fatalf("confirm while self-service is off: %v", r)
	}

	settings := owner.must(200, "GET", "/api/v1/settings", nil).m(t)
	if settings["self_service_methods"] != false {
		t.Fatalf("self-service on by default: %v", settings["self_service_methods"])
	}
	settings["self_service_methods"] = true
	settings["lockout_threshold"] = 3
	owner.must(200, "PUT", "/api/v1/settings", settings)
	if st := pc.must(200, "POST", "/api/v1/client/users/status", alice(nil)).m(t); st["can_add_methods"] != true {
		t.Fatalf("self-service on, but not offered: %v", st)
	}

	// The password alone still does not add a factor.
	if r := pc.must(200, "POST", "/api/v1/client/enroll/otp", alice(map[string]any{"device_name": "Attacker phone"})).m(t); r["error"] != "ENROLLMENT_CODE_REQUIRED" {
		t.Fatalf("added a factor without proof: %v", r)
	}

	// A wrong code counts like a wrong sign-in.
	if r := confirm("000000"); r["success"] != false || r["error"] != "INVALID_CODE" || r["remaining_attempts"] != float64(2) {
		t.Fatalf("wrong code: %v", r)
	}

	// A correct code returns a one-time enrollment code, and is used up.
	code := totpNow(t, secret, s.Clock.Now())
	r := confirm(code)
	if r["success"] != true || r["enrollment_code"] == nil {
		t.Fatalf("confirm: %v", r)
	}
	if again := confirm(code); again["success"] != false {
		t.Fatalf("the same code was accepted twice: %v", again)
	}
	e := pc.must(200, "POST", "/api/v1/client/enroll/otp", alice(map[string]any{"device_name": "Second phone",
		"enrollment_code": r["enrollment_code"]})).m(t)
	if e["success"] != true {
		t.Fatalf("enroll with the self-service code: %v", e)
	}
	if v := pc.must(200, "POST", "/api/v1/client/enroll/verify", alice(map[string]any{"method_id": e["method_id"],
		"otp_code": totpNow(t, e["secret"].(string), s.Clock.Now())})).m(t); v["success"] != true {
		t.Fatalf("activate the second factor: %v", v)
	}
	if r := pc.must(200, "POST", "/api/v1/client/enroll/otp", alice(map[string]any{"device_name": "Third phone",
		"enrollment_code": r["enrollment_code"]})).m(t); r["error"] != "INVALID_ENROLLMENT_CODE" {
		t.Fatalf("enrollment code used twice: %v", r)
	}
	st := pc.must(200, "POST", "/api/v1/client/users/status", alice(nil)).m(t)
	if methods := st["available_methods"].([]any); len(methods) != 2 {
		t.Fatalf("methods after adding one: %v", methods)
	}

	// The code runs out.
	s.Clock.Advance(30 * time.Second)
	r = confirm(totpNow(t, secret, s.Clock.Now()))
	if r["success"] != true {
		t.Fatalf("confirm again: %v", r)
	}
	s.Clock.Advance(11 * time.Minute)
	if late := pc.must(200, "POST", "/api/v1/client/enroll/otp", alice(map[string]any{"device_name": "Late",
		"enrollment_code": r["enrollment_code"]})).m(t); late["error"] != "INVALID_ENROLLMENT_CODE" {
		t.Fatalf("expired enrollment code accepted: %v", late)
	}

	// Guessing locks the account, as at the sign-in.
	for i := 0; i < 3; i++ {
		confirm("000000")
	}
	if r := confirm(totpNow(t, secret, s.Clock.Now())); r["error"] != "ACCOUNT_LOCKED" {
		t.Fatalf("locked account confirmed: %v", r)
	}
	if st := pc.must(200, "POST", "/api/v1/client/users/status", alice(nil)).m(t); st["can_add_methods"] != false {
		t.Fatalf("locked account may add methods: %v", st)
	}

	// Without a factor there is nothing to prove.
	if r := pc.must(200, "POST", "/api/v1/client/enroll/confirm", map[string]any{"username": "bob", "domain": "corp",
		"otp_code": "123456"}).m(t); r["success"] != false {
		t.Fatalf("confirm for an account without a factor: %v", r)
	}
}
