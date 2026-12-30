package httpapi_test

import (
	"context"
	"testing"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/directory"
)

// ldapGroups is an Active Directory that records what it is asked.
type ldapGroups struct {
	fakeDirectory
	calls    int
	password string
}

func (l *ldapGroups) SearchLDAPGroups(_ context.Context, cfg directory.LDAPConfig, q string) ([]directory.Group, error) {
	l.calls, l.password = l.calls+1, cfg.BindPassword
	return []directory.Group{{ID: "CN=" + q + ",DC=corp", DisplayName: q}}, nil
}

// Groups can be searched before the settings are saved, but the saved bind
// password only goes to the server it was saved for.
func TestSearchLDAPGroups(t *testing.T) {
	const path = "/api/v1/directory/ldap/groups"
	ldap := func(url string) map[string]any {
		return map[string]any{"url": url, "bind_dn": "CN=svc,DC=corp", "base_dn": "DC=corp", "user_filter": "", "domain": "",
			"insecure_skip_verify": false}
	}
	s := newServer(t, "sqlite://"+t.TempDir()+"/s.db", config.ModeSingle)
	owner := setupSingle(t, s)
	dir := &ldapGroups{}
	s.App.SetDirectoryConnector(dir)

	owner.must(400, "POST", path, map[string]any{"query": "Staff", "ldap": ldap("ldaps://dc1:636")}) // no password yet
	var found []map[string]any
	owner.must(200, "POST", path, map[string]any{"query": "Staff", "ldap": ldap("ldaps://dc1:636"), "secret": "typed"}).json(t, &found)
	if len(found) != 1 || found[0]["id"] != "CN=Staff,DC=corp" || dir.password != "typed" {
		t.Fatalf("search with a typed password: %v, sent %q", found, dir.password)
	}

	owner.must(200, "PUT", "/api/v1/directory", map[string]any{"provider": "ldap", "enabled": false, "interval_minutes": 60,
		"disable_missing": false, "secret": "saved", "ldap": ldap("ldaps://dc1:636")})
	owner.must(200, "POST", path, map[string]any{"query": "Staff", "ldap": ldap("ldaps://dc1:636")})
	if dir.password != "saved" {
		t.Fatalf("search with the saved password sent %q", dir.password)
	}
	calls := dir.calls
	owner.must(400, "POST", path, map[string]any{"query": "Staff", "ldap": ldap("ldaps://attacker:636")})
	if dir.calls != calls {
		t.Fatal("the saved password went to another server")
	}
}

// The cloud service must not connect to addresses that a tenant names.
func TestSearchLDAPGroupsNotInCloud(t *testing.T) {
	s := newServer(t, "sqlite://"+t.TempDir()+"/s.db", config.ModeMulti)
	dir := &ldapGroups{}
	s.App.SetDirectoryConnector(dir)
	platform := s.browser()
	platform.must(201, "POST", "/api/v1/setup", map[string]any{"setup_token": s.Setup, "email": "ops@example.com",
		"name": "Ops", "password": testPassword})
	platform.must(201, "POST", "/api/v1/platform/tenants", map[string]any{"slug": "acme", "name": "Acme",
		"owner_email": "o@acme.com", "owner_name": "O", "owner_password": testPassword})
	owner := s.browser()
	owner.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "o@acme.com", "password": testPassword})
	owner.must(400, "POST", "/api/v1/directory/ldap/groups", map[string]any{"query": "x", "secret": "p", "ldap": map[string]any{
		"url": "ldaps://10.0.0.1:636", "bind_dn": "CN=svc,DC=corp", "base_dn": "DC=corp", "user_filter": "", "domain": "",
		"insecure_skip_verify": false}})
	if dir.calls != 0 {
		t.Fatal("the cloud service searched an LDAP server")
	}
}
