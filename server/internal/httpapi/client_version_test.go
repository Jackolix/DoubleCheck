package httpapi_test

import (
	"context"
	"testing"

	"github.com/Jackolix/DoubleCheck/server/internal/app"
	"github.com/Jackolix/DoubleCheck/server/internal/config"
)

// The console shows which machines have a client older than the server, from
// the version the client reports at every sign-in screen.
func TestOutdatedClients(t *testing.T) {
	old := app.Version
	app.Version = "2.6.0"
	defer func() { app.Version = old }()

	for name, db := range databases(t) {
		t.Run(name, func(t *testing.T) {
			s := newServer(t, db(t), config.ModeSingle)
			owner := setupSingle(t, s)
			report := func(pc *client, version string) {
				t.Helper()
				v := pc.must(200, "POST", "/api/v1/client/heartbeat", map[string]any{"credential_provider_version": version}).m(t)
				if v["success"] != true || v["server_config"] == nil {
					t.Fatalf("heartbeat: %v", v)
				}
			}
			pc1, pc2 := registerMachine(t, s, owner, "PC-1"), registerMachine(t, s, owner, "PC-2")
			registerMachine(t, s, owner, "PC-3") // reports no version
			report(pc1, "1.1.0")
			report(pc2, "2.6.0")

			outdated := func(query string) []string {
				t.Helper()
				page := owner.must(200, "GET", "/api/v1/machines?"+query, nil).m(t)
				names := []string{}
				for _, i := range page["items"].([]any) {
					m := i.(map[string]any)
					if m["outdated"] == true {
						names = append(names, m["hostname"].(string))
					}
				}
				if query != "" && page["total"] != float64(len(names)) {
					t.Fatalf("total %v, outdated machines %v", page["total"], names)
				}
				return names
			}
			expect := func(want ...string) {
				t.Helper()
				for _, query := range []string{"", "outdated=true"} {
					got := outdated(query)
					if len(got) != len(want) || (len(want) == 1 && got[0] != want[0]) {
						t.Fatalf("outdated with %q: %v, want %v", query, got, want)
					}
				}
				if n := owner.must(200, "GET", "/api/v1/stats", nil).m(t)["machines_outdated"]; n != float64(len(want)) {
					t.Fatalf("machines_outdated: %v, want %d", n, len(want))
				}
			}
			expect("PC-1")
			if got := outdated("outdated=true&q=pc-2"); len(got) != 0 {
				t.Fatalf("search among the outdated: %v", got)
			}

			report(pc1, "2.6.0") // updated
			expect()

			// What a machine reports must not undo a block that is made at the same time.
			ctx := context.Background()
			session, err := s.App.AuthenticateMachine(ctx, pc1.bearer)
			if err != nil {
				t.Fatal(err)
			}
			path := "/api/v1/machines/" + session.Machine.ID
			owner.must(200, "PATCH", path, map[string]any{"enabled": false, "notes": "stolen"})
			if _, err := s.App.Heartbeat(ctx, session, app.HeartbeatInput{ClientVersion: "2.6.0"}); err != nil {
				t.Fatal(err)
			}
			if m := owner.must(200, "GET", path, nil).m(t); m["enabled"] != false || m["notes"] != "stolen" {
				t.Fatalf("machine after a late report: enabled %v, notes %v", m["enabled"], m["notes"])
			}
		})
	}
}
