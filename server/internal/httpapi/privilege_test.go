package httpapi_test

import (
	"testing"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
)

// Privilege escalation: no administrator gets more than they were given, by
// any request, and a change of role or access applies to sessions at once.

func TestNoEscalationSingle(t *testing.T) {
	for name, db := range databases(t) {
		t.Run(name, func(t *testing.T) { noEscalationSingle(t, newServer(t, db(t), config.ModeSingle)) })
	}
}

func noEscalationSingle(t *testing.T, s *testServer) {
	owner := setupSingle(t, s)
	s.machine("") // machines below
	add := func(email, role string) (string, *client) {
		t.Helper()
		id := owner.must(201, "POST", "/api/v1/admins", map[string]any{"email": email, "name": email,
			"role": role, "password": testPassword}).m(t)["id"].(string)
		c := s.browser()
		c.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": email, "password": testPassword})
		return id, c
	}
	adminID, admin := add("admin@example.com", "admin")
	viewerID, viewer := add("viewer@example.com", "viewer")
	ownerID := owner.must(200, "GET", "/api/v1/auth/me", nil).m(t)["admin"].(map[string]any)["id"].(string)

	// Only owners manage administrators: nobody else adds one, changes a
	// role (their own included), resets a password or removes one.
	for _, c := range []*client{admin, viewer} {
		c.must(403, "POST", "/api/v1/admins", map[string]any{"email": "x@example.com", "name": "X", "role": "owner", "password": testPassword})
		for _, id := range []string{adminID, viewerID, ownerID} {
			c.must(403, "PATCH", "/api/v1/admins/"+id, map[string]any{"role": "owner"})
			c.must(403, "PATCH", "/api/v1/admins/"+id, map[string]any{"password": "taken over now please"})
			c.must(403, "PATCH", "/api/v1/admins/"+id, map[string]any{"disabled": true})
			c.must(403, "DELETE", "/api/v1/admins/"+id, nil)
		}
	}
	// Viewers change nothing at all.
	viewer.must(403, "POST", "/api/v1/enrollment-tokens", map[string]any{"name": "x"})
	viewer.must(403, "POST", "/api/v1/users", map[string]any{"username": "x", "domain": "EXAMPLE"})
	// No role beyond owner exists in a tenant, and no field moves an account.
	owner.must(400, "PATCH", "/api/v1/admins/"+adminID, map[string]any{"role": "platform_admin"})
	owner.must(400, "POST", "/api/v1/admins", map[string]any{"email": "p@example.com", "name": "P", "role": "platform_admin", "password": testPassword})
	// Fields the API doesn't know are ignored: the account stays here.
	owner.must(200, "PATCH", "/api/v1/admins/"+adminID, map[string]any{"tenant_id": "01a29975-0000-7000-8000-000000000009", "kind": "platform"})
	if me := admin.must(200, "GET", "/api/v1/auth/me", nil).m(t); me["role"] != "admin" || tenantOf(t, me)["kind"] != "default" {
		t.Fatalf("unknown fields changed the account: %v", me)
	}
	// No platform endpoints in single mode, and setup can't run twice.
	owner.must(403, "GET", "/api/v1/platform/tenants", nil)
	owner.must(403, "POST", "/api/v1/platform/admins", map[string]any{"email": "p@example.com", "name": "P", "password": testPassword})
	if r := s.browser().do("POST", "/api/v1/setup", map[string]any{"setup_token": s.Setup, "email": "evil@example.com",
		"name": "Evil", "password": testPassword, "organization_name": "Evil"}); r.Status < 400 {
		t.Fatalf("setup ran twice: %d %s", r.Status, r.Body)
	}

	// A lower role applies to the open session at once.
	owner.must(200, "PATCH", "/api/v1/admins/"+adminID, map[string]any{"role": "viewer"})
	admin.must(403, "POST", "/api/v1/enrollment-tokens", map[string]any{"name": "x"})
	owner.must(200, "PATCH", "/api/v1/admins/"+viewerID, map[string]any{"disabled": true})
	viewer.must(401, "GET", "/api/v1/auth/me", nil)

	// Machines and administrators don't use each other's credentials.
	m := registerMachine(t, s, owner, "pc1")
	m.must(401, "GET", "/api/v1/admins", nil)
	m.must(401, "GET", "/api/v1/auth/me", nil)
	owner.must(401, "POST", "/api/v1/client/heartbeat", map[string]any{})
}

func TestNoEscalationMulti(t *testing.T) {
	for name, db := range databases(t) {
		t.Run(name, func(t *testing.T) { noEscalationMulti(t, newServer(t, db(t), config.ModeMulti)) })
	}
}

func noEscalationMulti(t *testing.T, s *testServer) {
	main := s.browser()
	main.must(201, "POST", "/api/v1/setup", map[string]any{"setup_token": s.Setup,
		"email": "main@example.com", "name": "Main", "password": testPassword})
	mainID := main.must(200, "GET", "/api/v1/auth/me", nil).m(t)["admin"].(map[string]any)["id"].(string)
	acme := main.must(201, "POST", "/api/v1/platform/tenants", map[string]any{"name": "Acme"}).m(t)["id"].(string)
	globex := main.must(201, "POST", "/api/v1/platform/tenants", map[string]any{"name": "Globex"}).m(t)["id"].(string)

	account := func(email string, platform bool, grants ...map[string]any) (string, *client) {
		t.Helper()
		if grants == nil {
			grants = []map[string]any{}
		}
		id := main.must(201, "POST", "/api/v1/platform/admins", map[string]any{"email": email, "name": email,
			"password": testPassword, "platform_admin": platform, "tenants": grants}).m(t)["id"].(string)
		c := s.browser()
		c.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": email, "password": testPassword})
		return id, c
	}
	grant := func(tenant, role string) map[string]any { return map[string]any{"tenant_id": tenant, "role": role} }
	ownerID, owner := account("owner@acme.example", false, grant(acme, "owner"))
	adminID, admin := account("admin@acme.example", false, grant(acme, "admin"))
	viewerID, viewer := account("viewer@acme.example", false, grant(acme, "viewer"))
	globexOwnerID, _ := account("owner@globex.example", false, grant(globex, "owner"))
	opsID, ops := account("ops@example.com", true)

	// Members: no platform endpoint, whatever their role in a tenant.
	for _, c := range []*client{owner, admin, viewer} {
		c.must(403, "GET", "/api/v1/platform/tenants", nil)
		c.must(403, "GET", "/api/v1/platform/admins", nil)
		c.must(403, "POST", "/api/v1/platform/tenants", map[string]any{"name": "Mine"})
		c.must(403, "PATCH", "/api/v1/platform/tenants/"+globex, map[string]any{"slug": "stolen"})
		c.must(403, "POST", "/api/v1/platform/admins", map[string]any{"email": "x@x.example", "name": "X", "password": testPassword, "platform_admin": true})
		for _, id := range []string{ownerID, adminID, viewerID, mainID} {
			c.must(403, "PATCH", "/api/v1/platform/admins/"+id, map[string]any{"platform_admin": true})
			c.must(403, "PATCH", "/api/v1/platform/admins/"+id, map[string]any{"tenants": []map[string]any{grant(globex, "owner")}})
		}
		c.must(403, "PUT", "/api/v1/platform/server-update", map[string]any{"check_enabled": false})
		// Another tenant can't be opened, by id, at sign-in or by its address.
		c.must(404, "PUT", "/api/v1/auth/tenant", map[string]any{"tenant_id": globex})
	}
	for _, how := range []map[string]any{{"tenant": "globex"}, {}} {
		c := s.browser()
		if how["tenant"] == nil {
			c.host = "globex.dc.test"
		}
		body := map[string]any{"email": "owner@acme.example", "password": testPassword}
		for k, v := range how {
			body[k] = v
		}
		if me := c.must(200, "POST", "/api/v1/auth/login", body).m(t); tenantOf(t, me)["id"] == globex {
			t.Fatalf("opened a tenant without access: %v", me)
		}
	}

	// In their tenant: admins and viewers manage no administrators; nobody
	// raises a role above owner or moves an account; an owner reaches only
	// accounts of their own tenant, and not platform administrators.
	for _, c := range []*client{admin, viewer} {
		c.must(403, "POST", "/api/v1/admins", map[string]any{"email": "x@acme.example", "name": "X", "role": "owner", "password": testPassword})
		for _, id := range []string{ownerID, adminID, viewerID} {
			c.must(403, "PATCH", "/api/v1/admins/"+id, map[string]any{"role": "owner"})
			c.must(403, "PATCH", "/api/v1/admins/"+id, map[string]any{"password": "taken over now please"})
			c.must(403, "DELETE", "/api/v1/admins/"+id, nil)
		}
	}
	owner.must(400, "PATCH", "/api/v1/admins/"+adminID, map[string]any{"role": "platform_admin"})
	owner.must(400, "POST", "/api/v1/admins", map[string]any{"email": "p@acme.example", "name": "P", "role": "platform_admin", "password": testPassword})
	for _, id := range []string{globexOwnerID, opsID, mainID} {
		owner.must(404, "PATCH", "/api/v1/admins/"+id, map[string]any{"password": "taken over now please"})
		owner.must(404, "PATCH", "/api/v1/admins/"+id, map[string]any{"role": "viewer"})
		owner.must(404, "DELETE", "/api/v1/admins/"+id, nil)
	}
	// Existing accounts are claimed by email by nobody but a platform admin.
	for _, email := range []string{"owner@globex.example", "ops@example.com", "main@example.com"} {
		owner.must(409, "POST", "/api/v1/admins", map[string]any{"email": email, "name": "X", "role": "viewer", "password": testPassword})
	}

	// Lower roles and removed access apply to open sessions at once.
	main.must(200, "PATCH", "/api/v1/platform/admins/"+adminID, map[string]any{"tenants": []map[string]any{grant(acme, "viewer")}})
	admin.must(403, "POST", "/api/v1/enrollment-tokens", map[string]any{"name": "x"})
	main.must(200, "PATCH", "/api/v1/platform/admins/"+viewerID, map[string]any{"tenants": []map[string]any{}})
	viewer.must(403, "GET", "/api/v1/users", nil)
	viewer.must(404, "PUT", "/api/v1/auth/tenant", map[string]any{"tenant_id": acme})
	main.must(200, "PATCH", "/api/v1/platform/tenants/"+acme, map[string]any{"enabled": false})
	owner.must(403, "GET", "/api/v1/users", nil)
	main.must(200, "PATCH", "/api/v1/platform/tenants/"+acme, map[string]any{"enabled": true})

	// Platform administrators: nobody changes their own role, and the main
	// one (the first) can't be demoted, disabled, removed or taken over.
	ops.must(400, "PATCH", "/api/v1/platform/admins/"+opsID, map[string]any{"platform_admin": false})
	main.must(403, "PATCH", "/api/v1/platform/admins/"+mainID, map[string]any{"platform_admin": false})
	ops.must(403, "PATCH", "/api/v1/platform/admins/"+mainID, map[string]any{"platform_admin": false})
	ops.must(403, "PATCH", "/api/v1/platform/admins/"+mainID, map[string]any{"disabled": true})
	ops.must(403, "PATCH", "/api/v1/platform/admins/"+mainID, map[string]any{"password": "taken over now please"})
	ops.must(403, "PATCH", "/api/v1/platform/admins/"+mainID, map[string]any{"name": "Not main"})
	ops.must(403, "DELETE", "/api/v1/platform/admins/"+mainID, nil)
	var accounts []map[string]any
	ops.must(200, "GET", "/api/v1/platform/admins", nil).json(t, &accounts)
	for _, a := range accounts {
		if (a["id"] == mainID) != (a["primary"] == true) {
			t.Fatalf("main platform administrator: %v", a)
		}
	}
	main.must(200, "PATCH", "/api/v1/platform/admins/"+mainID, map[string]any{"name": "Main Admin"})
	// Other platform admins can be demoted, and lose the platform at once.
	main.must(200, "PATCH", "/api/v1/platform/admins/"+opsID, map[string]any{"platform_admin": false})
	ops.must(403, "GET", "/api/v1/platform/tenants", nil)
	ops.must(404, "PUT", "/api/v1/auth/tenant", map[string]any{"tenant_id": acme})
	main.must(200, "PATCH", "/api/v1/platform/admins/"+opsID, map[string]any{"platform_admin": true})
	main.must(204, "DELETE", "/api/v1/platform/admins/"+opsID, nil)
	ops.must(401, "GET", "/api/v1/auth/me", nil)

	// Setup can't run again to create another platform administrator.
	if r := s.browser().do("POST", "/api/v1/setup", map[string]any{"setup_token": s.Setup,
		"email": "evil@example.com", "name": "Evil", "password": testPassword}); r.Status < 400 {
		t.Fatalf("setup ran twice: %d %s", r.Status, r.Body)
	}

	// Machines: a credential of one tenant reads nothing of another and is
	// no administrator.
	owner.must(200, "PUT", "/api/v1/auth/tenant", map[string]any{"tenant_id": acme})
	m := registerMachine(t, s, owner, "acme-pc")
	m.must(401, "GET", "/api/v1/admins", nil)
	m.must(401, "GET", "/api/v1/platform/tenants", nil)
	m.must(401, "PUT", "/api/v1/auth/tenant", map[string]any{"tenant_id": globex})
}
