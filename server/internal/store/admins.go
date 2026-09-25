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
