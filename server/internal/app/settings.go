package app

import (
	"context"
	"encoding/json"
	"slices"
	"strings"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

// Enforcement modes.
const (
	EnforceAllUsers     = "all_users"
	EnforceEnrolledOnly = "enrolled_only"
	EnforceDisabled     = "disabled"
)

// Policies for local Windows accounts.
const (
	LocalIncluded     = "included"      // same rules as domain and Entra ID accounts
	LocalPasswordOnly = "password_only" // never asked for a second factor
)

// Policies for the local account that Windows LAPS manages.
const (
	LAPSPasswordOnly   = "password_only"   // the LAPS password is enough
	LAPSTechnicianCode = "technician_code" // the technician confirms with their own second factor
)

// When to ask for the second factor again at an unlock.
const (
	UnlockAlways       = "always"
	UnlockAfterMinutes = "after_minutes" // only when the last second factor is older than Minutes
	UnlockNever        = "never"
)

// How Remote Desktop sign-ins are treated.
const (
	RDPSame   = "same"   // like a sign-in at the machine
	RDPAlways = "always" // always ask, also at an unlock
)

const maxPolicies = 50

// Settings is a tenant's configuration. It is stored as JSON in
// tenants.settings; missing fields take their defaults, so new settings need
// no migration.
//
// Enforcement, AllowedMethods, Offline, Unlock and RemoteDesktop are the
// default policy: they apply to every account that no entry of Policies
// matches.
type Settings struct {
	Enforcement            string          `json:"enforcement"`
	LocalAccounts          string          `json:"local_accounts"`
	LAPSAccounts           string          `json:"laps_accounts"`
	SelfEnrollment         bool            `json:"self_enrollment"`
	SelfServiceMethods     bool            `json:"self_service_methods"` // users add more second factors after a code of one they have
	AutoCreateUsers        bool            `json:"auto_create_users"`
	EnrollmentLimit        EnrollmentLimit `json:"enrollment_limit"`
	AllowedMethods         []string        `json:"allowed_methods"`
	LockoutThreshold       int             `json:"lockout_threshold"`
	LockoutMinutes         int             `json:"lockout_minutes"`
	Offline                OfflineSettings `json:"offline_login"`
	Unlock                 UnlockSettings  `json:"unlock"`
	RemoteDesktop          string          `json:"remote_desktop"`
	Policies               []Policy        `json:"policies"`
	ClientHeartbeatMinutes int             `json:"client_heartbeat_minutes"`
	AutoUpdateClients      bool            `json:"auto_update_clients"` // machines install the client of this server's version
}

// EnrollmentLimit is how long users may put off setting up the second factor
// they need. Not enabled: without a limit.
type EnrollmentLimit struct {
	Enabled bool `json:"enabled"`
	Days    int  `json:"days"` // from the first time the user is asked; 0: right away
}

type OfflineSettings struct {
	Enabled    bool `json:"enabled"`
	RequireTPM bool `json:"require_tpm"`
	MaxDays    int  `json:"max_days"`
}

type UnlockSettings struct {
	Mode    string `json:"mode"`
	Minutes int    `json:"minutes"` // for UnlockAfterMinutes
}

// Policy decides whether, how and how often the second factor is asked. A
// policy with Groups applies to the members of those directory groups; the
// first policy of Settings.Policies that matches an account wins.
type Policy struct {
	ID             string          `json:"id"` // "" for the default policy
	Name           string          `json:"name"`
	Groups         []PolicyGroup   `json:"groups"`
	Enforcement    string          `json:"enforcement"`
	AllowedMethods []string        `json:"allowed_methods"`
	Offline        OfflineSettings `json:"offline_login"`
	Unlock         UnlockSettings  `json:"unlock"`
	RemoteDesktop  string          `json:"remote_desktop"`
}

// PolicyGroup is a directory group: an Entra ID group's object ID or an
// Active Directory group's distinguished name.
type PolicyGroup struct {
	ID   string `json:"id"`
	Name string `json:"name"`
}

// DefaultPolicyName is shown for the settings that apply when no policy matches.
const DefaultPolicyName = "Default"

// AllMethodTypes lists every supported method type.
var AllMethodTypes = []string{store.MethodTOTP, store.MethodYubiKeyTOTP, store.MethodYubiKeyHOTP, store.MethodYubiKeyOTP}

// DefaultSettings are used for new tenants and missing fields.
func DefaultSettings() Settings {
	return Settings{
		Enforcement:            EnforceAllUsers,
		LocalAccounts:          LocalIncluded,
		LAPSAccounts:           LAPSPasswordOnly,
		SelfEnrollment:         true,
		SelfServiceMethods:     false,
		AutoCreateUsers:        true,
		EnrollmentLimit:        EnrollmentLimit{Enabled: false, Days: 14},
		AllowedMethods:         slices.Clone(AllMethodTypes),
		LockoutThreshold:       5,
		LockoutMinutes:         15,
		Offline:                OfflineSettings{Enabled: false, RequireTPM: true, MaxDays: 14},
		Unlock:                 UnlockSettings{Mode: UnlockAlways, Minutes: 15},
		RemoteDesktop:          RDPSame,
		Policies:               []Policy{},
		ClientHeartbeatMinutes: 15,
		AutoUpdateClients:      false,
	}
}

func parseSettings(raw string) Settings {
	s := DefaultSettings()
	if raw != "" {
		_ = json.Unmarshal([]byte(raw), &s)
	}
	if s.Policies == nil {
		s.Policies = []Policy{}
	}
	return s
}

// DefaultPolicy returns the policy for accounts that no group policy matches.
func (s Settings) DefaultPolicy() Policy {
	return Policy{Name: DefaultPolicyName, Enforcement: s.Enforcement, AllowedMethods: s.AllowedMethods,
		Offline: s.Offline, Unlock: s.Unlock, RemoteDesktop: s.RemoteDesktop}
}

// PolicyFor returns the policy of an account that is a member of the given
// directory groups (see GroupKey): the first group policy that names one of
// them, or the default policy.
func (s Settings) PolicyFor(groups []string) Policy {
	if len(groups) > 0 {
		for _, p := range s.Policies {
			for _, g := range p.Groups {
				if slices.Contains(groups, GroupKey(g.ID)) {
					return p
				}
			}
		}
	}
	return s.DefaultPolicy()
}

// GroupKey is how directory group IDs are compared and stored: distinguished
// names and object IDs are both case-insensitive.
func GroupKey(id string) string { return strings.ToLower(strings.TrimSpace(id)) }

// policyGroups returns the keys of all groups that policies refer to.
func (s Settings) policyGroups() []string {
	var keys []string
	for _, p := range s.Policies {
		for _, g := range p.Groups {
			if k := GroupKey(g.ID); !slices.Contains(keys, k) {
				keys = append(keys, k)
			}
		}
	}
	return keys
}

// MethodAllowed reports whether a method type may be used.
func (p Policy) MethodAllowed(t string) bool { return slices.Contains(p.AllowedMethods, t) }

// validate checks the settings a policy consists of and tidies them.
func (p *Policy) validate() error {
	switch p.Enforcement {
	case EnforceAllUsers, EnforceEnrolledOnly, EnforceDisabled:
	default:
		return Invalid("unknown enforcement mode %q", p.Enforcement)
	}
	if len(p.AllowedMethods) == 0 {
		return Invalid("allow at least one method type")
	}
	for _, m := range p.AllowedMethods {
		if !slices.Contains(AllMethodTypes, m) {
			return Invalid("unknown method type %q", m)
		}
	}
	slices.Sort(p.AllowedMethods)
	p.AllowedMethods = slices.Compact(p.AllowedMethods)
	if p.Offline.MaxDays < 0 || p.Offline.MaxDays > 365 {
		return Invalid("offline login days must be between 0 and 365")
	}
	switch p.Unlock.Mode {
	case UnlockAlways, UnlockNever:
	case UnlockAfterMinutes:
		if p.Unlock.Minutes < 1 || p.Unlock.Minutes > 1440 {
			return Invalid("the time before an unlock asks again must be between 1 and 1440 minutes")
		}
	default:
		return Invalid("unknown unlock mode %q", p.Unlock.Mode)
	}
	if p.Unlock.Mode != UnlockAfterMinutes && (p.Unlock.Minutes < 1 || p.Unlock.Minutes > 1440) {
		p.Unlock.Minutes = 15 // unused; keep a sensible value for when the mode changes
	}
	switch p.RemoteDesktop {
	case RDPSame, RDPAlways:
	default:
		return Invalid("unknown Remote Desktop mode %q", p.RemoteDesktop)
	}
	return nil
}

// Validate checks settings entered by an admin.
func (s *Settings) Validate(mode config.Mode) error {
	def := s.DefaultPolicy()
	if err := def.validate(); err != nil {
		return err
	}
	s.AllowedMethods, s.Unlock = def.AllowedMethods, def.Unlock
	switch s.LocalAccounts {
	case LocalIncluded, LocalPasswordOnly:
	default:
		return Invalid("unknown local account policy %q", s.LocalAccounts)
	}
	switch s.LAPSAccounts {
	case LAPSPasswordOnly, LAPSTechnicianCode:
	default:
		return Invalid("unknown LAPS account policy %q", s.LAPSAccounts)
	}
	if s.LockoutThreshold < 1 || s.LockoutThreshold > 100 {
		return Invalid("lockout threshold must be between 1 and 100")
	}
	if s.LockoutMinutes < 1 || s.LockoutMinutes > 10080 {
		return Invalid("lockout duration must be between 1 minute and 7 days")
	}
	if s.EnrollmentLimit.Days < 0 || s.EnrollmentLimit.Days > 365 {
		return Invalid("the days users may put off the setup must be between 0 and 365")
	}
	if s.ClientHeartbeatMinutes < 1 || s.ClientHeartbeatMinutes > 1440 {
		return Invalid("heartbeat interval must be between 1 and 1440 minutes")
	}
	return s.validatePolicies()
}

func (s *Settings) validatePolicies() error {
	if s.Policies == nil {
		s.Policies = []Policy{}
	}
	if len(s.Policies) > maxPolicies {
		return Invalid("at most %d policies", maxPolicies)
	}
	ids, names := map[string]bool{}, map[string]bool{}
	for i := range s.Policies {
		p := &s.Policies[i]
		p.Name = strings.TrimSpace(p.Name)
		if p.Name == "" || len(p.Name) > 128 {
			return Invalid("every policy needs a name of up to 128 characters")
		}
		if names[strings.ToLower(p.Name)] || strings.EqualFold(p.Name, DefaultPolicyName) {
			return Invalid("there is already a policy named %q", p.Name)
		}
		names[strings.ToLower(p.Name)] = true
		if p.ID == "" || ids[p.ID] {
			p.ID = newID()
		}
		ids[p.ID] = true
		if len(p.Groups) == 0 {
			return Invalid("policy %q needs at least one directory group", p.Name)
		}
		if len(p.Groups) > 50 {
			return Invalid("policy %q has more than 50 groups", p.Name)
		}
		seen := map[string]bool{}
		groups := p.Groups[:0]
		for _, g := range p.Groups {
			g.ID, g.Name = strings.TrimSpace(g.ID), strings.TrimSpace(g.Name)
			if g.ID == "" || len(g.ID) > 1024 {
				return Invalid("policy %q has a group without an ID", p.Name)
			}
			if g.Name == "" {
				g.Name = g.ID
			}
			if !seen[GroupKey(g.ID)] {
				seen[GroupKey(g.ID)] = true
				groups = append(groups, g)
			}
		}
		p.Groups = groups
		if err := p.validate(); err != nil {
			return Invalid("policy %q: %s", p.Name, err.Error())
		}
	}
	return nil
}

// GetSettings returns a tenant's settings.
func (a *App) GetSettings(ctx context.Context, tenantID string) (Settings, error) {
	t, err := a.Store.GetTenant(ctx, tenantID)
	if err != nil {
		return Settings{}, err
	}
	return parseSettings(t.Settings), nil
}

// UpdateSettings validates and stores settings.
func (a *App) UpdateSettings(ctx context.Context, actor Actor, s Settings) (Settings, error) {
	if err := s.Validate(a.Mode()); err != nil {
		return Settings{}, err
	}
	t, err := a.Store.GetTenant(ctx, actor.TenantID)
	if err != nil {
		return Settings{}, err
	}
	old := parseSettings(t.Settings)
	raw, _ := json.Marshal(s)
	t.Settings, t.UpdatedAt = string(raw), a.now()
	if err := a.Store.SetTenantSettings(ctx, t.ID, t.Settings, t.UpdatedAt); err != nil {
		return Settings{}, err
	}
	// Without a limit nobody's time runs: setting one again starts it anew.
	if old.EnrollmentLimit.Enabled && !s.EnrollmentLimit.Enabled {
		if err := a.Store.DeleteEnrollmentPrompts(ctx, t.ID); err != nil {
			return Settings{}, err
		}
	}
	a.audit(ctx, actor, Event{Type: "settings.updated", Outcome: OutcomeInfo, Message: "Settings changed",
		Details: map[string]any{"before": old, "after": s}})
	// Members of a group that a policy names for the first time are read by
	// directory sync; do not make the administrator wait for the next run.
	before := old.policyGroups()
	for _, g := range s.policyGroups() {
		if !slices.Contains(before, g) {
			a.syncForPolicies(ctx, actor)
			break
		}
	}
	return s, nil
}

// syncForPolicies starts a directory sync if a directory is set up.
func (a *App) syncForPolicies(ctx context.Context, actor Actor) {
	c, err := a.Store.GetDirectoryConfig(ctx, actor.TenantID)
	if err != nil || c.Provider == ProviderNone || c.Secret == nil {
		return
	}
	if _, err := a.StartDirectorySync(ctx, actor); err != nil {
		a.Log.Debug("directory sync after a policy change not started", "err", err)
	}
}

// userPolicy returns the policy that applies to a user; nil is an account
// DoubleCheck does not know yet.
func (a *App) userPolicy(ctx context.Context, s Settings, u *store.User) (Policy, error) {
	if u == nil || len(s.Policies) == 0 {
		return s.DefaultPolicy(), nil
	}
	groups, err := a.Store.ListUserGroups(ctx, u.TenantID, u.ID)
	if err != nil {
		return Policy{}, err
	}
	return s.PolicyFor(groups), nil
}
