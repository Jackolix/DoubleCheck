package app

import (
	"context"
	"encoding/json"
	"errors"
	"regexp"
	"slices"
	"strings"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

const (
	defaultTenantSlug  = "default"
	platformTenantSlug = "platform"
	setupTokenKey      = "setup_token"
)

var (
	slugRE        = regexp.MustCompile(`^[a-z0-9](?:[a-z0-9-]{0,38}[a-z0-9])?$`)
	reservedSlugs = []string{"platform", "default", "admin", "api", "app", "www", "static", "assets", "mail"}
)

// Bootstrap prepares the database for the configured mode: it creates the
// default tenant (single mode) or the platform tenant (multi mode), applies
// the bootstrap admin from the configuration, and returns the one-time setup
// token while no administrator exists ("" otherwise).
func (a *App) Bootstrap(ctx context.Context) (setupToken string, err error) {
	switch a.Mode() {
	case config.ModeSingle:
		if _, err := a.ensureTenant(ctx, store.TenantDefault, defaultTenantSlug, "DoubleCheck"); err != nil {
			return "", err
		}
	case config.ModeMulti:
		if _, err := a.ensureTenant(ctx, store.TenantPlatform, platformTenantSlug, "Platform"); err != nil {
			return "", err
		}
	}

	n, err := a.Store.CountAdmins(ctx)
	if err != nil {
		return "", err
	}
	if n > 0 {
		_ = a.Store.DeleteState(ctx, setupTokenKey)
		return "", nil
	}
	if a.Cfg.BootstrapAdminEmail != "" {
		_, err := a.createFirstAdmin(ctx, a.Cfg.BootstrapAdminEmail, "Administrator", a.Cfg.BootstrapAdminPassword, "")
		if err != nil {
			return "", err
		}
		a.Log.Info("created bootstrap administrator", "email", a.Cfg.BootstrapAdminEmail)
		return "", nil
	}
	// Reuse the token across restarts (and replicas) until setup completes.
	token, err := a.Store.GetState(ctx, setupTokenKey)
	if errors.Is(err, store.ErrNotFound) {
		token = humanCode() + "-" + humanCode()
		err = a.Store.SetState(ctx, setupTokenKey, token)
	}
	return token, err
}

// ensureTenant returns the first tenant of kind, creating it if needed.
func (a *App) ensureTenant(ctx context.Context, kind, slug, name string) (*store.Tenant, error) {
	t, err := a.Store.GetTenantByKind(ctx, kind)
	if err == nil {
		return t, nil
	}
	if !errors.Is(err, store.ErrNotFound) {
		return nil, err
	}
	t, err = a.newTenant(kind, slug, name)
	if err != nil {
		return nil, err
	}
	if err := a.Store.CreateTenant(ctx, t); err != nil {
		if errors.Is(err, store.ErrConflict) { // another replica won the race
			return a.Store.GetTenantByKind(ctx, kind)
		}
		return nil, err
	}
	a.Log.Info("created tenant", "kind", kind, "slug", slug)
	return t, nil
}

func (a *App) newTenant(kind, slug, name string) (*store.Tenant, error) {
	id := newID()
	wrapped, err := a.Keys.NewTenantKey(id)
	if err != nil {
		return nil, err
	}
	settings, _ := json.Marshal(DefaultSettings())
	now := a.now()
	return &store.Tenant{ID: id, Slug: slug, Name: name, Kind: kind, Enabled: true, DataKey: wrapped,
		Settings: string(settings), CreatedAt: now, UpdatedAt: now}, nil
}

// DefaultTenant returns the tenant used in single mode.
func (a *App) DefaultTenant(ctx context.Context) (*store.Tenant, error) {
	return a.Store.GetTenantByKind(ctx, store.TenantDefault)
}

// PlatformTenant returns the tenant holding platform admins (multi mode).
func (a *App) PlatformTenant(ctx context.Context) (*store.Tenant, error) {
	return a.Store.GetTenantByKind(ctx, store.TenantPlatform)
}

// SetupRequired reports whether no administrator exists yet.
func (a *App) SetupRequired(ctx context.Context) (bool, error) {
	n, err := a.Store.CountAdmins(ctx)
	return n == 0, err
}

// TenantFromHost resolves {slug}.{base domain} to a customer tenant in multi
// mode. It returns nil when the host does not name a tenant.
func (a *App) TenantFromHost(ctx context.Context, host string) *store.Tenant {
	if a.Mode() != config.ModeMulti || a.Cfg.BaseDomain == "" {
		return nil
	}
	host = strings.ToLower(host)
	if i := strings.LastIndexByte(host, ':'); i > strings.LastIndexByte(host, ']') {
		host = host[:i]
	}
	slug, ok := strings.CutSuffix(host, "."+a.Cfg.BaseDomain)
	if !ok || strings.Contains(slug, ".") {
		return nil
	}
	t, err := a.Store.GetTenantBySlug(ctx, slug)
	if err != nil || t.Kind == store.TenantPlatform || !t.Enabled {
		return nil
	}
	return t
}

// ----------------------------------------------------------- platform API

// CreateTenantInput describes a new customer tenant and its first owner.
type CreateTenantInput struct {
	Slug, Name                           string
	OwnerEmail, OwnerName, OwnerPassword string
}

// CreateTenant creates a customer tenant with an owner (multi mode).
func (a *App) CreateTenant(ctx context.Context, actor Actor, in CreateTenantInput) (*store.TenantStats, error) {
	if a.Mode() != config.ModeMulti {
		return nil, Forbidden("tenants can only be created in multi-tenant mode")
	}
	in.Slug = strings.ToLower(strings.TrimSpace(in.Slug))
	if !slugRE.MatchString(in.Slug) || slices.Contains(reservedSlugs, in.Slug) {
		return nil, Invalid("slug %q is not allowed (lowercase letters, digits and dashes)", in.Slug)
	}
	if strings.TrimSpace(in.Name) == "" {
		return nil, Invalid("name is required")
	}
	if err := checkPassword(in.OwnerPassword); err != nil {
		return nil, err
	}
	t, err := a.newTenant(store.TenantCustomer, in.Slug, strings.TrimSpace(in.Name))
	if err != nil {
		return nil, err
	}
	err = a.Store.Tx(ctx, func(q *store.Q) error {
		if err := q.CreateTenant(ctx, t); err != nil {
			if errors.Is(err, store.ErrConflict) {
				return Conflict("a tenant with slug %q already exists", in.Slug)
			}
			return err
		}
		_, err := a.insertAdmin(ctx, q, t.ID, in.OwnerEmail, in.OwnerName, store.RoleOwner, in.OwnerPassword)
		return err
	})
	if err != nil {
		return nil, err
	}
	a.audit(ctx, actor, Event{Type: "tenant.created", Outcome: OutcomeInfo, Message: "Created tenant " + t.Slug,
		Details: map[string]any{"tenant_id": t.ID, "owner": in.OwnerEmail}})
	return a.Store.GetTenantStats(ctx, t.ID)
}

// ListTenants lists customer tenants.
func (a *App) ListTenants(ctx context.Context) ([]store.TenantStats, error) {
	return a.Store.ListTenants(ctx)
}

// UpdateTenant renames or enables/disables a tenant.
func (a *App) UpdateTenant(ctx context.Context, actor Actor, id string, name *string, enabled *bool) (*store.TenantStats, error) {
	t, err := a.Store.GetTenant(ctx, id)
	if err != nil || t.Kind == store.TenantPlatform {
		return nil, NotFound("tenant")
	}
	if name != nil {
		if strings.TrimSpace(*name) == "" {
			return nil, Invalid("name is required")
		}
		t.Name = strings.TrimSpace(*name)
	}
	if enabled != nil {
		t.Enabled = *enabled
	}
	t.UpdatedAt = a.now()
	if err := a.Store.UpdateTenant(ctx, t); err != nil {
		return nil, err
	}
	a.audit(ctx, actor, Event{Type: "tenant.updated", Outcome: OutcomeInfo, Message: "Updated tenant " + t.Slug,
		Details: map[string]any{"tenant_id": t.ID, "enabled": t.Enabled}})
	return a.Store.GetTenantStats(ctx, id)
}

// DeleteTenant removes a customer tenant and all its data.
func (a *App) DeleteTenant(ctx context.Context, actor Actor, id string) error {
	t, err := a.Store.GetTenant(ctx, id)
	if err != nil || t.Kind != store.TenantCustomer {
		return NotFound("tenant")
	}
	if err := a.Store.DeleteTenant(ctx, id); err != nil {
		return notFound(err, "tenant")
	}
	a.Keys.Forget(id)
	a.audit(ctx, actor, Event{Type: "tenant.deleted", Outcome: OutcomeInfo, Message: "Deleted tenant " + t.Slug,
		Details: map[string]any{"tenant_id": t.ID}})
	return nil
}
