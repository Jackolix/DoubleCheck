package httpapi

import (
	"encoding/json"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/api"
	"github.com/Jackolix/DoubleCheck/server/internal/app"
	"github.com/Jackolix/DoubleCheck/server/internal/directory"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

func ptr[T any](v T) *T { return &v }

func strPtr(s string) *string {
	if s == "" {
		return nil
	}
	return &s
}

func deref[T any](p *T) T {
	var zero T
	if p == nil {
		return zero
	}
	return *p
}

func toAdmin(a *store.Admin) api.Admin {
	return api.Admin{Id: a.ID, Email: a.Email, Name: a.Name, Role: api.AdminRole(a.Role), MfaEnabled: a.MFAEnabled,
		Disabled: a.Disabled, LastLoginAt: a.LastLoginAt, CreatedAt: a.CreatedAt}
}

func toAdmins(as []store.Admin) []api.Admin {
	out := make([]api.Admin, len(as))
	for i := range as {
		out[i] = toAdmin(&as[i])
	}
	return out
}

func toTenant(t *store.Tenant) api.Tenant {
	return api.Tenant{Id: t.ID, Slug: t.Slug, Name: t.Name, Kind: api.TenantKind(t.Kind), Enabled: t.Enabled}
}

func toTenantSummary(t *store.TenantStats) api.TenantSummary {
	return api.TenantSummary{Id: t.ID, Slug: t.Slug, Name: t.Name, Kind: api.TenantSummaryKind(t.Kind), Enabled: t.Enabled,
		UserCount: t.UserCount, MachineCount: t.MachineCount, CreatedAt: t.CreatedAt}
}

func (h *Handler) toMe(s *app.AdminSession) api.Me {
	return api.Me{Admin: toAdmin(s.Admin), Tenant: toTenant(s.Tenant), Mode: api.DeploymentMode(h.app.Mode())}
}

func toUser(u *store.UserWithCounts) api.User {
	return api.User{Id: u.ID, Username: u.Username, Domain: u.Domain, AccountType: api.AccountType(u.AccountType),
		MachineId: u.MachineID, Sid: u.SID, EntraSid: u.EntraSID, DisplayName: u.DisplayName, Email: u.Email,
		Source: api.UserSource(u.Source), Enabled: u.Enabled, MfaExempt: u.MFAExempt, Enrolled: u.ActiveMethods > 0,
		MethodCount: u.MethodCount, FailedAttempts: u.FailedAttempts, LockedUntil: lockedUntil(u.LockedUntil),
		LastLoginAt: u.LastLoginAt, CreatedAt: u.CreatedAt, UpdatedAt: u.UpdatedAt}
}

// lockedUntil hides lock times that have passed.
func lockedUntil(t *time.Time) *time.Time {
	if t == nil || !t.After(time.Now()) {
		return nil
	}
	return t
}

func toMethod(m *store.Method) api.Method {
	return api.Method{Id: m.ID, Type: api.MethodType(m.Type), Name: m.Name, Status: api.MethodStatus(m.Status),
		Primary: m.IsPrimary, AllowOffline: m.AllowOffline, TouchPolicy: api.TouchPolicy(m.TouchPolicy),
		YubikeyPublicId: m.YubiKeyPublicID, CreatedAt: m.CreatedAt, VerifiedAt: m.VerifiedAt, LastUsedAt: m.LastUsedAt}
}

func toMachine(m *store.Machine) api.Machine {
	return api.Machine{Id: m.ID, MachineGuid: m.MachineGUID, Hostname: m.Hostname, OsVersion: m.OSVersion,
		ClientVersion: m.ClientVersion, IpAddress: m.IPAddress, Enabled: m.Enabled, Notes: m.Notes,
		RegisteredVia: m.RegisteredVia, TpmAvailable: &m.TPMAvailable, LastSeenAt: m.LastSeenAt, CreatedAt: m.CreatedAt}
}

func toToken(t *store.EnrollmentToken) api.EnrollmentToken {
	return api.EnrollmentToken{Id: t.ID, Name: t.Name, Prefix: t.Prefix, MaxUses: t.MaxUses, Uses: t.Uses,
		ExpiresAt: t.ExpiresAt, Enabled: t.Enabled, CreatedAt: t.CreatedAt, CreatedBy: &t.CreatedBy}
}

func toAuditEvent(e *store.AuditEvent) api.AuditEvent {
	out := api.AuditEvent{Id: e.ID, At: e.At, Type: e.Type, Outcome: api.AuditOutcome(e.Outcome),
		ActorType: api.AuditEventActorType(e.ActorType), ActorId: e.ActorID, ActorName: e.ActorName, UserId: e.UserID,
		UserName: e.UserName, MachineId: e.MachineID, MachineName: e.MachineName, Ip: e.IP, Message: e.Message}
	var details map[string]any
	if json.Unmarshal([]byte(e.Details), &details) == nil && len(details) > 0 {
		out.Details = &details
	}
	return out
}

func toAuditEvents(es []store.AuditEvent) []api.AuditEvent {
	out := make([]api.AuditEvent, len(es))
	for i := range es {
		out[i] = toAuditEvent(&es[i])
	}
	return out
}

func toSettings(s app.Settings) api.Settings {
	out := api.Settings{Enforcement: api.Enforcement(s.Enforcement), LocalAccounts: api.LocalAccountPolicy(s.LocalAccounts),
		SelfEnrollment: s.SelfEnrollment, AutoCreateUsers: s.AutoCreateUsers, LockoutThreshold: s.LockoutThreshold, LockoutMinutes: s.LockoutMinutes,
		AutoRegistration: s.AutoRegistration, ClientHeartbeatMinutes: s.ClientHeartbeatMinutes}
	for _, m := range s.AllowedMethods {
		out.AllowedMethods = append(out.AllowedMethods, api.MethodType(m))
	}
	out.OfflineLogin.Enabled, out.OfflineLogin.RequireTpm, out.OfflineLogin.MaxDays = s.Offline.Enabled, s.Offline.RequireTPM, s.Offline.MaxDays
	return out
}

func fromSettings(in api.Settings) app.Settings {
	s := app.Settings{Enforcement: string(in.Enforcement), LocalAccounts: string(in.LocalAccounts), SelfEnrollment: in.SelfEnrollment,
		AutoCreateUsers: in.AutoCreateUsers, LockoutThreshold: in.LockoutThreshold, LockoutMinutes: in.LockoutMinutes,
		AutoRegistration: in.AutoRegistration, ClientHeartbeatMinutes: in.ClientHeartbeatMinutes,
		Offline: app.OfflineSettings{Enabled: in.OfflineLogin.Enabled, RequireTPM: in.OfflineLogin.RequireTpm, MaxDays: in.OfflineLogin.MaxDays}}
	for _, m := range in.AllowedMethods {
		s.AllowedMethods = append(s.AllowedMethods, string(m))
	}
	return s
}

func toDirectoryRun(r *store.DirectoryRun) api.DirectoryRun {
	out := api.DirectoryRun{Id: r.ID, Status: api.DirectoryRunStatus(r.Status), Trigger: api.DirectoryRunTrigger(r.Trigger),
		StartedAt: r.StartedAt, FinishedAt: r.FinishedAt, Created: r.Created, Updated: r.Updated, Disabled: r.Disabled,
		Errors: []string{}}
	_ = json.Unmarshal([]byte(r.Errors), &out.Errors)
	if out.Errors == nil {
		out.Errors = []string{}
	}
	return out
}

func toDirectoryConfig(ds *app.DirectorySettings) api.DirectoryConfig {
	out := api.DirectoryConfig{Provider: api.DirectoryProvider(ds.Provider), Enabled: ds.Enabled,
		IntervalMinutes: ds.IntervalMinutes, DisableMissing: ds.DisableMissing, HasSecret: ds.HasSecret}
	if ds.Provider == app.ProviderLDAP || ds.LDAP.URL != "" {
		l := ds.LDAP
		out.Ldap = &api.LdapConfig{Url: l.URL, BindDn: l.BindDN, BaseDn: l.BaseDN, UserFilter: l.UserFilter,
			GroupDn: strPtr(l.GroupDN), Domain: l.Domain, InsecureSkipVerify: l.InsecureSkipVerify}
	}
	if ds.Provider == app.ProviderEntra || ds.Entra.TenantID != "" {
		e := ds.Entra
		groups := e.GroupIDs
		if groups == nil {
			groups = []string{}
		}
		out.Entra = &api.EntraConfig{TenantId: e.TenantID, ClientId: e.ClientID, GroupIds: groups, Domain: e.Domain}
	}
	if ds.LastRun != nil {
		out.LastRun = ptr(toDirectoryRun(ds.LastRun))
	}
	return out
}

func fromDirectoryInput(in *api.DirectoryConfigInput) app.DirectorySettings {
	ds := app.DirectorySettings{Provider: string(in.Provider), Enabled: in.Enabled, IntervalMinutes: in.IntervalMinutes,
		DisableMissing: in.DisableMissing, Secret: in.Secret}
	if l := in.Ldap; l != nil {
		ds.LDAP = app.LDAPSettings{URL: l.Url, BindDN: l.BindDn, BaseDN: l.BaseDn, UserFilter: l.UserFilter,
			GroupDN: deref(l.GroupDn), Domain: l.Domain, InsecureSkipVerify: l.InsecureSkipVerify}
	}
	if e := in.Entra; e != nil {
		ds.Entra = app.EntraSettings{TenantID: e.TenantId, ClientID: e.ClientId, GroupIDs: e.GroupIds, Domain: e.Domain}
	}
	return ds
}

func toDirectoryUsers(us []directory.User) []struct {
	DisplayName string `json:"display_name"`
	Domain      string `json:"domain"`
	Email       string `json:"email"`
	Username    string `json:"username"`
} {
	out := make([]struct {
		DisplayName string `json:"display_name"`
		Domain      string `json:"domain"`
		Email       string `json:"email"`
		Username    string `json:"username"`
	}, len(us))
	for i, u := range us {
		out[i].DisplayName, out[i].Domain, out[i].Email, out[i].Username = u.DisplayName, u.Domain, u.Email, u.Username
	}
	return out
}

func clientConfig(c app.ClientConfig) api.ClientConfig {
	return api.ClientConfig{TwofaEnforcement: api.Enforcement(c.Enforcement), OfflineEnabled: c.OfflineEnabled,
		OfflineRequireTpm: c.OfflineRequireTPM, OfflineMaxDays: c.OfflineMaxDays, MaxOtpAttempts: c.LockoutThreshold,
		LockoutDurationMinutes: c.LockoutMinutes, HeartbeatMinutes: c.ClientHeartbeatMinutes}
}

func pageArgs(page, size *int) (offset, limit, p, s int) {
	p, s = 1, 50
	if page != nil && *page > 0 {
		p = *page
	}
	if size != nil && *size > 0 && *size <= 200 {
		s = *size
	}
	return (p - 1) * s, s, p, s
}
