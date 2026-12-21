package app

import (
	"context"
	"errors"
	"slices"
	"strings"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

var tenantRoles = []string{store.RoleOwner, store.RoleAdmin, store.RoleViewer}

func validTenantRole(r string) bool { return slices.Contains(tenantRoles, r) }

func (a Actor) requireOwner() error {
	if a.Type == ActorAdmin && a.Role != store.RoleOwner && a.Role != store.RolePlatformAdmin {
		return Forbidden("only owners can manage administrators")
	}
	return nil
}

// AdminInfo is an administrator as a list shows them.
type AdminInfo struct {
	store.Admin
	// Role is their role in the tenant the list is for; on the platform's
	// list, platform_admin or member.
	Role string
	// Shared: the account also manages other tenants (multi mode), so only
	// a platform administrator may change its name, password or status.
	Shared bool
	// Tenants are the tenants the account may manage (platform list only).
	Tenants []store.AdminTenant
	// Primary: the main platform administrator (platform list only).
	Primary bool
}

// ListAdmins lists the administrators of the actor's tenant. In multi mode
// these are the accounts with access to it; platform administrators, who may
// open every tenant, are not listed.
func (a *App) ListAdmins(ctx context.Context, actor Actor) ([]AdminInfo, error) {
	if a.Mode() != config.ModeMulti {
		as, err := a.Store.ListAdmins(ctx, actor.TenantID)
		if err != nil {
			return nil, err
		}
		out := make([]AdminInfo, len(as))
		for i := range as {
			out[i] = AdminInfo{Admin: as[i], Role: as[i].Role}
		}
		return out, nil
	}
	as, err := a.Store.ListTenantAdmins(ctx, actor.TenantID)
	if err != nil {
		return nil, err
	}
	out := make([]AdminInfo, 0, len(as))
	for _, x := range as {
		if x.Admin.Role != store.RolePlatformAdmin {
			out = append(out, tenantAdminInfo(&x))
		}
	}
	return out, nil
}

func tenantAdminInfo(x *store.TenantAdmin) AdminInfo {
	return AdminInfo{Admin: x.Admin, Role: x.TenantRole, Shared: x.OtherTenants > 0}
}

// CreateAdmin adds an administrator to the actor's tenant. In multi mode it
// creates an account; an email that has one already is refused, unless a
// platform administrator adds it. Emails are not verified: an owner of one
// tenant could otherwise create an account with someone's email and wait for
// the owner of another tenant to add that email.
func (a *App) CreateAdmin(ctx context.Context, actor Actor, email, name, role, password string) (*AdminInfo, error) {
	if err := actor.requireOwner(); err != nil {
		return nil, err
	}
	if !validTenantRole(role) {
		return nil, Invalid("unknown role %q", role)
	}
	if a.Mode() != config.ModeMulti {
		admin, err := a.insertAdmin(ctx, a.Store.Q, actor.TenantID, email, name, role, password)
		if err != nil {
			return nil, err
		}
		a.audit(ctx, actor, Event{Type: "admin.created", Outcome: OutcomeInfo,
			Message: "Added administrator " + admin.Email + " (" + role + ")", Details: map[string]any{"admin_id": admin.ID}})
		return &AdminInfo{Admin: *admin, Role: role}, nil
	}
	home, err := a.PlatformTenant(ctx)
	if err != nil {
		return nil, err
	}
	var id string
	existed := false
	err = a.Store.Tx(ctx, func(q *store.Q) error {
		existing, err := q.GetAdminByEmail(ctx, home.ID, store.NormalizeName(strings.TrimSpace(email)))
		switch {
		case err == nil:
			if _, err := q.GetAdminTenantRole(ctx, existing.ID, actor.TenantID); err == nil {
				return Conflict("%s is an administrator here already", existing.Email)
			}
			if !actor.Platform || existing.Role == store.RolePlatformAdmin {
				return Conflict("an administrator account with this email exists already; a platform administrator can give it access")
			}
			id, existed = existing.ID, true
		case errors.Is(err, store.ErrNotFound):
			admin, err := a.insertAdmin(ctx, q, home.ID, email, name, store.RoleMember, password)
			if err != nil {
				return err
			}
			id = admin.ID
		default:
			return err
		}
		return q.SetAdminTenant(ctx, id, actor.TenantID, role, a.now())
	})
	if err != nil {
		return nil, err
	}
	x, err := a.Store.GetTenantAdmin(ctx, actor.TenantID, id)
	if err != nil {
		return nil, err
	}
	msg := "Added administrator " + x.Email + " (" + role + ")"
	if existed {
		msg = "Gave " + x.Email + " access as " + role
	}
	a.audit(ctx, actor, Event{Type: "admin.created", Outcome: OutcomeInfo, Message: msg, Details: map[string]any{"admin_id": id}})
	info := tenantAdminInfo(x)
	return &info, nil
}

// AdminUpdate changes an administrator.
type AdminUpdate struct {
	Name     *string
	Role     *string
	Disabled *bool
	Password *string
}

// UpdateAdmin changes another administrator of the actor's tenant.
func (a *App) UpdateAdmin(ctx context.Context, actor Actor, id string, u AdminUpdate) (*AdminInfo, error) {
	if err := actor.requireOwner(); err != nil {
		return nil, err
	}
	if a.Mode() != config.ModeMulti {
		admin, err := a.Store.GetAdmin(ctx, actor.TenantID, id)
		if err != nil {
			return nil, notFound(err, "administrator")
		}
		if u.Role != nil && *u.Role != admin.Role {
			if admin.Role == store.RolePlatformAdmin || !validTenantRole(*u.Role) {
				return nil, Invalid("unknown role %q", *u.Role)
			}
			if admin.Role == store.RoleOwner {
				if err := a.keepAnOwner(ctx, actor.TenantID); err != nil {
					return nil, err
				}
			}
			admin.Role = *u.Role
		}
		if u.Disabled != nil && *u.Disabled && !admin.Disabled && admin.Role == store.RoleOwner {
			if err := a.keepAnOwner(ctx, actor.TenantID); err != nil {
				return nil, err
			}
		}
		if err := a.changeAccount(ctx, actor, admin, u); err != nil {
			return nil, err
		}
		return &AdminInfo{Admin: *admin, Role: admin.Role}, nil
	}

	x, err := a.Store.GetTenantAdmin(ctx, actor.TenantID, id)
	if err != nil || x.Admin.Role == store.RolePlatformAdmin {
		return nil, NotFound("administrator")
	}
	accountChange := u.Name != nil || u.Disabled != nil || u.Password != nil
	if accountChange && x.OtherTenants > 0 && !actor.Platform {
		return nil, Forbidden("%s also manages other tenants; only a platform administrator can change their account", x.Email)
	}
	isOwner := x.TenantRole == store.RoleOwner && !x.Disabled
	if isOwner && ((u.Role != nil && *u.Role != store.RoleOwner) || (u.Disabled != nil && *u.Disabled)) {
		if err := a.keepAnOwner(ctx, actor.TenantID); err != nil {
			return nil, err
		}
	}
	if u.Role != nil && *u.Role != x.TenantRole {
		if !validTenantRole(*u.Role) {
			return nil, Invalid("unknown role %q", *u.Role)
		}
		if err := a.Store.SetAdminTenant(ctx, x.ID, actor.TenantID, *u.Role, a.now()); err != nil {
			return nil, err
		}
		x.TenantRole = *u.Role
		a.audit(ctx, actor, Event{Type: "admin.updated", Outcome: OutcomeInfo, Message: "Made " + x.Email + " " + *u.Role,
			Details: map[string]any{"admin_id": x.ID, "role": *u.Role}})
	}
	if accountChange {
		if err := a.changeAccount(ctx, actor, &x.Admin, AdminUpdate{Name: u.Name, Disabled: u.Disabled, Password: u.Password}); err != nil {
			return nil, err
		}
	}
	info := tenantAdminInfo(x)
	return &info, nil
}

// changeAccount changes an account's name, status or password.
func (a *App) changeAccount(ctx context.Context, actor Actor, admin *store.Admin, u AdminUpdate) error {
	if u.Name != nil {
		if strings.TrimSpace(*u.Name) == "" {
			return Invalid("name is required")
		}
		admin.Name = strings.TrimSpace(*u.Name)
	}
	if u.Disabled != nil && *u.Disabled != admin.Disabled {
		if *u.Disabled && admin.ID == actor.ID {
			return Invalid("you cannot disable your own account")
		}
		admin.Disabled = *u.Disabled
	}
	resetSessions := admin.Disabled
	if u.Password != nil {
		if err := checkPassword(*u.Password); err != nil {
			return err
		}
		var err error
		if admin.PasswordHash, err = a.hashPassword(*u.Password); err != nil {
			return err
		}
		resetSessions = true
	}
	admin.UpdatedAt = a.now()
	if err := a.Store.UpdateAdmin(ctx, admin); err != nil {
		return err
	}
	if resetSessions {
		_ = a.Store.DeleteAdminSessions(ctx, admin.ID, "")
	}
	if u.Role != nil || u.Name != nil || u.Disabled != nil || u.Password != nil {
		a.audit(ctx, actor, Event{Type: "admin.updated", Outcome: OutcomeInfo, Message: "Changed administrator " + admin.Email,
			Details: map[string]any{"admin_id": admin.ID, "role": admin.Role, "disabled": admin.Disabled, "password_reset": u.Password != nil}})
	}
	return nil
}

// DeleteAdmin removes an administrator of the actor's tenant. In multi mode
// it takes their access to the tenant away, and removes the account when it
// had no other tenant.
func (a *App) DeleteAdmin(ctx context.Context, actor Actor, id string) error {
	if err := actor.requireOwner(); err != nil {
		return err
	}
	if id == actor.ID {
		return Invalid("you cannot remove your own account")
	}
	if a.Mode() != config.ModeMulti {
		admin, err := a.Store.GetAdmin(ctx, actor.TenantID, id)
		if err != nil {
			return notFound(err, "administrator")
		}
		if admin.Role == store.RoleOwner {
			if err := a.keepAnOwner(ctx, actor.TenantID); err != nil {
				return err
			}
		}
		if err := a.Store.DeleteAdmin(ctx, actor.TenantID, id); err != nil {
			return notFound(err, "administrator")
		}
		a.audit(ctx, actor, Event{Type: "admin.deleted", Outcome: OutcomeInfo, Message: "Removed administrator " + admin.Email,
			Details: map[string]any{"admin_id": admin.ID}})
		return nil
	}
	x, err := a.Store.GetTenantAdmin(ctx, actor.TenantID, id)
	if err != nil || x.Admin.Role == store.RolePlatformAdmin {
		return NotFound("administrator")
	}
	if x.TenantRole == store.RoleOwner && !x.Disabled {
		if err := a.keepAnOwner(ctx, actor.TenantID); err != nil {
			return err
		}
	}
	err = a.Store.Tx(ctx, func(q *store.Q) error {
		if err := q.DeleteAdminTenant(ctx, x.ID, actor.TenantID); err != nil {
			return err
		}
		if x.OtherTenants == 0 {
			return q.DeleteAdmin(ctx, x.TenantID, x.ID)
		}
		return nil
	})
	if err != nil {
		return notFound(err, "administrator")
	}
	a.audit(ctx, actor, Event{Type: "admin.deleted", Outcome: OutcomeInfo, Message: "Removed administrator " + x.Email,
		Details: map[string]any{"admin_id": x.ID}})
	return nil
}

// keepAnOwner fails if the tenant would be left without an active owner
// (or the platform without an active platform administrator).
func (a *App) keepAnOwner(ctx context.Context, tenantID string) error {
	t, err := a.Store.GetTenant(ctx, tenantID)
	if err != nil {
		return err
	}
	role := store.RoleOwner
	var n int
	switch {
	case t.Kind == store.TenantPlatform:
		role = store.RolePlatformAdmin
		n, err = a.Store.CountAdminsWithRole(ctx, tenantID, role)
	case a.Mode() == config.ModeMulti:
		n, err = a.Store.CountTenantOwners(ctx, tenantID)
	default:
		n, err = a.Store.CountAdminsWithRole(ctx, tenantID, role)
	}
	if err != nil {
		return err
	}
	if n <= 1 {
		return Invalid("at least one active %s must remain", strings.ReplaceAll(role, "_", " "))
	}
	return nil
}

// ------------------------------------------------------- platform accounts

// TenantGrant gives an account a role in a tenant.
type TenantGrant struct {
	TenantID, Role string
}

// AccountInput creates an administrator account (multi mode).
type AccountInput struct {
	Email, Name, Password string
	Platform              bool
	Tenants               []TenantGrant
}

// AccountUpdate changes an administrator account (multi mode). Tenants, when
// set, replaces the account's tenant access.
type AccountUpdate struct {
	Name     *string
	Disabled *bool
	Password *string
	Platform *bool
	Tenants  *[]TenantGrant
}

// ListAccounts lists every administrator account with its tenant access.
func (a *App) ListAccounts(ctx context.Context) ([]AdminInfo, error) {
	home, err := a.PlatformTenant(ctx)
	if err != nil {
		return nil, err
	}
	as, err := a.Store.ListAdmins(ctx, home.ID)
	if err != nil {
		return nil, err
	}
	access, err := a.Store.ListAllAdminTenants(ctx)
	if err != nil {
		return nil, err
	}
	byAdmin := map[string][]store.AdminTenant{}
	for _, t := range access {
		byAdmin[t.AdminID] = append(byAdmin[t.AdminID], t)
	}
	out := make([]AdminInfo, len(as))
	primary := -1
	for i := range as {
		ts := byAdmin[as[i].ID]
		if ts == nil {
			ts = []store.AdminTenant{}
		}
		out[i] = AdminInfo{Admin: as[i], Role: as[i].Role, Tenants: ts}
		if as[i].Role == store.RolePlatformAdmin && (primary < 0 || olderThan(&as[i], &as[primary])) {
			primary = i
		}
	}
	if primary >= 0 {
		out[primary].Primary = true
	}
	return out, nil
}

// The main platform administrator is the oldest platform administrator:
// the one created with the setup token or the bootstrap settings. It is
// always there, as the console cannot demote, disable or remove it, so it
// stays the oldest. Only itself, or doublecheck admin reset on the server,
// changes its name or password.
func olderThan(a, b *store.Admin) bool {
	if !a.CreatedAt.Equal(b.CreatedAt) {
		return a.CreatedAt.Before(b.CreatedAt)
	}
	return a.ID < b.ID
}

func checkPrimary(actor Actor, info *AdminInfo, u AccountUpdate) error {
	if !info.Primary {
		return nil
	}
	switch {
	case u.Platform != nil && !*u.Platform:
		return Forbidden("the main platform administrator stays a platform administrator")
	case u.Disabled != nil && *u.Disabled:
		return Forbidden("the main platform administrator cannot be disabled")
	case actor.ID != info.ID && (u.Name != nil || u.Password != nil):
		return Forbidden("only the main platform administrator changes their own name and password; " +
			"on the server, doublecheck admin reset sets a new password")
	}
	return nil
}

func (a *App) account(ctx context.Context, id string) (*AdminInfo, error) {
	as, err := a.ListAccounts(ctx)
	if err != nil {
		return nil, err
	}
	for i := range as {
		if as[i].ID == id {
			return &as[i], nil
		}
	}
	return nil, NotFound("administrator")
}

func (a *App) checkGrants(ctx context.Context, grants []TenantGrant) error {
	seen := map[string]bool{}
	for _, g := range grants {
		if !validTenantRole(g.Role) {
			return Invalid("unknown role %q", g.Role)
		}
		if seen[g.TenantID] {
			return Invalid("a tenant is listed twice")
		}
		seen[g.TenantID] = true
		t, err := a.Store.GetTenant(ctx, g.TenantID)
		if err != nil || t.Kind != store.TenantCustomer {
			return NotFound("tenant")
		}
	}
	return nil
}

func setGrants(ctx context.Context, q *store.Q, adminID string, grants []TenantGrant, now time.Time) error {
	if err := q.DeleteAdminTenants(ctx, adminID); err != nil {
		return err
	}
	for _, g := range grants {
		if err := q.SetAdminTenant(ctx, adminID, g.TenantID, g.Role, now); err != nil {
			return err
		}
	}
	return nil
}

// CreateAccount creates an administrator account: a platform administrator,
// or one who manages the tenants given.
func (a *App) CreateAccount(ctx context.Context, actor Actor, in AccountInput) (*AdminInfo, error) {
	home, err := a.PlatformTenant(ctx)
	if err != nil {
		return nil, err
	}
	if err := a.checkGrants(ctx, in.Tenants); err != nil {
		return nil, err
	}
	role := store.RoleMember
	if in.Platform {
		role = store.RolePlatformAdmin
	}
	var id string
	err = a.Store.Tx(ctx, func(q *store.Q) error {
		admin, err := a.insertAdmin(ctx, q, home.ID, in.Email, in.Name, role, in.Password)
		if err != nil {
			return err
		}
		id = admin.ID
		return setGrants(ctx, q, id, in.Tenants, a.now())
	})
	if err != nil {
		return nil, err
	}
	info, err := a.account(ctx, id)
	if err != nil {
		return nil, err
	}
	a.audit(ctx, actor, Event{Type: "admin.created", Outcome: OutcomeInfo,
		Message: "Added administrator " + info.Email + " (" + role + ")", Details: accountDetails(info)})
	return info, nil
}

// UpdateAccount changes an administrator account and its tenant access.
func (a *App) UpdateAccount(ctx context.Context, actor Actor, id string, u AccountUpdate) (*AdminInfo, error) {
	info, err := a.account(ctx, id)
	if err != nil {
		return nil, err
	}
	if err := checkPrimary(actor, info, u); err != nil {
		return nil, err
	}
	admin := &info.Admin
	if u.Platform != nil && *u.Platform != (admin.Role == store.RolePlatformAdmin) {
		if admin.ID == actor.ID {
			return nil, Invalid("you cannot change your own role")
		}
		if !*u.Platform {
			if err := a.keepAnOwner(ctx, admin.TenantID); err != nil {
				return nil, err
			}
			admin.Role = store.RoleMember
		} else {
			admin.Role = store.RolePlatformAdmin
		}
	}
	if u.Disabled != nil && *u.Disabled && !admin.Disabled && admin.Role == store.RolePlatformAdmin {
		if err := a.keepAnOwner(ctx, admin.TenantID); err != nil {
			return nil, err
		}
	}
	if u.Tenants != nil {
		if err := a.checkGrants(ctx, *u.Tenants); err != nil {
			return nil, err
		}
		if err := a.Store.Tx(ctx, func(q *store.Q) error { return setGrants(ctx, q, admin.ID, *u.Tenants, a.now()) }); err != nil {
			return nil, err
		}
	}
	if err := a.changeAccount(ctx, actor, admin, AdminUpdate{Name: u.Name, Disabled: u.Disabled, Password: u.Password, Role: roleChange(u)}); err != nil {
		return nil, err
	}
	if info, err = a.account(ctx, id); err != nil {
		return nil, err
	}
	if u.Tenants != nil {
		a.audit(ctx, actor, Event{Type: "admin.access_changed", Outcome: OutcomeInfo,
			Message: "Changed the tenants of " + info.Email, Details: accountDetails(info)})
	}
	return info, nil
}

func roleChange(u AccountUpdate) *string {
	if u.Platform == nil {
		return nil
	}
	r := store.RoleMember
	if *u.Platform {
		r = store.RolePlatformAdmin
	}
	return &r
}

func accountDetails(info *AdminInfo) map[string]any {
	tenants := make([]string, len(info.Tenants))
	for i, t := range info.Tenants {
		tenants[i] = t.Slug + ":" + t.Role
	}
	return map[string]any{"admin_id": info.ID, "role": info.Role, "tenants": tenants}
}

// DeleteAccount removes an administrator account.
func (a *App) DeleteAccount(ctx context.Context, actor Actor, id string) error {
	if id == actor.ID {
		return Invalid("you cannot remove your own account")
	}
	info, err := a.account(ctx, id)
	if err != nil {
		return err
	}
	if info.Primary {
		return Forbidden("the main platform administrator cannot be removed")
	}
	if info.Role == store.RolePlatformAdmin && !info.Disabled {
		if err := a.keepAnOwner(ctx, info.TenantID); err != nil {
			return err
		}
	}
	if err := a.Store.DeleteAdmin(ctx, info.TenantID, id); err != nil {
		return notFound(err, "administrator")
	}
	a.audit(ctx, actor, Event{Type: "admin.deleted", Outcome: OutcomeInfo, Message: "Removed administrator " + info.Email,
		Details: map[string]any{"admin_id": id}})
	return nil
}
