-- +goose Up
-- Directory groups that policies refer to, and their members as read by
-- directory sync. group_id is an Entra ID group's object ID or an Active
-- Directory group's distinguished name, in lower case.
CREATE TABLE user_groups (
    tenant_id  TEXT NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
    user_id    TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    group_id   TEXT NOT NULL,
    PRIMARY KEY (user_id, group_id)
);
CREATE INDEX user_groups_group_idx ON user_groups (tenant_id, group_id);

-- +goose Down
DROP TABLE user_groups;
