package httpapi_test

import (
	"context"
	"testing"

	"golang.org/x/crypto/bcrypt"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/otp"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

func TestTenantAccess(t *testing.T) {
	for name, db := range databases(t) {
		t.Run(name, func(t *testing.T) { tenantAccess(t, newServer(t, db(t), config.ModeMulti)) })
	}
}

func tenantOf(t *testing.T, me map[string]any) map[string]any {
	t.Helper()
	if inner, ok := me["me"].(map[string]any); ok {
		me = inner
	}
	return me["tenant"].(map[string]any)
}

// tenantAccess: accounts sign in at one place and open the tenants they were
// given, with a role per tenant; platform admins open every tenant.
func tenantAccess(t *testing.T, s *testServer) {
	platform := s.browser()
	platform.must(201, "POST", "/api/v1/setup", map[string]any{"setup_token": s.Setup,
		"email": "ops@example.com", "name": "Ops", "password": testPassword})

	// A tenant needs no owner and no short name.
	acme := platform.must(201, "POST", "/api/v1/platform/tenants", map[string]any{"name": "Acme Inc"}).m(t)
	if acme["slug"] != "acme-inc" {
		t.Fatalf("slug from name: %v", acme)
	}
	again := platform.must(201, "POST", "/api/v1/platform/tenants", map[string]any{"name": "Acme Inc"}).m(t)
	if again["slug"] != "acme-inc-2" {
		t.Fatalf("second slug from the same name: %v", again)
	}
	globex := platform.must(201, "POST", "/api/v1/platform/tenants", map[string]any{"name": "Globex", "slug": "globex"}).m(t)
	acmeID, globexID := acme["id"].(string), globex["id"].(string)

	// The short name (the subdomain) can change; it stays unique and valid.
	second := "/api/v1/platform/tenants/" + again["id"].(string)
	platform.must(409, "PATCH", second, map[string]any{"slug": "acme-inc"})
	platform.must(400, "PATCH", second, map[string]any{"slug": "api"})
	platform.must(400, "PATCH", second, map[string]any{"slug": "Not a host"})
	if moved := platform.must(200, "PATCH", second, map[string]any{"slug": " Acme-Two "}).m(t); moved["slug"] != "acme-two" {
		t.Fatalf("new short name: %v", moved)
	}

	// Platform admins open any tenant and act as its owner there.
	me := platform.must(200, "GET", "/api/v1/auth/me", nil).m(t)
	if len(me["tenants"].([]any)) != 3 || tenantOf(t, me)["kind"] != "platform" {
		t.Fatalf("platform me: %v", me)
	}
	platform.must(403, "GET", "/api/v1/users", nil)
	if me := platform.must(200, "PUT", "/api/v1/auth/tenant", map[string]any{"tenant_id": acmeID}).m(t); me["role"] != "owner" {
		t.Fatalf("platform admin in a tenant: %v", me)
	}
	platform.must(201, "POST", "/api/v1/users", map[string]any{"username": "jdoe", "domain": "ACME"})
	platform.must(200, "GET", "/api/v1/platform/tenants", nil) // platform pages still work
	platform.must(200, "PUT", "/api/v1/auth/tenant", map[string]any{"tenant_id": nil})

	// An account with two tenants and a role in each chooses one.
	dana := platform.must(201, "POST", "/api/v1/platform/admins", map[string]any{"email": "dana@msp.example",
		"name": "Dana", "password": testPassword, "tenants": []map[string]any{
			{"tenant_id": acmeID, "role": "admin"}, {"tenant_id": globexID, "role": "viewer"}}}).m(t)
	if dana["role"] != "member" || len(dana["tenants"].([]any)) != 2 {
		t.Fatalf("new account: %v", dana)
	}
	d := s.browser()
	if m := d.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "dana@msp.example", "password": testPassword}).m(t); tenantOf(t, m)["kind"] != "platform" {
		t.Fatalf("a tenant opened for an account with two: %v", m)
	}
	d.must(403, "GET", "/api/v1/users", nil)
	d.must(403, "GET", "/api/v1/platform/tenants", nil)
	d.must(200, "PUT", "/api/v1/auth/tenant", map[string]any{"tenant_id": acmeID})
	if n := d.must(200, "GET", "/api/v1/users", nil).m(t)["total"]; n != float64(1) {
		t.Fatalf("acme users: %v", n)
	}
	d.must(403, "POST", "/api/v1/admins", map[string]any{"email": "x@x.example", "name": "X", "role": "viewer", "password": testPassword})
	d.must(200, "PUT", "/api/v1/auth/tenant", map[string]any{"tenant_id": globexID})
	d.must(403, "POST", "/api/v1/users", map[string]any{"username": "x", "domain": "GLOBEX"}) // viewer there
	// The login can also name the tenant to open.
	if m := s.browser().must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "dana@msp.example",
		"password": testPassword, "tenant": "globex"}).m(t); tenantOf(t, m)["slug"] != "globex" {
		t.Fatalf("named tenant: %v", m)
	}

	// An owner of Acme adds a new administrator and gives an existing
	// account access; only the former's account is theirs to change.
	platform.must(200, "PATCH", "/api/v1/platform/admins/"+dana["id"].(string), map[string]any{"tenants": []map[string]any{
		{"tenant_id": acmeID, "role": "owner"}, {"tenant_id": globexID, "role": "viewer"}}})
	d.must(200, "PUT", "/api/v1/auth/tenant", map[string]any{"tenant_id": acmeID})
	if m := d.must(200, "GET", "/api/v1/auth/me", nil).m(t); m["role"] != "owner" {
		t.Fatalf("role after change: %v", m)
	}
	eve := d.must(201, "POST", "/api/v1/admins", map[string]any{"email": "eve@acme.example", "name": "Eve",
		"role": "viewer", "password": testPassword}).m(t)
	d.must(409, "POST", "/api/v1/admins", map[string]any{"email": "eve@acme.example", "name": "Eve",
		"role": "viewer", "password": testPassword})
	d.must(409, "POST", "/api/v1/admins", map[string]any{"email": "ops@example.com", "name": "Ops",
		"role": "viewer", "password": testPassword}) // platform admins have access already
	eveC := s.browser()
	eveC.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "eve@acme.example", "password": testPassword})
	d.must(200, "PATCH", "/api/v1/admins/"+eve["id"].(string), map[string]any{"password": "another long password"})
	eveC.must(401, "GET", "/api/v1/auth/me", nil) // a new password signs out everywhere

	frank := platform.must(201, "POST", "/api/v1/platform/admins", map[string]any{"email": "frank@globex.example",
		"name": "Frank", "password": testPassword, "tenants": []map[string]any{{"tenant_id": globexID, "role": "owner"}}}).m(t)
	// Emails are not verified, so an owner can't claim an existing account
	// for their tenant; a platform administrator can give it access.
	d.must(409, "POST", "/api/v1/admins", map[string]any{"email": "frank@globex.example", "name": "ignored",
		"role": "admin", "password": "ignored password"})
	platform.must(200, "PUT", "/api/v1/auth/tenant", map[string]any{"tenant_id": acmeID})
	if added := platform.must(201, "POST", "/api/v1/admins", map[string]any{"email": "frank@globex.example", "name": "ignored",
		"role": "admin", "password": "ignored password"}).m(t); added["name"] != "Frank" || added["shared"] != true {
		t.Fatalf("existing account added: %v", added)
	}
	platform.must(200, "PUT", "/api/v1/auth/tenant", map[string]any{"tenant_id": nil})
	// A new tenant's owner: an existing account only without a password.
	platform.must(409, "POST", "/api/v1/platform/tenants", map[string]any{"name": "Initech",
		"owner_email": "frank@globex.example", "owner_name": "Frank", "owner_password": "chosen by someone else"})
	platform.must(400, "POST", "/api/v1/platform/tenants", map[string]any{"name": "Initech", "owner_email": "nobody@initech.example"})
	platform.must(201, "POST", "/api/v1/platform/tenants", map[string]any{"name": "Initech", "owner_email": "frank@globex.example"})
	frankID := frank["id"].(string)
	d.must(403, "PATCH", "/api/v1/admins/"+frankID, map[string]any{"password": "taken over now"})
	d.must(403, "PATCH", "/api/v1/admins/"+frankID, map[string]any{"disabled": true})
	d.must(200, "PATCH", "/api/v1/admins/"+frankID, map[string]any{"role": "viewer"})
	// Removing access keeps an account with other tenants and deletes one without.
	d.must(204, "DELETE", "/api/v1/admins/"+frankID, nil)
	s.browser().must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "frank@globex.example", "password": testPassword})
	d.must(204, "DELETE", "/api/v1/admins/"+eve["id"].(string), nil)
	s.browser().must(401, "POST", "/api/v1/auth/login", map[string]any{"email": "eve@acme.example", "password": "another long password"})

	// The tenant list shows accounts with access, not platform admins.
	list := d.must(200, "GET", "/api/v1/admins", nil).json
	var admins []map[string]any
	list(t, &admins)
	if len(admins) != 1 || admins[0]["email"] != "dana@msp.example" || admins[0]["role"] != "owner" {
		t.Fatalf("acme admins: %v", admins)
	}
	// The last owner stays.
	d.must(400, "PATCH", "/api/v1/admins/"+dana["id"].(string), map[string]any{"role": "admin"})

	// Taking access away closes the open tenant.
	platform.must(200, "PATCH", "/api/v1/platform/admins/"+dana["id"].(string), map[string]any{"tenants": []map[string]any{}})
	d.must(403, "GET", "/api/v1/users", nil)
	if m := d.must(200, "GET", "/api/v1/auth/me", nil).m(t); len(m["tenants"].([]any)) != 0 || tenantOf(t, m)["kind"] != "platform" {
		t.Fatalf("after access was taken: %v", m)
	}

	// Platform admins: nobody demotes themself, and the first is the main one.
	ops := platform.must(200, "GET", "/api/v1/auth/me", nil).m(t)["admin"].(map[string]any)["id"].(string)
	platform.must(403, "PATCH", "/api/v1/platform/admins/"+ops, map[string]any{"platform_admin": false})
	platform.must(200, "PATCH", "/api/v1/platform/admins/"+dana["id"].(string), map[string]any{"platform_admin": true})
	if m := d.must(200, "GET", "/api/v1/auth/me", nil).m(t); len(m["tenants"].([]any)) != 4 {
		t.Fatalf("new platform admin's tenants: %v", m)
	}
}

func TestTenantAdminsMoveToPlatform(t *testing.T) {
	for name, db := range databases(t) {
		t.Run(name, func(t *testing.T) { tenantAdminsMoveToPlatform(t, newServer(t, db(t), config.ModeMulti)) })
	}
}

// tenantAdminsMoveToPlatform: administrators that earlier versions kept in
// customer tenants become platform accounts with access to their tenant,
// keeping their password and authenticator.
func tenantAdminsMoveToPlatform(t *testing.T, s *testServer) {
	ctx := context.Background()
	platform := s.browser()
	platform.must(201, "POST", "/api/v1/setup", map[string]any{"setup_token": s.Setup,
		"email": "ops@example.com", "name": "Ops", "password": testPassword})
	var tenants []*store.Tenant
	for _, slug := range []string{"acme", "globex"} {
		ts := platform.must(201, "POST", "/api/v1/platform/tenants", map[string]any{"name": slug, "slug": slug}).m(t)
		tn, err := s.App.Store.GetTenant(ctx, ts["id"].(string))
		if err != nil {
			t.Fatal(err)
		}
		tenants = append(tenants, tn)
	}
	hash, _ := bcrypt.GenerateFromPassword([]byte(testPassword), bcrypt.MinCost)
	secret := otp.GenerateSecret(20)
	now := s.Clock.Now()
	legacy := func(tn *store.Tenant, id, email, role string, withMFA bool) {
		a := &store.Admin{ID: id, TenantID: tn.ID, Email: email, EmailNorm: store.NormalizeName(email), Name: email,
			Role: role, PasswordHash: string(hash), CreatedAt: now, UpdatedAt: now}
		if withMFA {
			c, err := s.App.Keys.Tenant(tn.ID, tn.DataKey)
			if err != nil {
				t.Fatal(err)
			}
			enc, err := c.EncryptString("admin.mfa", id, secret)
			if err != nil {
				t.Fatal(err)
			}
			a.MFASecret, a.MFAEnabled = &enc, true
		}
		if err := s.App.Store.CreateAdmin(ctx, a); err != nil {
			t.Fatal(err)
		}
	}
	legacy(tenants[0], "01a29975-0000-7000-8000-000000000001", "it@acme.example", "owner", true)
	legacy(tenants[0], "01a29975-0000-7000-8000-000000000002", "consultant@msp.example", "viewer", false)
	legacy(tenants[1], "01a29975-0000-7000-8000-000000000003", "consultant@msp.example", "admin", false)
	legacy(tenants[1], "01a29975-0000-7000-8000-000000000004", "ops@example.com", "owner", false)

	if _, err := s.App.Bootstrap(ctx); err != nil {
		t.Fatal(err)
	}
	if _, err := s.App.Bootstrap(ctx); err != nil { // nothing left to move
		t.Fatal(err)
	}

	it := s.browser()
	if m := it.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "it@acme.example", "password": testPassword}).m(t); m["status"] != "mfa_required" {
		t.Fatalf("authenticator lost: %v", m)
	}
	if m := it.must(200, "POST", "/api/v1/auth/login/mfa", map[string]any{"code": totpNow(t, secret, s.Clock.Now())}).m(t); tenantOf(t, m)["slug"] != "acme" || m["role"] != "owner" {
		t.Fatalf("moved owner: %v", m)
	}
	var accounts []map[string]any
	platform.must(200, "GET", "/api/v1/platform/admins", nil).json(t, &accounts)
	byEmail := map[string]map[string]any{}
	for _, a := range accounts {
		byEmail[a["email"].(string)] = a
	}
	if len(accounts) != 3 {
		t.Fatalf("accounts: %v", accounts)
	}
	// Emails were never verified: the same email in two tenants is not
	// merged into one account; only one of them moves.
	if c := byEmail["consultant@msp.example"]; c == nil || len(c["tenants"].([]any)) != 1 {
		t.Fatalf("account with a duplicate email: %v", c)
	}
	if o := byEmail["ops@example.com"]; o["role"] != "platform_admin" {
		t.Fatalf("platform admin: %v", o)
	}
}
