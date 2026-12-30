package directory

import (
	"context"
	"encoding/binary"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"github.com/go-ldap/ldap/v3"
)

func TestGUIDString(t *testing.T) {
	raw := []byte{0x33, 0x22, 0x11, 0x00, 0x55, 0x44, 0x77, 0x66, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff}
	if got := guidString(raw); got != "00112233-4455-6677-8899-aabbccddeeff" {
		t.Fatalf("got %s", got)
	}
}

func TestDomainFromDN(t *testing.T) {
	if got := domainFromDN("OU=Staff, DC=corp,DC=example,DC=com"); got != "CORP" {
		t.Fatalf("got %q", got)
	}
}

func TestSIDs(t *testing.T) {
	// objectSid of S-1-5-21-1757981266-436374069-1957994488-13206
	b := []byte{1, 5, 0, 0, 0, 0, 0, 5}
	for _, sub := range []uint32{21, 1757981266, 436374069, 1957994488, 13206} {
		b = binary.LittleEndian.AppendUint32(b, sub)
	}
	if got := sidString(b); got != "S-1-5-21-1757981266-436374069-1957994488-13206" {
		t.Fatalf("sidString: %s", got)
	}
	if got := sidString(b[:len(b)-1]); got != "" {
		t.Fatalf("truncated SID: %q", got)
	}
	if got := entraSID("73d664e4-0886-4a73-b745-c694da45ddb4"); got != "S-1-12-1-1943430372-1249052806-2496021943-3034400218" {
		t.Fatalf("entraSID: %s", got)
	}
}

func TestMapEntraUser(t *testing.T) {
	f := false
	cloud := mapEntraUser(graphUser{ID: "1", UserPrincipalName: "alice@example.com", DisplayName: "Alice"}, "")
	if cloud.Username != "alice" || cloud.Domain != "example.com" || cloud.Email != "alice@example.com" || !cloud.Enabled ||
		!cloud.CloudOnly {
		t.Fatalf("cloud user: %+v", cloud)
	}
	hybrid := mapEntraUser(graphUser{ID: "73d664e4-0886-4a73-b745-c694da45ddb4", UserPrincipalName: "bob@example.com",
		OnPremisesSamAccountName: "bsmith", OnPremisesDomainName: "corp.example.com", OnPremisesSID: "s-1-5-21-1-2-3-1104",
		AccountEnabled: &f}, "")
	if hybrid.Username != "bsmith" || hybrid.Domain != "CORP" || hybrid.Enabled || hybrid.CloudOnly ||
		hybrid.SID != "S-1-5-21-1-2-3-1104" || hybrid.EntraSID != "S-1-12-1-1943430372-1249052806-2496021943-3034400218" {
		t.Fatalf("hybrid user: %+v", hybrid)
	}
	forced := mapEntraUser(graphUser{ID: "3", UserPrincipalName: "carol@example.com"}, "azuread")
	if forced.Domain != "AZUREAD" {
		t.Fatalf("configured domain: %+v", forced)
	}
}

func TestFetchEntraGroupsPagingAndDedup(t *testing.T) {
	var srv *httptest.Server
	srv = httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		switch {
		case strings.HasSuffix(r.URL.Path, "/oauth2/v2.0/token"):
			_ = r.ParseForm()
			if r.Form.Get("client_secret") != "s&cret=+" {
				w.WriteHeader(401)
				_, _ = w.Write([]byte(`{"error":"invalid_client","error_description":"bad secret"}`))
				return
			}
			_, _ = w.Write([]byte(`{"access_token":"tok"}`))
		case r.Header.Get("Authorization") != "Bearer tok":
			w.WriteHeader(401)
		case strings.Contains(r.URL.Path, "/groups/g1/transitiveMembers"):
			if r.URL.Query().Get("page") == "2" {
				_ = json.NewEncoder(w).Encode(map[string]any{"value": []any{
					map[string]any{"id": "u2", "userPrincipalName": "b@x.com"}}})
				return
			}
			_ = json.NewEncoder(w).Encode(map[string]any{
				"value":           []any{map[string]any{"id": "u1", "userPrincipalName": "a@x.com"}},
				"@odata.nextLink": srv.URL + "/v1.0/groups/g1/transitiveMembers/microsoft.graph.user?page=2",
			})
		case strings.Contains(r.URL.Path, "/groups/g2/transitiveMembers"):
			_ = json.NewEncoder(w).Encode(map[string]any{"value": []any{
				map[string]any{"id": "u1", "userPrincipalName": "a@x.com"},
				map[string]any{"id": "u3", "userPrincipalName": "c@x.com"}}})
		default:
			w.WriteHeader(404)
		}
	}))
	defer srv.Close()
	graphBase, loginBase = srv.URL+"/v1.0", srv.URL

	users, err := FetchEntra(context.Background(), srv.Client(), EntraConfig{TenantID: "t", ClientID: "c",
		ClientSecret: "s&cret=+", GroupIDs: []string{"g1", "g2"}})
	if err != nil {
		t.Fatal(err)
	}
	var names []string
	for _, u := range users {
		names = append(names, u.Username)
	}
	if strings.Join(names, ",") != "a,b,c" {
		t.Fatalf("got %v", names)
	}

	_, err = FetchEntra(context.Background(), srv.Client(), EntraConfig{TenantID: "t", ClientID: "c", ClientSecret: "wrong"})
	if err == nil || !strings.Contains(err.Error(), "bad secret") {
		t.Fatalf("expected the Entra error message, got %v", err)
	}
}

func TestLDAPGroupSearch(t *testing.T) {
	const root = "dc=corp,dc=example,dc=com"
	for query, want := range map[string]struct {
		base   string
		scope  int
		filter string
	}{
		"":         {root, ldap.ScopeWholeSubtree, "(objectCategory=group)"},
		" Staff ":  {root, ldap.ScopeWholeSubtree, "(&(objectCategory=group)(|(cn=*Staff*)(sAMAccountName=*Staff*)))"},
		"a*)(cn=b": {root, ldap.ScopeWholeSubtree, `(&(objectCategory=group)(|(cn=*a\2a\29\28cn=b*)(sAMAccountName=*a\2a\29\28cn=b*)))`},
		"CN=Staff": {root, ldap.ScopeWholeSubtree, "(&(objectCategory=group)(|(cn=*CN=Staff*)(sAMAccountName=*CN=Staff*)))"},
		"CN=Staff,OU=Groups,DC=corp,DC=example,DC=com": {"CN=Staff,OU=Groups,DC=corp,DC=example,DC=com", ldap.ScopeBaseObject, "(objectCategory=group)"},
	} {
		// Groups are found outside the OU that users are synced from.
		r := ldapGroupSearch("OU=People, DC=corp,DC=example,DC=com", query)
		if !strings.EqualFold(r.BaseDN, want.base) || r.Scope != want.scope || r.Filter != want.filter {
			t.Errorf("%q: got base %q, scope %d, filter %s", query, r.BaseDN, r.Scope, r.Filter)
		}
		if _, err := ldap.CompileFilter(r.Filter); err != nil {
			t.Errorf("%q: %v", query, err)
		}
	}
}

func TestSearchEntraGroups(t *testing.T) {
	const id = "73d664e4-0886-4a73-b745-c694da45ddb4"
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if strings.HasSuffix(r.URL.Path, "/oauth2/v2.0/token") {
			_, _ = w.Write([]byte(`{"access_token":"tok"}`))
			return
		}
		q := r.URL.Query()
		// Like Microsoft Graph: filter and sort together need an advanced query.
		if q.Has("$filter") && q.Has("$orderby") && (q.Get("$count") != "true" || r.Header.Get("ConsistencyLevel") != "eventual") {
			w.WriteHeader(400)
			_, _ = w.Write([]byte(`{"error":{"code":"Request_UnsupportedQuery","message":"Sorting not supported for current query."}}`))
			return
		}
		_ = json.NewEncoder(w).Encode(map[string]any{"value": []any{
			map[string]any{"id": id, "displayName": q.Get("$filter")}}})
	}))
	defer srv.Close()
	graphBase, loginBase = srv.URL+"/v1.0", srv.URL

	for query, filter := range map[string]string{
		"":                  "",
		" R&D ":             "startswith(displayName,'R&D')",
		"Bob's team":        "startswith(displayName,'Bob''s team')",
		strings.ToUpper(id): "id eq '" + id + "'",
	} {
		groups, err := SearchEntraGroups(context.Background(), srv.Client(), EntraConfig{TenantID: "t", ClientID: "c", ClientSecret: "s"}, query)
		if err != nil {
			t.Fatalf("%q: %v", query, err)
		}
		if len(groups) != 1 || groups[0].ID != id || groups[0].DisplayName != filter {
			t.Fatalf("%q: got %+v", query, groups)
		}
	}
}
