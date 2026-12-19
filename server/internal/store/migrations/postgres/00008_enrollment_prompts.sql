-- +goose Up
-- When an account without a second factor was first asked to enroll while the
-- tenant limits how long that can be put off. Accounts are asked before they
-- are users, so account is one of user:<id>, sid:<SID>,
-- local:<machine id>:<SID> or name:<domain>\<user name>.
CREATE TABLE enrollment_prompts (
    tenant_id       UUID NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
    account         TEXT NOT NULL,
    first_asked_at  TIMESTAMPTZ NOT NULL,
    PRIMARY KEY (tenant_id, account)
);

-- +goose Down
DROP TABLE enrollment_prompts;
