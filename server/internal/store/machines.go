package store

import (
	"context"
	"strings"
	"time"
)

// UpsertMachine registers a machine, or re-registers it (new credential) if
// the tenant already knows its GUID. It returns the stored row.
func (q *Q) UpsertMachine(ctx context.Context, m *Machine) (*Machine, error) {
	_, err := q.exec(ctx, `INSERT INTO machines (id, tenant_id, machine_guid, hostname, os_version, client_version,
			ip_address, secret_hash, enabled, notes, registered_via, enrollment_token_id, tpm_available, last_seen_at,
			created_at, updated_at)
		VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
		ON CONFLICT (tenant_id, machine_guid) DO UPDATE SET hostname = excluded.hostname,
			os_version = excluded.os_version, client_version = excluded.client_version,
			ip_address = excluded.ip_address, secret_hash = excluded.secret_hash,
			registered_via = excluded.registered_via, enrollment_token_id = excluded.enrollment_token_id,
			tpm_available = excluded.tpm_available, last_seen_at = excluded.last_seen_at,
			updated_at = excluded.updated_at`,
		m.ID, m.TenantID, m.MachineGUID, m.Hostname, m.OSVersion, m.ClientVersion, m.IPAddress, m.SecretHash,
		m.Enabled, m.Notes, m.RegisteredVia, m.EnrollmentTokenID, m.TPMAvailable, m.LastSeenAt, m.CreatedAt, m.UpdatedAt)
	if err != nil {
		return nil, err
	}
	var out Machine
	return &out, q.get(ctx, &out, `SELECT * FROM machines WHERE tenant_id = ? AND machine_guid = ?`, m.TenantID, m.MachineGUID)
}

func (q *Q) GetMachine(ctx context.Context, tenantID, id string) (*Machine, error) {
	var m Machine
	return &m, q.get(ctx, &m, `SELECT * FROM machines WHERE tenant_id = ? AND id = ?`, tenantID, id)
}

// GetMachineByID loads a machine without a tenant (machine authentication
// resolves the tenant from the machine).
func (q *Q) GetMachineByID(ctx context.Context, id string) (*Machine, error) {
	var m Machine
	return &m, q.get(ctx, &m, `SELECT * FROM machines WHERE id = ?`, id)
}

// Values of MachineFilter.Status. All of them leave out blocked machines.
const (
	MachineInactive       = "inactive"         // not in contact since MachineFilter.InactiveSince
	MachineNoRecoveryCode = "no_recovery_code" // has not confirmed a recovery code
	MachineOfflineSignIn  = "offline_sign_in"  // holds the offline secret of a user
)

// Conditions that the list and the dashboard counters share.
const (
	machineInactive = `COALESCE(last_seen_at, created_at) < ?`
	machineOffline  = `EXISTS (SELECT 1 FROM offline_grants g WHERE g.machine_id = machines.id AND g.revoked_at IS NULL)`
)

// MachineFilter narrows ListMachines.
type MachineFilter struct {
	Query          string
	Status         string // "" for every machine
	InactiveSince  time.Time
	ByVersion      bool     // only machines with one of ClientVersions
	ClientVersions []string // none: no machine matches
	Offset, Limit  int
}

func (q *Q) ListMachines(ctx context.Context, tenantID string, f MachineFilter) ([]Machine, int, error) {
	where := []string{"tenant_id = ?"}
	args := []any{tenantID}
	if f.ByVersion {
		if len(f.ClientVersions) == 0 {
			return nil, 0, nil
		}
		where = append(where, "client_version IN (?"+strings.Repeat(", ?", len(f.ClientVersions)-1)+")")
		for _, v := range f.ClientVersions {
			args = append(args, v)
		}
	}
	if f.Status != "" {
		where = append(where, "enabled = ?")
		args = append(args, true)
	}
	switch f.Status {
	case MachineInactive:
		where = append(where, machineInactive)
		args = append(args, f.InactiveSince)
	case MachineNoRecoveryCode:
		where = append(where, "recovery_code_at IS NULL")
	case MachineOfflineSignIn:
		where = append(where, machineOffline)
	}
	if f.Query != "" {
		where = append(where, `(lower(hostname) LIKE ? ESCAPE '\' OR lower(machine_guid) LIKE ? ESCAPE '\' OR lower(ip_address) LIKE ? ESCAPE '\')`)
		p := likePattern(f.Query)
		args = append(args, p, p, p)
	}
	cond := " WHERE " + strings.Join(where, " AND ")
	var total int
	if err := q.get(ctx, &total, `SELECT COUNT(*) FROM machines`+cond, args...); err != nil {
		return nil, 0, err
	}
	var ms []Machine
	err := q.sel(ctx, &ms, `SELECT * FROM machines`+cond+` ORDER BY lower(hostname) LIMIT ? OFFSET ?`,
		append(args, f.Limit, f.Offset)...)
	return ms, total, err
}

// MachineHostnames returns the names of a tenant's machines by ID.
func (q *Q) MachineHostnames(ctx context.Context, tenantID string) (map[string]string, error) {
	var rows []struct {
		ID       string `db:"id"`
		Hostname string `db:"hostname"`
	}
	err := q.sel(ctx, &rows, `SELECT id, hostname FROM machines WHERE tenant_id = ?`, tenantID)
	names := make(map[string]string, len(rows))
	for _, r := range rows {
		names[r.ID] = r.Hostname
	}
	return names, err
}

func (q *Q) UpdateMachine(ctx context.Context, m *Machine) error {
	return q.execOne(ctx, `UPDATE machines SET hostname = ?, os_version = ?, client_version = ?, ip_address = ?,
			enabled = ?, notes = ?, tpm_available = ?, last_seen_at = ?, updated_at = ?
		WHERE tenant_id = ? AND id = ?`,
		m.Hostname, m.OSVersion, m.ClientVersion, m.IPAddress, m.Enabled, m.Notes, m.TPMAvailable, m.LastSeenAt,
		m.UpdatedAt, m.TenantID, m.ID)
}

// ReportMachine stores what a machine says about itself. What administrators
// decide (enabled, notes) is not written, so a report cannot undo a change
// that is made at the same time.
func (q *Q) ReportMachine(ctx context.Context, m *Machine) error {
	return q.execOne(ctx, `UPDATE machines SET hostname = ?, os_version = ?, client_version = ?, ip_address = ?,
			tpm_available = ?, last_seen_at = ?, updated_at = ?
		WHERE tenant_id = ? AND id = ?`,
		m.Hostname, m.OSVersion, m.ClientVersion, m.IPAddress, m.TPMAvailable, m.LastSeenAt, m.UpdatedAt, m.TenantID, m.ID)
}

// SetUpdateChecked stores that the machine's updater asked for an update.
func (q *Q) SetUpdateChecked(ctx context.Context, m *Machine) error {
	return q.execOne(ctx, `UPDATE machines SET client_version = ?, update_checked_at = ?, last_seen_at = ?
		WHERE tenant_id = ? AND id = ?`, m.ClientVersion, m.UpdateCheckedAt, m.LastSeenAt, m.TenantID, m.ID)
}

// SetUpdateResult stores how the last update ended, and whether one is requested.
func (q *Q) SetUpdateResult(ctx context.Context, m *Machine) error {
	return q.execOne(ctx, `UPDATE machines SET update_requested_at = ?, update_failed_at = ?, update_failed_version = ?,
			update_error = ?
		WHERE tenant_id = ? AND id = ?`,
		m.UpdateRequestedAt, m.UpdateFailedAt, m.UpdateFailedVersion, m.UpdateError, m.TenantID, m.ID)
}

// RequestUpdates asks machines with one of the client versions to update, or
// only the one with the ID, and returns how many. Machines that are blocked or
// whose client has no updater are left out.
func (q *Q) RequestUpdates(ctx context.Context, tenantID, id string, versions []string, now time.Time) (int, error) {
	if len(versions) == 0 {
		return 0, nil
	}
	query := `UPDATE machines SET update_requested_at = ? WHERE tenant_id = ? AND enabled = ?
		AND update_checked_at IS NOT NULL AND client_version IN (?` + strings.Repeat(", ?", len(versions)-1) + `)`
	args := []any{now, tenantID, true}
	for _, v := range versions {
		args = append(args, v)
	}
	if id != "" {
		query += ` AND id = ?`
		args = append(args, id)
	}
	n, err := q.exec(ctx, query, args...)
	return int(n), err
}

func (q *Q) TouchMachine(ctx context.Context, tenantID, id string, now time.Time) error {
	_, err := q.exec(ctx, `UPDATE machines SET last_seen_at = ? WHERE tenant_id = ? AND id = ?`, now, tenantID, id)
	return err
}

func (q *Q) SetMachineClockSkew(ctx context.Context, tenantID, id string, seconds int64) error {
	_, err := q.exec(ctx, `UPDATE machines SET clock_skew_seconds = ? WHERE tenant_id = ? AND id = ?`, seconds, tenantID, id)
	return err
}

func (q *Q) DeleteMachine(ctx context.Context, tenantID, id string) error {
	return q.execOne(ctx, `DELETE FROM machines WHERE tenant_id = ? AND id = ?`, tenantID, id)
}

// MachineCounts are dashboard counters. All but Total and Blocked leave out
// blocked machines.
type MachineCounts struct {
	Total         int `db:"total"`
	Blocked       int `db:"blocked"`
	Recent        int `db:"recent"`
	Inactive      int `db:"inactive"`
	RecoveryCode  int `db:"recovery_code"`
	OfflineSignIn int `db:"offline_sign_in"`
}

func (q *Q) CountMachines(ctx context.Context, tenantID string, recentSince, inactiveSince time.Time) (MachineCounts, error) {
	var c MachineCounts
	err := q.get(ctx, &c, `SELECT COUNT(*) AS total,
			COALESCE(SUM(CASE WHEN enabled = ? THEN 1 ELSE 0 END), 0) AS blocked,
			COALESCE(SUM(CASE WHEN enabled = ? AND last_seen_at >= ? THEN 1 ELSE 0 END), 0) AS recent,
			COALESCE(SUM(CASE WHEN enabled = ? AND `+machineInactive+` THEN 1 ELSE 0 END), 0) AS inactive,
			COALESCE(SUM(CASE WHEN enabled = ? AND recovery_code_at IS NOT NULL THEN 1 ELSE 0 END), 0) AS recovery_code,
			COALESCE(SUM(CASE WHEN enabled = ? AND `+machineOffline+` THEN 1 ELSE 0 END), 0) AS offline_sign_in
		FROM machines WHERE tenant_id = ?`,
		false, true, recentSince, true, inactiveSince, true, true, tenantID)
	return c, err
}

// ClientVersionCount is how many machines have a client version.
type ClientVersionCount struct {
	ClientVersion string `db:"client_version"`
	Machines      int    `db:"machines"`
}

func (q *Q) CountClientVersions(ctx context.Context, tenantID string) ([]ClientVersionCount, error) {
	var cs []ClientVersionCount
	err := q.sel(ctx, &cs, `SELECT client_version, COUNT(*) AS machines FROM machines
		WHERE tenant_id = ? GROUP BY client_version`, tenantID)
	return cs, err
}

// ------------------------------------------------------- enrollment tokens

func (q *Q) CreateEnrollmentToken(ctx context.Context, t *EnrollmentToken) error {
	_, err := q.exec(ctx, `INSERT INTO enrollment_tokens (id, tenant_id, name, token_hash, prefix, max_uses, uses,
			expires_at, enabled, created_by, created_at)
		VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
		t.ID, t.TenantID, t.Name, t.TokenHash, t.Prefix, t.MaxUses, t.Uses, t.ExpiresAt, t.Enabled, t.CreatedBy, t.CreatedAt)
	return err
}

func (q *Q) GetEnrollmentToken(ctx context.Context, tenantID, id string) (*EnrollmentToken, error) {
	var t EnrollmentToken
	return &t, q.get(ctx, &t, `SELECT * FROM enrollment_tokens WHERE tenant_id = ? AND id = ?`, tenantID, id)
}

// GetEnrollmentTokenByHash resolves a token across tenants (registration
// learns the tenant from the token).
func (q *Q) GetEnrollmentTokenByHash(ctx context.Context, hash string) (*EnrollmentToken, error) {
	var t EnrollmentToken
	return &t, q.get(ctx, &t, `SELECT * FROM enrollment_tokens WHERE token_hash = ?`, hash)
}

func (q *Q) ListEnrollmentTokens(ctx context.Context, tenantID string) ([]EnrollmentToken, error) {
	var ts []EnrollmentToken
	err := q.sel(ctx, &ts, `SELECT * FROM enrollment_tokens WHERE tenant_id = ? ORDER BY created_at DESC`, tenantID)
	return ts, err
}

func (q *Q) UpdateEnrollmentToken(ctx context.Context, t *EnrollmentToken) error {
	return q.execOne(ctx, `UPDATE enrollment_tokens SET name = ?, enabled = ? WHERE tenant_id = ? AND id = ?`,
		t.Name, t.Enabled, t.TenantID, t.ID)
}

// UseEnrollmentToken counts one use, unless the token ran out in the meantime.
func (q *Q) UseEnrollmentToken(ctx context.Context, t *EnrollmentToken) (bool, error) {
	n, err := q.exec(ctx, `UPDATE enrollment_tokens SET uses = uses + 1
		WHERE id = ? AND enabled = ? AND (max_uses IS NULL OR uses < max_uses)`, t.ID, true)
	return n == 1, err
}

func (q *Q) DeleteEnrollmentToken(ctx context.Context, tenantID, id string) error {
	return q.execOne(ctx, `DELETE FROM enrollment_tokens WHERE tenant_id = ? AND id = ?`, tenantID, id)
}
