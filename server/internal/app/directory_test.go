package app

import (
	"context"
	"io"
	"log/slog"
	"path/filepath"
	"testing"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/directory"
	"github.com/Jackolix/DoubleCheck/server/internal/secrets"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

// TestDirectorySyncBySID checks how directory sync matches existing users:
// by SID first, then by name, never adopting a user of another account.
func TestDirectorySyncBySID(t *testing.T) {
	ctx := context.Background()
	st, err := store.Open(ctx, "sqlite://"+filepath.ToSlash(filepath.Join(t.TempDir(), "test.db")))
	if err != nil {
		t.Fatal(err)
	}
	defer st.Close()
	if err := st.Migrate(ctx); err != nil {
		t.Fatal(err)
	}
	keys, _ := secrets.NewKeyring(secrets.GenerateKey())
	a := New(st, keys, &config.Config{Mode: config.ModeSingle, DataDir: t.TempDir()}, slog.New(slog.NewTextHandler(io.Discard, nil)))
	if _, err := a.Bootstrap(ctx); err != nil {
		t.Fatal(err)
	}
	tenant, err := st.GetTenantByKind(ctx, store.TenantDefault)
	if err != nil {
		t.Fatal(err)
	}

	now := time.Now().UTC()
	existing := func(username, domain, sid, entraSID string) string {
		t.Helper()
		u := &store.User{ID: newID(), TenantID: tenant.ID, Username: username, Domain: domain, SID: sid, EntraSID: entraSID,
			Source: store.SourceWorkstation, Enabled: true, CreatedAt: now, UpdatedAt: now}
		if err := st.CreateUser(ctx, u); err != nil {
			t.Fatal(err)
		}
		return u.ID
	}
	sync := func(du directory.User) (string, bool) {
		t.Helper()
		du.Enabled = true
		id, created, _, err := a.applyDirectoryUser(ctx, tenant.ID, store.SourceLDAP, du)
		if err != nil {
			t.Fatalf("sync %s\\%s: %v", du.Domain, du.Username, err)
		}
		return id, created
	}

	// Signed in before under the same SID: adopted, even though AD renamed it.
	ann := existing("ann", "CORP", "S-1-5-21-1-2-3-1001", "")
	if id, created := sync(directory.User{ExternalID: "g-ann", Username: "ann.smith", Domain: "CORP", SID: "S-1-5-21-1-2-3-1001"}); id != ann || created {
		t.Fatalf("user with the same SID not adopted: %s, created %v", id, created)
	}

	// Same name, other SID: another account (the name was reused), so a new user.
	bob := existing("bob", "CORP", "S-1-5-21-1-2-3-1002", "")
	if id, created := sync(directory.User{ExternalID: "g-bob", Username: "bob", Domain: "CORP", SID: "S-1-5-21-1-2-3-2002"}); id == bob || !created {
		t.Fatalf("user of another account adopted: %s, created %v", id, created)
	}

	// Same name, no SID yet (added by hand or signed in before SIDs): adopted and linked.
	carol := existing("carol", "CORP", "", "")
	if id, _ := sync(directory.User{ExternalID: "g-carol", Username: "carol", Domain: "CORP", SID: "S-1-5-21-1-2-3-1003"}); id != carol {
		t.Fatalf("unlinked user not adopted: %s", id)
	}
	if u, err := st.FindUserBySID(ctx, tenant.ID, "S-1-5-21-1-2-3-1003"); err != nil || u.ID != carol || u.Source != store.SourceLDAP {
		t.Fatalf("SID not linked by sync: %+v, %v", u, err)
	}

	// A hybrid user who signed in on an Entra-joined device (cloud SID, UPN
	// name) is the same user as the directory's CORP\dave.
	dave := existing("dave", "contoso.com", "", "S-1-12-1-5-6-7-8")
	if id, _ := sync(directory.User{ExternalID: "g-dave", Username: "dave", Domain: "CORP", SID: "S-1-5-21-1-2-3-1004",
		EntraSID: "S-1-12-1-5-6-7-8"}); id != dave {
		t.Fatalf("hybrid user not matched by the Entra SID: %s", id)
	}
	for _, sid := range []string{"S-1-5-21-1-2-3-1004", "S-1-12-1-5-6-7-8"} {
		if u, err := st.FindUserBySID(ctx, tenant.ID, sid); err != nil || u.ID != dave || u.Key() != `CORP\dave` {
			t.Fatalf("hybrid user by %s: %+v, %v", sid, u, err)
		}
	}
}
