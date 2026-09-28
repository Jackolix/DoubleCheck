package app

import (
	"context"
	"encoding/json"
	"slices"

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

// Settings is a tenant's policy. It is stored as JSON in tenants.settings;
// missing fields take their defaults, so new settings need no migration.
type Settings struct {
	Enforcement            string          `json:"enforcement"`
	LocalAccounts          string          `json:"local_accounts"`
	SelfEnrollment         bool            `json:"self_enrollment"`
	AutoCreateUsers        bool            `json:"auto_create_users"`
	AllowedMethods         []string        `json:"allowed_methods"`
	LockoutThreshold       int             `json:"lockout_threshold"`
	LockoutMinutes         int             `json:"lockout_minutes"`
	Offline                OfflineSettings `json:"offline_login"`
	AutoRegistration       bool            `json:"auto_registration"`
	ClientHeartbeatMinutes int             `json:"client_heartbeat_minutes"`
}

type OfflineSettings struct {
	Enabled    bool `json:"enabled"`
	RequireTPM bool `json:"require_tpm"`
	MaxDays    int  `json:"max_days"`
}

// AllMethodTypes lists every supported method type.
var AllMethodTypes = []string{store.MethodTOTP, store.MethodYubiKeyTOTP, store.MethodYubiKeyHOTP, store.MethodYubiKeyOTP}

// DefaultSettings are used for new tenants and missing fields.
func DefaultSettings() Settings {
	return Settings{
		Enforcement:            EnforceAllUsers,
		LocalAccounts:          LocalIncluded,
		SelfEnrollment:         true,
		AutoCreateUsers:        true,
		AllowedMethods:         slices.Clone(AllMethodTypes),
		LockoutThreshold:       5,
		LockoutMinutes:         15,
		Offline:                OfflineSettings{Enabled: false, RequireTPM: true, MaxDays: 14},
		AutoRegistration:       false,
		ClientHeartbeatMinutes: 15,
	}
}

func parseSettings(raw string) Settings {
	s := DefaultSettings()
	if raw != "" {
		_ = json.Unmarshal([]byte(raw), &s)
	}
	return s
}

// MethodAllowed reports whether a method type may be used.
func (s Settings) MethodAllowed(t string) bool { return slices.Contains(s.AllowedMethods, t) }

// Validate checks settings entered by an admin.
func (s *Settings) Validate(mode config.Mode) error {
	switch s.Enforcement {
	case EnforceAllUsers, EnforceEnrolledOnly, EnforceDisabled:
	default:
		return Invalid("unknown enforcement mode %q", s.Enforcement)
	}
	switch s.LocalAccounts {
	case LocalIncluded, LocalPasswordOnly:
	default:
		return Invalid("unknown local account policy %q", s.LocalAccounts)
	}
	if len(s.AllowedMethods) == 0 {
		return Invalid("allow at least one method type")
	}
	for _, m := range s.AllowedMethods {
		if !slices.Contains(AllMethodTypes, m) {
			return Invalid("unknown method type %q", m)
		}
	}
	slices.Sort(s.AllowedMethods)
	s.AllowedMethods = slices.Compact(s.AllowedMethods)
	if s.LockoutThreshold < 1 || s.LockoutThreshold > 100 {
		return Invalid("lockout threshold must be between 1 and 100")
	}
	if s.LockoutMinutes < 1 || s.LockoutMinutes > 10080 {
		return Invalid("lockout duration must be between 1 minute and 7 days")
	}
	if s.Offline.MaxDays < 0 || s.Offline.MaxDays > 365 {
		return Invalid("offline login days must be between 0 and 365")
	}
	if s.ClientHeartbeatMinutes < 1 || s.ClientHeartbeatMinutes > 1440 {
		return Invalid("heartbeat interval must be between 1 and 1440 minutes")
	}
	if s.AutoRegistration && mode == config.ModeMulti {
		return Invalid("automatic registration is not available in multi-tenant mode; use enrollment tokens")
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
	if err := a.Store.UpdateTenant(ctx, t); err != nil {
		return Settings{}, err
	}
	a.audit(ctx, actor, Event{Type: "settings.updated", Outcome: OutcomeInfo, Message: "Settings changed",
		Details: map[string]any{"before": old, "after": s}})
	return s, nil
}
