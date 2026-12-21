package app

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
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
		pt, err := a.ensureTenant(ctx, store.TenantPlatform, platformTenantSlug, "Platform")
		if err != nil {
			return "", err
		}
		if err := a.moveTenantAdmins(ctx, pt); err != nil {
			return "", fmt.Errorf("move administrators to the platform: %w", err)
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
		token = humanCode(4)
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

// CreateTenantInput describes a new customer tenant and, optionally, its
// first owner. Without a slug one is made from the name.
type CreateTenantInput struct {
	Slug, Name                           string
	OwnerEmail, OwnerName, OwnerPassword string
}

// slugFrom makes a short name from an organization name.
func slugFrom(name string) string {
	var b strings.Builder
	dash := false
	for _, r := range strings.ToLower(name) {
		switch {
		case r >= 'a' && r <= 'z', r >= '0' && r <= '9':
			b.WriteRune(r)
			dash = false
		case b.Len() > 0 && !dash:
			b.WriteByte('-')
			dash = true
		}
	}
	s := strings.Trim(b.String(), "-")
	if len(s) > 32 {
		s = strings.Trim(s[:32], "-")
	}
	if s == "" || slices.Contains(reservedSlugs, s) {
		s = "tenant" + strings.TrimPrefix("-"+s, "-")
	}
	return s
}

// CreateTenant creates a customer tenant (multi mode). With an owner email,
// that account becomes its owner: a new one with the name and password given,
// or, when no password is given, the account that has the email already.
// Platform administrators can open it either way.
func (a *App) CreateTenant(ctx context.Context, actor Actor, in CreateTenantInput) (*store.TenantStats, error) {
	if a.Mode() != config.ModeMulti {
		return nil, Forbidden("tenants can only be created in multi-tenant mode")
	}
	in.Name = strings.TrimSpace(in.Name)
	if in.Name == "" {
		return nil, Invalid("name is required")
	}
	in.Slug = strings.ToLower(strings.TrimSpace(in.Slug))
	explicit := in.Slug != ""
	if !explicit {
		in.Slug = slugFrom(in.Name)
	}
	if !slugRE.MatchString(in.Slug) || slices.Contains(reservedSlugs, in.Slug) {
		return nil, Invalid("short name %q is not allowed (lowercase letters, digits and dashes)", in.Slug)
	}
	home, err := a.PlatformTenant(ctx)
	if err != nil {
		return nil, err
	}
	in.OwnerEmail = strings.TrimSpace(in.OwnerEmail)
	for n := 1; ; n++ {
		slug := in.Slug
		if n > 1 {
			slug = fmt.Sprintf("%s-%d", in.Slug, n)
		}
		t, err := a.newTenant(store.TenantCustomer, slug, in.Name)
		if err != nil {
			return nil, err
		}
		err = a.Store.Tx(ctx, func(q *store.Q) error {
			if err := q.CreateTenant(ctx, t); err != nil {
				return err
			}
			if in.OwnerEmail == "" {
				return nil
			}
			owner, err := q.GetAdminByEmail(ctx, home.ID, store.NormalizeName(in.OwnerEmail))
			switch {
			case errors.Is(err, store.ErrNotFound):
				if in.OwnerPassword == "" {
					return Invalid("no administrator has the email %s; give a name and password to create one", in.OwnerEmail)
				}
				owner, err = a.insertAdmin(ctx, q, home.ID, in.OwnerEmail, in.OwnerName, store.RoleMember, in.OwnerPassword)
			case err == nil && in.OwnerPassword != "":
				// Emails are not verified: someone else may have made this
				// account. Giving it the tenant must be a deliberate choice.
				return Conflict("an administrator with the email %s exists already; to make that account the owner, leave the name and password empty", in.OwnerEmail)
			}
			if err != nil {
				return err
			}
			if owner.Role == store.RolePlatformAdmin {
				return nil
			}
			return q.SetAdminTenant(ctx, owner.ID, t.ID, store.RoleOwner, a.now())
		})
		if errors.Is(err, store.ErrConflict) {
			if _, e := a.Store.GetTenantBySlug(ctx, slug); e != nil {
				return nil, Conflict("an administrator with this email already exists")
			}
			if explicit || n >= 50 {
				return nil, Conflict("a tenant with short name %q already exists", slug)
			}
			continue
		}
		if err != nil {
			return nil, err
		}
		a.audit(ctx, actor, Event{Type: "tenant.created", Outcome: OutcomeInfo, Message: "Created tenant " + t.Name,
			Details: map[string]any{"tenant_id": t.ID, "slug": t.Slug, "owner": in.OwnerEmail}})
		return a.Store.GetTenantStats(ctx, t.ID)
	}
}

// ListTenants lists customer tenants.
func (a *App) ListTenants(ctx context.Context) ([]store.TenantStats, error) {
	return a.Store.ListTenants(ctx)
}

// UpdateTenant renames or enables/disables a tenant.
// A new short name moves the tenant's subdomain: the old one stops working.
// Machines are not affected, they find their tenant by their credential.
func (a *App) UpdateTenant(ctx context.Context, actor Actor, id string, name, slug *string, enabled *bool) (*store.TenantStats, error) {
	t, err := a.Store.GetTenant(ctx, id)
	if err != nil || t.Kind == store.TenantPlatform {
		return nil, NotFound("tenant")
	}
	oldSlug := t.Slug
	if slug != nil {
		s := strings.ToLower(strings.TrimSpace(*slug))
		if t.Kind != store.TenantCustomer && s != t.Slug {
			return nil, Invalid("only a customer tenant's short name can change")
		}
		if !slugRE.MatchString(s) || slices.Contains(reservedSlugs, s) {
			return nil, Invalid("short name %q is not allowed (lowercase letters, digits and dashes)", s)
		}
		t.Slug = s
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
	if err := a.Store.UpdateTenant(ctx, t); errors.Is(err, store.ErrConflict) {
		return nil, Conflict("a tenant with short name %q already exists", t.Slug)
	} else if err != nil {
		return nil, err
	}
	msg := "Updated tenant " + t.Slug
	if t.Slug != oldSlug {
		msg = "Changed the short name of tenant " + oldSlug + " to " + t.Slug
	}
	a.audit(ctx, actor, Event{Type: "tenant.updated", Outcome: OutcomeInfo, Message: msg,
		Details: map[string]any{"tenant_id": t.ID, "enabled": t.Enabled, "slug": t.Slug}})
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
