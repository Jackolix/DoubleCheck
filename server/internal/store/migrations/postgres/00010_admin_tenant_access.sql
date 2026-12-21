-- +goose Up
-- Multi mode: administrator accounts live in the platform tenant, and this
-- table says which customer tenants each one may manage, with which role.
-- Platform administrators may open every tenant without a row here. A
-- session's active_tenant_id is the tenant its console shows (NULL: none,
-- the platform pages or the choice of a tenant).
CREATE TABLE admin_tenants (
    admin_id    UUID NOT NULL REFERENCES admins(id) ON DELETE CASCADE,
    tenant_id   UUID NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
    role        TEXT NOT NULL,
    created_at  TIMESTAMPTZ NOT NULL,
    PRIMARY KEY (admin_id, tenant_id)
);
CREATE INDEX admin_tenants_tenant_idx ON admin_tenants (tenant_id);
ALTER TABLE sessions ADD COLUMN active_tenant_id UUID REFERENCES tenants(id) ON DELETE SET NULL;

-- +goose Down
ALTER TABLE sessions DROP COLUMN active_tenant_id;
DROP TABLE admin_tenants;
