package secrets

import (
	"path/filepath"
	"testing"
)

func TestTenantCipherRoundTripAndBinding(t *testing.T) {
	k, err := NewKeyring(GenerateKey())
	if err != nil {
		t.Fatal(err)
	}
	wrapA, _ := k.NewTenantKey("tenant-a")
	wrapB, _ := k.NewTenantKey("tenant-b")
	a, err := k.Tenant("tenant-a", wrapA)
	if err != nil {
		t.Fatal(err)
	}
	b, _ := k.Tenant("tenant-b", wrapB)

	ct, err := a.EncryptString("method.secret", "row-1", "JBSWY3DPEHPK3PXP")
	if err != nil {
		t.Fatal(err)
	}
	pt, err := a.DecryptString("method.secret", "row-1", ct)
	if err != nil || pt != "JBSWY3DPEHPK3PXP" {
		t.Fatalf("round trip: %q %v", pt, err)
	}

	for name, fn := range map[string]func() error{
		"other row":     func() error { _, err := a.DecryptString("method.secret", "row-2", ct); return err },
		"other column":  func() error { _, err := a.DecryptString("admin.mfa", "row-1", ct); return err },
		"other tenant":  func() error { _, err := b.DecryptString("method.secret", "row-1", ct); return err },
		"tampered":      func() error { _, err := a.DecryptString("method.secret", "row-1", ct[:len(ct)-2]+"AA"); return err },
		"wrong version": func() error { _, err := a.DecryptString("method.secret", "row-1", "v0:"+ct[3:]); return err },
	} {
		if fn() == nil {
			t.Errorf("%s: decrypt succeeded, want error", name)
		}
	}
}

func TestTenantKeyNeedsSameMasterKey(t *testing.T) {
	k1, _ := NewKeyring(GenerateKey())
	k2, _ := NewKeyring(GenerateKey())
	wrapped, _ := k1.NewTenantKey("t")
	if _, err := k2.Tenant("t", wrapped); err == nil {
		t.Fatal("unwrapped a tenant key with the wrong master key")
	}
	if _, err := k1.Tenant("other", wrapped); err == nil {
		t.Fatal("unwrapped a tenant key under a different tenant ID")
	}
}

func TestLoadOrCreateKeyFile(t *testing.T) {
	path := filepath.Join(t.TempDir(), "sub", "master.key")
	k1, created, err := LoadOrCreateKeyFile(path)
	if err != nil || !created || len(k1) != 32 {
		t.Fatalf("create: %v created=%v len=%d", err, created, len(k1))
	}
	k2, created, err := LoadOrCreateKeyFile(path)
	if err != nil || created || string(k1) != string(k2) {
		t.Fatalf("reload: %v created=%v same=%v", err, created, string(k1) == string(k2))
	}
}
