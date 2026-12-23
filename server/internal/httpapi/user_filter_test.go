package httpapi_test

import (
	"slices"
	"testing"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
)

// The user list can be narrowed to one account type, together with the other
// filters.
func TestUserAccountTypeFilter(t *testing.T) {
	for name, db := range databases(t) {
		t.Run(name, func(t *testing.T) { userAccountTypeFilter(t, newServer(t, db(t), config.ModeSingle)) })
	}
}

func userAccountTypeFilter(t *testing.T, s *testServer) {
	owner := setupSingle(t, s)
	pc := registerMachine(t, s, owner, "PC01")
	for _, a := range []map[string]any{
		{"username": "ann", "domain": "CORP", "account_type": "domain", "sid": "S-1-5-21-10-20-30-1104"},
		{"username": "eve", "domain": "contoso.com", "account_type": "entra", "sid": "S-1-12-1-11-22-33-44"},
		{"username": "admin", "account_type": "local", "sid": "S-1-5-21-1111-2222-3333-500"},
	} {
		a["device_name"] = "Phone"
		if e := pc.must(200, "POST", "/api/v1/client/enroll/otp", a).m(t); e["success"] != true {
			t.Fatalf("enroll %v: %v", a["username"], e)
		}
	}

	for query, want := range map[string][]string{
		"":                                    {"admin", "ann", "eve"},
		"?account_type=domain":                {"ann"},
		"?account_type=entra":                 {"eve"},
		"?account_type=local":                 {"admin"},
		"?account_type=local&q=ann":           nil,
		"?account_type=entra&status=enrolled": nil,
		"?account_type=entra&status=not_enrolled": {"eve"},
	} {
		page := owner.must(200, "GET", "/api/v1/users"+query, nil).m(t)
		var got []string
		for _, i := range page["items"].([]any) {
			got = append(got, i.(map[string]any)["username"].(string))
		}
		slices.Sort(got)
		if !slices.Equal(got, want) || page["total"] != float64(len(want)) {
			t.Errorf("users%s: %v (total %v), want %v", query, got, page["total"], want)
		}
	}
	owner.must(400, "GET", "/api/v1/users?account_type=nonsense", nil)
}
