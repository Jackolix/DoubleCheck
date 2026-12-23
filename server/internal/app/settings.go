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

// Where somebody signs in. A client that does not say (or cannot tell) sends
// neither.
const (
	PlaceComputer = "computer"       // the machine's own screen, or the console of its virtualization host
	PlaceRDP      = "remote_desktop" // a Remote Desktop session
)

const (
	maxPolicies       = 50
	maxPolicyGroups   = 50
	maxPolicyMachines = 500
)

// Settings is a tenant's configuration. It is stored as JSON in
// tenants.settings; missing fields take their defaults, so new settings need
// no migration.
//
// Enforcement, AllowedMethods, Offline, AtComputer and OverRDP are the
// default policy: they apply to every sign-in that no entry of Policies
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
	AtComputer             AskRule         `json:"at_computer"`
	OverRDP                AskRule         `json:"over_rdp"`
	Policies               []Policy        `json:"policies"`
	ClientHeartbeatMinutes int             `json:"client_heartbeat_minutes"`
	AutoUpdateClients      bool            `json:"auto_update_clients"`  // machines install the client of this server's version
	CheckServerUpdates     bool            `json:"check_server_updates"` // ask GitHub for new releases; in multi mode only the platform tenant's counts

	legacyAsk
}

// legacyAsk is how settings up to 2.7.0 said when to ask: one unlock rule, and
// whether Remote Desktop follows it ("same") or asks at every unlock
// ("always"). It is only read; parseSettings turns it into AskRules.
type legacyAsk struct {
	Unlock        *UnlockSettings `json:"unlock,omitempty"`
	RemoteDesktop string          `json:"remote_desktop,omitempty"`
}

func (l *legacyAsk) upgrade(atComputer, overRDP *AskRule) {
	if l.Unlock != nil {
		*atComputer = AskRule{SignIn: true, Unlock: *l.Unlock}
		*overRDP = *atComputer
		if l.RemoteDesktop == "always" {
			overRDP.Unlock.Mode = UnlockAlways
		}
	}
	*l = legacyAsk{}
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

// AskRule is when the second factor is asked at one place.
type AskRule struct {
	SignIn bool           `json:"sign_in"` // false: the password is enough here, also to unlock
	Unlock UnlockSettings `json:"unlock"`
}

// unlock is the rule for unlocking, which never asks where signing in does not.
func (r AskRule) unlock() UnlockSettings {
	if !r.SignIn {
		return UnlockSettings{Mode: UnlockNever, Minutes: r.Unlock.Minutes}
	}
	return r.Unlock
}

// Policy decides whether, where, how and how often the second factor is
// asked. It applies to the members of Groups, on Machines; an empty list does
// not restrict it, and one of the two is set. The first policy of
// Settings.Policies that matches a sign-in wins.
type Policy struct {
	ID             string          `json:"id"` // "" for the default policy
	Name           string          `json:"name"`
	Groups         []PolicyGroup   `json:"groups"`
	Machines       []PolicyMachine `json:"machines"`
	Enforcement    string          `json:"enforcement"`
	AllowedMethods []string        `json:"allowed_methods"`
	Offline        OfflineSettings `json:"offline_login"`
	AtComputer     AskRule         `json:"at_computer"`
	OverRDP        AskRule         `json:"over_rdp"`

	legacyAsk
}

// PolicyMachine is a machine a policy names. A machine that was removed stays
// in the list: without it the policy could apply to every machine.
type PolicyMachine struct {
	ID       string `json:"id"`
	Hostname string `json:"hostname"` // as of when the policy was saved
}

// asks reports whether signing in at a place asks for the second factor. When
// the place is not known, one that asks is enough.
func (p Policy) asks(place string) bool {
	switch place {
	case PlaceComputer:
		return p.AtComputer.SignIn
	case PlaceRDP:
		return p.OverRDP.SignIn
	default:
		return p.AtComputer.SignIn || p.OverRDP.SignIn
	}
}

// LegacyUnlock is the policy for clients up to 2.7.0. They know one unlock
// rule, for both places, and whether Remote Desktop asks at every unlock
// instead. Where that cannot express the policy, they ask more often, never
// less.
func (p Policy) LegacyUnlock() (unlock UnlockSettings, rdpAlways bool) {
	pc, rdp := p.AtComputer.unlock(), p.OverRDP.unlock()
	if rdp.Mode == UnlockAlways {
		return pc, pc.Mode != UnlockAlways
	}
	switch {
	case pc.Mode == UnlockAlways, rdp.Mode == UnlockNever:
		return pc, false
	case pc.Mode == UnlockNever:
		return rdp, false
	}
	pc.Minutes = min(pc.Minutes, rdp.Minutes)
	return pc, false
}

// PolicyGroup is a directory group: an Entra ID group's object ID or an
// Active Directory group's distinguished name.
type PolicyGroup struct {
	ID   string `json:"id"`
	Name string `json:"name"`
}

// DefaultPolicyName is shown for the settings that apply when no policy matches.
const DefaultPolicyName = "Default"

// AllMethodTypes lists every method type that users enroll here. Policies can
// also allow store.MethodMicrosoft, which is never on by default: it needs a
// setup at Microsoft (see microsoft.go).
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
		AtComputer:             AskRule{SignIn: true, Unlock: UnlockSettings{Mode: UnlockAlways, Minutes: 15}},
		OverRDP:                AskRule{SignIn: true, Unlock: UnlockSettings{Mode: UnlockAlways, Minutes: 15}},
		Policies:               []Policy{},
		ClientHeartbeatMinutes: 15,
		AutoUpdateClients:      true,
		CheckServerUpdates:     true,
	}
}

func parseSettings(raw string) Settings {
	s := DefaultSettings()
	if raw != "" {
		_ = json.Unmarshal([]byte(raw), &s)
	}
	s.legacyAsk.upgrade(&s.AtComputer, &s.OverRDP)
	for i := range s.Policies {
		p := &s.Policies[i]
		p.legacyAsk.upgrade(&p.AtComputer, &p.OverRDP)
	}
	if s.Policies == nil {
		s.Policies = []Policy{}
	}
	return s
}

// DefaultPolicy returns the policy for sign-ins that no other policy matches.
func (s Settings) DefaultPolicy() Policy {
	return Policy{Name: DefaultPolicyName, Enforcement: s.Enforcement, AllowedMethods: s.AllowedMethods,
		Offline: s.Offline, AtComputer: s.AtComputer, OverRDP: s.OverRDP}
}

// hasMember reports whether the policy applies to a member of the given
// directory groups (see GroupKey), on the machines it is for.
func (p Policy) hasMember(groups []string) bool {
	if len(p.Groups) == 0 {
		return len(p.Machines) > 0 // a policy without both would apply to everyone
	}
	return slices.ContainsFunc(p.Groups, func(g PolicyGroup) bool { return slices.Contains(groups, GroupKey(g.ID)) })
}

// onMachine reports whether the policy applies on a machine ("": on any).
func (p Policy) onMachine(id string) bool {
	return len(p.Machines) == 0 || slices.ContainsFunc(p.Machines, func(m PolicyMachine) bool { return m.ID == id })
}

// PolicyFor returns the policy for an account that is a member of the given
// directory groups on a machine: the first policy that matches both, or the
// default policy. Without a machine, policies for machines do not match.
func (s Settings) PolicyFor(groups []string, machineID string) Policy {
	for _, p := range s.Policies {
		if p.hasMember(groups) && p.onMachine(machineID) {
			return p
		}
	}
	return s.DefaultPolicy()
}

// machinePoliciesFor returns the policies that apply to a member of the given
// groups instead of PolicyFor(groups, ""), on the machines they name.
func (s Settings) machinePoliciesFor(groups []string) []Policy {
	var out []Policy
	for _, p := range s.Policies {
		if !p.hasMember(groups) {
			continue
		}
		if len(p.Machines) == 0 {
			break // comes first on every machine
		}
		out = append(out, p)
	}
	return out
}

// anyoneAsked reports whether some account could be asked for a second factor
// when it signs in on a machine at a place.
func (s Settings) anyoneAsked(machineID, place string) bool {
	for _, p := range s.Policies {
		if !p.onMachine(machineID) || len(p.Groups)+len(p.Machines) == 0 {
			continue
		}
		if p.asks(place) {
			return true
		}
		if len(p.Groups) == 0 {
			return false // applies to everyone on this machine
		}
	}
	return s.DefaultPolicy().asks(place)
}

// anyPolicyAllows reports whether some policy allows a method type.
func (s Settings) anyPolicyAllows(t string) bool {
	return s.DefaultPolicy().MethodAllowed(t) ||
		slices.ContainsFunc(s.Policies, func(p Policy) bool { return p.MethodAllowed(t) })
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
		if m != store.MethodMicrosoft && !slices.Contains(AllMethodTypes, m) {
			return Invalid("unknown method type %q", m)
		}
	}
	slices.Sort(p.AllowedMethods)
	p.AllowedMethods = slices.Compact(p.AllowedMethods)
	if p.Offline.MaxDays < 0 || p.Offline.MaxDays > 365 {
		return Invalid("offline login days must be between 0 and 365")
	}
	if err := p.AtComputer.Unlock.validate(); err != nil {
		return err
	}
	return p.OverRDP.Unlock.validate()
}

func (u *UnlockSettings) validate() error {
	switch u.Mode {
	case UnlockAlways, UnlockNever:
		if u.Minutes < 1 || u.Minutes > 1440 {
			u.Minutes = 15 // unused; keep a sensible value for when the mode changes
		}
	case UnlockAfterMinutes:
		if u.Minutes < 1 || u.Minutes > 1440 {
			return Invalid("the time before an unlock asks again must be between 1 and 1440 minutes")
		}
	default:
		return Invalid("unknown unlock mode %q", u.Mode)
	}
	return nil
}

// Validate checks settings entered by an admin.
func (s *Settings) Validate(mode config.Mode) error {
	def := s.DefaultPolicy()
	if err := def.validate(); err != nil {
		return err
	}
	s.AllowedMethods, s.AtComputer, s.OverRDP = def.AllowedMethods, def.AtComputer, def.OverRDP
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
		if len(p.Groups) == 0 && len(p.Machines) == 0 {
			return Invalid("policy %q needs at least one directory group or machine", p.Name)
		}
		if len(p.Groups) > maxPolicyGroups {
			return Invalid("policy %q has more than %d groups", p.Name, maxPolicyGroups)
		}
		if len(p.Machines) > maxPolicyMachines {
			return Invalid("policy %q has more than %d machines", p.Name, maxPolicyMachines)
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
		seen = map[string]bool{}
		machines := p.Machines[:0]
		for _, m := range p.Machines {
			if m.ID == "" || len(m.ID) > 64 {
				return Invalid("policy %q has a machine without an ID", p.Name)
			}
			if !seen[m.ID] {
				seen[m.ID] = true
				m.Hostname = truncate(m.Hostname, 256)
				machines = append(machines, m)
			}
		}
		p.Machines = machines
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
	if s.anyPolicyAllows(store.MethodMicrosoft) {
		if c, err := a.microsoftConfig(ctx, t.ID); err != nil {
			return Settings{}, err
		} else if c == nil {
			return Settings{}, Invalid("set up and turn on Microsoft MFA in the settings before a policy allows it")
		}
	}
	if err := a.nameMachines(ctx, t.ID, s.Policies); err != nil {
		return Settings{}, err
	}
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

// nameMachines stores the current names of the machines that policies name, to
// still show them after a machine was removed.
func (a *App) nameMachines(ctx context.Context, tenantID string, policies []Policy) error {
	if !slices.ContainsFunc(policies, func(p Policy) bool { return len(p.Machines) > 0 }) {
		return nil
	}
	names, err := a.Store.MachineHostnames(ctx, tenantID)
	if err != nil {
		return err
	}
	for _, p := range policies {
		for i, m := range p.Machines {
			if name, ok := names[m.ID]; ok {
				p.Machines[i].Hostname = name
			}
		}
	}
	return nil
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

// userPolicy returns the policy that applies to a user on a machine ("": on
// machines that no policy names). nil is an account DoubleCheck does not know
// yet.
func (a *App) userPolicy(ctx context.Context, s Settings, u *store.User, machineID string) (Policy, error) {
	groups, err := a.policyGroupsOf(ctx, s, u)
	if err != nil {
		return Policy{}, err
	}
	return s.PolicyFor(groups, machineID), nil
}

// policyGroupsOf returns the directory groups of a user that policies name.
func (a *App) policyGroupsOf(ctx context.Context, s Settings, u *store.User) ([]string, error) {
	if u == nil || len(s.Policies) == 0 {
		return nil, nil
	}
	return a.Store.ListUserGroups(ctx, u.TenantID, u.ID)
}
