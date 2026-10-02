package store

import (
	"context"
)

// ListUserGroups returns the directory groups (see user_groups) a user is a
// member of.
func (q *Q) ListUserGroups(ctx context.Context, tenantID, userID string) ([]string, error) {
	var gs []string
	err := q.sel(ctx, &gs, `SELECT group_id FROM user_groups WHERE tenant_id = ? AND user_id = ?`, tenantID, userID)
	return gs, err
}

// ReplaceGroupMembers sets the members of a directory group.
func (q *Q) ReplaceGroupMembers(ctx context.Context, tenantID, groupID string, userIDs []string) error {
	if _, err := q.exec(ctx, `DELETE FROM user_groups WHERE tenant_id = ? AND group_id = ?`, tenantID, groupID); err != nil {
		return err
	}
	for _, id := range userIDs {
		if _, err := q.exec(ctx, `INSERT INTO user_groups (tenant_id, user_id, group_id) VALUES (?, ?, ?)`,
			tenantID, id, groupID); err != nil {
			return err
		}
	}
	return nil
}

// ListGroups returns the directory groups that have stored members.
func (q *Q) ListGroups(ctx context.Context, tenantID string) ([]string, error) {
	var gs []string
	err := q.sel(ctx, &gs, `SELECT DISTINCT group_id FROM user_groups WHERE tenant_id = ?`, tenantID)
	return gs, err
}

// CountGroupMembers counts the members of each stored directory group.
func (q *Q) CountGroupMembers(ctx context.Context, tenantID string) (map[string]int, error) {
	var rows []struct {
		GroupID string `db:"group_id"`
		N       int    `db:"n"`
	}
	err := q.sel(ctx, &rows, `SELECT group_id, COUNT(*) AS n FROM user_groups WHERE tenant_id = ? GROUP BY group_id`, tenantID)
	counts := make(map[string]int, len(rows))
	for _, r := range rows {
		counts[r.GroupID] = r.N
	}
	return counts, err
}
