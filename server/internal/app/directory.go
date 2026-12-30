package app

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"net/http"
	"strings"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/directory"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

// DirectoryConnector reads users from a directory. Tests replace it.
type DirectoryConnector interface {
	FetchLDAP(ctx context.Context, cfg directory.LDAPConfig) ([]directory.User, error)
	FetchEntra(ctx context.Context, cfg directory.EntraConfig) ([]directory.User, error)
	SearchEntraGroups(ctx context.Context, cfg directory.EntraConfig, query string) ([]directory.Group, error)
	SearchLDAPGroups(ctx context.Context, cfg directory.LDAPConfig, query string) ([]directory.Group, error)
	// The group member functions return the ExternalID of the member users.
	FetchLDAPGroupMembers(ctx context.Context, cfg directory.LDAPConfig, groupDN string) ([]string, error)
	FetchEntraGroupMembers(ctx context.Context, cfg directory.EntraConfig, groupID string) ([]string, error)
}

var httpClient = &http.Client{Timeout: 60 * time.Second}

type defaultConnector struct{}

func (defaultConnector) FetchLDAP(ctx context.Context, cfg directory.LDAPConfig) ([]directory.User, error) {
	return directory.FetchLDAP(ctx, cfg)
}
func (defaultConnector) FetchEntra(ctx context.Context, cfg directory.EntraConfig) ([]directory.User, error) {
	return directory.FetchEntra(ctx, httpClient, cfg)
}
func (defaultConnector) SearchEntraGroups(ctx context.Context, cfg directory.EntraConfig, q string) ([]directory.Group, error) {
	return directory.SearchEntraGroups(ctx, httpClient, cfg, q)
}
func (defaultConnector) SearchLDAPGroups(ctx context.Context, cfg directory.LDAPConfig, q string) ([]directory.Group, error) {
	return directory.SearchLDAPGroups(ctx, cfg, q)
}
func (defaultConnector) FetchLDAPGroupMembers(ctx context.Context, cfg directory.LDAPConfig, groupDN string) ([]string, error) {
	return directory.FetchLDAPGroupMembers(ctx, cfg, groupDN)
}
func (defaultConnector) FetchEntraGroupMembers(ctx context.Context, cfg directory.EntraConfig, groupID string) ([]string, error) {
	return directory.FetchEntraGroupMembers(ctx, httpClient, cfg, groupID)
}

// SetDirectoryConnector replaces the directory connector (tests).
func (a *App) SetDirectoryConnector(c DirectoryConnector) { a.directory = c }

// Directory providers.
const (
	ProviderNone  = "none"
	ProviderLDAP  = "ldap"
	ProviderEntra = "entra"
)

// LDAPSettings / EntraSettings are the non-secret parts of a directory configuration.
type LDAPSettings struct {
	URL                string `json:"url"`
	BindDN             string `json:"bind_dn"`
	BaseDN             string `json:"base_dn"`
	UserFilter         string `json:"user_filter"`
	GroupDN            string `json:"group_dn"`
	Domain             string `json:"domain"`
	InsecureSkipVerify bool   `json:"insecure_skip_verify"`
}

type EntraSettings struct {
	TenantID string   `json:"tenant_id"`
	ClientID string   `json:"client_id"`
	GroupIDs []string `json:"group_ids"`
	Domain   string   `json:"domain"`
}

// DirectorySettings is a tenant's directory configuration.
type DirectorySettings struct {
	Provider        string
	Enabled         bool
	IntervalMinutes int
	DisableMissing  bool
	LDAP            LDAPSettings
	Entra           EntraSettings
	HasSecret       bool
	LastRun         *store.DirectoryRun
	// Secret is only set on input: nil keeps the stored secret.
	Secret *string
}

type storedDirectoryConfig struct {
	LDAP  LDAPSettings  `json:"ldap"`
	Entra EntraSettings `json:"entra"`
}

// GetDirectory returns the tenant's directory configuration (without secret).
func (a *App) GetDirectory(ctx context.Context, actor Actor) (*DirectorySettings, error) {
	ds := &DirectorySettings{Provider: ProviderNone, IntervalMinutes: 60}
	c, err := a.Store.GetDirectoryConfig(ctx, actor.TenantID)
	if err == nil {
		var sc storedDirectoryConfig
		_ = json.Unmarshal([]byte(c.Config), &sc)
		ds.Provider, ds.Enabled, ds.IntervalMinutes, ds.DisableMissing = c.Provider, c.Enabled, c.IntervalMinutes, c.DisableMissing
		ds.LDAP, ds.Entra, ds.HasSecret = sc.LDAP, sc.Entra, c.Secret != nil
	} else if !errors.Is(err, store.ErrNotFound) {
		return nil, err
	}
	if runs, err := a.Store.ListDirectoryRuns(ctx, actor.TenantID, 1); err == nil && len(runs) > 0 {
		ds.LastRun = &runs[0]
	}
	return ds, nil
}

func (a *App) validateDirectory(ds *DirectorySettings) error {
	switch ds.Provider {
	case ProviderNone:
	case ProviderLDAP:
		if a.Mode() == config.ModeMulti {
			return Invalid("on-premises LDAP sync is not available in the cloud service; use Entra ID")
		}
		l := &ds.LDAP
		l.URL, l.BaseDN, l.BindDN = strings.TrimSpace(l.URL), strings.TrimSpace(l.BaseDN), strings.TrimSpace(l.BindDN)
		if !strings.HasPrefix(l.URL, "ldap://") && !strings.HasPrefix(l.URL, "ldaps://") {
			return Invalid("the LDAP URL must start with ldaps:// or ldap://")
		}
		if l.BaseDN == "" || l.BindDN == "" {
			return Invalid("base DN and bind DN are required")
		}
	case ProviderEntra:
		e := &ds.Entra
		e.TenantID, e.ClientID = strings.TrimSpace(e.TenantID), strings.TrimSpace(e.ClientID)
		if e.TenantID == "" || e.ClientID == "" {
			return Invalid("tenant ID and client ID are required")
		}
	default:
		return Invalid("unknown directory provider %q", ds.Provider)
	}
	if ds.IntervalMinutes < 15 || ds.IntervalMinutes > 10080 {
		return Invalid("the sync interval must be between 15 minutes and 7 days")
	}
	return nil
}

// SaveDirectory validates and stores the directory configuration.
func (a *App) SaveDirectory(ctx context.Context, actor Actor, ds DirectorySettings) (*DirectorySettings, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, err
	}
	if err := a.validateDirectory(&ds); err != nil {
		return nil, err
	}
	old, err := a.Store.GetDirectoryConfig(ctx, actor.TenantID)
	if err != nil && !errors.Is(err, store.ErrNotFound) {
		return nil, err
	}
	raw, _ := json.Marshal(storedDirectoryConfig{LDAP: ds.LDAP, Entra: ds.Entra})
	c := &store.DirectoryConfig{TenantID: actor.TenantID, Provider: ds.Provider, Enabled: ds.Enabled && ds.Provider != ProviderNone,
		IntervalMinutes: ds.IntervalMinutes, DisableMissing: ds.DisableMissing, Config: string(raw), UpdatedAt: a.now()}
	switch {
	case ds.Secret != nil && *ds.Secret != "":
		cipher, err := a.tenantCipherByID(ctx, actor.TenantID)
		if err != nil {
			return nil, err
		}
		enc, err := cipher.EncryptString("directory.secret", actor.TenantID, *ds.Secret)
		if err != nil {
			return nil, err
		}
		c.Secret = &enc
	case old != nil && old.Provider == ds.Provider && sameDirectoryTarget(old, ds):
		c.Secret = old.Secret // keep the stored secret while it goes to the same directory account
	}
	if c.Enabled && c.Secret == nil {
		return nil, Invalid("enter the bind password / client secret to enable sync")
	}
	if err := a.Store.SaveDirectoryConfig(ctx, c); err != nil {
		return nil, err
	}
	a.audit(ctx, actor, Event{Type: "directory.updated", Outcome: OutcomeInfo, Message: "Changed directory sync settings",
		Details: map[string]any{"provider": ds.Provider, "enabled": c.Enabled, "secret_changed": ds.Secret != nil && *ds.Secret != ""}})
	return a.GetDirectory(ctx, actor)
}

// fetchDirectory reads users with the given settings; secret falls back to the stored one.
func (a *App) fetchDirectory(ctx context.Context, tenantID string, ds DirectorySettings) ([]directory.User, error) {
	secret, err := a.directorySecret(ctx, tenantID, ds)
	if err != nil {
		return nil, err
	}
	switch ds.Provider {
	case ProviderLDAP:
		return a.directory.FetchLDAP(ctx, ds.ldapConfig(secret))
	case ProviderEntra:
		return a.directory.FetchEntra(ctx, ds.entraConfig(secret))
	}
	return nil, Invalid("no directory is configured")
}

func (ds DirectorySettings) ldapConfig(secret string) directory.LDAPConfig {
	l := ds.LDAP
	return directory.LDAPConfig{URL: l.URL, BindDN: l.BindDN, BindPassword: secret, BaseDN: l.BaseDN,
		UserFilter: l.UserFilter, GroupDN: l.GroupDN, Domain: l.Domain, InsecureSkipVerify: l.InsecureSkipVerify}
}

func (ds DirectorySettings) entraConfig(secret string) directory.EntraConfig {
	e := ds.Entra
	return directory.EntraConfig{TenantID: e.TenantID, ClientID: e.ClientID, ClientSecret: secret, GroupIDs: e.GroupIDs,
		Domain: e.Domain}
}

func (a *App) directorySecret(ctx context.Context, tenantID string, ds DirectorySettings) (string, error) {
	if ds.Secret != nil && *ds.Secret != "" {
		return *ds.Secret, nil
	}
	c, err := a.Store.GetDirectoryConfig(ctx, tenantID)
	if err != nil || c.Secret == nil || c.Provider != ds.Provider {
		return "", Invalid("enter the bind password / client secret")
	}
	if !sameDirectoryTarget(c, ds) {
		return "", Invalid("the server, account or certificate check changed: enter the bind password / client secret again")
	}
	cipher, err := a.tenantCipherByID(ctx, tenantID)
	if err != nil {
		return "", err
	}
	return cipher.DecryptString("directory.secret", tenantID, *c.Secret)
}

// sameDirectoryTarget reports whether settings send the stored secret where
// it was meant to go: the same LDAP server and bind account with the same
// certificate check, or the same Entra ID tenant and app. Otherwise whoever
// may change the settings could have the server send the stored password to a
// server of their own.
func sameDirectoryTarget(stored *store.DirectoryConfig, ds DirectorySettings) bool {
	var sc storedDirectoryConfig
	if err := json.Unmarshal([]byte(stored.Config), &sc); err != nil {
		return false
	}
	switch ds.Provider {
	case ProviderLDAP:
		return strings.EqualFold(strings.TrimSpace(sc.LDAP.URL), strings.TrimSpace(ds.LDAP.URL)) &&
			strings.EqualFold(strings.TrimSpace(sc.LDAP.BindDN), strings.TrimSpace(ds.LDAP.BindDN)) &&
			(sc.LDAP.InsecureSkipVerify || !ds.LDAP.InsecureSkipVerify)
	case ProviderEntra:
		return strings.EqualFold(strings.TrimSpace(sc.Entra.TenantID), strings.TrimSpace(ds.Entra.TenantID)) &&
			strings.EqualFold(strings.TrimSpace(sc.Entra.ClientID), strings.TrimSpace(ds.Entra.ClientID))
	}
	return false
}

// DirectoryTest is the result of a connection test.
type DirectoryTest struct {
	OK      bool
	Message string
	Count   int
	Sample  []directory.User
}

// TestDirectory checks settings without saving them.
func (a *App) TestDirectory(ctx context.Context, actor Actor, ds DirectorySettings) (*DirectoryTest, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, err
	}
	if err := a.validateDirectory(&ds); err != nil {
		return nil, err
	}
	ctx, cancel := context.WithTimeout(ctx, 60*time.Second)
	defer cancel()
	users, err := a.fetchDirectory(ctx, actor.TenantID, ds)
	if err != nil {
		var ae *Error
		if errors.As(err, &ae) {
			return nil, err
		}
		return &DirectoryTest{OK: false, Message: err.Error()}, nil
	}
	t := &DirectoryTest{OK: true, Count: len(users), Message: fmt.Sprintf("Connected. %d users found.", len(users))}
	t.Sample = users[:min(len(users), 10)]
	return t, nil
}

// SearchEntraGroups searches groups with the stored or given credentials.
func (a *App) SearchEntraGroups(ctx context.Context, actor Actor, query string, override *EntraSettings, secret string) ([]directory.Group, error) {
	ds := DirectorySettings{Provider: ProviderEntra}
	if override != nil && override.TenantID != "" {
		ds.Entra = *override
	} else if cur, err := a.GetDirectory(ctx, actor); err == nil {
		ds.Entra = cur.Entra
	}
	if secret != "" {
		ds.Secret = &secret
	}
	s, err := a.directorySecret(ctx, actor.TenantID, ds)
	if err != nil {
		return nil, err
	}
	groups, err := a.directory.SearchEntraGroups(ctx, directory.EntraConfig{TenantID: ds.Entra.TenantID,
		ClientID: ds.Entra.ClientID, ClientSecret: s}, query)
	if err != nil {
		return nil, Invalid("%s", err.Error())
	}
	return groups, nil
}

// SearchLDAPGroups searches groups with settings that need not be saved yet.
// The secret falls back to the stored one, as for a connection test.
func (a *App) SearchLDAPGroups(ctx context.Context, actor Actor, query string, ds DirectorySettings) ([]directory.Group, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, err
	}
	ds.Provider, ds.IntervalMinutes = ProviderLDAP, 60
	if err := a.validateDirectory(&ds); err != nil { // also refuses LDAP in the cloud service
		return nil, err
	}
	secret, err := a.directorySecret(ctx, actor.TenantID, ds)
	if err != nil {
		return nil, err
	}
	ctx, cancel := context.WithTimeout(ctx, 60*time.Second)
	defer cancel()
	groups, err := a.directory.SearchLDAPGroups(ctx, ds.ldapConfig(secret), query)
	if err != nil {
		return nil, Invalid("%s", err.Error())
	}
	return groups, nil
}

// SearchDirectoryGroups searches the groups of the configured directory, for
// choosing the groups a policy applies to.
func (a *App) SearchDirectoryGroups(ctx context.Context, actor Actor, query string) ([]directory.Group, error) {
	ds, err := a.GetDirectory(ctx, actor)
	if err != nil {
		return nil, err
	}
	if ds.Provider == ProviderNone {
		return nil, Invalid("set up directory sync first: policies apply to groups of your directory")
	}
	secret, err := a.directorySecret(ctx, actor.TenantID, *ds)
	if err != nil {
		return nil, err
	}
	ctx, cancel := context.WithTimeout(ctx, 60*time.Second)
	defer cancel()
	var groups []directory.Group
	if ds.Provider == ProviderLDAP {
		groups, err = a.directory.SearchLDAPGroups(ctx, ds.ldapConfig(secret), query)
	} else {
		groups, err = a.directory.SearchEntraGroups(ctx, ds.entraConfig(secret), query)
	}
	if err != nil {
		return nil, Invalid("%s", err.Error())
	}
	return groups, nil
}

// syncGroupMembers reads the members of the directory groups that policies
// name and stores them. Members of groups that could not be read stay as they
// were. It returns what went wrong.
func (a *App) syncGroupMembers(ctx context.Context, tenantID, source string, ds DirectorySettings) (errs []string) {
	s, err := a.GetSettings(ctx, tenantID)
	if err != nil {
		return []string{err.Error()}
	}
	wanted := map[string]PolicyGroup{}
	for _, p := range s.Policies {
		for _, g := range p.Groups {
			wanted[GroupKey(g.ID)] = g
		}
	}
	stored, err := a.Store.ListGroups(ctx, tenantID)
	if err != nil {
		return []string{err.Error()}
	}
	for _, key := range stored {
		if _, ok := wanted[key]; !ok { // no policy names this group any more
			if err := a.Store.ReplaceGroupMembers(ctx, tenantID, key, nil); err != nil {
				errs = append(errs, err.Error())
			}
		}
	}
	if len(wanted) == 0 {
		return errs
	}
	secret, err := a.directorySecret(ctx, tenantID, ds)
	if err != nil {
		return append(errs, err.Error())
	}
	users, err := a.Store.ListUsersBySource(ctx, tenantID, source)
	if err != nil {
		return append(errs, err.Error())
	}
	byExternalID := make(map[string]string, len(users))
	for i := range users {
		if id := deref(users[i].ExternalID); id != "" {
			byExternalID[strings.ToLower(id)] = users[i].ID
		}
	}
	for key, g := range wanted {
		var members []string
		if ds.Provider == ProviderLDAP {
			members, err = a.directory.FetchLDAPGroupMembers(ctx, ds.ldapConfig(secret), g.ID)
		} else {
			members, err = a.directory.FetchEntraGroupMembers(ctx, ds.entraConfig(secret), g.ID)
		}
		if err != nil {
			errs = append(errs, fmt.Sprintf("group %s: %v", g.Name, err))
			continue
		}
		seen := map[string]bool{}
		var ids []string
		for _, m := range members {
			// Members outside the synced users (another filter or group) are not DoubleCheck users.
			if id, ok := byExternalID[strings.ToLower(m)]; ok && !seen[id] {
				seen[id] = true
				ids = append(ids, id)
			}
		}
		if err := a.Store.Tx(ctx, func(q *store.Q) error { return q.ReplaceGroupMembers(ctx, tenantID, key, ids) }); err != nil {
			errs = append(errs, fmt.Sprintf("group %s: %v", g.Name, err))
		}
	}
	return errs
}

// ListDirectoryRuns returns recent sync runs.
func (a *App) ListDirectoryRuns(ctx context.Context, actor Actor, limit int) ([]store.DirectoryRun, error) {
	return a.Store.ListDirectoryRuns(ctx, actor.TenantID, limit)
}

// StartDirectorySync runs a sync in the background and returns its run record.
func (a *App) StartDirectorySync(ctx context.Context, actor Actor) (*store.DirectoryRun, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, err
	}
	release, ok, err := a.Store.TryLock(ctx, "directory-sync:"+actor.TenantID)
	if err != nil {
		return nil, err
	}
	if !ok {
		return nil, Conflict("a sync is already running")
	}
	run, err := a.newRun(ctx, actor.TenantID, "manual")
	if err != nil {
		release()
		return nil, err
	}
	go func() {
		defer release()
		bg, cancel := context.WithTimeout(context.WithoutCancel(ctx), 30*time.Minute)
		defer cancel()
		a.runDirectorySync(bg, actor, run)
	}()
	return run, nil
}

func (a *App) newRun(ctx context.Context, tenantID, trigger string) (*store.DirectoryRun, error) {
	run := &store.DirectoryRun{ID: newID(), TenantID: tenantID, Status: "running", Trigger: trigger,
		StartedAt: a.now(), Errors: "[]"}
	return run, a.Store.CreateDirectoryRun(ctx, run)
}

// SyncDirectoryIfDue runs a scheduled sync for a tenant when its interval has
// passed. The caller holds the tenant's sync lock.
func (a *App) SyncDirectoryIfDue(ctx context.Context, c store.DirectoryConfig) {
	runs, err := a.Store.ListDirectoryRuns(ctx, c.TenantID, 1)
	if err != nil {
		return
	}
	if len(runs) > 0 && runs[0].StartedAt.Add(time.Duration(c.IntervalMinutes)*time.Minute).After(a.now()) {
		return
	}
	run, err := a.newRun(ctx, c.TenantID, "schedule")
	if err != nil {
		a.Log.Error("directory sync", "tenant", c.TenantID, "err", err)
		return
	}
	a.runDirectorySync(ctx, SystemActor(c.TenantID), run)
}

// runDirectorySync fetches users and applies them to the tenant.
func (a *App) runDirectorySync(ctx context.Context, actor Actor, run *store.DirectoryRun) {
	var errs []string
	finish := func(status string) {
		now := a.now()
		run.Status, run.FinishedAt = status, &now
		if len(errs) > 50 {
			errs = append(errs[:50], fmt.Sprintf("... and %d more", len(errs)-50))
		}
		b, _ := json.Marshal(errs)
		run.Errors = string(b)
		if err := a.Store.FinishDirectoryRun(context.WithoutCancel(ctx), run); err != nil {
			a.Log.Error("finish directory run", "err", err)
		}
		outcome := OutcomeSuccess
		if status == "failed" {
			outcome = OutcomeFailure
		}
		a.audit(ctx, actor, Event{Type: "directory.sync", Outcome: outcome,
			Message: fmt.Sprintf("Directory sync %s: %d created, %d updated, %d disabled", status, run.Created, run.Updated, run.Disabled),
			Details: map[string]any{"run_id": run.ID, "errors": len(errs)}})
	}

	ds, err := a.GetDirectory(ctx, actor)
	if err != nil || ds.Provider == ProviderNone {
		errs = append(errs, "no directory is configured")
		finish("failed")
		return
	}
	users, err := a.fetchDirectory(ctx, actor.TenantID, *ds)
	if err != nil {
		errs = append(errs, err.Error())
		finish("failed")
		return
	}
	source := store.SourceLDAP
	if ds.Provider == ProviderEntra {
		source = store.SourceEntra
	}
	seen := map[string]bool{}
	for _, du := range users {
		id, created, updated, err := a.applyDirectoryUser(ctx, actor.TenantID, source, du)
		if err != nil {
			errs = append(errs, fmt.Sprintf("%s\\%s: %v", du.Domain, du.Username, err))
			continue
		}
		seen[id] = true
		if created {
			run.Created++
		} else if updated {
			run.Updated++
		}
	}
	if ds.DisableMissing {
		existing, err := a.Store.ListUsersBySource(ctx, actor.TenantID, source)
		if err != nil {
			errs = append(errs, err.Error())
		}
		for i := range existing {
			u := &existing[i]
			if seen[u.ID] || !u.Enabled {
				continue
			}
			u.Enabled, u.UpdatedAt = false, a.now()
			if err := a.Store.UpdateUser(ctx, u); err != nil {
				errs = append(errs, fmt.Sprintf("%s: %v", u.Key(), err))
				continue
			}
			run.Disabled++
		}
	}
	errs = append(errs, a.syncGroupMembers(ctx, actor.TenantID, source, *ds)...)
	finish("success")
}

// applyDirectoryUser creates or updates one user. It finds the user by the
// directory's object ID, then by SID; existing manual or workstation users with
// the same name are adopted unless they belong to another account (another SID).
func (a *App) applyDirectoryUser(ctx context.Context, tenantID, source string, du directory.User) (id string, created, updated bool, err error) {
	if du.Username == "" {
		return "", false, false, errors.New("missing username")
	}
	now := a.now()
	accountType := store.AccountDomain
	if du.CloudOnly {
		accountType = store.AccountEntra
	}
	u, err := &store.User{}, store.ErrNotFound
	if du.ExternalID != "" {
		u, err = a.Store.FindUserByExternalID(ctx, tenantID, source, du.ExternalID)
	}
	for _, sid := range []string{du.SID, du.EntraSID} {
		if sid != "" && errors.Is(err, store.ErrNotFound) {
			u, err = a.Store.FindUserBySID(ctx, tenantID, sid)
		}
	}
	if errors.Is(err, store.ErrNotFound) {
		u, err = a.adoptableUser(ctx, tenantID, du)
	}
	if errors.Is(err, store.ErrNotFound) {
		u = &store.User{ID: newID(), TenantID: tenantID, Username: du.Username, Domain: du.Domain, AccountType: accountType,
			SID: du.SID, EntraSID: du.EntraSID, DisplayName: du.DisplayName, Email: du.Email, Source: source,
			ExternalID: optional(du.ExternalID), Enabled: du.Enabled, CreatedAt: now, UpdatedAt: now}
		return u.ID, true, false, a.Store.CreateUser(ctx, u)
	}
	if err != nil {
		return "", false, false, err
	}
	before := *u
	u.Username, u.Domain, u.DisplayName, u.Email = du.Username, du.Domain, du.DisplayName, du.Email
	u.Source, u.ExternalID, u.Enabled, u.AccountType = source, optional(du.ExternalID), du.Enabled, accountType
	if du.SID != "" {
		u.SID = du.SID
	}
	if du.EntraSID != "" {
		u.EntraSID = du.EntraSID
	}
	if before.Username == u.Username && before.Domain == u.Domain && before.AccountType == u.AccountType &&
		before.SID == u.SID && before.EntraSID == u.EntraSID && before.DisplayName == u.DisplayName &&
		before.Email == u.Email && before.Source == u.Source && deref(before.ExternalID) == du.ExternalID &&
		before.Enabled == u.Enabled {
		return u.ID, false, false, nil
	}
	u.UpdatedAt = now
	if err := a.Store.UpdateUser(ctx, u); err != nil {
		return "", false, false, err
	}
	return u.ID, false, true, nil
}

// adoptableUser returns the oldest user with the directory user's name that
// does not belong to another account.
func (a *App) adoptableUser(ctx context.Context, tenantID string, du directory.User) (*store.User, error) {
	users, err := a.Store.FindUsersByName(ctx, tenantID, du.Username, du.Domain)
	if err != nil {
		return nil, err
	}
	for i := range users {
		u := &users[i]
		if (du.SID == "" || u.SID == "" || u.SID == du.SID) && (du.EntraSID == "" || u.EntraSID == "" || u.EntraSID == du.EntraSID) {
			return u, nil
		}
	}
	return nil, store.ErrNotFound
}
