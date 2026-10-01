-- +goose Up
-- Domain and Entra ID accounts are recognized by SID when it is known: sid
-- holds the Windows (Active Directory) SID, entra_sid the SID of the Entra ID
-- account. A name is unique only among users without a SID, so a new account
-- that reuses the name of a deleted or renamed one becomes a new user.
ALTER TABLE users ADD COLUMN entra_sid TEXT NOT NULL DEFAULT '';
DROP INDEX users_account_idx;
CREATE INDEX users_name_idx ON users (tenant_id, domain_norm, username_norm) WHERE machine_id IS NULL;
CREATE UNIQUE INDEX users_unbound_name_idx ON users (tenant_id, domain_norm, username_norm)
    WHERE machine_id IS NULL AND sid = '' AND entra_sid = '';
CREATE UNIQUE INDEX users_sid_idx ON users (tenant_id, sid) WHERE machine_id IS NULL AND sid <> '';
CREATE UNIQUE INDEX users_entra_sid_idx ON users (tenant_id, entra_sid) WHERE entra_sid <> '';

-- +goose Down
-- Fails if two users share a name (possible once SIDs are in use).
DROP INDEX users_entra_sid_idx;
DROP INDEX users_sid_idx;
DROP INDEX users_unbound_name_idx;
DROP INDEX users_name_idx;
UPDATE users SET sid = '' WHERE machine_id IS NULL;
CREATE UNIQUE INDEX users_account_idx ON users (tenant_id, domain_norm, username_norm) WHERE machine_id IS NULL;
ALTER TABLE users DROP COLUMN entra_sid;
