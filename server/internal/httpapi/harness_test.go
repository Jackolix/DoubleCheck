package httpapi_test

import (
	"bytes"
	"context"
	"database/sql"
	"encoding/json"
	"fmt"
	"io"
	"log/slog"
	"net/http"
	"net/http/cookiejar"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/app"
	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/httpapi"
	"github.com/Jackolix/DoubleCheck/server/internal/otp"
	"github.com/Jackolix/DoubleCheck/server/internal/secrets"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
	"github.com/Jackolix/DoubleCheck/server/internal/web"
	"golang.org/x/crypto/bcrypt"
)

// databases returns the database URLs to run the API tests against: SQLite
// always, PostgreSQL when DOUBLECHECK_TEST_POSTGRES_URL points at a server
// (a fresh database is created per test).
func databases(t *testing.T) map[string]func(t *testing.T) string {
	dbs := map[string]func(t *testing.T) string{
		"sqlite": func(t *testing.T) string {
			return "sqlite://" + filepath.ToSlash(filepath.Join(t.TempDir(), "test.db"))
		},
	}
	if pg := os.Getenv("DOUBLECHECK_TEST_POSTGRES_URL"); pg != "" {
		dbs["postgres"] = func(t *testing.T) string { return freshPostgres(t, pg) }
	}
	return dbs
}

var dbCounter struct {
	sync.Mutex
	n int
}

func freshPostgres(t *testing.T, adminURL string) string {
	t.Helper()
	dbCounter.Lock()
	dbCounter.n++
	name := fmt.Sprintf("dc_test_%d_%d", time.Now().UnixNano(), dbCounter.n)
	dbCounter.Unlock()
	db, err := sql.Open("pgx", adminURL)
	if err != nil {
		t.Fatal(err)
	}
	defer db.Close()
	if _, err := db.Exec("CREATE DATABASE " + name); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() {
		db, err := sql.Open("pgx", adminURL)
		if err == nil {
			_, _ = db.Exec("DROP DATABASE IF EXISTS " + name + " WITH (FORCE)")
			db.Close()
		}
	})
	u := adminURL[:strings.LastIndex(adminURL, "/")+1] + name
	if i := strings.Index(adminURL, "?"); i >= 0 {
		u += adminURL[i:]
	}
	return u
}

// clock is a controllable time source.
type clock struct {
	mu sync.Mutex
	t  time.Time
}

func (c *clock) Now() time.Time {
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.t
}

func (c *clock) Advance(d time.Duration) {
	c.mu.Lock()
	c.t = c.t.Add(d)
	c.mu.Unlock()
}

type testServer struct {
	t      *testing.T
	URL    string
	App    *app.App
	Clock  *clock
	Setup  string // setup token
	server *httptest.Server
}

func newServer(t *testing.T, dbURL string, mode config.Mode) *testServer {
	t.Helper()
	ctx := context.Background()
	dir := t.TempDir()
	cfg := &config.Config{Mode: mode, DataDir: dir, DatabaseURL: dbURL, Listen: ":0", Issuer: "DoubleCheck",
		LogLevel: "error", AuditRetentionDays: 365, BaseDomain: "dc.test"}
	st, err := store.Open(ctx, dbURL)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { st.Close() })
	if err := st.Migrate(ctx); err != nil {
		t.Fatal(err)
	}
	keys, _ := secrets.NewKeyring(secrets.GenerateKey())
	log := slog.New(slog.NewTextHandler(io.Discard, nil))
	if os.Getenv("DOUBLECHECK_TEST_LOG") != "" {
		log = slog.New(slog.NewTextHandler(os.Stderr, &slog.HandlerOptions{Level: slog.LevelDebug}))
	}
	a := app.New(st, keys, cfg, log)
	clk := &clock{t: time.Date(2026, 9, 25, 12, 0, 0, 0, time.UTC)}
	a.Now = clk.Now
	a.PasswordCost = bcrypt.MinCost
	token, err := a.Bootstrap(ctx)
	if err != nil {
		t.Fatal(err)
	}
	h, err := httpapi.New(a, web.Handler())
	if err != nil {
		t.Fatal(err)
	}
	srv := httptest.NewServer(h)
	t.Cleanup(srv.Close)
	return &testServer{t: t, URL: srv.URL, App: a, Clock: clk, Setup: token, server: srv}
}

// client is an HTTP client with a cookie jar (browser) or machine token.
type client struct {
	t      *testing.T
	s      *testServer
	http   *http.Client
	bearer string
	host   string
	noCSRF bool
	header map[string]string // extra request headers
}

func (s *testServer) browser() *client {
	jar, _ := cookiejar.New(nil)
	return &client{t: s.t, s: s, http: &http.Client{Jar: jar}}
}

func (s *testServer) machine(token string) *client {
	return &client{t: s.t, s: s, http: &http.Client{}, bearer: token}
}

type response struct {
	Status int
	Body   []byte
	Header http.Header
}

func (r response) json(t *testing.T, v any) {
	t.Helper()
	if err := json.Unmarshal(r.Body, v); err != nil {
		t.Fatalf("decode %s: %v", r.Body, err)
	}
}

func (r response) m(t *testing.T) map[string]any {
	t.Helper()
	var v map[string]any
	r.json(t, &v)
	return v
}

func (c *client) do(method, path string, body any) response {
	c.t.Helper()
	var rd io.Reader
	if body != nil {
		b, _ := json.Marshal(body)
		rd = bytes.NewReader(b)
	}
	req, _ := http.NewRequest(method, c.s.URL+path, rd)
	if body != nil {
		req.Header.Set("Content-Type", "application/json")
	}
	if !c.noCSRF {
		req.Header.Set("X-Requested-With", "doublecheck")
	}
	if c.bearer != "" {
		req.Header.Set("Authorization", "Bearer "+c.bearer)
	}
	if c.host != "" {
		req.Host = c.host
	}
	for k, v := range c.header {
		req.Header.Set(k, v)
	}
	resp, err := c.http.Do(req)
	if err != nil {
		c.t.Fatal(err)
	}
	defer resp.Body.Close()
	b, _ := io.ReadAll(resp.Body)
	return response{Status: resp.StatusCode, Body: b, Header: resp.Header}
}

// must performs a request and fails the test unless the status matches.
func (c *client) must(status int, method, path string, body any) response {
	c.t.Helper()
	r := c.do(method, path, body)
	if r.Status != status {
		c.t.Fatalf("%s %s: status %d, want %d: %s", method, path, r.Status, status, r.Body)
	}
	return r
}

func totpNow(t *testing.T, secret string, now time.Time) string {
	t.Helper()
	key, err := otp.DecodeSecret(secret)
	if err != nil {
		t.Fatal(err)
	}
	return otp.TOTP(key, now)
}

const testPassword = "correct horse battery staple"

// setupSingle completes setup and returns a signed-in owner.
func setupSingle(t *testing.T, s *testServer) *client {
	t.Helper()
	owner := s.browser()
	owner.must(201, "POST", "/api/v1/setup", map[string]any{"setup_token": s.Setup, "email": "owner@example.com",
		"name": "Owner", "password": testPassword, "organization_name": "Example Corp"})
	return owner
}

// registerMachine creates an enrollment token and registers a machine with it.
func registerMachine(t *testing.T, s *testServer, admin *client, hostname string) *client {
	t.Helper()
	tok := admin.must(201, "POST", "/api/v1/enrollment-tokens", map[string]any{"name": "rollout " + hostname}).m(t)
	reg := s.machine("").must(200, "POST", "/api/v1/client/register", map[string]any{
		"enrollment_token": tok["secret"], "machine_guid": "guid-" + hostname, "hostname": hostname,
		"tpm_available": true}).m(t)
	if reg["success"] != true {
		t.Fatalf("register: %v", reg)
	}
	return s.machine(reg["client_secret"].(string))
}

// enrollTOTP enrolls an authenticator app for user at machine and returns its secret.
func enrollTOTP(t *testing.T, s *testServer, m *client, user, domain string) string {
	t.Helper()
	e := m.must(200, "POST", "/api/v1/client/enroll/otp", map[string]any{"username": user, "domain": domain,
		"device_name": "Phone", "method_type": "totp"}).m(t)
	if e["success"] != true {
		t.Fatalf("enroll: %v", e)
	}
	secret := e["secret"].(string)
	v := m.must(200, "POST", "/api/v1/client/enroll/verify", map[string]any{"username": user, "domain": domain,
		"method_id": e["method_id"], "otp_code": totpNow(t, secret, s.Clock.Now())}).m(t)
	if v["success"] != true {
		t.Fatalf("enroll verify: %v", v)
	}
	s.Clock.Advance(30 * time.Second) // the enrollment code's time step is used up
	return secret
}

// tenantID returns the ID of the only tenant of a single-mode server.
func (s *testServer) tenantID(t *testing.T) string {
	t.Helper()
	tenant, err := s.App.Store.GetTenantByKind(context.Background(), store.TenantDefault)
	if err != nil {
		t.Fatal(err)
	}
	return tenant.ID
}
