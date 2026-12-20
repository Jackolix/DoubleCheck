package httpapi_test

import (
	"context"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/app"
	"github.com/Jackolix/DoubleCheck/server/internal/config"
)

// releases stands in for GitHub.
type releases struct {
	t        *testing.T
	url      string
	status   int
	body     string
	requests int
}

func newReleases(t *testing.T) *releases {
	r := &releases{t: t, status: 200}
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, req *http.Request) {
		r.requests++
		// Nothing about the installation: not even its version.
		if ua := req.Header.Get("User-Agent"); ua != "DoubleCheck" {
			t.Errorf("User-Agent %q", ua)
		}
		for name := range req.Header {
			switch name {
			case "User-Agent", "Accept", "Accept-Encoding":
			default:
				t.Errorf("unexpected header %s", name)
			}
		}
		if body, _ := io.ReadAll(req.Body); req.Method != "GET" || req.URL.RawQuery != "" || len(body) > 0 {
			t.Errorf("request: %s %s %q", req.Method, req.URL, body)
		}
		w.WriteHeader(r.status)
		_, _ = io.WriteString(w, r.body)
	}))
	t.Cleanup(srv.Close)
	r.url = srv.URL
	return r
}

func (r *releases) tag(tag string) {
	r.status, r.body = 200, `{"tag_name":"`+tag+`","draft":false,"prerelease":false}`
}

func setVersion(t *testing.T, v string) {
	old := app.Version
	app.Version = v
	t.Cleanup(func() { app.Version = old })
}

func TestServerUpdate(t *testing.T) {
	for name, db := range databases(t) {
		t.Run(name, func(t *testing.T) {
			setVersion(t, "2.9.0")
			ctx := context.Background()
			s := newServer(t, db(t), config.ModeSingle)
			gh := newReleases(t)
			s.App.ReleaseURL = gh.url

			// No connection before the setup is done.
			gh.tag("v2.10.0")
			s.App.CheckServerReleaseIfDue(ctx)
			if gh.requests != 0 {
				t.Fatal("asked before the setup was done")
			}
			owner := setupSingle(t, s)

			// available returns the version the console offers, "" for none.
			available := func() string {
				t.Helper()
				v := owner.must(200, "GET", "/api/v1/server-update", nil).m(t)
				if v["version"] != app.Version {
					t.Fatalf("version: %v", v)
				}
				if v["available"] == nil {
					return ""
				}
				a := v["available"].(map[string]any)
				if a["release_notes_url"] != "https://github.com/Jackolix/DoubleCheck/releases/tag/v"+a["version"].(string) {
					t.Fatalf("release notes: %v", a)
				}
				return a["version"].(string)
			}
			// nextDay lets a day pass, runs the check and compares the result.
			nextDay := func(what, want string, requests int) {
				t.Helper()
				s.Clock.Advance(24 * time.Hour)
				owner = s.browser()
				owner.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "owner@example.com", "password": testPassword})
				before := gh.requests
				s.App.CheckServerReleaseIfDue(ctx)
				if n := gh.requests - before; n != requests {
					t.Fatalf("%s: %d requests, want %d", what, n, requests)
				}
				if got := available(); got != want {
					t.Fatalf("%s: available %q, want %q", what, got, want)
				}
			}
			setCheck := func(on any) map[string]any {
				t.Helper()
				v := owner.must(200, "GET", "/api/v1/settings", nil).m(t)
				if on == nil {
					delete(v, "check_server_updates")
				} else {
					v["check_server_updates"] = on
				}
				return owner.must(200, "PUT", "/api/v1/settings", v).m(t)
			}

			// On by default: asks once a day, and compares numbers, not text.
			if got := available(); got != "" {
				t.Fatalf("available before the first check: %q", got)
			}
			s.App.CheckServerReleaseIfDue(ctx)
			if got := available(); got != "2.10.0" || gh.requests != 1 {
				t.Fatalf("newer version: %q after %d requests", got, gh.requests)
			}
			s.Clock.Advance(23 * time.Hour)
			s.App.CheckServerReleaseIfDue(ctx)
			if gh.requests != 1 {
				t.Fatal("asked twice in a day")
			}

			// Only for signed-in administrators, and not in the public /meta.
			s.browser().must(401, "GET", "/api/v1/server-update", nil)
			if r := s.browser().must(200, "GET", "/api/v1/meta", nil); strings.Contains(string(r.Body), "2.10.0") {
				t.Fatalf("meta: %s", r.Body)
			}

			// No answer that can be used: keep what is known, show no error, try again a day later.
			for what, set := range map[string]func(){
				"rate limited":   func() { gh.status, gh.body = 403, `{"message":"rate limit"}` },
				"not JSON":       func() { gh.status, gh.body = 200, "<html>proxy sign-in</html>" },
				"no tag":         func() { gh.status, gh.body = 200, "{}" },
				"draft":          func() { gh.body = `{"tag_name":"v3.0.0","draft":true}` },
				"pre-release":    func() { gh.body = `{"tag_name":"v3.0.0","prerelease":true}` },
				"candidate":      func() { gh.tag("v3.0.0-rc.1") },
				"other tag":      func() { gh.tag("nightly") },
				"markup in tag":  func() { gh.tag("v3.0.0/../<b>") },
				"answer too big": func() { gh.body = `{"body":"` + strings.Repeat("x", 2<<20) + `","tag_name":"v3.0.0"}` },
			} {
				gh.status = 200
				set()
				nextDay(what, "2.10.0", 1)
			}
			s.App.ReleaseURL = "http://127.0.0.1:1" // nothing listens there
			nextDay("no internet", "2.10.0", 0)
			s.App.ReleaseURL = gh.url
			gh.tag("v2.11.0")
			s.App.CheckServerReleaseIfDue(ctx)
			if got := available(); got != "2.10.0" {
				t.Fatalf("a failed check was repeated right away: %q", got)
			}
			nextDay("back online", "2.11.0", 1)

			// The server was updated: the notice goes without another check.
			app.Version = "2.11.0"
			if got := available(); got != "" {
				t.Fatalf("offered the version it runs: %q", got)
			}
			nextDay("same version", "", 1)
			gh.tag("v2.9.9")
			nextDay("older version", "", 1)

			// Development builds do not ask.
			gh.tag("v3.0.0")
			app.Version = "develop"
			nextDay("development build", "", 0)
			app.Version = "2.11.0"

			// Switched off: no connection, and nothing is shown.
			nextDay("newer again", "3.0.0", 1)
			if v := setCheck(false); v["check_server_updates"] != false {
				t.Fatalf("settings: %v", v)
			}
			nextDay("switched off", "", 0)
			if v := setCheck(nil); v["check_server_updates"] != false {
				t.Fatal("settings without the switch turned it on")
			}
			setCheck(true)
			nextDay("switched on", "3.0.0", 1)
		})
	}
}

// A server that never had an answer shows nothing, and no error.
func TestServerUpdateOffline(t *testing.T) {
	for name, db := range databases(t) {
		t.Run(name, func(t *testing.T) {
			setVersion(t, "2.9.0")
			s := newServer(t, db(t), config.ModeSingle)
			owner := setupSingle(t, s)
			s.App.ReleaseURL = "http://127.0.0.1:1"
			s.App.CheckServerReleaseIfDue(context.Background())
			v := owner.must(200, "GET", "/api/v1/server-update", nil).m(t)
			if v["check_enabled"] != true || v["available"] != nil {
				t.Fatalf("server update: %v", v)
			}
		})
	}
}

// In multi mode only platform administrators update the server: they see the
// notice and have the switch.
func TestServerUpdateMulti(t *testing.T) {
	for name, db := range databases(t) {
		if name == "sqlite" && len(databases(t)) > 1 {
			continue // multi mode runs on PostgreSQL
		}
		t.Run(name, func(t *testing.T) {
			setVersion(t, "2.9.0")
			ctx := context.Background()
			s := newServer(t, db(t), config.ModeMulti)
			gh := newReleases(t)
			gh.tag("v2.10.0")
			s.App.ReleaseURL = gh.url
			platform := s.browser()
			platform.must(201, "POST", "/api/v1/setup", map[string]any{"setup_token": s.Setup,
				"email": "ops@example.com", "name": "Ops", "password": testPassword})
			platform.must(201, "POST", "/api/v1/platform/tenants", map[string]any{"slug": "acme", "name": "Acme",
				"owner_email": "owner@acme.example", "owner_name": "Owner", "owner_password": testPassword})
			tenant := s.browser()
			tenant.host = "acme.dc.test"
			tenant.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "owner@acme.example", "password": testPassword})

			s.App.CheckServerReleaseIfDue(ctx)
			v := platform.must(200, "GET", "/api/v1/server-update", nil).m(t)
			if v["available"] == nil || v["available"].(map[string]any)["version"] != "2.10.0" {
				t.Fatalf("platform: %v", v)
			}

			// A tenant neither sees it nor can turn it off.
			tenant.must(403, "GET", "/api/v1/server-update", nil)
			tenant.must(403, "PUT", "/api/v1/platform/server-update", map[string]any{"check_enabled": false})
			settings := tenant.must(200, "GET", "/api/v1/settings", nil).m(t)
			if _, ok := settings["check_server_updates"]; ok {
				t.Fatal("a tenant's settings have the switch")
			}
			settings["check_server_updates"] = false
			tenant.must(200, "PUT", "/api/v1/settings", settings)
			if v := platform.must(200, "GET", "/api/v1/server-update", nil).m(t); v["check_enabled"] != true {
				t.Fatalf("a tenant turned the check off: %v", v)
			}

			v = platform.must(200, "PUT", "/api/v1/platform/server-update", map[string]any{"check_enabled": false}).m(t)
			if v["check_enabled"] != false || v["available"] != nil {
				t.Fatalf("switched off: %v", v)
			}
			s.Clock.Advance(25 * time.Hour)
			s.App.CheckServerReleaseIfDue(ctx)
			if gh.requests != 1 {
				t.Fatalf("%d requests, want 1", gh.requests)
			}
		})
	}
}
