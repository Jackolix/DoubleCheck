package httpapi_test

import (
	"strconv"
	"testing"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
)

// The server tells every caller its time, and learns how far a machine's
// clock is off from the time the client sends along.
func TestClocks(t *testing.T) {
	for name, db := range databases(t) {
		t.Run(name, func(t *testing.T) {
			s := newServer(t, db(t), config.ModeSingle)
			owner := setupSingle(t, s)
			pc := registerMachine(t, s, owner, "PC-1")

			serverTime := func(r response) int64 {
				t.Helper()
				v, err := strconv.ParseInt(r.Header.Get("X-Server-Time"), 10, 64)
				if err != nil {
					t.Fatalf("X-Server-Time %q: %v", r.Header.Get("X-Server-Time"), err)
				}
				return v
			}
			if got := serverTime(s.browser().must(200, "GET", "/api/v1/meta", nil)); got != s.Clock.Now().Unix() {
				t.Fatalf("X-Server-Time for the console: %d, want %d", got, s.Clock.Now().Unix())
			}

			machine := func() map[string]any {
				t.Helper()
				items := owner.must(200, "GET", "/api/v1/machines", nil).m(t)["items"].([]any)
				return items[0].(map[string]any)
			}
			status := func(pcClock time.Time) response {
				t.Helper()
				pc.header = map[string]string{"X-Client-Time": strconv.FormatInt(pcClock.Unix(), 10)}
				return pc.must(200, "POST", "/api/v1/client/users/status", map[string]any{"username": "alice", "domain": "corp"})
			}

			// A client that does not send its time: nothing is known about its clock.
			if got := serverTime(pc.must(200, "POST", "/api/v1/client/users/status", map[string]any{"username": "alice", "domain": "corp"})); got != s.Clock.Now().Unix() {
				t.Fatalf("X-Server-Time for the client: %d, want %d", got, s.Clock.Now().Unix())
			}
			if skew, ok := machine()["clock_skew_seconds"]; ok && skew != nil {
				t.Fatalf("clock skew without a reported time: %v", skew)
			}

			// 95 seconds behind, then a second of jitter, then 4 minutes ahead.
			status(s.Clock.Now().Add(-95 * time.Second))
			if skew := machine()["clock_skew_seconds"]; skew != float64(-95) {
				t.Fatalf("clock skew of a machine that is behind: %v", skew)
			}
			status(s.Clock.Now().Add(-94 * time.Second))
			if skew := machine()["clock_skew_seconds"]; skew != float64(-95) {
				t.Fatalf("clock skew after jitter: %v", skew)
			}
			status(s.Clock.Now().Add(4 * time.Minute))
			if skew := machine()["clock_skew_seconds"]; skew != float64(240) {
				t.Fatalf("clock skew of a machine that is ahead: %v", skew)
			}

			// A machine that is off still enrolls and signs in with a YubiKey: the
			// client asks the key for the code at the server's time.
			acc := map[string]any{"username": "alice", "domain": "corp"}
			e := pc.must(200, "POST", "/api/v1/client/enroll/otp", map[string]any{"username": "alice", "domain": "corp",
				"device_name": "YubiKey", "method_type": "yubikey_totp", "touch_policy": "NEVER"})
			enroll := e.m(t)
			acc["method_id"] = enroll["method_id"]
			acc["otp_code"] = totpNow(t, enroll["secret"].(string), time.Unix(serverTime(e), 0))
			if v := pc.must(200, "POST", "/api/v1/client/enroll/verify", acc).m(t); v["success"] != true {
				t.Fatalf("enroll verify with a code at the server's time: %v", v)
			}
		})
	}
}
