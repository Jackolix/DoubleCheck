package store

import (
	"context"
	"errors"
	"time"
)

// FirstEnrollmentPrompt returns when an account was first asked to enroll,
// and records now if it never was. The account can go by several names (see
// the enrollment_prompts table); the earliest time counts for all of them.
func (q *Q) FirstEnrollmentPrompt(ctx context.Context, tenantID string, accounts []string, now time.Time) (time.Time, error) {
	first := now
	var missing []string
	for _, account := range accounts {
		var at time.Time
		err := q.get(ctx, &at, `SELECT first_asked_at FROM enrollment_prompts WHERE tenant_id = ? AND account = ?`, tenantID, account)
		switch {
		case errors.Is(err, ErrNotFound):
			missing = append(missing, account)
		case err != nil:
			return time.Time{}, err
		case at.Before(first):
			first = at
		}
	}
	for _, account := range missing {
		if _, err := q.exec(ctx, `INSERT INTO enrollment_prompts (tenant_id, account, first_asked_at) VALUES (?, ?, ?)
			ON CONFLICT (tenant_id, account) DO NOTHING`, tenantID, account, first); err != nil {
			return time.Time{}, err
		}
	}
	return first, nil
}

// DeleteEnrollmentPrompts forgets when the tenant's accounts were asked.
func (q *Q) DeleteEnrollmentPrompts(ctx context.Context, tenantID string) error {
	_, err := q.exec(ctx, `DELETE FROM enrollment_prompts WHERE tenant_id = ?`, tenantID)
	return err
}
