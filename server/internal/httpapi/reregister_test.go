package httpapi_test

import (
	"testing"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
)

// A client that still has a credential registers again with a new enrollment
// token only when the server answers "unknown_machine" (see
// CustomProvider::_CheckServerConnectivity). That must mean the credential is
// not valid any more, and nothing else.
func TestRegisterAgain(t *testing.T) {
	for name, db := range databases(t) {
		t.Run(name, func(t *testing.T) {
			s := newServer(t, db(t), config.ModeSingle)
			owner := setupSingle(t, s)
			rejected := func(pc *client, code string) {
				t.Helper()
				r := pc.must(401, "POST", "/api/v1/client/heartbeat", map[string]any{}).m(t)
				if got := r["error"].(map[string]any)["code"]; got != code {
					t.Fatalf("code %v, want %s", got, code)
				}
			}
			machine := func() map[string]any {
				t.Helper()
				items := owner.must(200, "GET", "/api/v1/machines", nil).m(t)["items"].([]any)
				if len(items) != 1 {
					t.Fatalf("machines: %v", items)
				}
				return items[0].(map[string]any)
			}
			// The client sends its old credential along with the new token.
			again := func(old *client) *client {
				t.Helper()
				tok := owner.must(201, "POST", "/api/v1/enrollment-tokens", map[string]any{"name": "again"}).m(t)
				reg := old.must(200, "POST", "/api/v1/client/register", map[string]any{"enrollment_token": tok["secret"],
					"machine_guid": "guid-PC-1", "hostname": "PC-1"}).m(t)
				if reg["success"] != true {
					t.Fatalf("register again: %v", reg)
				}
				return s.machine(reg["client_secret"].(string))
			}

			// Removed: the client may register again.
			removed := registerMachine(t, s, owner, "PC-1")
			owner.must(204, "DELETE", "/api/v1/machines/"+machine()["id"].(string), nil)
			rejected(removed, "unknown_machine")
			pc := again(removed)
			pc.must(200, "POST", "/api/v1/client/heartbeat", map[string]any{})
			rejected(removed, "unknown_machine")

			// Registered again: the entry stays, the old credential does not.
			id := machine()["id"].(string)
			old := pc
			pc = again(old)
			if got := machine()["id"]; got != id {
				t.Fatalf("new entry %v instead of %s", got, id)
			}
			rejected(old, "unknown_machine")

			// Blocked: not unknown, and a registration does not unblock it.
			owner.must(200, "PATCH", "/api/v1/machines/"+id, map[string]any{"enabled": false})
			rejected(pc, "unauthorized")
			rejected(again(pc), "unauthorized")
			if machine()["enabled"] != false {
				t.Fatal("a registration unblocked the machine")
			}

			rejected(s.machine("dcm_not-a-uuid-but-as-long-as-one-would-be_secret"), "unknown_machine")
			rejected(s.machine(""), "unauthorized")

			// A failing database says nothing about the credential.
			s.App.Store.Close()
			pc.must(500, "POST", "/api/v1/client/heartbeat", map[string]any{})
		})
	}
}
