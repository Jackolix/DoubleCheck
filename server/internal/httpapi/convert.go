package httpapi

import (
	"context"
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

func toAdminInfo(a *app.AdminInfo) api.Admin {
	out := toAdmin(&a.Admin)
	out.Role = api.AdminRole(a.Role)
	if a.Shared {
		out.Shared = ptr(true)
	}
	if a.Primary {
		out.Primary = ptr(true)
	}
	if a.Tenants != nil {
		ts := make([]api.TenantAccess, len(a.Tenants))
		for i, t := range a.Tenants {
			ts[i] = api.TenantAccess{TenantId: t.TenantID, Slug: t.Slug, Name: t.Name, Role: api.TenantRole(t.Role), Enabled: t.Enabled}
		}
		out.Tenants = &ts
	}
	return out
}

func toAdminInfos(as []app.AdminInfo) []api.Admin {
	out := make([]api.Admin, len(as))
	for i := range as {
		out[i] = toAdminInfo(&as[i])
	}
	return out
}

func toGrants(gs *[]api.TenantGrant) *[]app.TenantGrant {
	if gs == nil {
		return nil
	}
	out := make([]app.TenantGrant, len(*gs))
	for i, g := range *gs {
		out[i] = app.TenantGrant{TenantID: g.TenantId.String(), Role: string(g.Role)}
	}
	return &out
}

func toTenant(t *store.Tenant) api.Tenant {
	return api.Tenant{Id: t.ID, Slug: t.Slug, Name: t.Name, Kind: api.TenantKind(t.Kind), Enabled: t.Enabled}
}

func toTenantSummary(t *store.TenantStats) api.TenantSummary {
	return api.TenantSummary{Id: t.ID, Slug: t.Slug, Name: t.Name, Kind: api.TenantSummaryKind(t.Kind), Enabled: t.Enabled,
		UserCount: t.UserCount, MachineCount: t.MachineCount, CreatedAt: t.CreatedAt}
}

func (h *Handler) toMe(ctx context.Context, s *app.AdminSession) (api.Me, error) {
	choices, err := h.app.TenantChoices(ctx, s)
	if err != nil {
		return api.Me{}, err
	}
	ts := make([]api.TenantAccess, len(choices))
	for i, t := range choices {
		ts[i] = api.TenantAccess{TenantId: t.ID, Slug: t.Slug, Name: t.Name, Role: api.TenantRole(t.Role), Enabled: t.Enabled}
	}
	return api.Me{Admin: toAdmin(s.Admin), Tenant: toTenant(s.Tenant), Role: api.AdminRole(s.Role), Tenants: ts,
		Mode: api.DeploymentMode(h.app.Mode())}, nil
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

// toMachine converts a machine; s are the settings of its tenant.
func (h *Handler) toMachine(m *store.Machine, s app.Settings) api.Machine {
	out := api.Machine{Id: m.ID, MachineGuid: m.MachineGUID, Hostname: m.Hostname, OsVersion: m.OSVersion,
		ClientVersion: m.ClientVersion, Outdated: app.ClientOutdated(m.ClientVersion), IpAddress: m.IPAddress, Enabled: m.Enabled, Notes: m.Notes,
		RegisteredVia: m.RegisteredVia, TpmAvailable: &m.TPMAvailable, ClockSkewSeconds: m.ClockSkewSeconds,
		RecoveryCodeAt: m.RecoveryCodeAt, LastSeenAt: m.LastSeenAt, CreatedAt: m.CreatedAt,
		UpdateState: api.ClientUpdateState(h.app.UpdateState(m, s))}
	if out.UpdateState == app.UpdateFailed {
		out.UpdateError, out.UpdateFailedAt = strPtr(m.UpdateError), m.UpdateFailedAt
	}
	return out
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

// toSettings converts settings for the console. members holds the number of
// users per directory group (see app.GroupKey) as of the last sync, hostnames
// the names of the registered machines by ID.
func toSettings(s app.Settings, members map[string]int, hostnames map[string]string) api.Settings {
	def := toPolicy(s.DefaultPolicy(), nil, nil)
	out := api.Settings{Enforcement: def.Enforcement, AllowedMethods: def.AllowedMethods, OfflineLogin: def.OfflineLogin,
		AtComputer: def.AtComputer, OverRdp: def.OverRdp, Policies: []api.Policy{},
		LocalAccounts: api.LocalAccountPolicy(s.LocalAccounts), LapsAccounts: api.LapsAccountPolicy(s.LAPSAccounts),
		SelfEnrollment: s.SelfEnrollment, SelfServiceMethods: s.SelfServiceMethods, AutoCreateUsers: s.AutoCreateUsers,
		EnrollmentLimit:  api.EnrollmentLimit{Enabled: s.EnrollmentLimit.Enabled, Days: s.EnrollmentLimit.Days},
		LockoutThreshold: s.LockoutThreshold,
		LockoutMinutes:   s.LockoutMinutes, ClientHeartbeatMinutes: s.ClientHeartbeatMinutes, AutoUpdateClients: s.AutoUpdateClients}
	for _, p := range s.Policies {
		out.Policies = append(out.Policies, toPolicy(p, members, hostnames))
	}
	return out
}

func toPolicy(p app.Policy, members map[string]int, hostnames map[string]string) api.Policy {
	out := api.Policy{Id: p.ID, Name: p.Name, Groups: []api.PolicyGroup{}, Machines: []api.PolicyMachine{}, Enforcement: api.Enforcement(p.Enforcement),
		AllowedMethods: []api.MethodType{},
		OfflineLogin:   api.OfflineLogin{Enabled: p.Offline.Enabled, RequireTpm: p.Offline.RequireTPM, MaxDays: p.Offline.MaxDays},
		AtComputer:     toAskRule(p.AtComputer), OverRdp: toAskRule(p.OverRDP)}
	for _, m := range p.AllowedMethods {
		out.AllowedMethods = append(out.AllowedMethods, api.MethodType(m))
	}
	for _, g := range p.Groups {
		out.Groups = append(out.Groups, api.PolicyGroup{Id: g.ID, Name: g.Name, MemberCount: ptr(members[app.GroupKey(g.ID)])})
	}
	for _, m := range p.Machines {
		pm := api.PolicyMachine{Id: m.ID, Hostname: m.Hostname}
		if name, ok := hostnames[m.ID]; ok {
			pm.Hostname = name
		} else if hostnames != nil {
			pm.Removed = ptr(true)
		}
		out.Machines = append(out.Machines, pm)
	}
	return out
}

func toAskRule(r app.AskRule) api.AskRule {
	return api.AskRule{SignIn: r.SignIn, Unlock: api.Unlock{Mode: api.UnlockMode(r.Unlock.Mode), Minutes: r.Unlock.Minutes}}
}

func fromAskRule(r api.AskRule) app.AskRule {
	return app.AskRule{SignIn: r.SignIn, Unlock: app.UnlockSettings{Mode: string(r.Unlock.Mode), Minutes: r.Unlock.Minutes}}
}

func fromPolicy(in api.Policy) app.Policy {
	p := app.Policy{ID: in.Id, Name: in.Name, Enforcement: string(in.Enforcement),
		Offline:    app.OfflineSettings{Enabled: in.OfflineLogin.Enabled, RequireTPM: in.OfflineLogin.RequireTpm, MaxDays: in.OfflineLogin.MaxDays},
		AtComputer: fromAskRule(in.AtComputer), OverRDP: fromAskRule(in.OverRdp)}
	for _, m := range in.AllowedMethods {
		p.AllowedMethods = append(p.AllowedMethods, string(m))
	}
	for _, g := range in.Groups {
		p.Groups = append(p.Groups, app.PolicyGroup{ID: g.Id, Name: g.Name})
	}
	for _, m := range in.Machines {
		p.Machines = append(p.Machines, app.PolicyMachine{ID: m.Id, Hostname: m.Hostname})
	}
	return p
}

func fromSettings(in api.Settings) app.Settings {
	def := fromPolicy(api.Policy{Enforcement: in.Enforcement, AllowedMethods: in.AllowedMethods, OfflineLogin: in.OfflineLogin,
		AtComputer: in.AtComputer, OverRdp: in.OverRdp})
	s := app.Settings{Enforcement: def.Enforcement, AllowedMethods: def.AllowedMethods, Offline: def.Offline,
		AtComputer: def.AtComputer, OverRDP: def.OverRDP, LocalAccounts: string(in.LocalAccounts), LAPSAccounts: string(in.LapsAccounts),
		SelfEnrollment: in.SelfEnrollment, SelfServiceMethods: in.SelfServiceMethods, AutoCreateUsers: in.AutoCreateUsers,
		EnrollmentLimit:  app.EnrollmentLimit{Enabled: in.EnrollmentLimit.Enabled, Days: in.EnrollmentLimit.Days},
		LockoutThreshold: in.LockoutThreshold,
		LockoutMinutes:   in.LockoutMinutes, ClientHeartbeatMinutes: in.ClientHeartbeatMinutes, AutoUpdateClients: in.AutoUpdateClients,
		CheckServerUpdates: deref(in.CheckServerUpdates)}
	for _, p := range in.Policies {
		s.Policies = append(s.Policies, fromPolicy(p))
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
		LockoutDurationMinutes: c.LockoutMinutes, HeartbeatMinutes: c.ClientHeartbeatMinutes,
		ComputerSignIn: c.ComputerSignIn, RdpSignIn: c.RDPSignIn}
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
