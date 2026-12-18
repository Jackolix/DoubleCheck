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
	_, err := q.exec(ctx, `INSERT INTO sessions (id, token_hash, admin_id, tenant_id, mfa_pending, ip, user_agent,
			created_at, last_seen_at, expires_at)
		VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
		s.ID, s.TokenHash, s.AdminID, s.TenantID, s.MFAPending, s.IP, s.UserAgent, s.CreatedAt, s.LastSeenAt, s.ExpiresAt)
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

func (q *Q) CompleteSessionMFA(ctx context.Context, id string) error {
	return q.execOne(ctx, `UPDATE sessions SET mfa_pending = ? WHERE id = ?`, false, id)
}

func (q *Q) DeleteSession(ctx context.Context, id string) error {
	_, err := q.exec(ctx, `DELETE FROM sessions WHERE id = ?`, id)
	return err
}

// DeleteAdminSessions signs an admin out everywhere, except keepID (may be "").
func (q *Q) DeleteAdminSessions(ctx context.Context, adminID, keepID string) error {
	_, err := q.exec(ctx, `DELETE FROM sessions WHERE admin_id = ? AND id <> ?`, adminID, keepID)
	return err
}

func (q *Q) DeleteExpiredSessions(ctx context.Context, now time.Time) (int64, error) {
	return q.exec(ctx, `DELETE FROM sessions WHERE expires_at < ?`, now)
}
