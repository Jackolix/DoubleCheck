-- +goose Up
-- A local Windows account belongs to one machine: the same name on two
-- machines, or a local account named like a domain account, is a different
-- user. Local accounts are identified by machine and SID, all others by
-- domain and name.
ALTER TABLE users ADD COLUMN account_type TEXT NOT NULL DEFAULT 'domain';
ALTER TABLE users ADD COLUMN machine_id UUID REFERENCES machines(id) ON DELETE CASCADE;
ALTER TABLE users ADD COLUMN sid TEXT NOT NULL DEFAULT '';
ALTER TABLE users DROP CONSTRAINT users_tenant_id_domain_norm_username_norm_key;
CREATE UNIQUE INDEX users_account_idx ON users (tenant_id, domain_norm, username_norm) WHERE machine_id IS NULL;
CREATE UNIQUE INDEX users_local_idx ON users (machine_id, sid) WHERE machine_id IS NOT NULL;

-- +goose Down
DROP INDEX users_local_idx;
DROP INDEX users_account_idx;
DELETE FROM users WHERE machine_id IS NOT NULL;
ALTER TABLE users ADD CONSTRAINT users_tenant_id_domain_norm_username_norm_key UNIQUE (tenant_id, domain_norm, username_norm);
ALTER TABLE users DROP COLUMN sid;
ALTER TABLE users DROP COLUMN machine_id;
ALTER TABLE users DROP COLUMN account_type;
