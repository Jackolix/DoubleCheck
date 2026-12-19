package store

import (
	"context"
	"time"
)

// LockMachine makes concurrent transactions about the same machine wait for
// each other (SQLite has one writer at a time anyway).
func (q *Q) LockMachine(ctx context.Context, tenantID, id string) error {
	return q.execOne(ctx, `UPDATE machines SET updated_at = updated_at WHERE tenant_id = ? AND id = ?`, tenantID, id)
}

func (q *Q) CreateRecoveryCode(ctx context.Context, c *RecoveryCode) error {
	_, err := q.exec(ctx, `INSERT INTO recovery_codes (id, tenant_id, machine_id, code, created_at, confirmed_at, shown_at)
		VALUES (?, ?, ?, ?, ?, ?, ?)`, c.ID, c.TenantID, c.MachineID, c.Code, c.CreatedAt, c.ConfirmedAt, c.ShownAt)
	return err
}

// ListRecoveryCodes returns a machine's codes, oldest first.
func (q *Q) ListRecoveryCodes(ctx context.Context, tenantID, machineID string) ([]RecoveryCode, error) {
	var cs []RecoveryCode
	err := q.sel(ctx, &cs, `SELECT * FROM recovery_codes WHERE tenant_id = ? AND machine_id = ? ORDER BY created_at, id`,
		tenantID, machineID)
	return cs, err
}

// ConfirmRecoveryCode records that the machine has this code, and forgets its
// other ones.
func (q *Q) ConfirmRecoveryCode(ctx context.Context, tenantID, machineID, id string, now time.Time) error {
	if err := q.execOne(ctx, `UPDATE recovery_codes SET confirmed_at = ? WHERE tenant_id = ? AND machine_id = ? AND id = ?`,
		now, tenantID, machineID, id); err != nil {
		return err
	}
	if _, err := q.exec(ctx, `DELETE FROM recovery_codes WHERE tenant_id = ? AND machine_id = ? AND id <> ?`,
		tenantID, machineID, id); err != nil {
		return err
	}
	return q.SetMachineRecoveryCodeAt(ctx, tenantID, machineID, &now)
}

// ShowRecoveryCodes records that a machine's codes were shown, unless they
// were before.
func (q *Q) ShowRecoveryCodes(ctx context.Context, tenantID, machineID string, now time.Time) error {
	_, err := q.exec(ctx, `UPDATE recovery_codes SET shown_at = ? WHERE tenant_id = ? AND machine_id = ? AND shown_at IS NULL`,
		now, tenantID, machineID)
	return err
}

func (q *Q) DeleteRecoveryCode(ctx context.Context, tenantID, machineID, id string) error {
	return q.execOne(ctx, `DELETE FROM recovery_codes WHERE tenant_id = ? AND machine_id = ? AND id = ?`, tenantID, machineID, id)
}

func (q *Q) SetMachineRecoveryCodeAt(ctx context.Context, tenantID, id string, at *time.Time) error {
	return q.execOne(ctx, `UPDATE machines SET recovery_code_at = ? WHERE tenant_id = ? AND id = ?`, at, tenantID, id)
}
