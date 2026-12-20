package app

import (
	"context"
	"strings"

	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

var tenantRoles = []string{store.RoleOwner, store.RoleAdmin, store.RoleViewer}

func validTenantRole(r string) bool {
	for _, x := range tenantRoles {
		if r == x {
			return true
		}
	}
	return false
}

func (a Actor) requireOwner() error {
	if a.Type == ActorAdmin && a.Role != store.RoleOwner && a.Role != store.RolePlatformAdmin {
		return Forbidden("only owners can manage administrators")
	}
	return nil
}

// ListAdmins lists the administrators of the actor's tenant.
func (a *App) ListAdmins(ctx context.Context, actor Actor) ([]store.Admin, error) {
	return a.Store.ListAdmins(ctx, actor.TenantID)
}

// CreateAdmin adds an administrator to the actor's tenant.
func (a *App) CreateAdmin(ctx context.Context, actor Actor, email, name, role, password string) (*store.Admin, error) {
	if err := actor.requireOwner(); err != nil {
		return nil, err
	}
	if actor.Role == store.RolePlatformAdmin {
		role = store.RolePlatformAdmin
	} else if !validTenantRole(role) {
		return nil, Invalid("unknown role %q", role)
	}
	admin, err := a.insertAdmin(ctx, a.Store.Q, actor.TenantID, email, name, role, password)
	if err != nil {
		return nil, err
	}
	a.audit(ctx, actor, Event{Type: "admin.created", Outcome: OutcomeInfo,
		Message: "Added administrator " + admin.Email + " (" + role + ")", Details: map[string]any{"admin_id": admin.ID}})
	return admin, nil
}

// AdminUpdate changes an administrator.
type AdminUpdate struct {
	Name     *string
	Role     *string
	Disabled *bool
	Password *string
}

// UpdateAdmin changes another administrator of the actor's tenant.
func (a *App) UpdateAdmin(ctx context.Context, actor Actor, id string, u AdminUpdate) (*store.Admin, error) {
	if err := actor.requireOwner(); err != nil {
		return nil, err
	}
	admin, err := a.Store.GetAdmin(ctx, actor.TenantID, id)
	if err != nil {
		return nil, notFound(err, "administrator")
	}
	demotesOwner := false
	if u.Name != nil {
		if strings.TrimSpace(*u.Name) == "" {
			return nil, Invalid("name is required")
		}
		admin.Name = strings.TrimSpace(*u.Name)
	}
	if u.Role != nil && *u.Role != admin.Role {
		if admin.Role == store.RolePlatformAdmin || !validTenantRole(*u.Role) {
			return nil, Invalid("unknown role %q", *u.Role)
		}
		demotesOwner = admin.Role == store.RoleOwner
		admin.Role = *u.Role
	}
	if u.Disabled != nil && *u.Disabled != admin.Disabled {
		if *u.Disabled && admin.ID == actor.ID {
			return nil, Invalid("you cannot disable your own account")
		}
		demotesOwner = demotesOwner || (*u.Disabled && admin.Role == store.RoleOwner)
		admin.Disabled = *u.Disabled
	}
	if demotesOwner {
		if err := a.keepAnOwner(ctx, actor.TenantID); err != nil {
			return nil, err
		}
	}
	resetSessions := admin.Disabled
	if u.Password != nil {
		if err := checkPassword(*u.Password); err != nil {
			return nil, err
		}
		if admin.PasswordHash, err = a.hashPassword(*u.Password); err != nil {
			return nil, err
		}
		resetSessions = true
	}
	admin.UpdatedAt = a.now()
	if err := a.Store.UpdateAdmin(ctx, admin); err != nil {
		return nil, err
	}
	if resetSessions {
		_ = a.Store.DeleteAdminSessions(ctx, admin.ID, "")
	}
	a.audit(ctx, actor, Event{Type: "admin.updated", Outcome: OutcomeInfo, Message: "Changed administrator " + admin.Email,
		Details: map[string]any{"admin_id": admin.ID, "role": admin.Role, "disabled": admin.Disabled, "password_reset": u.Password != nil}})
	return admin, nil
}

// DeleteAdmin removes an administrator of the actor's tenant.
func (a *App) DeleteAdmin(ctx context.Context, actor Actor, id string) error {
	if err := actor.requireOwner(); err != nil {
		return err
	}
	if id == actor.ID {
		return Invalid("you cannot delete your own account")
	}
	admin, err := a.Store.GetAdmin(ctx, actor.TenantID, id)
	if err != nil {
		return notFound(err, "administrator")
	}
	if admin.Role == store.RoleOwner || admin.Role == store.RolePlatformAdmin {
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

// keepAnOwner fails if the tenant would be left without an active owner.
func (a *App) keepAnOwner(ctx context.Context, tenantID string) error {
	role := store.RoleOwner
	if t, err := a.Store.GetTenant(ctx, tenantID); err == nil && t.Kind == store.TenantPlatform {
		role = store.RolePlatformAdmin
	}
	n, err := a.Store.CountAdminsWithRole(ctx, tenantID, role)
	if err != nil {
		return err
	}
	if n <= 1 {
		return Invalid("at least one active %s must remain", strings.ReplaceAll(role, "_", " "))
	}
	return nil
}
