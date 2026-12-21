package app

import (
	"context"
	"errors"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

// Tenant access in multi mode
//
// Every administrator account is kept in the platform tenant and signs in at
// the same address. A platform administrator may open every customer tenant
// and acts there as an owner; any other account (role member) may open the
// tenants admin_tenants lists, with the role given there. The session
// remembers which tenant the console shows.

// tenantRole returns the role an administrator has in a customer tenant, or
// ErrNotFound when they may not open it.
func (a *App) tenantRole(ctx context.Context, admin *store.Admin, t *store.Tenant) (string, error) {
	if t.Kind != store.TenantCustomer {
		return "", store.ErrNotFound
	}
	if admin.Role == store.RolePlatformAdmin {
		return store.RoleOwner, nil
	}
	if !t.Enabled {
		return "", store.ErrNotFound
	}
	return a.Store.GetAdminTenantRole(ctx, admin.ID, t.ID)
}

// resolveSession finds the tenant a session shows and the administrator's
// role there. A tenant the administrator may no longer open is closed.
func (a *App) resolveSession(ctx context.Context, sess *store.Session, admin *store.Admin) (*AdminSession, error) {
	home, err := a.Store.GetTenant(ctx, sess.TenantID)
	if err != nil {
		return nil, err
	}
	if !home.Enabled {
		return nil, store.ErrNotFound
	}
	s := &AdminSession{Session: sess, Admin: admin, Tenant: home, Role: admin.Role}
	if a.Mode() != config.ModeMulti || sess.ActiveTenantID == nil {
		return s, nil
	}
	t, err := a.Store.GetTenant(ctx, *sess.ActiveTenantID)
	if err == nil {
		var role string
		if role, err = a.tenantRole(ctx, admin, t); err == nil {
			s.Tenant, s.Role = t, role
			return s, nil
		}
	}
	if !errors.Is(err, store.ErrNotFound) {
		return nil, err
	}
	if err := a.Store.SetSessionTenant(ctx, sess.ID, nil); err != nil && !errors.Is(err, store.ErrNotFound) {
		return nil, err
	}
	sess.ActiveTenantID = nil
	return s, nil
}

// TenantChoice is a tenant an administrator may open, with their role there.
type TenantChoice struct {
	ID, Slug, Name, Role string
	Enabled              bool
}

// TenantChoices lists the tenants the session's administrator may open
// (multi mode; nil in single mode).
func (a *App) TenantChoices(ctx context.Context, s *AdminSession) ([]TenantChoice, error) {
	if a.Mode() != config.ModeMulti {
		return nil, nil
	}
	if s.IsPlatform() {
		ts, err := a.Store.ListTenants(ctx)
		if err != nil {
			return nil, err
		}
		out := make([]TenantChoice, 0, len(ts))
		for _, t := range ts {
			if t.Kind == store.TenantCustomer {
				out = append(out, TenantChoice{ID: t.ID, Slug: t.Slug, Name: t.Name, Role: store.RoleOwner, Enabled: t.Enabled})
			}
		}
		return out, nil
	}
	ts, err := a.Store.ListAdminTenants(ctx, s.Admin.ID)
	if err != nil {
		return nil, err
	}
	out := make([]TenantChoice, len(ts))
	for i, t := range ts {
		out[i] = TenantChoice{ID: t.TenantID, Slug: t.Slug, Name: t.Name, Role: t.Role, Enabled: t.Enabled}
	}
	return out, nil
}

// OpenTenant switches the console of a session to another tenant; "" closes
// the tenant (the platform pages, or the choice of a tenant).
func (a *App) OpenTenant(ctx context.Context, s *AdminSession, tenantID, ip string) (*AdminSession, error) {
	if a.Mode() != config.ModeMulti {
		return nil, Invalid("there is only one organization on this server")
	}
	var active *string
	if tenantID != "" {
		t, err := a.Store.GetTenant(ctx, tenantID)
		if err == nil {
			_, err = a.tenantRole(ctx, s.Admin, t)
		}
		if err != nil {
			return nil, notFound(err, "tenant")
		}
		active = &t.ID
	}
	if err := a.Store.SetSessionTenant(ctx, s.Session.ID, active); err != nil {
		return nil, err
	}
	s.Session.ActiveTenantID = active
	return a.resolveSession(ctx, s.Session, s.Admin)
}

// ---------------------------------------------------------- migration

// moveTenantAdmins moves the administrators that earlier versions kept in
// customer tenants to the platform tenant, with access to their tenant in
// the same role. Their sessions end.
//
// Emails were never verified, and an owner could create an administrator
// with any email in their tenant. So accounts are never merged: when the
// email is in the platform tenant already, the legacy account is removed and
// logged, and a platform administrator decides who gets access.
func (a *App) moveTenantAdmins(ctx context.Context, platform *store.Tenant) error {
	admins, err := a.Store.ListAdminsOfTenantKind(ctx, store.TenantCustomer)
	if err != nil || len(admins) == 0 {
		return err
	}
	pc, err := a.tenantCipher(platform)
	if err != nil {
		return err
	}
	for i := range admins {
		old := &admins[i]
		err := a.Store.Tx(ctx, func(q *store.Q) error {
			now := a.now()
			if _, err := q.GetAdminByEmail(ctx, platform.ID, old.EmailNorm); err == nil {
				a.Log.Warn("removed an administrator whose email has an account already; give that account access if it is the same person",
					"email", old.Email, "tenant", old.TenantID, "role", old.Role)
				return q.DeleteAdmin(ctx, old.TenantID, old.ID)
			} else if !errors.Is(err, store.ErrNotFound) {
				return err
			}
			secret := old.MFASecret
			if secret != nil {
				tc, err := a.tenantCipherByID(ctx, old.TenantID)
				if err != nil {
					return err
				}
				plain, err := tc.DecryptString("admin.mfa", old.ID, *secret)
				if err != nil {
					return err
				}
				enc, err := pc.EncryptString("admin.mfa", old.ID, plain)
				if err != nil {
					return err
				}
				secret = &enc
			}
			if err := q.DeleteAdminSessions(ctx, old.ID, ""); err != nil {
				return err
			}
			if err := q.MoveAdmin(ctx, old.ID, old.TenantID, platform.ID, store.RoleMember, secret, now); err != nil {
				return err
			}
			return q.SetAdminTenant(ctx, old.ID, old.TenantID, old.Role, now)
		})
		if errors.Is(err, store.ErrNotFound) {
			continue // another replica moved it
		}
		if err != nil {
			return err
		}
		a.Log.Info("moved administrator to the platform", "email", old.Email, "tenant", old.TenantID)
	}
	return nil
}
