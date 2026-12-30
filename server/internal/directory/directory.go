// Package directory reads user accounts from Active Directory (LDAP) and
// Microsoft Entra ID (Microsoft Graph).
package directory

import (
	"context"
	"crypto/tls"
	"encoding/binary"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net"
	"net/http"
	"net/url"
	"strconv"
	"strings"
	"time"

	"github.com/go-ldap/ldap/v3"
	"github.com/google/uuid"
)

// User is an account read from a directory.
type User struct {
	ExternalID  string
	Username    string
	Domain      string
	DisplayName string
	Email       string
	Enabled     bool
	CloudOnly   bool   // an Entra ID account without an on-premises account
	SID         string // Windows SID of the (on-premises) account, if known
	EntraSID    string // Windows SID of the Entra ID account (S-1-12-1-...)
}

// --------------------------------------------------------------------- LDAP

// LDAPConfig describes an Active Directory connection.
type LDAPConfig struct {
	URL                string // ldaps://dc01.corp.example.com:636 or ldap://... (StartTLS)
	BindDN             string
	BindPassword       string
	BaseDN             string
	UserFilter         string
	GroupDN            string // optional: only members (including nested) of this group
	Domain             string // NetBIOS domain for synced users; derived from BaseDN if empty
	InsecureSkipVerify bool
}

// DefaultLDAPFilter selects enabled and disabled user accounts, not computers.
const DefaultLDAPFilter = "(&(objectCategory=person)(objectClass=user))"

// FetchLDAP returns all users matching the configuration.
func FetchLDAP(ctx context.Context, cfg LDAPConfig) ([]User, error) {
	conn, err := dialLDAP(cfg)
	if err != nil {
		return nil, err
	}
	defer conn.Close()

	filter := strings.TrimSpace(cfg.UserFilter)
	if filter == "" {
		filter = DefaultLDAPFilter
	}
	if cfg.GroupDN != "" {
		// LDAP_MATCHING_RULE_IN_CHAIN resolves nested group membership.
		filter = "(&" + filter + "(memberOf:1.2.840.113556.1.4.1941:=" + ldap.EscapeFilter(cfg.GroupDN) + "))"
	}
	req := ldap.NewSearchRequest(cfg.BaseDN, ldap.ScopeWholeSubtree, ldap.NeverDerefAliases, 0, 0, false, filter,
		[]string{"objectGUID", "objectSid", "sAMAccountName", "displayName", "mail", "userPrincipalName", "userAccountControl"}, nil)
	res, err := conn.SearchWithPaging(req, 500)
	if err != nil {
		return nil, fmt.Errorf("LDAP search: %w", err)
	}
	domain := strings.ToUpper(strings.TrimSpace(cfg.Domain))
	if domain == "" {
		domain = domainFromDN(cfg.BaseDN)
	}
	users := make([]User, 0, len(res.Entries))
	for _, e := range res.Entries {
		sam := e.GetAttributeValue("sAMAccountName")
		if sam == "" {
			continue
		}
		uac, _ := strconv.ParseInt(e.GetAttributeValue("userAccountControl"), 10, 64)
		email := e.GetAttributeValue("mail")
		if email == "" {
			email = e.GetAttributeValue("userPrincipalName")
		}
		users = append(users, User{
			ExternalID:  guidString(e.GetRawAttributeValue("objectGUID")),
			SID:         sidString(e.GetRawAttributeValue("objectSid")),
			Username:    sam,
			Domain:      domain,
			DisplayName: e.GetAttributeValue("displayName"),
			Email:       email,
			Enabled:     uac&0x2 == 0, // ACCOUNTDISABLE
		})
	}
	return users, nil
}

// FetchLDAPGroupMembers returns the ExternalID of every user that is a member
// of the group, directly or through nested groups.
func FetchLDAPGroupMembers(ctx context.Context, cfg LDAPConfig, groupDN string) ([]string, error) {
	conn, err := dialLDAP(cfg)
	if err != nil {
		return nil, err
	}
	defer conn.Close()
	filter := strings.TrimSpace(cfg.UserFilter)
	if filter == "" {
		filter = DefaultLDAPFilter
	}
	filter = "(&" + filter + "(memberOf:1.2.840.113556.1.4.1941:=" + ldap.EscapeFilter(groupDN) + "))"
	req := ldap.NewSearchRequest(cfg.BaseDN, ldap.ScopeWholeSubtree, ldap.NeverDerefAliases, 0, 0, false, filter,
		[]string{"objectGUID"}, nil)
	res, err := conn.SearchWithPaging(req, 500)
	if err != nil {
		return nil, fmt.Errorf("LDAP search for the members of %s: %w", groupDN, err)
	}
	ids := make([]string, 0, len(res.Entries))
	for _, e := range res.Entries {
		ids = append(ids, guidString(e.GetRawAttributeValue("objectGUID")))
	}
	return ids, nil
}

// SearchLDAPGroups lists groups whose name contains query, or the group whose
// distinguished name it is. A group's ID is its distinguished name.
func SearchLDAPGroups(ctx context.Context, cfg LDAPConfig, query string) ([]Group, error) {
	conn, err := dialLDAP(cfg)
	if err != nil {
		return nil, err
	}
	defer conn.Close()
	res, err := conn.Search(ldapGroupSearch(cfg.BaseDN, query))
	if ldap.IsErrorWithCode(err, ldap.LDAPResultNoSuchObject) {
		return []Group{}, nil // no group with this distinguished name
	}
	if err != nil && !ldap.IsErrorWithCode(err, ldap.LDAPResultSizeLimitExceeded) {
		return nil, fmt.Errorf("LDAP group search: %w", err)
	}
	groups := []Group{}
	if res != nil {
		for _, e := range res.Entries {
			groups = append(groups, Group{ID: e.DN, DisplayName: e.GetAttributeValue("cn"), Description: e.GetAttributeValue("description")})
		}
	}
	return groups, nil
}

// ldapGroupSearch builds the search for SearchLDAPGroups. It covers the whole
// domain, because groups are often kept outside the OU that users are synced from.
func ldapGroupSearch(baseDN, query string) *ldap.SearchRequest {
	base, scope, filter := domainRoot(baseDN), ldap.ScopeWholeSubtree, "(objectCategory=group)"
	if q := strings.TrimSpace(query); domainRoot(q) != q {
		base, scope = q, ldap.ScopeBaseObject
	} else if q != "" {
		q = ldap.EscapeFilter(q)
		filter = "(&" + filter + "(|(cn=*" + q + "*)(sAMAccountName=*" + q + "*)))"
	}
	// 50 results are enough for a picker; the administrator narrows the search.
	return ldap.NewSearchRequest(base, scope, ldap.NeverDerefAliases, 50, 0, false, filter, []string{"cn", "description"}, nil)
}

// domainRoot returns the domain part of a distinguished name, e.g.
// DC=corp,DC=example,DC=com, or the text itself if it has none.
func domainRoot(dn string) string {
	parsed, err := ldap.ParseDN(dn)
	if err != nil {
		return dn
	}
	for i, rdn := range parsed.RDNs {
		if len(rdn.Attributes) == 1 && strings.EqualFold(rdn.Attributes[0].Type, "DC") {
			return (&ldap.DN{RDNs: parsed.RDNs[i:]}).String()
		}
	}
	return dn
}

func dialLDAP(cfg LDAPConfig) (*ldap.Conn, error) {
	u, err := url.Parse(cfg.URL)
	if err != nil || (u.Scheme != "ldap" && u.Scheme != "ldaps") || u.Hostname() == "" {
		return nil, fmt.Errorf("LDAP URL must look like ldaps://dc.example.com:636 or ldap://dc.example.com:389")
	}
	tlsCfg := &tls.Config{ServerName: u.Hostname(), InsecureSkipVerify: cfg.InsecureSkipVerify, MinVersion: tls.VersionTLS12} //nolint:gosec // opt-in
	dialer := ldap.DialWithDialer(&net.Dialer{Timeout: 15 * time.Second})
	conn, err := ldap.DialURL(cfg.URL, dialer, ldap.DialWithTLSConfig(tlsCfg))
	if err != nil {
		return nil, fmt.Errorf("connect to %s: %w", u.Host, err)
	}
	conn.SetTimeout(30 * time.Second)
	if u.Scheme == "ldap" {
		// Never send the bind password in clear text.
		if err := conn.StartTLS(tlsCfg); err != nil {
			conn.Close()
			return nil, fmt.Errorf("StartTLS on %s failed (use ldaps:// or enable LDAP over TLS): %w", u.Host, err)
		}
	}
	if err := conn.Bind(cfg.BindDN, cfg.BindPassword); err != nil {
		conn.Close()
		return nil, fmt.Errorf("bind as %s: %w", cfg.BindDN, err)
	}
	return conn, nil
}

// domainFromDN returns the first DC component, e.g. CORP for DC=corp,DC=example,DC=com.
func domainFromDN(dn string) string {
	for _, part := range strings.Split(dn, ",") {
		k, v, ok := strings.Cut(strings.TrimSpace(part), "=")
		if ok && strings.EqualFold(k, "DC") {
			return strings.ToUpper(v)
		}
	}
	return ""
}

// guidString formats a binary objectGUID as xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx.
func guidString(b []byte) string {
	if len(b) != 16 {
		return hex.EncodeToString(b)
	}
	// The first three fields are little-endian.
	o := []byte{b[3], b[2], b[1], b[0], b[5], b[4], b[7], b[6], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]}
	h := hex.EncodeToString(o)
	return h[0:8] + "-" + h[8:12] + "-" + h[12:16] + "-" + h[16:20] + "-" + h[20:32]
}

// sidString formats a binary SID (objectSid) as S-1-5-21-..., or returns "".
func sidString(b []byte) string {
	if len(b) < 8 || b[0] != 1 || len(b) != 8+4*int(b[1]) {
		return ""
	}
	var authority uint64
	for _, x := range b[2:8] {
		authority = authority<<8 | uint64(x)
	}
	var sb strings.Builder
	fmt.Fprintf(&sb, "S-1-%d", authority)
	for i := 8; i < len(b); i += 4 {
		fmt.Fprintf(&sb, "-%d", binary.LittleEndian.Uint32(b[i:]))
	}
	return sb.String()
}

// ------------------------------------------------------------------- Entra

// EntraConfig describes an app registration with User.Read.All and
// GroupMember.Read.All application permissions.
type EntraConfig struct {
	TenantID     string
	ClientID     string
	ClientSecret string
	GroupIDs     []string // optional: only (transitive) members of these groups
	Domain       string   // optional: domain for synced users (see mapEntraUser)
}

// Group is a directory group. ID is the object ID of an Entra ID group or the
// distinguished name of an Active Directory group.
type Group struct {
	ID, DisplayName, Description string
}

var (
	graphBase = "https://graph.microsoft.com/v1.0"
	loginBase = "https://login.microsoftonline.com"
)

const userSelect = "id,userPrincipalName,displayName,mail,accountEnabled,onPremisesSamAccountName,onPremisesDomainName," +
	"onPremisesSecurityIdentifier"

type graphUser struct {
	ID                       string `json:"id"`
	UserPrincipalName        string `json:"userPrincipalName"`
	DisplayName              string `json:"displayName"`
	Mail                     string `json:"mail"`
	AccountEnabled           *bool  `json:"accountEnabled"`
	OnPremisesSamAccountName string `json:"onPremisesSamAccountName"`
	OnPremisesDomainName     string `json:"onPremisesDomainName"`
	OnPremisesSID            string `json:"onPremisesSecurityIdentifier"`
}

// FetchEntra returns the users of the tenant, or of the configured groups.
func FetchEntra(ctx context.Context, client *http.Client, cfg EntraConfig) ([]User, error) {
	g, err := newGraph(ctx, client, cfg)
	if err != nil {
		return nil, err
	}
	var urls []string
	if len(cfg.GroupIDs) == 0 {
		urls = []string{graphBase + "/users?$top=999&$select=" + userSelect}
	} else {
		for _, id := range cfg.GroupIDs {
			urls = append(urls, graphBase+"/groups/"+url.PathEscape(id)+"/transitiveMembers/microsoft.graph.user?$top=999&$select="+userSelect)
		}
	}
	seen := map[string]bool{}
	var users []User
	for _, next := range urls {
		for next != "" {
			var page struct {
				Value    []graphUser `json:"value"`
				NextLink string      `json:"@odata.nextLink"`
			}
			if err := g.get(ctx, next, &page); err != nil {
				return nil, err
			}
			for _, gu := range page.Value {
				if seen[gu.ID] || gu.UserPrincipalName == "" {
					continue
				}
				seen[gu.ID] = true
				users = append(users, mapEntraUser(gu, cfg.Domain))
			}
			next = page.NextLink
		}
	}
	return users, nil
}

// FetchEntraGroupMembers returns the ExternalID (object ID) of every user that
// is a member of the group, directly or through nested groups.
func FetchEntraGroupMembers(ctx context.Context, client *http.Client, cfg EntraConfig, groupID string) ([]string, error) {
	g, err := newGraph(ctx, client, cfg)
	if err != nil {
		return nil, err
	}
	var ids []string
	next := graphBase + "/groups/" + url.PathEscape(groupID) + "/transitiveMembers/microsoft.graph.user?$top=999&$select=id"
	for next != "" {
		var page struct {
			Value []struct {
				ID string `json:"id"`
			} `json:"value"`
			NextLink string `json:"@odata.nextLink"`
		}
		if err := g.get(ctx, next, &page); err != nil {
			return nil, err
		}
		for _, v := range page.Value {
			ids = append(ids, v.ID)
		}
		next = page.NextLink
	}
	return ids, nil
}

// mapEntraUser maps a Graph user to a Windows account. Hybrid users sign in
// with their on-premises sAMAccountName; cloud-only users with the part of
// the UPN before the @.
func mapEntraUser(gu graphUser, domain string) User {
	u := User{ExternalID: gu.ID, DisplayName: gu.DisplayName, Email: gu.Mail, Enabled: gu.AccountEnabled == nil || *gu.AccountEnabled,
		SID: strings.ToUpper(gu.OnPremisesSID), EntraSID: entraSID(gu.ID)}
	if u.Email == "" {
		u.Email = gu.UserPrincipalName
	}
	prefix, suffix, _ := strings.Cut(gu.UserPrincipalName, "@")
	switch {
	case gu.OnPremisesSamAccountName != "":
		u.Username = gu.OnPremisesSamAccountName
		if d, _, _ := strings.Cut(gu.OnPremisesDomainName, "."); d != "" {
			u.Domain = strings.ToUpper(d)
		}
	default:
		u.Username, u.Domain, u.CloudOnly = prefix, suffix, true
	}
	if domain = strings.TrimSpace(domain); domain != "" {
		u.Domain = strings.ToUpper(domain)
	}
	return u
}

// entraSID returns the SID Windows gives an Entra ID account on Entra-joined
// devices: S-1-12-1- and the object ID read as four little-endian numbers.
func entraSID(objectID string) string {
	id, err := uuid.Parse(objectID)
	if err != nil {
		return ""
	}
	// The object ID in Windows GUID byte order: the first three fields little-endian.
	b := []byte{id[3], id[2], id[1], id[0], id[5], id[4], id[7], id[6], id[8], id[9], id[10], id[11], id[12], id[13], id[14], id[15]}
	return fmt.Sprintf("S-1-12-1-%d-%d-%d-%d", binary.LittleEndian.Uint32(b[0:]), binary.LittleEndian.Uint32(b[4:]),
		binary.LittleEndian.Uint32(b[8:]), binary.LittleEndian.Uint32(b[12:]))
}

// SearchEntraGroups lists groups whose display name starts with query, or the
// group whose object ID it is.
func SearchEntraGroups(ctx context.Context, client *http.Client, cfg EntraConfig, query string) ([]Group, error) {
	g, err := newGraph(ctx, client, cfg)
	if err != nil {
		return nil, err
	}
	params := url.Values{"$top": {"50"}, "$select": {"id,displayName,description"}}
	q := strings.TrimSpace(query)
	if id, err := uuid.Parse(q); err == nil {
		params.Set("$filter", "id eq '"+id.String()+"'")
	} else {
		params.Set("$orderby", "displayName")
		if q != "" {
			params.Set("$filter", "startswith(displayName,'"+strings.ReplaceAll(q, "'", "''")+"')")
			// Graph only filters and sorts in one request as an "advanced query": with
			// $count and the ConsistencyLevel header that get sends.
			params.Set("$count", "true")
		}
	}
	u := graphBase + "/groups?" + params.Encode()
	var page struct {
		Value []struct {
			ID          string `json:"id"`
			DisplayName string `json:"displayName"`
			Description string `json:"description"`
		} `json:"value"`
	}
	if err := g.get(ctx, u, &page); err != nil {
		return nil, err
	}
	groups := make([]Group, 0, len(page.Value))
	for _, v := range page.Value {
		groups = append(groups, Group{ID: v.ID, DisplayName: v.DisplayName, Description: v.Description})
	}
	return groups, nil
}

type graph struct {
	client *http.Client
	token  string
}

func newGraph(ctx context.Context, client *http.Client, cfg EntraConfig) (*graph, error) {
	if cfg.TenantID == "" || cfg.ClientID == "" || cfg.ClientSecret == "" {
		return nil, errors.New("Entra ID needs a tenant ID, client ID and client secret")
	}
	form := url.Values{
		"client_id":     {cfg.ClientID},
		"client_secret": {cfg.ClientSecret},
		"scope":         {"https://graph.microsoft.com/.default"},
		"grant_type":    {"client_credentials"},
	}
	req, err := http.NewRequestWithContext(ctx, http.MethodPost,
		loginBase+"/"+url.PathEscape(cfg.TenantID)+"/oauth2/v2.0/token", strings.NewReader(form.Encode()))
	if err != nil {
		return nil, err
	}
	req.Header.Set("Content-Type", "application/x-www-form-urlencoded")
	var tok struct {
		AccessToken string `json:"access_token"`
		Error       string `json:"error_description"`
	}
	if err := do(client, req, &tok); err != nil {
		return nil, fmt.Errorf("Entra ID sign-in: %w", err)
	}
	return &graph{client: client, token: tok.AccessToken}, nil
}

func (g *graph) get(ctx context.Context, u string, out any) error {
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, u, nil)
	if err != nil {
		return err
	}
	req.Header.Set("Authorization", "Bearer "+g.token)
	req.Header.Set("ConsistencyLevel", "eventual")
	return do(g.client, req, out)
}

func do(client *http.Client, req *http.Request, out any) error {
	resp, err := client.Do(req)
	if err != nil {
		return err
	}
	defer resp.Body.Close()
	body, err := io.ReadAll(io.LimitReader(resp.Body, 32<<20))
	if err != nil {
		return err
	}
	if resp.StatusCode != http.StatusOK {
		var e struct {
			Error            any    `json:"error"`
			ErrorDescription string `json:"error_description"`
		}
		_ = json.Unmarshal(body, &e)
		msg := e.ErrorDescription
		if m, ok := e.Error.(map[string]any); ok && msg == "" {
			msg, _ = m["message"].(string)
		}
		if msg == "" {
			msg = http.StatusText(resp.StatusCode)
		}
		return fmt.Errorf("%s (HTTP %d)", firstLine(msg), resp.StatusCode)
	}
	return json.Unmarshal(body, out)
}

func firstLine(s string) string {
	if i := strings.IndexAny(s, "\r\n"); i >= 0 {
		return s[:i]
	}
	return s
}
