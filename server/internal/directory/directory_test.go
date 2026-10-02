package directory

import (
	"context"
	"encoding/binary"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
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
