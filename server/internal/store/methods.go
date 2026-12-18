package store

import (
	"context"
	"time"
)

func (q *Q) CreateMethod(ctx context.Context, m *Method) error {
	_, err := q.exec(ctx, `INSERT INTO mfa_methods (id, tenant_id, user_id, type, name, status, is_primary, allow_offline,
			touch_policy, secret, yubikey_private_id, yubikey_public_id, yubikey_slot, counter, session_counter,
			last_step, created_by, created_at, updated_at, verified_at, last_used_at)
		VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
		m.ID, m.TenantID, m.UserID, m.Type, m.Name, m.Status, m.IsPrimary, m.AllowOffline, m.TouchPolicy, m.Secret,
		m.YubiKeyPrivateID, m.YubiKeyPublicID, m.YubiKeySlot, m.Counter, m.SessionCounter, m.LastStep, m.CreatedBy,
		m.CreatedAt, m.UpdatedAt, m.VerifiedAt, m.LastUsedAt)
	return err
}

func (q *Q) GetMethod(ctx context.Context, tenantID, userID, id string) (*Method, error) {
	var m Method
	return &m, q.get(ctx, &m, `SELECT * FROM mfa_methods WHERE tenant_id = ? AND user_id = ? AND id = ?`,
		tenantID, userID, id)
}

// ListMethods returns a user's methods, primary first. Pending methods are
// included only if includePending is set.
func (q *Q) ListMethods(ctx context.Context, tenantID, userID string, includePending bool) ([]Method, error) {
	var ms []Method
	query := `SELECT * FROM mfa_methods WHERE tenant_id = ? AND user_id = ?`
	args := []any{tenantID, userID}
	if !includePending {
		query += ` AND status <> ?`
		args = append(args, MethodPending)
	}
	err := q.sel(ctx, &ms, query+` ORDER BY is_primary DESC, created_at`, args...)
	return ms, err
}

// ListActiveMethods returns a user's active methods, primary first.
func (q *Q) ListActiveMethods(ctx context.Context, tenantID, userID string) ([]Method, error) {
	var ms []Method
	err := q.sel(ctx, &ms, `SELECT * FROM mfa_methods WHERE tenant_id = ? AND user_id = ? AND status = ?
		ORDER BY is_primary DESC, created_at`, tenantID, userID, MethodActive)
	return ms, err
}

func (q *Q) UpdateMethod(ctx context.Context, m *Method) error {
	return q.execOne(ctx, `UPDATE mfa_methods SET name = ?, status = ?, is_primary = ?, allow_offline = ?,
			touch_policy = ?, yubikey_public_id = ?, counter = ?, session_counter = ?, last_step = ?,
			updated_at = ?, verified_at = ?, last_used_at = ?
		WHERE tenant_id = ? AND id = ?`,
		m.Name, m.Status, m.IsPrimary, m.AllowOffline, m.TouchPolicy, m.YubiKeyPublicID, m.Counter,
		m.SessionCounter, m.LastStep, m.UpdatedAt, m.VerifiedAt, m.LastUsedAt, m.TenantID, m.ID)
}

// AdvanceMethodCounters stores new replay-protection state, but only if it
// moved forward. It returns false if another request already used the code
// (concurrent replay), which the caller must treat as a failed attempt.
func (q *Q) AdvanceMethodCounters(ctx context.Context, m *Method, now time.Time) (bool, error) {
	n, err := q.exec(ctx, `UPDATE mfa_methods SET counter = ?, session_counter = ?, last_step = ?, last_used_at = ?, updated_at = ?
		WHERE tenant_id = ? AND id = ? AND (counter < ? OR (counter = ? AND session_counter < ?) OR last_step < ?)`,
		m.Counter, m.SessionCounter, m.LastStep, now, now, m.TenantID, m.ID,
		m.Counter, m.Counter, m.SessionCounter, m.LastStep)
	return n == 1, err
}

// SetYubiKeyPublicID pins a Yubico OTP method to the public ID of the key it
// was first used with. It touches nothing else, so it cannot set the replay
// counters back that AdvanceMethodCounters just stored.
func (q *Q) SetYubiKeyPublicID(ctx context.Context, tenantID, id, publicID string) error {
	_, err := q.exec(ctx, `UPDATE mfa_methods SET yubikey_public_id = ? WHERE tenant_id = ? AND id = ? AND yubikey_public_id IS NULL`,
		publicID, tenantID, id)
	return err
}

// ClearPrimary unsets the primary flag on all of a user's methods.
func (q *Q) ClearPrimary(ctx context.Context, tenantID, userID string) error {
	_, err := q.exec(ctx, `UPDATE mfa_methods SET is_primary = ? WHERE tenant_id = ? AND user_id = ?`, false, tenantID, userID)
	return err
}

func (q *Q) DeleteMethod(ctx context.Context, tenantID, userID, id string) error {
	return q.execOne(ctx, `DELETE FROM mfa_methods WHERE tenant_id = ? AND user_id = ? AND id = ?`, tenantID, userID, id)
}

// MoveMethods gives the methods of one user to another and returns how many
// moved. Unverified methods of the source are dropped, and so are its offline
// grants: machines hold those secrets for the source account. When keepPrimary
// is set the target keeps its own primary method.
func (q *Q) MoveMethods(ctx context.Context, tenantID, fromID, toID string, keepPrimary bool, now time.Time) (int64, error) {
	if err := q.DeleteUserPendingMethods(ctx, tenantID, fromID); err != nil {
		return 0, err
	}
	if _, err := q.exec(ctx, `DELETE FROM offline_grants WHERE tenant_id = ? AND user_id = ?`, tenantID, fromID); err != nil {
		return 0, err
	}
	if keepPrimary {
		if err := q.ClearPrimary(ctx, tenantID, fromID); err != nil {
			return 0, err
		}
	}
	return q.exec(ctx, `UPDATE mfa_methods SET user_id = ?, updated_at = ? WHERE tenant_id = ? AND user_id = ?`,
		toID, now, tenantID, fromID)
}

// DeletePendingMethods removes unverified methods created before cutoff.
func (q *Q) DeletePendingMethods(ctx context.Context, cutoff time.Time) (int64, error) {
	return q.exec(ctx, `DELETE FROM mfa_methods WHERE status = ? AND created_at < ?`, MethodPending, cutoff)
}

// DeleteUserPendingMethods removes a user's unverified methods (a new
// enrollment replaces an abandoned one).
func (q *Q) DeleteUserPendingMethods(ctx context.Context, tenantID, userID string) error {
	_, err := q.exec(ctx, `DELETE FROM mfa_methods WHERE tenant_id = ? AND user_id = ? AND status = ?`,
		tenantID, userID, MethodPending)
	return err
}

// ---------------------------------------------------------- offline grants

// UpsertOfflineGrant records that machineID holds user's secret for methodID.
func (q *Q) UpsertOfflineGrant(ctx context.Context, g *OfflineGrant) error {
	_, err := q.exec(ctx, `INSERT INTO offline_grants (id, tenant_id, user_id, machine_id, method_id, tpm_protected, granted_at, revoked_at)
		VALUES (?, ?, ?, ?, ?, ?, ?, NULL)
		ON CONFLICT (machine_id, user_id) DO UPDATE SET method_id = excluded.method_id,
			tpm_protected = excluded.tpm_protected, granted_at = excluded.granted_at, revoked_at = NULL`,
		g.ID, g.TenantID, g.UserID, g.MachineID, g.MethodID, g.TPMProtected, g.GrantedAt)
	return err
}

func (q *Q) GetOfflineGrant(ctx context.Context, tenantID, machineID, userID string) (*OfflineGrant, error) {
	var g OfflineGrant
	return &g, q.get(ctx, &g, `SELECT g.*, m.hostname AS machine_hostname FROM offline_grants g
		JOIN machines m ON m.id = g.machine_id
		WHERE g.tenant_id = ? AND g.machine_id = ? AND g.user_id = ?`, tenantID, machineID, userID)
}

func (q *Q) ListUserOfflineGrants(ctx context.Context, tenantID, userID string) ([]OfflineGrant, error) {
	var gs []OfflineGrant
	err := q.sel(ctx, &gs, `SELECT g.*, m.hostname AS machine_hostname FROM offline_grants g
		JOIN machines m ON m.id = g.machine_id
		WHERE g.tenant_id = ? AND g.user_id = ? ORDER BY g.granted_at DESC`, tenantID, userID)
	return gs, err
}

func (q *Q) RevokeOfflineGrant(ctx context.Context, tenantID, userID, id string, now time.Time) error {
	return q.execOne(ctx, `UPDATE offline_grants SET revoked_at = ? WHERE tenant_id = ? AND user_id = ? AND id = ? AND revoked_at IS NULL`,
		now, tenantID, userID, id)
}

// DeleteMachineOfflineGrants forgets every grant of a machine (used when it
// registers again: the new installation holds no secrets yet).
func (q *Q) DeleteMachineOfflineGrants(ctx context.Context, tenantID, machineID string) error {
	_, err := q.exec(ctx, `DELETE FROM offline_grants WHERE tenant_id = ? AND machine_id = ?`, tenantID, machineID)
	return err
}

// RevokeUserOfflineGrants revokes all grants of a user, or only those for
// methodID when it is not empty.
func (q *Q) RevokeUserOfflineGrants(ctx context.Context, tenantID, userID, methodID string, now time.Time) error {
	query := `UPDATE offline_grants SET revoked_at = ? WHERE tenant_id = ? AND user_id = ? AND revoked_at IS NULL`
	args := []any{now, tenantID, userID}
	if methodID != "" {
		query += ` AND method_id = ?`
		args = append(args, methodID)
	}
	_, err := q.exec(ctx, query, args...)
	return err
}
