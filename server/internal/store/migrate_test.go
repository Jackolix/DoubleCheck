package store

import (
	"context"
	"database/sql"
	"errors"
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"github.com/google/uuid"
	"github.com/pressly/goose/v3"
)

// testDatabases returns fresh database URLs: SQLite always, PostgreSQL when
// DOUBLECHECK_TEST_POSTGRES_URL points at a server.
func testDatabases(t *testing.T) map[string]func(t *testing.T) string {
	dbs := map[string]func(t *testing.T) string{
		"sqlite": func(t *testing.T) string {
			return "sqlite://" + filepath.ToSlash(filepath.Join(t.TempDir(), "test.db"))
		},
	}
	if pg := os.Getenv("DOUBLECHECK_TEST_POSTGRES_URL"); pg != "" {
		dbs["postgres"] = func(t *testing.T) string {
			admin, err := sql.Open("pgx", pg)
			if err != nil {
				t.Fatal(err)
			}
			defer admin.Close()
			name := fmt.Sprintf("dc_store_%d", time.Now().UnixNano())
			if _, err := admin.Exec("CREATE DATABASE " + name); err != nil {
				t.Fatal(err)
			}
			t.Cleanup(func() {
				if db, err := sql.Open("pgx", pg); err == nil {
					_, _ = db.Exec("DROP DATABASE IF EXISTS " + name + " WITH (FORCE)")
					db.Close()
				}
			})
			u := pg[:strings.LastIndex(pg, "/")+1] + name
			if i := strings.Index(pg, "?"); i >= 0 {
				u += pg[i:]
			}
			return u
		}
	}
	return dbs
}

// migrateTo applies the migrations up to and including version.
func migrateTo(t *testing.T, s *Store, version int64) {
	t.Helper()
	sub, err := fs.Sub(migrationsFS, "migrations/"+string(s.dialect))
	if err != nil {
		t.Fatal(err)
	}
	d := goose.DialectPostgres
	if s.dialect == SQLite {
		d = goose.DialectSQLite3
	}
	p, err := goose.NewProvider(d, s.db.DB, sub)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := p.UpTo(context.Background(), version); err != nil {
		t.Fatal(err)
	}
}

// TestAccountIdentityMigration upgrades a database that has users, methods
// and offline grants, and checks that nothing is lost (the SQLite version
// rebuilds the users table) and that local accounts are keyed per machine.
func TestAccountIdentityMigration(t *testing.T) {
	for name, dbURL := range testDatabases(t) {
		t.Run(name, func(t *testing.T) {
			ctx := context.Background()
			s, err := Open(ctx, dbURL(t))
			if err != nil {
				t.Fatal(err)
			}
			defer s.Close()
			migrateTo(t, s, 1)

			now := Now()
			tenant, alice, machine, method := uuid.NewString(), uuid.NewString(), uuid.NewString(), uuid.NewString()
			for _, q := range []struct {
				sql  string
				args []any
			}{
				{`INSERT INTO tenants (id, slug, name, kind, data_key, created_at, updated_at) VALUES (?, 'default', 'Default', 'default', 'k', ?, ?)`,
					[]any{tenant, now, now}},
				{`INSERT INTO users (id, tenant_id, username, domain, username_norm, domain_norm, source, created_at, updated_at)
					VALUES (?, ?, 'alice', 'CORP', 'alice', 'corp', 'manual', ?, ?)`, []any{alice, tenant, now, now}},
				{`INSERT INTO machines (id, tenant_id, machine_guid, hostname, secret_hash, registered_via, created_at, updated_at)
					VALUES (?, ?, 'guid', 'PC01', 'h', 'token', ?, ?)`, []any{machine, tenant, now, now}},
				{`INSERT INTO mfa_methods (id, tenant_id, user_id, type, name, status, secret, created_at, updated_at)
					VALUES (?, ?, ?, 'totp', 'Phone', 'active', 's', ?, ?)`, []any{method, tenant, alice, now, now}},
				{`INSERT INTO offline_grants (id, tenant_id, user_id, machine_id, method_id, granted_at) VALUES (?, ?, ?, ?, ?, ?)`,
					[]any{uuid.NewString(), tenant, alice, machine, method, now}},
			} {
				if _, err := s.exec(ctx, q.sql, q.args...); err != nil {
					t.Fatalf("%s: %v", q.sql, err)
				}
			}

			if err := s.Migrate(ctx); err != nil {
				t.Fatal(err)
			}

			var methods, grants int
			if err := s.get(ctx, &methods, `SELECT COUNT(*) FROM mfa_methods`); err != nil || methods != 1 {
				t.Fatalf("methods after migration: %d, %v", methods, err)
			}
			if err := s.get(ctx, &grants, `SELECT COUNT(*) FROM offline_grants`); err != nil || grants != 1 {
				t.Fatalf("offline grants after migration: %d, %v", grants, err)
			}
			byName := func(username, domain string) []User {
				t.Helper()
				us, err := s.FindUsersByName(ctx, tenant, username, domain)
				if err != nil {
					t.Fatal(err)
				}
				return us
			}
			if us := byName("ALICE", "corp"); len(us) != 1 || us[0].ID != alice || us[0].AccountType != AccountDomain ||
				us[0].MachineID != nil || us[0].SID != "" || us[0].EntraSID != "" {
				t.Fatalf("existing user after migration: %+v", us)
			}

			// A local account named like the domain account, and two local
			// accounts with the same name on different machines, are separate users.
			other := uuid.NewString()
			if _, err := s.exec(ctx, `INSERT INTO machines (id, tenant_id, machine_guid, hostname, secret_hash, registered_via, created_at, updated_at)
				VALUES (?, ?, 'guid2', 'PC02', 'h', 'token', ?, ?)`, other, tenant, now, now); err != nil {
				t.Fatal(err)
			}
			local := func(machineID, username, sid string) *User {
				return &User{ID: uuid.NewString(), TenantID: tenant, Username: username, Domain: "CORP", AccountType: AccountLocal,
					MachineID: &machineID, SID: sid, Source: SourceWorkstation, Enabled: true, CreatedAt: now, UpdatedAt: now}
			}
			sid1, sid2 := "S-1-5-21-1-2-3-1001", "S-1-5-21-4-5-6-1001"
			for _, u := range []*User{local(machine, "alice", sid1), local(other, "alice", sid2)} {
				if err := s.CreateUser(ctx, u); err != nil {
					t.Fatalf("create local user on %s: %v", *u.MachineID, err)
				}
			}
			if err := s.CreateUser(ctx, local(machine, "renamed", sid1)); !errors.Is(err, ErrConflict) {
				t.Fatalf("same SID on the same machine: got %v, want ErrConflict", err)
			}
			if us := byName("alice", "CORP"); len(us) != 1 || us[0].ID != alice {
				t.Fatalf("FindUsersByName must not return local accounts: %+v", us)
			}
			if _, err := s.FindUserBySID(ctx, tenant, sid1); !errors.Is(err, ErrNotFound) {
				t.Fatalf("FindUserBySID must not return local accounts: %v", err)
			}
			if u, err := s.FindLocalUser(ctx, tenant, other, sid2); err != nil || *u.MachineID != other {
				t.Fatalf("FindLocalUser: %+v, %v", u, err)
			}
			dup := &User{ID: uuid.NewString(), TenantID: tenant, Username: "Alice", Domain: "corp", Source: SourceManual,
				Enabled: true, CreatedAt: now, UpdatedAt: now}
			if err := s.CreateUser(ctx, dup); !errors.Is(err, ErrConflict) {
				t.Fatalf("duplicate domain account: got %v, want ErrConflict", err)
			}

			// Linking SIDs: once alice has one, a new account that reuses the
			// name (another SID) is a separate user; SIDs stay unique.
			const adSID, entraSID = "S-1-5-21-7-8-9-1104", "S-1-12-1-1-2-3-4"
			if ok, err := s.BindSID(ctx, tenant, alice, adSID, now); err != nil || !ok {
				t.Fatalf("bind SID: %v, %v", ok, err)
			}
			if ok, err := s.BindSID(ctx, tenant, alice, "S-1-5-21-7-8-9-9999", now); err != nil || ok {
				t.Fatalf("second Windows SID bound: %v, %v", ok, err)
			}
			if ok, err := s.BindSID(ctx, tenant, alice, entraSID, now); err != nil || !ok {
				t.Fatalf("bind Entra SID: %v, %v", ok, err)
			}
			for _, sid := range []string{adSID, entraSID} {
				if u, err := s.FindUserBySID(ctx, tenant, sid); err != nil || u.ID != alice {
					t.Fatalf("FindUserBySID(%s): %+v, %v", sid, u, err)
				}
			}
			dup.SID, dup.CreatedAt = "S-1-5-21-7-8-9-2208", now.Add(time.Second)
			if err := s.CreateUser(ctx, dup); err != nil {
				t.Fatalf("new account reusing a linked name: %v", err)
			}
			if us := byName("alice", "corp"); len(us) != 2 || us[0].ID != alice {
				t.Fatalf("users named alice: %+v", us)
			}
			again := *dup
			again.ID, again.Username = uuid.NewString(), "someone-else"
			if err := s.CreateUser(ctx, &again); !errors.Is(err, ErrConflict) {
				t.Fatalf("duplicate SID: got %v, want ErrConflict", err)
			}

			// Foreign keys are enforced again: removing a machine removes its local accounts.
			if err := s.DeleteMachine(ctx, tenant, other); err != nil {
				t.Fatal(err)
			}
			if n, err := s.CountLocalUsers(ctx, tenant, other); err != nil || n != 0 {
				t.Fatalf("local accounts after removing their machine: %d, %v", n, err)
			}
			if n, err := s.CountLocalUsers(ctx, tenant, machine); err != nil || n != 1 {
				t.Fatalf("local accounts of the other machine: %d, %v", n, err)
			}
		})
	}
}
