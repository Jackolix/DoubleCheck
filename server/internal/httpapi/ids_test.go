package httpapi_test

import (
	"regexp"
	"strings"
	"testing"

	"github.com/Jackolix/DoubleCheck/server/internal/api"
	"github.com/Jackolix/DoubleCheck/server/internal/config"
)

func TestMalformedIDs(t *testing.T) {
	for name, dbURL := range databases(t) {
		t.Run(name, func(t *testing.T) { malformedIDs(t, newServer(t, dbURL(t), config.ModeMulti)) })
	}
}

// malformedIDs checks that an ID in the path that is not a UUID is answered
// like an unknown one on every database. PostgreSQL's ID columns are UUID and
// fail a query for anything else, where SQLite's TEXT columns find no row.
func malformedIDs(t *testing.T, s *testServer) {
	platform := s.browser()
	platform.must(201, "POST", "/api/v1/setup", map[string]any{"setup_token": s.Setup,
		"email": "ops@example.com", "name": "Ops", "password": testPassword})
	platform.must(201, "POST", "/api/v1/platform/tenants", map[string]any{"slug": "acme", "name": "Acme",
		"owner_email": "owner@acme.com", "owner_name": "Owner", "owner_password": testPassword})
	owner := s.browser()
	owner.must(200, "POST", "/api/v1/auth/login", map[string]any{"email": "owner@acme.com", "password": testPassword, "tenant": "acme"})
	user := owner.must(201, "POST", "/api/v1/users", map[string]any{"username": "jdoe", "domain": "CORP"}).m(t)["id"].(string)

	// Every operation with an ID in its path, as in api/openapi.yaml. The
	// bodies are valid, so the ID alone decides the answer.
	requests := []struct {
		c            *client
		method, path string
		body         any
	}{
		{owner, "GET", "/users/{userId}", nil},
		{owner, "PATCH", "/users/{userId}", map[string]any{"display_name": "J. Doe"}},
		{owner, "DELETE", "/users/{userId}", nil},
		{owner, "POST", "/users/{userId}/unlock", nil},
		{owner, "POST", "/users/{userId}/enrollment-code", nil},
		{owner, "POST", "/users/{userId}/move-methods", map[string]any{"target_user_id": user}},
		{owner, "POST", "/users/{userId}/methods", map[string]any{"type": "totp", "name": "Phone"}},
		{owner, "PATCH", "/users/{userId}/methods/{methodId}", map[string]any{"name": "Phone"}},
		{owner, "DELETE", "/users/{userId}/methods/{methodId}", nil},
		{owner, "POST", "/users/{userId}/methods/{methodId}/verify", map[string]any{"code": "123456"}},
		{owner, "DELETE", "/users/{userId}/offline-grants/{grantId}", nil},
		{owner, "GET", "/machines/{machineId}", nil},
		{owner, "PATCH", "/machines/{machineId}", map[string]any{"notes": "x"}},
		{owner, "DELETE", "/machines/{machineId}", nil},
		{owner, "POST", "/machines/{machineId}/recovery-codes", nil},
		{owner, "PATCH", "/enrollment-tokens/{tokenId}", map[string]any{"enabled": false}},
		{owner, "DELETE", "/enrollment-tokens/{tokenId}", nil},
		{owner, "PATCH", "/admins/{adminId}", map[string]any{"name": "X"}},
		{owner, "DELETE", "/admins/{adminId}", nil},
		{platform, "PATCH", "/platform/tenants/{tenantId}", map[string]any{"name": "X"}},
		{platform, "DELETE", "/platform/tenants/{tenantId}", nil},
		{platform, "PATCH", "/platform/admins/{adminId}", map[string]any{"name": "X"}},
		{platform, "DELETE", "/platform/admins/{adminId}", nil},
	}
	param := regexp.MustCompile(`\{\w+\}`)
	const nobody = "00000000-0000-7000-8000-000000000000" // well-formed, but nothing has this ID
	for _, id := range []string{nobody, "no-such-id", "42", nobody + "0", strings.Replace(nobody, "7", "g", 1)} {
		for _, r := range requests {
			r.c.must(404, r.method, "/api/v1"+param.ReplaceAllString(r.path, id), r.body)
			// The same for what belongs to a user that exists.
			if sub, ok := strings.CutPrefix(r.path, "/users/{userId}/"); ok && param.MatchString(sub) {
				r.c.must(404, r.method, "/api/v1/users/"+user+"/"+param.ReplaceAllString(sub, id), r.body)
			}
		}
	}

	// A new operation with an ID in its path belongs in the list above.
	spec, err := api.GetSpec()
	if err != nil {
		t.Fatal(err)
	}
	checked := map[string]bool{}
	for _, r := range requests {
		checked[r.method+" "+r.path] = true
	}
	for path, item := range spec.Paths.Map() {
		for method := range item.Operations() {
			if param.MatchString(path) && !checked[method+" "+path] {
				t.Errorf("%s %s is not checked with a malformed ID", method, path)
			}
		}
	}

	// In a request body it is an invalid request, as an unknown ID is there.
	for _, id := range []string{nobody, "no-such-id"} {
		owner.must(400, "POST", "/api/v1/users/"+user+"/move-methods", map[string]any{"target_user_id": id})
	}

	// An ID names the same thing however it is written.
	if u := owner.must(200, "GET", "/api/v1/users/"+strings.ToUpper(user), nil).m(t); u["id"] != user {
		t.Fatalf("user by its ID in upper case: %v", u)
	}
}
