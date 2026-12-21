package app

import (
	"context"
	"errors"
	"strings"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

// Operations for the `doublecheck` command line. They run with direct
// database access, so they are trusted like the server itself.

// ResolveTenant finds the tenant a CLI command targets: the platform tenant
// when platform is set, the tenant with slug, or the default tenant.
func (a *App) ResolveTenant(ctx context.Context, slug string, platform bool) (*store.Tenant, error) {
	switch {
	case platform:
		if a.Mode() != config.ModeMulti {
			return nil, errors.New("platform admins only exist in multi mode")
		}
		return a.PlatformTenant(ctx)
	case slug != "":
		t, err := a.Store.GetTenantBySlug(ctx, strings.ToLower(slug))
		if err != nil {
			return nil, errors.New("no tenant with slug " + slug)
		}
		return t, nil
	case a.Mode() == config.ModeSingle:
		return a.DefaultTenant(ctx)
	default:
		return nil, errors.New("multi mode: pass --tenant <slug> or --platform")
	}
}

func cliActor(t *store.Tenant) Actor {
	// Whoever runs it has the server itself, so it acts as a platform administrator.
	return Actor{TenantID: t.ID, Type: ActorSystem, Name: "command line", Platform: true}
}

// CLICreateAdmin creates an administrator.
func (a *App) CLICreateAdmin(ctx context.Context, t *store.Tenant, email, name, role, password string) (*store.Admin, error) {
	if t.Kind == store.TenantPlatform {
		role = store.RolePlatformAdmin
	} else if !validTenantRole(role) {
		return nil, Invalid("role must be owner, admin or viewer")
	}
	if t.Kind == store.TenantCustomer {
		// Multi mode: an account on the platform with access to the tenant.
		info, err := a.CreateAdmin(ctx, cliActor(t), email, name, role, password)
		if err != nil {
			return nil, err
		}
		_ = a.Store.DeleteState(ctx, setupTokenKey)
		admin := info.Admin
		admin.Role = info.Role
		return &admin, nil
	}
	admin, err := a.insertAdmin(ctx, a.Store.Q, t.ID, email, name, role, password)
	if err != nil {
		return nil, err
	}
	_ = a.Store.DeleteState(ctx, setupTokenKey)
	a.audit(ctx, cliActor(t), Event{Type: "admin.created", Outcome: OutcomeInfo, Message: "Added administrator " + admin.Email + " from the command line"})
	return admin, nil
}

// ResolveAccountTenant is ResolveTenant for commands that find an existing
// account: in multi mode every account is on the platform, so a tenant need
// not be named.
func (a *App) ResolveAccountTenant(ctx context.Context, slug string, platform bool) (*store.Tenant, error) {
	if a.Mode() == config.ModeMulti && slug == "" {
		platform = true
	}
	return a.ResolveTenant(ctx, slug, platform)
}

// CLIResetAdmin sets a new password, optionally turns off the admin's
// two-factor sign-in and re-enables the account.
func (a *App) CLIResetAdmin(ctx context.Context, t *store.Tenant, email, password string, disableMFA bool) error {
	home := t
	if t.Kind == store.TenantCustomer { // multi mode: accounts are on the platform
		var err error
		if home, err = a.PlatformTenant(ctx); err != nil {
			return err
		}
	}
	admin, err := a.Store.GetAdminByEmail(ctx, home.ID, store.NormalizeName(email))
	if err != nil {
		return errors.New("no administrator " + email + " in tenant " + t.Slug)
	}
	if password != "" {
		if err := checkPassword(password); err != nil {
			return err
		}
		if admin.PasswordHash, err = a.hashPassword(password); err != nil {
			return err
		}
	}
	if disableMFA {
		admin.MFAEnabled, admin.MFASecret, admin.MFALastStep = false, nil, 0
	}
	admin.Disabled, admin.UpdatedAt = false, a.now()
	if err := a.Store.UpdateAdmin(ctx, admin); err != nil {
		return err
	}
	_ = a.Store.DeleteAdminSessions(ctx, admin.ID, "")
	a.audit(ctx, cliActor(t), Event{Type: "admin.reset", Outcome: OutcomeInfo,
		Message: "Reset administrator " + admin.Email + " from the command line",
		Details: map[string]any{"password": password != "", "mfa_disabled": disableMFA}})
	return nil
}

// CLICreateTenant creates a customer tenant (multi mode).
func (a *App) CLICreateTenant(ctx context.Context, in CreateTenantInput) (*store.TenantStats, error) {
	pt, err := a.PlatformTenant(ctx)
	if err != nil {
		return nil, errors.New("tenants can only be created in multi mode")
	}
	return a.CreateTenant(ctx, cliActor(pt), in)
}
