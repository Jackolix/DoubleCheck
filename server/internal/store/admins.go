package store

import (
	"context"
	"time"
)

func (q *Q) CreateAdmin(ctx context.Context, a *Admin) error {
	_, err := q.exec(ctx, `INSERT INTO admins (id, tenant_id, email, email_norm, name, role, password_hash,
			mfa_secret, mfa_enabled, mfa_last_step, disabled, last_login_at, created_at, updated_at)
		VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
		a.ID, a.TenantID, a.Email, a.EmailNorm, a.Name, a.Role, a.PasswordHash,
		a.MFASecret, a.MFAEnabled, a.MFALastStep, a.Disabled, a.LastLoginAt, a.CreatedAt, a.UpdatedAt)
	return err
}

func (q *Q) GetAdmin(ctx context.Context, tenantID, id string) (*Admin, error) {
	var a Admin
	return &a, q.get(ctx, &a, `SELECT * FROM admins WHERE tenant_id = ? AND id = ?`, tenantID, id)
}

func (q *Q) GetAdminByEmail(ctx context.Context, tenantID, emailNorm string) (*Admin, error) {
	var a Admin
	return &a, q.get(ctx, &a, `SELECT * FROM admins WHERE tenant_id = ? AND email_norm = ?`, tenantID, emailNorm)
}

func (q *Q) ListAdmins(ctx context.Context, tenantID string) ([]Admin, error) {
	var as []Admin
	err := q.sel(ctx, &as, `SELECT * FROM admins WHERE tenant_id = ? ORDER BY name, email`, tenantID)
	return as, err
}

// CountAdmins counts all administrators across tenants (setup is required while it is 0).
func (q *Q) CountAdmins(ctx context.Context) (int, error) {
	var n int
	return n, q.get(ctx, &n, `SELECT COUNT(*) FROM admins`)
}

// CountActiveOwners counts enabled owners of a tenant (the last one cannot be removed).
func (q *Q) CountActiveOwners(ctx context.Context, tenantID string) (int, error) {
	var n int
	return n, q.get(ctx, &n, `SELECT COUNT(*) FROM admins WHERE tenant_id = ? AND role = ? AND disabled = ?`,
		tenantID, RoleOwner, false)
}

func (q *Q) CountAdminsWithRole(ctx context.Context, tenantID, role string) (int, error) {
	var n int
	return n, q.get(ctx, &n, `SELECT COUNT(*) FROM admins WHERE tenant_id = ? AND role = ? AND disabled = ?`,
		tenantID, role, false)
}

func (q *Q) UpdateAdmin(ctx context.Context, a *Admin) error {
	return q.execOne(ctx, `UPDATE admins SET name = ?, role = ?, password_hash = ?, mfa_secret = ?, mfa_enabled = ?,
			mfa_last_step = ?, disabled = ?, last_login_at = ?, updated_at = ?
		WHERE tenant_id = ? AND id = ?`,
		a.Name, a.Role, a.PasswordHash, a.MFASecret, a.MFAEnabled, a.MFALastStep, a.Disabled, a.LastLoginAt,
		a.UpdatedAt, a.TenantID, a.ID)
}

// SetAdminLastLogin records a successful sign-in without touching the rest of
// the row, so that it cannot undo a concurrent change (disabling, a new role).
func (q *Q) SetAdminLastLogin(ctx context.Context, tenantID, id string, now time.Time) error {
	return q.execOne(ctx, `UPDATE admins SET last_login_at = ? WHERE tenant_id = ? AND id = ?`, now, tenantID, id)
}

// AdvanceAdminMFAStep stores the time step of an accepted authenticator code
// and clears the failure count. It reports false when that step (or a later
// one) was already used: the same code in two requests at once is accepted
// once.
func (q *Q) AdvanceAdminMFAStep(ctx context.Context, tenantID, id string, step int64, now time.Time) (bool, error) {
	n, err := q.exec(ctx, `UPDATE admins SET mfa_last_step = ?, mfa_failed_attempts = 0, mfa_locked_until = NULL,
			updated_at = ?
		WHERE tenant_id = ? AND id = ? AND mfa_last_step < ?`, step, now, tenantID, id, step)
	return n == 1, err
}

// RecordAdminMFAFailure counts a wrong authenticator code in one statement.
// When the count reaches threshold, the administrator is locked until
// now+lockFor and the count starts again. It returns the lock, if any.
func (q *Q) RecordAdminMFAFailure(ctx context.Context, tenantID, id string, threshold int, lockFor time.Duration, now time.Time) (*time.Time, error) {
	until := now.Add(lockFor)
	if _, err := q.exec(ctx, `UPDATE admins SET
			mfa_locked_until = CASE WHEN mfa_failed_attempts + 1 >= ? THEN ? ELSE mfa_locked_until END,
			mfa_failed_attempts = CASE WHEN mfa_failed_attempts + 1 >= ? THEN 0 ELSE mfa_failed_attempts + 1 END
		WHERE tenant_id = ? AND id = ?`, threshold, until, threshold, tenantID, id); err != nil {
		return nil, err
	}
	var locked *time.Time
	if err := q.get(ctx, &locked, `SELECT mfa_locked_until FROM admins WHERE tenant_id = ? AND id = ?`, tenantID, id); err != nil {
		return nil, err
	}
	if locked != nil && locked.After(now) {
		return locked, nil
	}
	return nil, nil
}

func (q *Q) DeleteAdmin(ctx context.Context, tenantID, id string) error {
	return q.execOne(ctx, `DELETE FROM admins WHERE tenant_id = ? AND id = ?`, tenantID, id)
}

// ---------------------------------------------------------------- sessions

func (q *Q) CreateSession(ctx context.Context, s *Session) error {
	_, err := q.exec(ctx, `INSERT INTO sessions (id, token_hash, admin_id, tenant_id, active_tenant_id, mfa_pending, ip,
			user_agent, created_at, last_seen_at, expires_at)
		VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
		s.ID, s.TokenHash, s.AdminID, s.TenantID, s.ActiveTenantID, s.MFAPending, s.IP, s.UserAgent, s.CreatedAt,
		s.LastSeenAt, s.ExpiresAt)
	return err
}

func (q *Q) GetSessionByTokenHash(ctx context.Context, tokenHash string) (*Session, error) {
	var s Session
	return &s, q.get(ctx, &s, `SELECT * FROM sessions WHERE token_hash = ?`, tokenHash)
}

func (q *Q) TouchSession(ctx context.Context, id string, lastSeen, expires time.Time) error {
	_, err := q.exec(ctx, `UPDATE sessions SET last_seen_at = ?, expires_at = ? WHERE id = ?`, lastSeen, expires, id)
	return err
}

// SetSessionTenant changes the tenant a session's console shows (nil: none).
func (q *Q) SetSessionTenant(ctx context.Context, id string, tenantID *string) error {
	return q.execOne(ctx, `UPDATE sessions SET active_tenant_id = ? WHERE id = ?`, tenantID, id)
}

func (q *Q) CompleteSessionMFA(ctx context.Context, id string) error {
	return q.execOne(ctx, `UPDATE sessions SET mfa_pending = ? WHERE id = ?`, false, id)
}

func (q *Q) DeleteSession(ctx context.Context, id string) error {
	_, err := q.exec(ctx, `DELETE FROM sessions WHERE id = ?`, id)
	return err
}

// DeleteAdminSessions signs an admin out everywhere, except keepID (may be "").
func (q *Q) DeleteAdminSessions(ctx context.Context, adminID, keepID string) error {
	if keepID == "" { // PostgreSQL's UUID column cannot be compared with ""
		_, err := q.exec(ctx, `DELETE FROM sessions WHERE admin_id = ?`, adminID)
		return err
	}
	_, err := q.exec(ctx, `DELETE FROM sessions WHERE admin_id = ? AND id <> ?`, adminID, keepID)
	return err
}

func (q *Q) DeleteExpiredSessions(ctx context.Context, now time.Time) (int64, error) {
	return q.exec(ctx, `DELETE FROM sessions WHERE expires_at < ?`, now)
}

// ------------------------------------------------------- tenant access

const adminTenantCols = `ta.admin_id, ta.tenant_id, ta.role, t.slug, t.name, t.enabled`

// ListAdminTenants lists the customer tenants an administrator may manage.
func (q *Q) ListAdminTenants(ctx context.Context, adminID string) ([]AdminTenant, error) {
	var out []AdminTenant
	err := q.sel(ctx, &out, `SELECT `+adminTenantCols+` FROM admin_tenants ta JOIN tenants t ON t.id = ta.tenant_id
		WHERE ta.admin_id = ? ORDER BY t.name`, adminID)
	return out, err
}

// ListAllAdminTenants lists the tenant access of every administrator.
func (q *Q) ListAllAdminTenants(ctx context.Context) ([]AdminTenant, error) {
	var out []AdminTenant
	err := q.sel(ctx, &out, `SELECT `+adminTenantCols+` FROM admin_tenants ta JOIN tenants t ON t.id = ta.tenant_id
		ORDER BY t.name`)
	return out, err
}

// GetAdminTenantRole returns an administrator's role in a tenant.
func (q *Q) GetAdminTenantRole(ctx context.Context, adminID, tenantID string) (string, error) {
	var role string
	return role, q.get(ctx, &role, `SELECT role FROM admin_tenants WHERE admin_id = ? AND tenant_id = ?`, adminID, tenantID)
}

// SetAdminTenant gives an administrator a role in a tenant, or changes it.
func (q *Q) SetAdminTenant(ctx context.Context, adminID, tenantID, role string, now time.Time) error {
	_, err := q.exec(ctx, `INSERT INTO admin_tenants (admin_id, tenant_id, role, created_at) VALUES (?, ?, ?, ?)
		ON CONFLICT (admin_id, tenant_id) DO UPDATE SET role = excluded.role`, adminID, tenantID, role, now)
	return err
}

// DeleteAdminTenant takes an administrator's access to a tenant away.
func (q *Q) DeleteAdminTenant(ctx context.Context, adminID, tenantID string) error {
	return q.execOne(ctx, `DELETE FROM admin_tenants WHERE admin_id = ? AND tenant_id = ?`, adminID, tenantID)
}

// DeleteAdminTenants takes all of an administrator's tenant access away.
func (q *Q) DeleteAdminTenants(ctx context.Context, adminID string) error {
	_, err := q.exec(ctx, `DELETE FROM admin_tenants WHERE admin_id = ?`, adminID)
	return err
}

// ListTenantAdmins lists the administrators with access to a tenant.
func (q *Q) ListTenantAdmins(ctx context.Context, tenantID string) ([]TenantAdmin, error) {
	var out []TenantAdmin
	err := q.sel(ctx, &out, `SELECT a.*, ta.role AS tenant_role,
			(SELECT COUNT(*) FROM admin_tenants o WHERE o.admin_id = a.id AND o.tenant_id <> ta.tenant_id) AS other_tenants
		FROM admin_tenants ta JOIN admins a ON a.id = ta.admin_id
		WHERE ta.tenant_id = ? ORDER BY a.name, a.email`, tenantID)
	return out, err
}

// GetTenantAdmin returns one administrator with access to a tenant.
func (q *Q) GetTenantAdmin(ctx context.Context, tenantID, adminID string) (*TenantAdmin, error) {
	var a TenantAdmin
	return &a, q.get(ctx, &a, `SELECT a.*, ta.role AS tenant_role,
			(SELECT COUNT(*) FROM admin_tenants o WHERE o.admin_id = a.id AND o.tenant_id <> ta.tenant_id) AS other_tenants
		FROM admin_tenants ta JOIN admins a ON a.id = ta.admin_id
		WHERE ta.tenant_id = ? AND ta.admin_id = ?`, tenantID, adminID)
}

// CountTenantOwners counts the enabled owners of a tenant (multi mode).
func (q *Q) CountTenantOwners(ctx context.Context, tenantID string) (int, error) {
	var n int
	return n, q.get(ctx, &n, `SELECT COUNT(*) FROM admin_tenants ta JOIN admins a ON a.id = ta.admin_id
		WHERE ta.tenant_id = ? AND ta.role = ? AND a.disabled = ?`, tenantID, RoleOwner, false)
}

// ListAdminsOfTenantKind lists the administrators kept in tenants of a kind;
// multi mode moves those of customer tenants to the platform tenant.
func (q *Q) ListAdminsOfTenantKind(ctx context.Context, kind string) ([]Admin, error) {
	var out []Admin
	err := q.sel(ctx, &out, `SELECT a.* FROM admins a JOIN tenants t ON t.id = a.tenant_id WHERE t.kind = ?
		ORDER BY a.created_at`, kind)
	return out, err
}

// MoveAdmin moves an administrator to another tenant with a new role and
// re-encrypted authenticator secret. It fails with ErrNotFound when the
// administrator is no longer in fromTenantID.
func (q *Q) MoveAdmin(ctx context.Context, id, fromTenantID, toTenantID, role string, mfaSecret *string, now time.Time) error {
	return q.execOne(ctx, `UPDATE admins SET tenant_id = ?, role = ?, mfa_secret = ?, updated_at = ?
		WHERE id = ? AND tenant_id = ?`, toTenantID, role, mfaSecret, now, id, fromTenantID)
}
