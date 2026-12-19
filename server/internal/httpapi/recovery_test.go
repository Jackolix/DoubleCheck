package httpapi_test

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"regexp"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
)

func TestRecoveryCodes(t *testing.T) {
	for name, dbURL := range databases(t) {
		t.Run(name, func(t *testing.T) { recoveryCodes(t, newServer(t, dbURL(t), config.ModeSingle)) })
	}
}

// recoveryPC does what the Windows client does with its recovery code.
type recoveryPC struct {
	t            *testing.T
	c            *client
	id, verifier string
}

func (p *recoveryPC) call(body map[string]any) (id, verifier string) {
	p.t.Helper()
	r := p.c.must(200, "POST", "/api/v1/client/recovery-code", body).m(p.t)
	verifier, _ = r["verifier"].(string)
	return r["code_id"].(string), verifier
}

// sync fetches a new code if the server has one, and confirms it.
func (p *recoveryPC) sync() (changed bool) {
	p.t.Helper()
	body := map[string]any{}
	if p.id != "" {
		body["code_id"] = p.id
	}
	id, verifier := p.call(body)
	if verifier == "" {
		if id != p.id {
			p.t.Fatalf("the server names code %s without its verifier; the machine has %q", id, p.id)
		}
		return false
	}
	p.id, p.verifier = id, verifier
	if id, verifier := p.call(map[string]any{"code_id": p.id}); id != p.id || verifier != "" {
		p.t.Fatalf("confirming %s was answered with %s, %q", p.id, id, verifier)
	}
	return true
}

// accepts checks a code like windows-credential-provider/RecoveryCode.cpp.
func (p *recoveryPC) accepts(code string) bool {
	sum := sha256.Sum256([]byte("doublecheck-recovery-code:" + p.id + ":" + strings.ReplaceAll(code, "-", "")))
	return hex.EncodeToString(sum[:]) == p.verifier
}

type shownCode struct {
	Code      string `json:"code"`
	Confirmed bool   `json:"confirmed"`
}

func recoveryCodes(t *testing.T, s *testServer) {
	owner := setupSingle(t, s)
	pc := &recoveryPC{t: t, c: registerMachine(t, s, owner, "PC01")}
	machine := owner.must(200, "GET", "/api/v1/machines", nil).m(t)["items"].([]any)[0].(map[string]any)
	path := "/api/v1/machines/" + machine["id"].(string)
	later := func(d time.Duration) {
		t.Helper()
		s.Clock.Advance(d)
		owner.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "owner@example.com", "password": testPassword})
	}
	show := func() []shownCode {
		t.Helper()
		var out struct{ Items []shownCode }
		owner.must(200, "POST", path+"/recovery-codes", nil).json(t, &out)
		return out.Items
	}
	ready := func() bool {
		t.Helper()
		return owner.must(200, "GET", path, nil).m(t)["recovery_code_at"] != nil
	}
	events := func(typ string) []any {
		t.Helper()
		return owner.must(200, "GET", "/api/v1/audit-events?type="+typ, nil).m(t)["items"].([]any)
	}

	// Nothing to show before the machine asked for a code
	if got := show(); len(got) != 0 || ready() || len(events("recovery.shown")) != 0 {
		t.Fatalf("codes of a machine that never asked: %v", got)
	}

	if !pc.sync() || !ready() {
		t.Fatal("the machine has no code after its first contact")
	}
	if pc.sync() {
		t.Fatal("the machine got another code although nothing happened to its first one")
	}
	first := show()
	if len(first) != 1 || !first[0].Confirmed || !pc.accepts(first[0].Code) {
		t.Fatalf("the console shows %v, which the machine does not accept", first)
	}
	if !regexp.MustCompile(`^[2-9A-HJKMNP-TV-Z]{5}(-[2-9A-HJKMNP-TV-Z]{5}){3}$`).MatchString(first[0].Code) {
		t.Fatalf("code %q", first[0].Code)
	}
	if n := len(events("recovery.shown")); n != 1 {
		t.Fatalf("%d audit events for showing the code, want 1", n)
	}

	// A code that was shown stays for a day, however often it is looked at
	later(23 * time.Hour)
	if pc.sync() || show()[0] != first[0] {
		t.Fatal("the code changed within a day of being shown")
	}
	later(time.Hour)

	// The new code is offered, but the answer does not arrive: the console
	// shows both, and the machine is offered the same one again.
	lostID, _ := pc.call(map[string]any{"code_id": pc.id})
	if lostID == pc.id {
		t.Fatal("a code that was shown a day ago was not replaced")
	}
	both := show()
	if len(both) != 2 || both[0] != first[0] || both[1].Confirmed {
		t.Fatalf("while the machine has not confirmed the new code: %v", both)
	}
	if !pc.sync() || pc.id != lostID || !pc.accepts(both[1].Code) || pc.accepts(first[0].Code) {
		t.Fatal("the machine did not get the new code that the console shows")
	}
	if got := show(); len(got) != 1 || got[0].Code != both[1].Code || !got[0].Confirmed {
		t.Fatalf("after the machine confirmed the new code: %v", got)
	}

	// Used without a network, reported later, and the report repeated because
	// the first answer got lost
	usedID, usedCode, usedAt := pc.id, both[1].Code, s.Clock.Now()
	later(2 * time.Hour)
	report := map[string]any{"used": map[string]any{"code_id": usedID, "used_at": usedAt.Unix(),
		"username": "jdoe", "domain": "CORP", "account_type": "domain", "sid": "S-1-5-21-1-2-3-1001"}}
	pc.call(report)
	if ready() {
		t.Fatal("the machine counts as having a code after it used its code")
	}
	pc.id, pc.verifier = pc.call(report)
	if pc.verifier == "" || pc.accepts(usedCode) {
		t.Fatal("no new code after the old one was used")
	}
	pc.sync()
	if got := show(); len(got) != 1 || got[0].Code == usedCode || !pc.accepts(got[0].Code) || !ready() {
		t.Fatalf("after a code was used: %v", got)
	}
	used := events("recovery.used")
	if len(used) != 1 {
		t.Fatalf("%d audit events for one use, want 1", len(used))
	}
	e := used[0].(map[string]any)
	if e["user_name"] != `CORP\jdoe` || e["machine_name"] != "PC01" ||
		e["details"].(map[string]any)["used_at"] != usedAt.Format(time.RFC3339) {
		t.Fatalf("audit event: %v", e)
	}

	// A machine that lost its code, or has one the server does not know
	// (a restored backup), gets a new one
	for _, id := range []string{"", "00000000-0000-7000-8000-000000000000"} {
		pc.id = id
		if !pc.sync() || len(show()) != 1 || !pc.accepts(show()[0].Code) {
			t.Fatalf("a machine with code %q got no working one", id)
		}
	}

	// Several sign-in screens at once end with one code
	pc.id = ""
	var wg sync.WaitGroup
	for range 4 {
		wg.Go(func() { pc.c.do("POST", "/api/v1/client/recovery-code", map[string]any{}) })
	}
	wg.Wait()
	later(time.Minute)
	pc.sync()
	if got := show(); len(got) != 1 || !pc.accepts(got[0].Code) {
		t.Fatalf("after concurrent requests: %v", got)
	}

	// One machine cannot touch another one's code
	other := &recoveryPC{t: t, c: registerMachine(t, s, owner, "PC02")}
	other.call(map[string]any{"code_id": pc.id, "used": map[string]any{"code_id": pc.id, "used_at": 0, "username": "x"}})
	if got := show(); len(got) != 1 || !pc.accepts(got[0].Code) || len(events("recovery.used")) != 1 {
		t.Fatalf("another machine changed the code: %v", got)
	}

	// Reading the code takes a role that may change things, and it stays
	// readable while the machine is blocked
	owner.must(201, "POST", "/api/v1/admins", map[string]any{"email": "v@example.com", "name": "V", "role": "viewer", "password": testPassword})
	viewer := s.browser()
	viewer.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "v@example.com", "password": testPassword})
	viewer.must(403, "POST", path+"/recovery-codes", nil)
	s.browser().must(401, "POST", path+"/recovery-codes", nil)
	pc.c.must(401, "POST", path+"/recovery-codes", nil)
	owner.must(200, "PATCH", path, map[string]any{"enabled": false})
	pc.c.must(401, "POST", "/api/v1/client/recovery-code", map[string]any{})
	if got := show(); len(got) != 1 || !pc.accepts(got[0].Code) {
		t.Fatalf("code of a blocked machine: %v", got)
	}

	// Only the encrypted code is stored
	rows, err := s.App.Store.ListRecoveryCodes(context.Background(), s.tenantID(t), machine["id"].(string))
	if err != nil || len(rows) != 1 || !strings.HasPrefix(rows[0].Code, "v1:") {
		t.Fatalf("stored codes: %v, %v", rows, err)
	}
	owner.must(204, "DELETE", path, nil)
	owner.must(404, "POST", path+"/recovery-codes", nil)
}
