package app

import (
	"context"
	"io"
	"log/slog"
	"path/filepath"
	"testing"

	"golang.org/x/crypto/bcrypt"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/secrets"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

// TestCLIResetFindsAccounts checks that admin reset needs no tenant in multi
// mode, where every account is on the platform: a platform administrator who
// forgot their password is reset with only their email.
func TestCLIResetFindsAccounts(t *testing.T) {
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
	a := New(st, keys, &config.Config{Mode: config.ModeMulti, DataDir: t.TempDir()}, slog.New(slog.NewTextHandler(io.Discard, nil)))
	if _, err := a.Bootstrap(ctx); err != nil {
		t.Fatal(err)
	}
	platform, err := a.ResolveTenant(ctx, "", true)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := a.CLICreateAdmin(ctx, platform, "ops@example.com", "Ops", "", "a long first password"); err != nil {
		t.Fatal(err)
	}
	if _, err := a.ResolveTenant(ctx, "", false); err == nil {
		t.Fatal("creating still needs --tenant or --platform in multi mode")
	}
	tn, err := a.ResolveAccountTenant(ctx, "", false)
	if err != nil || tn.Kind != store.TenantPlatform {
		t.Fatalf("tenant for reset: %v, %v", tn, err)
	}
	if err := a.CLIResetAdmin(ctx, tn, "ops@example.com", "a long new password", true); err != nil {
		t.Fatal(err)
	}
	admin, err := st.GetAdminByEmail(ctx, platform.ID, store.NormalizeName("ops@example.com"))
	if err != nil {
		t.Fatal(err)
	}
	if bcrypt.CompareHashAndPassword([]byte(admin.PasswordHash), []byte("a long new password")) != nil {
		t.Error("the new password does not work")
	}
}
