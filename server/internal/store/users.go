package store

import (
	"context"
	"strings"
	"time"
)

// NormalizeName is how usernames, domains and emails are compared.
func NormalizeName(s string) string { return strings.ToLower(strings.TrimSpace(s)) }

func (q *Q) CreateUser(ctx context.Context, u *User) error {
	u.UsernameNorm, u.DomainNorm = NormalizeName(u.Username), NormalizeName(u.Domain)
	if u.AccountType == "" {
		u.AccountType = AccountDomain
	}
	_, err := q.exec(ctx, `INSERT INTO users (id, tenant_id, username, domain, username_norm, domain_norm, account_type,
			machine_id, sid, entra_sid, display_name, email, source, external_id, enabled, mfa_exempt, failed_attempts,
			locked_until, enrollment_code_hash, enrollment_code_expires_at, last_login_at, created_at, updated_at)
		VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
		u.ID, u.TenantID, u.Username, u.Domain, u.UsernameNorm, u.DomainNorm, u.AccountType, u.MachineID, u.SID,
		u.EntraSID, u.DisplayName, u.Email, u.Source, u.ExternalID, u.Enabled, u.MFAExempt, u.FailedAttempts, u.LockedUntil,
		u.EnrollmentCodeHash, u.EnrollmentCodeExpiresAt, u.LastLoginAt, u.CreatedAt, u.UpdatedAt)
	return err
}

func (q *Q) GetUser(ctx context.Context, tenantID, id string) (*User, error) {
	var u User
	return &u, q.get(ctx, &u, `SELECT * FROM users WHERE tenant_id = ? AND id = ?`, tenantID, id)
}

// FindUsersByName returns the domain and Entra ID users with this name,
// compared case-insensitively, oldest first. Several users can share a name
// when they belong to different accounts (different SIDs). Never returns local
// accounts; see FindLocalUser.
func (q *Q) FindUsersByName(ctx context.Context, tenantID, username, domain string) ([]User, error) {
	var us []User
	err := q.sel(ctx, &us, `SELECT * FROM users
		WHERE tenant_id = ? AND username_norm = ? AND domain_norm = ? AND machine_id IS NULL ORDER BY created_at, id`,
		tenantID, NormalizeName(username), NormalizeName(domain))
	return us, err
}

// FindUsersByUsername returns the domain and Entra ID users with this user
// name in any domain, oldest first.
func (q *Q) FindUsersByUsername(ctx context.Context, tenantID, username string) ([]User, error) {
	var us []User
	err := q.sel(ctx, &us, `SELECT * FROM users
		WHERE tenant_id = ? AND username_norm = ? AND machine_id IS NULL ORDER BY created_at, id`,
		tenantID, NormalizeName(username))
	return us, err
}

// FindUserBySID returns the domain or Entra ID user with this SID (a Windows
// SID, or the SID of an Entra ID account).
func (q *Q) FindUserBySID(ctx context.Context, tenantID, sid string) (*User, error) {
	var u User
	if IsEntraSID(sid) {
		return &u, q.get(ctx, &u, `SELECT * FROM users WHERE tenant_id = ? AND entra_sid = ?`, tenantID, sid)
	}
	return &u, q.get(ctx, &u, `SELECT * FROM users WHERE tenant_id = ? AND sid = ? AND machine_id IS NULL`, tenantID, sid)
}

// BindSID records the SID of a user that has none of that kind yet. It
// reports false when the user already has one (another sign-in was faster).
func (q *Q) BindSID(ctx context.Context, tenantID, id, sid string, now time.Time) (bool, error) {
	query := `UPDATE users SET sid = ?, updated_at = ? WHERE tenant_id = ? AND id = ? AND sid = '' AND machine_id IS NULL`
	if IsEntraSID(sid) {
		query = `UPDATE users SET entra_sid = ?, updated_at = ? WHERE tenant_id = ? AND id = ? AND entra_sid = '' AND machine_id IS NULL`
	}
	n, err := q.exec(ctx, query, sid, now, tenantID, id)
	return n == 1, err
}

// FindLocalUser looks a local account of a machine up by its SID.
func (q *Q) FindLocalUser(ctx context.Context, tenantID, machineID, sid string) (*User, error) {
	var u User
	return &u, q.get(ctx, &u, `SELECT * FROM users WHERE tenant_id = ? AND machine_id = ? AND sid = ?`,
		tenantID, machineID, sid)
}

func (q *Q) FindUserByExternalID(ctx context.Context, tenantID, source, externalID string) (*User, error) {
	var u User
	return &u, q.get(ctx, &u, `SELECT * FROM users WHERE tenant_id = ? AND source = ? AND external_id = ?`,
		tenantID, source, externalID)
}

// UserFilter selects users for the console list.
type UserFilter struct {
	Query       string
	Status      string // all, enrolled, not_enrolled, locked, disabled
	AccountType string // AccountDomain, AccountEntra or AccountLocal; empty for all
	Offset      int
	Limit       int
	Now         time.Time
}

const userCountsSelect = `SELECT u.*,
	(SELECT COUNT(*) FROM mfa_methods m WHERE m.user_id = u.id AND m.status = 'active') AS active_methods,
	(SELECT COUNT(*) FROM mfa_methods m WHERE m.user_id = u.id AND m.status <> 'pending') AS method_count
	FROM users u`

func (q *Q) ListUsers(ctx context.Context, tenantID string, f UserFilter) ([]UserWithCounts, int, error) {
	where := []string{"u.tenant_id = ?"}
	args := []any{tenantID}
	if f.Query != "" {
		where = append(where, `(u.username_norm LIKE ? ESCAPE '\' OR u.domain_norm LIKE ? ESCAPE '\'
			OR lower(u.display_name) LIKE ? ESCAPE '\' OR lower(u.email) LIKE ? ESCAPE '\')`)
		p := likePattern(f.Query)
		args = append(args, p, p, p, p)
	}
	if f.AccountType != "" {
		where = append(where, "u.account_type = ?")
		args = append(args, f.AccountType)
	}
	active := `EXISTS (SELECT 1 FROM mfa_methods m WHERE m.user_id = u.id AND m.status = 'active')`
	switch f.Status {
	case "enrolled":
		where = append(where, active)
	case "not_enrolled":
		where = append(where, "NOT "+active)
	case "locked":
		where = append(where, "u.locked_until > ?")
		args = append(args, f.Now)
	case "disabled":
		where = append(where, "u.enabled = ?")
		args = append(args, false)
	}
	cond := " WHERE " + strings.Join(where, " AND ")

	var total int
	if err := q.get(ctx, &total, `SELECT COUNT(*) FROM users u`+cond, args...); err != nil {
		return nil, 0, err
	}
	var us []UserWithCounts
	err := q.sel(ctx, &us, userCountsSelect+cond+` ORDER BY u.domain_norm, u.username_norm LIMIT ? OFFSET ?`,
		append(args, f.Limit, f.Offset)...)
	return us, total, err
}

func (q *Q) GetUserWithCounts(ctx context.Context, tenantID, id string) (*UserWithCounts, error) {
	var u UserWithCounts
	return &u, q.get(ctx, &u, userCountsSelect+` WHERE u.tenant_id = ? AND u.id = ?`, tenantID, id)
}

// ListUsersBySource returns all users of a directory source (for sync).
func (q *Q) ListUsersBySource(ctx context.Context, tenantID, source string) ([]User, error) {
	var us []User
	err := q.sel(ctx, &us, `SELECT * FROM users WHERE tenant_id = ? AND source = ?`, tenantID, source)
	return us, err
}

func (q *Q) UpdateUser(ctx context.Context, u *User) error {
	u.UsernameNorm, u.DomainNorm = NormalizeName(u.Username), NormalizeName(u.Domain)
	return q.execOne(ctx, `UPDATE users SET username = ?, domain = ?, username_norm = ?, domain_norm = ?,
			account_type = ?, sid = ?, entra_sid = ?, display_name = ?, email = ?, source = ?, external_id = ?, enabled = ?, mfa_exempt = ?,
			failed_attempts = ?, locked_until = ?, enrollment_code_hash = ?, enrollment_code_expires_at = ?,
			last_login_at = ?, updated_at = ?
		WHERE tenant_id = ? AND id = ?`,
		u.Username, u.Domain, u.UsernameNorm, u.DomainNorm, u.AccountType, u.SID, u.EntraSID, u.DisplayName, u.Email,
		u.Source, u.ExternalID,
		u.Enabled, u.MFAExempt, u.FailedAttempts, u.LockedUntil, u.EnrollmentCodeHash, u.EnrollmentCodeExpiresAt,
		u.LastLoginAt, u.UpdatedAt, u.TenantID, u.ID)
}

// RecordFailedAttempt counts a wrong code in one statement and locks the user
// when threshold is reached; the count then starts again. It returns the
// count and the lock time, if this attempt locked the user.
func (q *Q) RecordFailedAttempt(ctx context.Context, tenantID, id string, threshold int, lockFor time.Duration, now time.Time) (int, *time.Time, error) {
	until := now.Add(lockFor)
	if _, err := q.exec(ctx, `UPDATE users SET
			locked_until = CASE WHEN failed_attempts + 1 >= ? THEN ? ELSE locked_until END,
			failed_attempts = CASE WHEN failed_attempts + 1 >= ? THEN 0 ELSE failed_attempts + 1 END,
			updated_at = ?
		WHERE tenant_id = ? AND id = ?`, threshold, until, threshold, now, tenantID, id); err != nil {
		return 0, nil, err
	}
	var row struct {
		N           int        `db:"failed_attempts"`
		LockedUntil *time.Time `db:"locked_until"`
	}
	if err := q.get(ctx, &row, `SELECT failed_attempts, locked_until FROM users WHERE tenant_id = ? AND id = ?`, tenantID, id); err != nil {
		return 0, nil, err
	}
	if row.N == 0 && row.LockedUntil != nil && row.LockedUntil.After(now) {
		return threshold, row.LockedUntil, nil
	}
	return row.N, nil, nil
}

// RecordSuccessfulLogin clears failure state, unless the user is locked: a
// right code in a request that raced the wrong codes which locked the user
// does not count. It reports whether the user was not locked.
func (q *Q) RecordSuccessfulLogin(ctx context.Context, tenantID, id string, now time.Time) (bool, error) {
	n, err := q.exec(ctx, `UPDATE users SET failed_attempts = 0, locked_until = NULL, last_login_at = ?, updated_at = ?
		WHERE tenant_id = ? AND id = ? AND (locked_until IS NULL OR locked_until <= ?)`, now, now, tenantID, id, now)
	return n == 1, err
}

// RenameUser stores the account name a user signs in with now (renamed in
// Windows), and nothing else: a full-row update from a copy read earlier could
// undo a lock or a cleared enrollment code written in the meantime.
func (q *Q) RenameUser(ctx context.Context, tenantID, id, username, domain string, now time.Time) error {
	return q.execOne(ctx, `UPDATE users SET username = ?, domain = ?, username_norm = ?, domain_norm = ?, updated_at = ?
		WHERE tenant_id = ? AND id = ?`, username, domain, NormalizeName(username), NormalizeName(domain), now, tenantID, id)
}

// ConsumeEnrollmentCode clears a user's enrollment code if it is still the
// one with this hash and has not expired. Only one request can use a code.
func (q *Q) ConsumeEnrollmentCode(ctx context.Context, tenantID, id, codeHash string, now time.Time) (bool, error) {
	n, err := q.exec(ctx, `UPDATE users SET enrollment_code_hash = NULL, enrollment_code_expires_at = NULL, updated_at = ?
		WHERE tenant_id = ? AND id = ? AND enrollment_code_hash = ? AND enrollment_code_expires_at > ?`,
		now, tenantID, id, codeHash, now)
	return n == 1, err
}

// CountLocalUsers counts the local accounts of a machine (deleted with it).
func (q *Q) CountLocalUsers(ctx context.Context, tenantID, machineID string) (int, error) {
	var n int
	err := q.get(ctx, &n, `SELECT COUNT(*) FROM users WHERE tenant_id = ? AND machine_id = ?`, tenantID, machineID)
	return n, err
}

func (q *Q) DeleteUser(ctx context.Context, tenantID, id string) error {
	return q.execOne(ctx, `DELETE FROM users WHERE tenant_id = ? AND id = ?`, tenantID, id)
}

// UserCounts are dashboard counters. Enrolled counts enabled, non-exempt
// users with an active method: the users the coverage figure is about.
type UserCounts struct {
	Total    int `db:"total"`
	Enrolled int `db:"enrolled"`
	Locked   int `db:"locked"`
	Exempt   int `db:"exempt"`
	Disabled int `db:"disabled"`
}

func (q *Q) CountUsers(ctx context.Context, tenantID string, now time.Time) (UserCounts, error) {
	var c UserCounts
	err := q.get(ctx, &c, `SELECT
			COUNT(*) AS total,
			COALESCE(SUM(CASE WHEN u.enabled = ? AND u.mfa_exempt = ?
				AND EXISTS (SELECT 1 FROM mfa_methods m WHERE m.user_id = u.id AND m.status = 'active') THEN 1 ELSE 0 END), 0) AS enrolled,
			COALESCE(SUM(CASE WHEN u.locked_until > ? THEN 1 ELSE 0 END), 0) AS locked,
			COALESCE(SUM(CASE WHEN u.mfa_exempt = ? AND u.enabled = ? THEN 1 ELSE 0 END), 0) AS exempt,
			COALESCE(SUM(CASE WHEN u.enabled = ? THEN 1 ELSE 0 END), 0) AS disabled
		FROM users u WHERE u.tenant_id = ?`, true, false, now, true, true, false, tenantID)
	return c, err
}
