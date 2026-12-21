package store

import (
	"context"
	"time"
)

func (q *Q) CreateTenant(ctx context.Context, t *Tenant) error {
	_, err := q.exec(ctx, `INSERT INTO tenants (id, slug, name, kind, enabled, data_key, settings, created_at, updated_at)
		VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)`,
		t.ID, t.Slug, t.Name, t.Kind, t.Enabled, t.DataKey, t.Settings, t.CreatedAt, t.UpdatedAt)
	return err
}

func (q *Q) GetTenant(ctx context.Context, id string) (*Tenant, error) {
	var t Tenant
	return &t, q.get(ctx, &t, `SELECT * FROM tenants WHERE id = ?`, id)
}

func (q *Q) GetTenantBySlug(ctx context.Context, slug string) (*Tenant, error) {
	var t Tenant
	return &t, q.get(ctx, &t, `SELECT * FROM tenants WHERE slug = ?`, slug)
}

// GetTenantByKind returns the first tenant of a kind (the default or platform tenant).
func (q *Q) GetTenantByKind(ctx context.Context, kind string) (*Tenant, error) {
	var t Tenant
	return &t, q.get(ctx, &t, `SELECT * FROM tenants WHERE kind = ? ORDER BY created_at LIMIT 1`, kind)
}

// ListTenants returns customer and default tenants with usage counters.
func (q *Q) ListTenants(ctx context.Context) ([]TenantStats, error) {
	var ts []TenantStats
	err := q.sel(ctx, &ts, `SELECT t.*,
			(SELECT COUNT(*) FROM users u WHERE u.tenant_id = t.id) AS user_count,
			(SELECT COUNT(*) FROM machines m WHERE m.tenant_id = t.id) AS machine_count
		FROM tenants t WHERE t.kind <> ? ORDER BY t.name`, TenantPlatform)
	return ts, err
}

func (q *Q) GetTenantStats(ctx context.Context, id string) (*TenantStats, error) {
	var t TenantStats
	return &t, q.get(ctx, &t, `SELECT t.*,
			(SELECT COUNT(*) FROM users u WHERE u.tenant_id = t.id) AS user_count,
			(SELECT COUNT(*) FROM machines m WHERE m.tenant_id = t.id) AS machine_count
		FROM tenants t WHERE t.id = ?`, id)
}

func (q *Q) ListTenantIDs(ctx context.Context) ([]string, error) {
	var ids []string
	err := q.sel(ctx, &ids, `SELECT id FROM tenants WHERE kind <> ? AND enabled = ?`, TenantPlatform, true)
	return ids, err
}

func (q *Q) UpdateTenant(ctx context.Context, t *Tenant) error {
	return q.execOne(ctx, `UPDATE tenants SET slug = ?, name = ?, enabled = ?, settings = ?, updated_at = ? WHERE id = ?`,
		t.Slug, t.Name, t.Enabled, t.Settings, t.UpdatedAt, t.ID)
}

// SetTenantSettings stores a tenant's settings only, so that saving them cannot
// undo a concurrent change of its name or a platform administrator disabling it.
func (q *Q) SetTenantSettings(ctx context.Context, id, settings string, now time.Time) error {
	return q.execOne(ctx, `UPDATE tenants SET settings = ?, updated_at = ? WHERE id = ?`, settings, now, id)
}

func (q *Q) DeleteTenant(ctx context.Context, id string) error {
	return q.execOne(ctx, `DELETE FROM tenants WHERE id = ? AND kind = ?`, id, TenantCustomer)
}

// ------------------------------------------------------------ system state

func (q *Q) GetState(ctx context.Context, key string) (string, error) {
	var v string
	return v, q.get(ctx, &v, `SELECT value FROM system_state WHERE key = ?`, key)
}

func (q *Q) SetState(ctx context.Context, key, value string) error {
	_, err := q.exec(ctx, `INSERT INTO system_state (key, value) VALUES (?, ?)
		ON CONFLICT (key) DO UPDATE SET value = excluded.value`, key, value)
	return err
}

func (q *Q) DeleteState(ctx context.Context, key string) error {
	_, err := q.exec(ctx, `DELETE FROM system_state WHERE key = ?`, key)
	return err
}
