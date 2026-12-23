package store

import (
	"context"
	"strings"
	"time"
)

func (q *Q) InsertAuditEvent(ctx context.Context, e *AuditEvent) error {
	_, err := q.exec(ctx, `INSERT INTO audit_events (id, tenant_id, at, type, outcome, actor_type, actor_id, actor_name,
			user_id, user_name, machine_id, machine_name, ip, message, details)
		VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
		e.ID, e.TenantID, e.At, e.Type, e.Outcome, e.ActorType, e.ActorID, e.ActorName, e.UserID, e.UserName,
		e.MachineID, e.MachineName, e.IP, e.Message, e.Details)
	return err
}

// AuditFilter selects audit events.
type AuditFilter struct {
	Query      string // part of the user, machine or actor name
	TypePrefix string
	Outcome    string
	UserID     string
	MachineID  string
	Since      *time.Time
	Until      *time.Time
	Offset     int
	Limit      int
}

func (q *Q) ListAuditEvents(ctx context.Context, tenantID string, f AuditFilter) ([]AuditEvent, int, error) {
	where := []string{"tenant_id = ?"}
	args := []any{tenantID}
	if strings.TrimSpace(f.Query) != "" {
		where = append(where, `(lower(user_name) LIKE ? ESCAPE '\' OR lower(machine_name) LIKE ? ESCAPE '\' OR lower(actor_name) LIKE ? ESCAPE '\')`)
		p := likePattern(f.Query)
		args = append(args, p, p, p)
	}
	if f.TypePrefix != "" {
		where = append(where, `type LIKE ? ESCAPE '\'`)
		r := strings.NewReplacer(`\`, `\\`, `%`, `\%`, `_`, `\_`)
		args = append(args, r.Replace(f.TypePrefix)+"%")
	}
	if f.Outcome != "" {
		where = append(where, "outcome = ?")
		args = append(args, f.Outcome)
	}
	if f.UserID != "" {
		where = append(where, "user_id = ?")
		args = append(args, f.UserID)
	}
	if f.MachineID != "" {
		where = append(where, "machine_id = ?")
		args = append(args, f.MachineID)
	}
	if f.Since != nil {
		where = append(where, "at >= ?")
		args = append(args, f.Since.UTC())
	}
	if f.Until != nil {
		where = append(where, "at < ?")
		args = append(args, f.Until.UTC())
	}
	cond := " WHERE " + strings.Join(where, " AND ")
	var total int
	if err := q.get(ctx, &total, `SELECT COUNT(*) FROM audit_events`+cond, args...); err != nil {
		return nil, 0, err
	}
	var es []AuditEvent
	err := q.sel(ctx, &es, `SELECT * FROM audit_events`+cond+` ORDER BY at DESC LIMIT ? OFFSET ?`,
		append(args, f.Limit, f.Offset)...)
	return es, total, err
}

// AuthOutcome is one login verification result, for dashboard charts.
type AuthOutcome struct {
	At      time.Time `db:"at"`
	Outcome string    `db:"outcome"`
}

// ListAuthOutcomes returns the time and outcome of login verifications since t.
func (q *Q) ListAuthOutcomes(ctx context.Context, tenantID string, since time.Time) ([]AuthOutcome, error) {
	var out []AuthOutcome
	err := q.sel(ctx, &out, `SELECT at, outcome FROM audit_events WHERE tenant_id = ? AND type = ? AND at >= ?`,
		tenantID, "auth.verify", since)
	return out, err
}

func (q *Q) DeleteAuditEventsBefore(ctx context.Context, cutoff time.Time) (int64, error) {
	return q.exec(ctx, `DELETE FROM audit_events WHERE at < ?`, cutoff)
}

// -------------------------------------------------------------- directory

func (q *Q) GetDirectoryConfig(ctx context.Context, tenantID string) (*DirectoryConfig, error) {
	var c DirectoryConfig
	return &c, q.get(ctx, &c, `SELECT * FROM directory_configs WHERE tenant_id = ?`, tenantID)
}

func (q *Q) SaveDirectoryConfig(ctx context.Context, c *DirectoryConfig) error {
	_, err := q.exec(ctx, `INSERT INTO directory_configs (tenant_id, provider, enabled, interval_minutes, disable_missing,
			config, secret, updated_at)
		VALUES (?, ?, ?, ?, ?, ?, ?, ?)
		ON CONFLICT (tenant_id) DO UPDATE SET provider = excluded.provider, enabled = excluded.enabled,
			interval_minutes = excluded.interval_minutes, disable_missing = excluded.disable_missing,
			config = excluded.config, secret = excluded.secret, updated_at = excluded.updated_at`,
		c.TenantID, c.Provider, c.Enabled, c.IntervalMinutes, c.DisableMissing, c.Config, c.Secret, c.UpdatedAt)
	return err
}

func (q *Q) GetMicrosoftMFAConfig(ctx context.Context, tenantID string) (*MicrosoftMFAConfig, error) {
	var c MicrosoftMFAConfig
	return &c, q.get(ctx, &c, `SELECT * FROM microsoft_mfa_configs WHERE tenant_id = ?`, tenantID)
}

func (q *Q) SaveMicrosoftMFAConfig(ctx context.Context, c *MicrosoftMFAConfig) error {
	_, err := q.exec(ctx, `INSERT INTO microsoft_mfa_configs (tenant_id, enabled, mode, entra_tenant_id, client_id, server,
			timeout_seconds, allow_unsigned, secret, updated_at)
		VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
		ON CONFLICT (tenant_id) DO UPDATE SET enabled = excluded.enabled, mode = excluded.mode,
			entra_tenant_id = excluded.entra_tenant_id, client_id = excluded.client_id, server = excluded.server,
			timeout_seconds = excluded.timeout_seconds, allow_unsigned = excluded.allow_unsigned,
			secret = excluded.secret, updated_at = excluded.updated_at`,
		c.TenantID, c.Enabled, c.Mode, c.EntraTenantID, c.ClientID, c.Server, c.TimeoutSeconds, c.AllowUnsigned, c.Secret, c.UpdatedAt)
	return err
}

// ListEnabledDirectoryConfigs returns sync configs of all tenants with sync enabled.
func (q *Q) ListEnabledDirectoryConfigs(ctx context.Context) ([]DirectoryConfig, error) {
	var cs []DirectoryConfig
	err := q.sel(ctx, &cs, `SELECT c.* FROM directory_configs c JOIN tenants t ON t.id = c.tenant_id
		WHERE c.enabled = ? AND c.provider <> ? AND t.enabled = ?`, true, "none", true)
	return cs, err
}

func (q *Q) CreateDirectoryRun(ctx context.Context, r *DirectoryRun) error {
	_, err := q.exec(ctx, `INSERT INTO directory_runs (id, tenant_id, status, trigger_type, started_at, finished_at,
			created, updated, disabled, errors)
		VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
		r.ID, r.TenantID, r.Status, r.Trigger, r.StartedAt, r.FinishedAt, r.Created, r.Updated, r.Disabled, r.Errors)
	return err
}

func (q *Q) FinishDirectoryRun(ctx context.Context, r *DirectoryRun) error {
	return q.execOne(ctx, `UPDATE directory_runs SET status = ?, finished_at = ?, created = ?, updated = ?, disabled = ?, errors = ?
		WHERE tenant_id = ? AND id = ?`,
		r.Status, r.FinishedAt, r.Created, r.Updated, r.Disabled, r.Errors, r.TenantID, r.ID)
}

func (q *Q) ListDirectoryRuns(ctx context.Context, tenantID string, limit int) ([]DirectoryRun, error) {
	var rs []DirectoryRun
	err := q.sel(ctx, &rs, `SELECT * FROM directory_runs WHERE tenant_id = ? ORDER BY started_at DESC LIMIT ?`, tenantID, limit)
	return rs, err
}

// FailStaleDirectoryRuns marks runs that never finished (process died) as failed.
func (q *Q) FailStaleDirectoryRuns(ctx context.Context, startedBefore, now time.Time) error {
	_, err := q.exec(ctx, `UPDATE directory_runs SET status = 'failed', finished_at = ?, errors = '["interrupted"]'
		WHERE status = 'running' AND started_at < ?`, now, startedBefore)
	return err
}

func (q *Q) DeleteDirectoryRunsBefore(ctx context.Context, cutoff time.Time) (int64, error) {
	return q.exec(ctx, `DELETE FROM directory_runs WHERE started_at < ?`, cutoff)
}
