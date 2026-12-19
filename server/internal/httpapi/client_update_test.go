package httpapi_test

import (
	"bytes"
	"encoding/base64"
	"testing"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/app"
	"github.com/Jackolix/DoubleCheck/server/internal/clientmsi"
	"github.com/Jackolix/DoubleCheck/server/internal/config"
)

// Machines update their client from the server: by themselves when the switch
// is on, otherwise when an administrator asks for it.
func TestClientUpdates(t *testing.T) {
	old := app.Version
	app.Version = "2.7.1"
	defer func() { app.Version = old }()

	for name, db := range databases(t) {
		t.Run(name, func(t *testing.T) {
			s := newServer(t, db(t), config.ModeSingle)
			owner := setupSingle(t, s)
			pc1, pc2 := registerMachine(t, s, owner, "PC-1"), registerMachine(t, s, owner, "PC-2")
			const path = "/api/v1/client/update"

			// check asks like the updater does, and reports whether there is an update.
			check := func(pc *client, body map[string]any) bool {
				t.Helper()
				s.Clock.Advance(time.Minute)
				v := pc.must(200, "POST", path, body).m(t)
				if v["check_minutes"] != float64(15) {
					t.Fatalf("check_minutes: %v", v)
				}
				if v["manifest"] == nil {
					return false
				}
				manifest, _ := base64.StdEncoding.DecodeString(v["manifest"].(string))
				signature, _ := base64.StdEncoding.DecodeString(v["signature"].(string))
				if !bytes.Equal(manifest, s.App.ClientMSI.Manifest) || string(signature) != "signature" {
					t.Fatalf("offer: %v", v)
				}
				return true
			}
			has := func(version string) map[string]any { return map[string]any{"client_version": version} }
			machine := func(hostname string) map[string]any {
				t.Helper()
				return owner.must(200, "GET", "/api/v1/machines?q="+hostname, nil).m(t)["items"].([]any)[0].(map[string]any)
			}
			state := func(hostname, want string) {
				t.Helper()
				if got := machine(hostname)["update_state"]; got != want {
					t.Fatalf("%s: update_state %v, want %s", hostname, got, want)
				}
			}
			automatic := func(on bool) {
				t.Helper()
				v := owner.must(200, "GET", "/api/v1/settings", nil).m(t)
				v["auto_update_clients"] = on
				owner.must(200, "PUT", "/api/v1/settings", v)
			}
			events := func(typ string) int {
				t.Helper()
				return int(owner.must(200, "GET", "/api/v1/audit-events?type="+typ, nil).m(t)["total"].(float64))
			}
			request := func(body map[string]any) float64 {
				t.Helper()
				return owner.must(200, "POST", "/api/v1/client-updates", body).m(t)["machines"].(float64)
			}

			// A server without the MSI: nothing to offer.
			pc1.must(200, "POST", "/api/v1/client/heartbeat", map[string]any{"credential_provider_version": "2.7.0"})
			state("PC-1", "manual")
			owner.must(409, "POST", "/api/v1/client-updates", map[string]any{})
			pc1.must(404, "GET", path+"/msi", nil)
			msi := []byte("an MSI")
			s.App.ClientMSI = &clientmsi.Package{Version: "2.7.1", MSI: msi, Manifest: clientmsi.Manifest("2.7.1", msi), Signature: []byte("signature")}

			// PC-1's client has no updater yet: it has not asked.
			state("PC-1", "manual")
			owner.must(409, "POST", "/api/v1/client-updates", map[string]any{"machine_id": machine("PC-1")["id"]})
			if n := request(map[string]any{}); n != 0 {
				t.Fatalf("requested for %v machines without an updater", n)
			}

			// On by default; off: only when asked for.
			if !check(pc1, has("2.7.0")) {
				t.Fatal("no update with the default settings")
			}
			state("PC-1", "waiting")
			automatic(false)
			if check(pc1, has("2.7.0")) || check(pc2, has("2.7.0")) {
				t.Fatal("offered an update with the switch off")
			}
			state("PC-1", "available")
			if n := request(map[string]any{"machine_id": machine("PC-1")["id"]}); n != 1 {
				t.Fatalf("requested for %v machines, want 1", n)
			}
			state("PC-1", "waiting")
			state("PC-2", "available")
			if !check(pc1, has("2.7.0")) || check(pc2, has("2.7.0")) {
				t.Fatal("want an update for PC-1 only")
			}
			r := pc1.must(200, "GET", path+"/msi", nil)
			if !bytes.Equal(r.Body, msi) {
				t.Fatalf("MSI: %q", r.Body)
			}
			s.machine("").must(401, "GET", path+"/msi", nil)

			// Updated: the request is done, also for the next version.
			if check(pc1, has("2.7.1")) {
				t.Fatal("offered the version the machine has")
			}
			state("PC-1", "none")
			if n := events("machine.client_updated"); n != 1 {
				t.Fatalf("%d client_updated events, want 1", n)
			}
			if check(pc1, has("2.7.0")) {
				t.Fatal("an old request came back")
			}
			check(pc1, has("2.7.1"))

			// The switch is on. A failure is shown, and tried again after a day.
			automatic(true)
			state("PC-2", "waiting")
			if !check(pc2, has("2.7.0")) {
				t.Fatal("no update with the switch on")
			}
			failed := map[string]any{"client_version": "2.7.0", "failed_version": "2.7.1", "error": "msiexec returned 1603"}
			if check(pc2, failed) || check(pc2, has("2.7.0")) {
				t.Fatal("offered the update again right after it failed")
			}
			state("PC-2", "failed")
			if m := machine("PC-2"); m["update_error"] != "msiexec returned 1603" || m["update_failed_at"] == nil {
				t.Fatalf("failure: %v", m)
			}
			if n := events("machine.update_failed"); n != 1 {
				t.Fatalf("%d update_failed events, want 1", n)
			}
			s.Clock.Advance(24 * time.Hour)
			owner = s.browser()
			owner.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "owner@example.com", "password": testPassword})
			if !check(pc2, has("2.7.0")) {
				t.Fatal("no second attempt after a day")
			}

			// "Update now" does not wait for that day.
			check(pc2, failed)
			if n := request(map[string]any{}); n != 1 {
				t.Fatalf("requested for %v machines, want 1", n)
			}
			if !check(pc2, has("2.7.0")) {
				t.Fatal("no update after Update now")
			}
			check(pc2, map[string]any{"client_version": "2.7.0", "failed_version": "unknown", "error": "no valid signature"})
			if check(pc2, has("2.7.0")) {
				t.Fatal("offered an update again that the client could not read")
			}
			check(pc2, has("2.7.1"))
			state("PC-2", "none")
			owner.must(409, "POST", "/api/v1/client-updates", map[string]any{"machine_id": machine("PC-2")["id"]})
		})
	}
}
