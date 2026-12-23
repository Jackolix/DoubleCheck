package httpapi

import (
	"context"

	openapi_types "github.com/oapi-codegen/runtime/types"

	"github.com/Jackolix/DoubleCheck/server/internal/api"
	"github.com/Jackolix/DoubleCheck/server/internal/app"
	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

// ------------------------------------------------------------- dashboard

func (h *Handler) GetStats(ctx context.Context, _ api.GetStatsRequestObject) (api.GetStatsResponseObject, error) {
	s, err := h.app.GetStats(ctx, actor(ctx))
	if err != nil {
		return nil, err
	}
	out := api.Stats{UsersTotal: s.Users.Total, UsersEnrolled: s.Users.Enrolled, UsersLocked: s.Users.Locked,
		UsersExempt: s.Users.Exempt, UsersDisabled: s.Users.Disabled,
		MachinesTotal: s.Machines.Total, MachinesBlocked: s.Machines.Blocked, MachinesSeen24h: s.Machines.Recent,
		MachinesInactive: s.Machines.Inactive, MachinesWithRecoveryCode: s.Machines.RecoveryCode,
		MachinesWithOfflineSignIn: s.Machines.OfflineSignIn, MachinesOutdated: s.Outdated, AuthSuccess24h: s.Success24h,
		AuthFailure24h: s.Failure24h, RecentEvents: toAuditEvents(s.RecentEvents)}
	for _, d := range s.Daily {
		out.AuthDaily = append(out.AuthDaily, struct {
			Date    openapi_types.Date `json:"date"`
			Failure int                `json:"failure"`
			Success int                `json:"success"`
		}{Date: openapi_types.Date{Time: d.Date}, Failure: d.Failure, Success: d.Success})
	}
	return api.GetStats200JSONResponse(out), nil
}

// ----------------------------------------------------------------- users

func (h *Handler) ListUsers(ctx context.Context, req api.ListUsersRequestObject) (api.ListUsersResponseObject, error) {
	offset, limit, page, size := pageArgs(req.Params.Page, req.Params.PageSize)
	f := store.UserFilter{Query: deref(req.Params.Q), Offset: offset, Limit: limit}
	if req.Params.Status != nil {
		f.Status = string(*req.Params.Status)
	}
	f.AccountType = string(deref(req.Params.AccountType))
	users, total, err := h.app.ListUsers(ctx, actor(ctx), f)
	if err != nil {
		return nil, err
	}
	items := make([]api.User, len(users))
	for i := range users {
		items[i] = toUser(&users[i])
	}
	return api.ListUsers200JSONResponse{Items: items, Total: total, Page: page, PageSize: size}, nil
}

func (h *Handler) CreateUser(ctx context.Context, req api.CreateUserRequestObject) (api.CreateUserResponseObject, error) {
	b := req.Body
	u, err := h.app.CreateUser(ctx, actor(ctx), app.UserInput{Username: b.Username, Domain: b.Domain,
		DisplayName: deref(b.DisplayName), Email: deref(b.Email), MFAExempt: deref(b.MfaExempt)})
	if err != nil {
		return nil, err
	}
	return api.CreateUser201JSONResponse(toUser(&store.UserWithCounts{User: *u})), nil
}

func (h *Handler) GetUser(ctx context.Context, req api.GetUserRequestObject) (api.GetUserResponseObject, error) {
	d, err := h.app.GetUser(ctx, actor(ctx), req.UserId.String())
	if err != nil {
		return nil, err
	}
	u := toUser(d.User)
	out := api.UserDetail{Id: u.Id, Username: u.Username, Domain: u.Domain, AccountType: u.AccountType,
		MachineId: u.MachineId, Sid: u.Sid, EntraSid: u.EntraSid, DisplayName: u.DisplayName, Email: u.Email,
		Source: u.Source, Enabled: u.Enabled, MfaExempt: u.MfaExempt, Enrolled: u.Enrolled, MethodCount: u.MethodCount,
		FailedAttempts: u.FailedAttempts, LockedUntil: u.LockedUntil, LastLoginAt: u.LastLoginAt, CreatedAt: u.CreatedAt,
		UpdatedAt: u.UpdatedAt, Methods: []api.Method{}, OfflineGrants: []api.OfflineGrant{}}
	out.Policy.Id, out.Policy.Name = d.Policy.ID, d.Policy.Name
	out.MachinePolicies = []struct {
		Id   string `json:"id"`
		Name string `json:"name"`
	}{}
	for _, p := range d.MachinePolicies {
		out.MachinePolicies = append(out.MachinePolicies, struct {
			Id   string `json:"id"`
			Name string `json:"name"`
		}{p.ID, p.Name})
	}
	for i := range d.Methods {
		out.Methods = append(out.Methods, toMethod(&d.Methods[i]))
	}
	for _, g := range d.Grants {
		out.OfflineGrants = append(out.OfflineGrants, api.OfflineGrant{Id: g.ID, MachineId: g.MachineID,
			MachineHostname: g.MachineHostname, MethodId: g.MethodID, TpmProtected: ptr(g.TPMProtected),
			GrantedAt: g.GrantedAt, RevokedAt: g.RevokedAt})
	}
	return api.GetUser200JSONResponse(out), nil
}

func (h *Handler) UpdateUser(ctx context.Context, req api.UpdateUserRequestObject) (api.UpdateUserResponseObject, error) {
	b := req.Body
	u, err := h.app.UpdateUser(ctx, actor(ctx), req.UserId.String(), app.UserUpdate{DisplayName: b.DisplayName, Email: b.Email,
		Enabled: b.Enabled, MFAExempt: b.MfaExempt})
	if err != nil {
		return nil, err
	}
	return api.UpdateUser200JSONResponse(toUser(u)), nil
}

func (h *Handler) DeleteUser(ctx context.Context, req api.DeleteUserRequestObject) (api.DeleteUserResponseObject, error) {
	if err := h.app.DeleteUser(ctx, actor(ctx), req.UserId.String()); err != nil {
		return nil, err
	}
	return api.DeleteUser204Response{}, nil
}

func (h *Handler) UnlockUser(ctx context.Context, req api.UnlockUserRequestObject) (api.UnlockUserResponseObject, error) {
	u, err := h.app.UnlockUser(ctx, actor(ctx), req.UserId.String())
	if err != nil {
		return nil, err
	}
	return api.UnlockUser200JSONResponse(toUser(u)), nil
}

func (h *Handler) CreateUserEnrollmentCode(ctx context.Context, req api.CreateUserEnrollmentCodeRequestObject) (api.CreateUserEnrollmentCodeResponseObject, error) {
	code, exp, err := h.app.CreateEnrollmentCode(ctx, actor(ctx), req.UserId.String())
	if err != nil {
		return nil, err
	}
	return api.CreateUserEnrollmentCode200JSONResponse{Code: code, ExpiresAt: exp}, nil
}

func (h *Handler) MoveUserMethods(ctx context.Context, req api.MoveUserMethodsRequestObject) (api.MoveUserMethodsResponseObject, error) {
	u, err := h.app.MoveUserMethods(ctx, actor(ctx), req.UserId.String(), req.Body.TargetUserId.String())
	if err != nil {
		return nil, err
	}
	return api.MoveUserMethods200JSONResponse(toUser(u)), nil
}

func (h *Handler) CreateUserOtpMethod(ctx context.Context, req api.CreateUserOtpMethodRequestObject) (api.CreateUserOtpMethodResponseObject, error) {
	b := req.Body
	touch := ""
	if b.TouchPolicy != nil {
		touch = string(*b.TouchPolicy)
	}
	p, err := h.app.StartUserOTPMethod(ctx, actor(ctx), req.UserId.String(), string(b.Type), b.Name, touch)
	if err != nil {
		return nil, err
	}
	return api.CreateUserOtpMethod201JSONResponse{Method: toMethod(p.Method), Secret: p.Secret, OtpauthUri: p.URI,
		QrCodeImage: p.QR}, nil
}

func (h *Handler) VerifyUserMethod(ctx context.Context, req api.VerifyUserMethodRequestObject) (api.VerifyUserMethodResponseObject, error) {
	m, err := h.app.VerifyUserMethod(ctx, actor(ctx), req.UserId.String(), req.MethodId.String(), req.Body.Code)
	if err != nil {
		return nil, err
	}
	return api.VerifyUserMethod200JSONResponse(toMethod(m)), nil
}

func (h *Handler) UpdateUserMethod(ctx context.Context, req api.UpdateUserMethodRequestObject) (api.UpdateUserMethodResponseObject, error) {
	b := req.Body
	m, err := h.app.UpdateUserMethod(ctx, actor(ctx), req.UserId.String(), req.MethodId.String(), app.MethodUpdate{Name: b.Name,
		Enabled: b.Enabled, Primary: b.Primary, AllowOffline: b.AllowOffline})
	if err != nil {
		return nil, err
	}
	return api.UpdateUserMethod200JSONResponse(toMethod(m)), nil
}

func (h *Handler) DeleteUserMethod(ctx context.Context, req api.DeleteUserMethodRequestObject) (api.DeleteUserMethodResponseObject, error) {
	if err := h.app.DeleteUserMethod(ctx, actor(ctx), req.UserId.String(), req.MethodId.String()); err != nil {
		return nil, err
	}
	return api.DeleteUserMethod204Response{}, nil
}

func (h *Handler) RevokeOfflineGrant(ctx context.Context, req api.RevokeOfflineGrantRequestObject) (api.RevokeOfflineGrantResponseObject, error) {
	if err := h.app.RevokeOfflineGrant(ctx, actor(ctx), req.UserId.String(), req.GrantId.String()); err != nil {
		return nil, err
	}
	return api.RevokeOfflineGrant204Response{}, nil
}

// -------------------------------------------------------------- machines

func (h *Handler) ListMachines(ctx context.Context, req api.ListMachinesRequestObject) (api.ListMachinesResponseObject, error) {
	offset, limit, page, size := pageArgs(req.Params.Page, req.Params.PageSize)
	ms, total, err := h.app.ListMachines(ctx, actor(ctx), deref(req.Params.Q), string(deref(req.Params.Status)), deref(req.Params.Outdated), offset, limit)
	if err != nil {
		return nil, err
	}
	settings, err := h.app.GetSettings(ctx, actor(ctx).TenantID)
	if err != nil {
		return nil, err
	}
	items := make([]api.Machine, len(ms))
	for i := range ms {
		items[i] = h.toMachine(&ms[i], settings)
	}
	return api.ListMachines200JSONResponse{Items: items, Total: total, Page: page, PageSize: size}, nil
}

func (h *Handler) GetMachine(ctx context.Context, req api.GetMachineRequestObject) (api.GetMachineResponseObject, error) {
	m, err := h.app.GetMachine(ctx, actor(ctx), req.MachineId.String())
	if err != nil {
		return nil, err
	}
	settings, err := h.app.GetSettings(ctx, m.TenantID)
	if err != nil {
		return nil, err
	}
	return api.GetMachine200JSONResponse(h.toMachine(m, settings)), nil
}

func (h *Handler) UpdateMachine(ctx context.Context, req api.UpdateMachineRequestObject) (api.UpdateMachineResponseObject, error) {
	m, err := h.app.UpdateMachine(ctx, actor(ctx), req.MachineId.String(), req.Body.Enabled, req.Body.Notes)
	if err != nil {
		return nil, err
	}
	settings, err := h.app.GetSettings(ctx, m.TenantID)
	if err != nil {
		return nil, err
	}
	return api.UpdateMachine200JSONResponse(h.toMachine(m, settings)), nil
}

func (h *Handler) RequestClientUpdate(ctx context.Context, req api.RequestClientUpdateRequestObject) (api.RequestClientUpdateResponseObject, error) {
	id := ""
	if req.Body.MachineId != nil {
		id = req.Body.MachineId.String()
	}
	n, err := h.app.RequestClientUpdate(ctx, actor(ctx), id)
	if err != nil {
		return nil, err
	}
	return api.RequestClientUpdate200JSONResponse{Machines: n}, nil
}

func (h *Handler) DeleteMachine(ctx context.Context, req api.DeleteMachineRequestObject) (api.DeleteMachineResponseObject, error) {
	if err := h.app.DeleteMachine(ctx, actor(ctx), req.MachineId.String()); err != nil {
		return nil, err
	}
	return api.DeleteMachine204Response{}, nil
}

func (h *Handler) ShowRecoveryCodes(ctx context.Context, req api.ShowRecoveryCodesRequestObject) (api.ShowRecoveryCodesResponseObject, error) {
	codes, err := h.app.ShowRecoveryCodes(ctx, actor(ctx), req.MachineId.String())
	if err != nil {
		return nil, err
	}
	out := api.ShowRecoveryCodes200JSONResponse{Items: make([]api.RecoveryCode, len(codes))}
	for i, c := range codes {
		out.Items[i] = api.RecoveryCode{Code: c.Code, Confirmed: c.Confirmed}
	}
	return out, nil
}

// ----------------------------------------------------- enrollment tokens

func (h *Handler) ListEnrollmentTokens(ctx context.Context, _ api.ListEnrollmentTokensRequestObject) (api.ListEnrollmentTokensResponseObject, error) {
	ts, err := h.app.ListEnrollmentTokens(ctx, actor(ctx))
	if err != nil {
		return nil, err
	}
	out := make(api.ListEnrollmentTokens200JSONResponse, len(ts))
	for i := range ts {
		out[i] = toToken(&ts[i])
	}
	return out, nil
}

func (h *Handler) CreateEnrollmentToken(ctx context.Context, req api.CreateEnrollmentTokenRequestObject) (api.CreateEnrollmentTokenResponseObject, error) {
	t, secret, err := h.app.CreateEnrollmentToken(ctx, actor(ctx), req.Body.Name, req.Body.MaxUses, req.Body.ExpiresAt)
	if err != nil {
		return nil, err
	}
	return api.CreateEnrollmentToken201JSONResponse{Token: toToken(t), Secret: secret}, nil
}

func (h *Handler) UpdateEnrollmentToken(ctx context.Context, req api.UpdateEnrollmentTokenRequestObject) (api.UpdateEnrollmentTokenResponseObject, error) {
	t, err := h.app.UpdateEnrollmentToken(ctx, actor(ctx), req.TokenId.String(), req.Body.Name, req.Body.Enabled)
	if err != nil {
		return nil, err
	}
	return api.UpdateEnrollmentToken200JSONResponse(toToken(t)), nil
}

func (h *Handler) DeleteEnrollmentToken(ctx context.Context, req api.DeleteEnrollmentTokenRequestObject) (api.DeleteEnrollmentTokenResponseObject, error) {
	if err := h.app.DeleteEnrollmentToken(ctx, actor(ctx), req.TokenId.String()); err != nil {
		return nil, err
	}
	return api.DeleteEnrollmentToken204Response{}, nil
}

// ----------------------------------------------------------------- audit

func (h *Handler) ListAuditEvents(ctx context.Context, req api.ListAuditEventsRequestObject) (api.ListAuditEventsResponseObject, error) {
	p := req.Params
	offset, limit, page, size := pageArgs(p.Page, p.PageSize)
	f := store.AuditFilter{Query: deref(p.Q), TypePrefix: deref(p.Type), UserID: deref(p.UserId), MachineID: deref(p.MachineId),
		Since: p.Since, Until: p.Until, Offset: offset, Limit: limit}
	if p.Outcome != nil {
		f.Outcome = string(*p.Outcome)
	}
	es, total, err := h.app.ListAudit(ctx, actor(ctx), f)
	if err != nil {
		return nil, err
	}
	return api.ListAuditEvents200JSONResponse{Items: toAuditEvents(es), Total: total, Page: page, PageSize: size}, nil
}

// -------------------------------------------------------------- settings

func (h *Handler) GetSettings(ctx context.Context, _ api.GetSettingsRequestObject) (api.GetSettingsResponseObject, error) {
	s, err := h.app.GetSettings(ctx, actor(ctx).TenantID)
	if err != nil {
		return nil, err
	}
	return api.GetSettings200JSONResponse(h.toSettings(ctx, s)), nil
}

// toSettings converts the settings of the administrator's tenant.
func (h *Handler) toSettings(ctx context.Context, s app.Settings) api.Settings {
	out := toSettings(s, h.groupMembers(ctx), h.hostnames(ctx))
	if h.app.Mode() == config.ModeSingle {
		out.CheckServerUpdates = &s.CheckServerUpdates
	}
	return out
}

// groupMembers returns the number of synced users per policy group.
func (h *Handler) groupMembers(ctx context.Context) map[string]int {
	members, err := h.app.Store.CountGroupMembers(ctx, actor(ctx).TenantID)
	if err != nil {
		h.log.Error("count group members", "err", err)
	}
	return members
}

// hostnames returns the names of the registered machines by ID.
func (h *Handler) hostnames(ctx context.Context) map[string]string {
	names, err := h.app.Store.MachineHostnames(ctx, actor(ctx).TenantID)
	if err != nil {
		h.log.Error("list machine names", "err", err)
		return nil
	}
	return names
}

func (h *Handler) UpdateSettings(ctx context.Context, req api.UpdateSettingsRequestObject) (api.UpdateSettingsResponseObject, error) {
	a := actor(ctx)
	if !a.CanWrite() {
		return nil, app.Forbidden("your role is read-only")
	}
	in := fromSettings(*req.Body)
	if req.Body.CheckServerUpdates == nil || h.app.Mode() != config.ModeSingle {
		old, err := h.app.GetSettings(ctx, a.TenantID)
		if err != nil {
			return nil, err
		}
		in.CheckServerUpdates = old.CheckServerUpdates
	}
	s, err := h.app.UpdateSettings(ctx, a, in)
	if err != nil {
		return nil, err
	}
	return api.UpdateSettings200JSONResponse(h.toSettings(ctx, s)), nil
}

// --------------------------------------------------------- server updates

func (h *Handler) GetServerUpdate(ctx context.Context, _ api.GetServerUpdateRequestObject) (api.GetServerUpdateResponseObject, error) {
	u, err := h.app.GetServerUpdate(ctx, actor(ctx))
	if err != nil {
		return nil, err
	}
	return api.GetServerUpdate200JSONResponse(toServerUpdate(u)), nil
}

func (h *Handler) UpdatePlatformServerUpdate(ctx context.Context, req api.UpdatePlatformServerUpdateRequestObject) (api.UpdatePlatformServerUpdateResponseObject, error) {
	u, err := h.app.SetServerUpdateCheck(ctx, platformActor(ctx), req.Body.CheckEnabled)
	if err != nil {
		return nil, err
	}
	return api.UpdatePlatformServerUpdate200JSONResponse(toServerUpdate(u)), nil
}

func toServerUpdate(u app.ServerUpdate) api.ServerUpdate {
	out := api.ServerUpdate{CheckEnabled: u.CheckEnabled, Version: u.Version}
	if u.Available != "" {
		out.Available = &api.ServerRelease{Version: u.Available, ReleaseNotesUrl: u.ReleaseNotesURL()}
	}
	return out
}

// ------------------------------------------------------------- directory

func (h *Handler) GetMicrosoftMfaConfig(ctx context.Context, _ api.GetMicrosoftMfaConfigRequestObject) (api.GetMicrosoftMfaConfigResponseObject, error) {
	c, err := h.app.GetMicrosoftMFA(ctx, actor(ctx))
	if err != nil {
		return nil, err
	}
	return api.GetMicrosoftMfaConfig200JSONResponse(toMicrosoftMFA(c)), nil
}

func (h *Handler) UpdateMicrosoftMfaConfig(ctx context.Context, req api.UpdateMicrosoftMfaConfigRequestObject) (api.UpdateMicrosoftMfaConfigResponseObject, error) {
	b := req.Body
	c, err := h.app.SaveMicrosoftMFA(ctx, actor(ctx), fromMicrosoftMFA(*b))
	if err != nil {
		return nil, err
	}
	return api.UpdateMicrosoftMfaConfig200JSONResponse(toMicrosoftMFA(c)), nil
}

func (h *Handler) TestMicrosoftMfaConfig(ctx context.Context, req api.TestMicrosoftMfaConfigRequestObject) (api.TestMicrosoftMfaConfigResponseObject, error) {
	b := req.Body
	t, err := h.app.TestMicrosoftMFA(ctx, actor(ctx), fromMicrosoftMFA(api.MicrosoftMfaConfigInput{Enabled: b.Enabled,
		Mode: api.MicrosoftMfaMode(b.Mode), EntraTenantId: b.EntraTenantId, ClientId: b.ClientId, Server: b.Server,
		TimeoutSeconds: b.TimeoutSeconds, AllowUnsigned: b.AllowUnsigned, Secret: b.Secret}), deref(b.Username))
	if err != nil {
		return nil, err
	}
	out := api.TestMicrosoftMfaConfig200JSONResponse{Ok: t.OK, Message: t.Message}
	if t.URL != "" {
		out.Url = &t.URL
	}
	return out, nil
}

func fromMicrosoftMFA(b api.MicrosoftMfaConfigInput) app.MicrosoftMFASettings {
	return app.MicrosoftMFASettings{Enabled: b.Enabled, Mode: string(b.Mode), EntraTenantID: b.EntraTenantId, ClientID: b.ClientId,
		Server: b.Server, TimeoutSeconds: b.TimeoutSeconds, AllowUnsigned: b.AllowUnsigned, Secret: b.Secret}
}

func toMicrosoftMFA(c *app.MicrosoftMFASettings) api.MicrosoftMfaConfig {
	return api.MicrosoftMfaConfig{Enabled: c.Enabled, Mode: api.MicrosoftMfaMode(c.Mode), EntraTenantId: c.EntraTenantID,
		ClientId: c.ClientID, RedirectUri: c.RedirectURI, Server: c.Server, TimeoutSeconds: c.TimeoutSeconds,
		AllowUnsigned: c.AllowUnsigned, HasSecret: c.HasSecret}
}

func (h *Handler) GetDirectoryConfig(ctx context.Context, _ api.GetDirectoryConfigRequestObject) (api.GetDirectoryConfigResponseObject, error) {
	ds, err := h.app.GetDirectory(ctx, actor(ctx))
	if err != nil {
		return nil, err
	}
	return api.GetDirectoryConfig200JSONResponse(toDirectoryConfig(ds)), nil
}

func (h *Handler) UpdateDirectoryConfig(ctx context.Context, req api.UpdateDirectoryConfigRequestObject) (api.UpdateDirectoryConfigResponseObject, error) {
	ds, err := h.app.SaveDirectory(ctx, actor(ctx), fromDirectoryInput(req.Body))
	if err != nil {
		return nil, err
	}
	return api.UpdateDirectoryConfig200JSONResponse(toDirectoryConfig(ds)), nil
}

func (h *Handler) TestDirectoryConfig(ctx context.Context, req api.TestDirectoryConfigRequestObject) (api.TestDirectoryConfigResponseObject, error) {
	t, err := h.app.TestDirectory(ctx, actor(ctx), fromDirectoryInput(req.Body))
	if err != nil {
		return nil, err
	}
	return api.TestDirectoryConfig200JSONResponse{Ok: t.OK, Message: t.Message, UserCount: t.Count,
		Sample: toDirectoryUsers(t.Sample)}, nil
}

func (h *Handler) RunDirectorySync(ctx context.Context, _ api.RunDirectorySyncRequestObject) (api.RunDirectorySyncResponseObject, error) {
	run, err := h.app.StartDirectorySync(ctx, actor(ctx))
	if err != nil {
		return nil, err
	}
	return api.RunDirectorySync202JSONResponse(toDirectoryRun(run)), nil
}

func (h *Handler) ListDirectoryRuns(ctx context.Context, req api.ListDirectoryRunsRequestObject) (api.ListDirectoryRunsResponseObject, error) {
	limit := 20
	if req.Params.Limit != nil {
		limit = *req.Params.Limit
	}
	runs, err := h.app.ListDirectoryRuns(ctx, actor(ctx), limit)
	if err != nil {
		return nil, err
	}
	out := make(api.ListDirectoryRuns200JSONResponse, len(runs))
	for i := range runs {
		out[i] = toDirectoryRun(&runs[i])
	}
	return out, nil
}

func (h *Handler) SearchDirectoryGroups(ctx context.Context, req api.SearchDirectoryGroupsRequestObject) (api.SearchDirectoryGroupsResponseObject, error) {
	groups, err := h.app.SearchDirectoryGroups(ctx, actor(ctx), deref(req.Params.Q))
	if err != nil {
		return nil, err
	}
	out := make(api.SearchDirectoryGroups200JSONResponse, len(groups))
	for i, g := range groups {
		out[i] = api.DirectoryGroup{Id: g.ID, DisplayName: g.DisplayName, Description: strPtr(g.Description)}
	}
	return out, nil
}

func (h *Handler) SearchEntraGroups(ctx context.Context, req api.SearchEntraGroupsRequestObject) (api.SearchEntraGroupsResponseObject, error) {
	b := req.Body
	var override *app.EntraSettings
	if deref(b.TenantId) != "" {
		override = &app.EntraSettings{TenantID: deref(b.TenantId), ClientID: deref(b.ClientId)}
	}
	groups, err := h.app.SearchEntraGroups(ctx, actor(ctx), deref(b.Query), override, deref(b.ClientSecret))
	if err != nil {
		return nil, err
	}
	out := make(api.SearchEntraGroups200JSONResponse, len(groups))
	for i, g := range groups {
		out[i] = api.EntraGroup{Id: g.ID, DisplayName: g.DisplayName, Description: strPtr(g.Description)}
	}
	return out, nil
}

// ---------------------------------------------------------------- admins

func (h *Handler) ListAdmins(ctx context.Context, _ api.ListAdminsRequestObject) (api.ListAdminsResponseObject, error) {
	as, err := h.app.ListAdmins(ctx, actor(ctx))
	if err != nil {
		return nil, err
	}
	return api.ListAdmins200JSONResponse(toAdminInfos(as)), nil
}

func (h *Handler) CreateAdmin(ctx context.Context, req api.CreateAdminRequestObject) (api.CreateAdminResponseObject, error) {
	b := req.Body
	a, err := h.app.CreateAdmin(ctx, actor(ctx), string(b.Email), b.Name, string(b.Role), b.Password)
	if err != nil {
		return nil, err
	}
	return api.CreateAdmin201JSONResponse(toAdminInfo(a)), nil
}

func (h *Handler) UpdateAdmin(ctx context.Context, req api.UpdateAdminRequestObject) (api.UpdateAdminResponseObject, error) {
	b := req.Body
	u := app.AdminUpdate{Name: b.Name, Disabled: b.Disabled, Password: b.Password}
	if b.Role != nil {
		u.Role = ptr(string(*b.Role))
	}
	a, err := h.app.UpdateAdmin(ctx, actor(ctx), req.AdminId.String(), u)
	if err != nil {
		return nil, err
	}
	return api.UpdateAdmin200JSONResponse(toAdminInfo(a)), nil
}

func (h *Handler) DeleteAdmin(ctx context.Context, req api.DeleteAdminRequestObject) (api.DeleteAdminResponseObject, error) {
	if err := h.app.DeleteAdmin(ctx, actor(ctx), req.AdminId.String()); err != nil {
		return nil, err
	}
	return api.DeleteAdmin204Response{}, nil
}

// -------------------------------------------------------------- platform

// platformActor records platform operations in the platform's log, whichever
// tenant the console shows.
func platformActor(ctx context.Context) app.Actor {
	return adminFrom(ctx).PlatformActor(info(ctx).IP)
}

func (h *Handler) ListTenants(ctx context.Context, _ api.ListTenantsRequestObject) (api.ListTenantsResponseObject, error) {
	ts, err := h.app.ListTenants(ctx)
	if err != nil {
		return nil, err
	}
	out := make(api.ListTenants200JSONResponse, len(ts))
	for i := range ts {
		out[i] = toTenantSummary(&ts[i])
	}
	return out, nil
}

func (h *Handler) CreateTenant(ctx context.Context, req api.CreateTenantRequestObject) (api.CreateTenantResponseObject, error) {
	b := req.Body
	t, err := h.app.CreateTenant(ctx, platformActor(ctx), app.CreateTenantInput{Slug: deref(b.Slug), Name: b.Name,
		OwnerEmail: string(deref(b.OwnerEmail)), OwnerName: deref(b.OwnerName), OwnerPassword: deref(b.OwnerPassword)})
	if err != nil {
		return nil, err
	}
	return api.CreateTenant201JSONResponse(toTenantSummary(t)), nil
}

func (h *Handler) UpdateTenant(ctx context.Context, req api.UpdateTenantRequestObject) (api.UpdateTenantResponseObject, error) {
	t, err := h.app.UpdateTenant(ctx, platformActor(ctx), req.TenantId.String(), req.Body.Name, req.Body.Slug, req.Body.Enabled)
	if err != nil {
		return nil, err
	}
	return api.UpdateTenant200JSONResponse(toTenantSummary(t)), nil
}

func (h *Handler) DeleteTenant(ctx context.Context, req api.DeleteTenantRequestObject) (api.DeleteTenantResponseObject, error) {
	if err := h.app.DeleteTenant(ctx, platformActor(ctx), req.TenantId.String()); err != nil {
		return nil, err
	}
	return api.DeleteTenant204Response{}, nil
}

func (h *Handler) ListPlatformAdmins(ctx context.Context, _ api.ListPlatformAdminsRequestObject) (api.ListPlatformAdminsResponseObject, error) {
	as, err := h.app.ListAccounts(ctx)
	if err != nil {
		return nil, err
	}
	return api.ListPlatformAdmins200JSONResponse(toAdminInfos(as)), nil
}

func (h *Handler) CreatePlatformAdmin(ctx context.Context, req api.CreatePlatformAdminRequestObject) (api.CreatePlatformAdminResponseObject, error) {
	b := req.Body
	in := app.AccountInput{Email: string(b.Email), Name: b.Name, Password: b.Password, Platform: deref(b.PlatformAdmin)}
	if gs := toGrants(b.Tenants); gs != nil {
		in.Tenants = *gs
	}
	a, err := h.app.CreateAccount(ctx, platformActor(ctx), in)
	if err != nil {
		return nil, err
	}
	return api.CreatePlatformAdmin201JSONResponse(toAdminInfo(a)), nil
}

func (h *Handler) UpdatePlatformAdmin(ctx context.Context, req api.UpdatePlatformAdminRequestObject) (api.UpdatePlatformAdminResponseObject, error) {
	b := req.Body
	a, err := h.app.UpdateAccount(ctx, platformActor(ctx), req.AdminId.String(), app.AccountUpdate{Name: b.Name,
		Disabled: b.Disabled, Password: b.Password, Platform: b.PlatformAdmin, Tenants: toGrants(b.Tenants)})
	if err != nil {
		return nil, err
	}
	return api.UpdatePlatformAdmin200JSONResponse(toAdminInfo(a)), nil
}

func (h *Handler) DeletePlatformAdmin(ctx context.Context, req api.DeletePlatformAdminRequestObject) (api.DeletePlatformAdminResponseObject, error) {
	if err := h.app.DeleteAccount(ctx, platformActor(ctx), req.AdminId.String()); err != nil {
		return nil, err
	}
	return api.DeletePlatformAdmin204Response{}, nil
}
