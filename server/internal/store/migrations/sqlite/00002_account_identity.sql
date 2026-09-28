-- +goose NO TRANSACTION
-- A local Windows account belongs to one machine: the same name on two
-- machines, or a local account named like a domain account, is a different
-- user. Local accounts are identified by machine and SID, all others by
-- domain and name.
--
-- SQLite cannot drop the old UNIQUE constraint, so the table is rebuilt.
-- Foreign keys must be off while the old table is dropped (otherwise the drop
-- cascades to mfa_methods and offline_grants), and that pragma has no effect
-- inside a transaction; hence NO TRANSACTION and one statement block, which
-- runs on a single connection.

-- +goose Up
-- +goose StatementBegin
PRAGMA foreign_keys = OFF;
BEGIN IMMEDIATE;
CREATE TABLE users_new (
    id                          TEXT PRIMARY KEY,
    tenant_id                   TEXT NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
    username                    TEXT NOT NULL,
    domain                      TEXT NOT NULL DEFAULT '',
    username_norm               TEXT NOT NULL,
    domain_norm                 TEXT NOT NULL DEFAULT '',
    account_type                TEXT NOT NULL DEFAULT 'domain',
    machine_id                  TEXT REFERENCES machines(id) ON DELETE CASCADE,
    sid                         TEXT NOT NULL DEFAULT '',
    display_name                TEXT NOT NULL DEFAULT '',
    email                       TEXT NOT NULL DEFAULT '',
    source                      TEXT NOT NULL,
    external_id                 TEXT,
    enabled                     BOOLEAN NOT NULL DEFAULT TRUE,
    mfa_exempt                  BOOLEAN NOT NULL DEFAULT FALSE,
    failed_attempts             INTEGER NOT NULL DEFAULT 0,
    locked_until                DATETIME,
    enrollment_code_hash        TEXT,
    enrollment_code_expires_at  DATETIME,
    last_login_at               DATETIME,
    created_at                  DATETIME NOT NULL,
    updated_at                  DATETIME NOT NULL
);
INSERT INTO users_new (id, tenant_id, username, domain, username_norm, domain_norm, display_name, email, source,
        external_id, enabled, mfa_exempt, failed_attempts, locked_until, enrollment_code_hash,
        enrollment_code_expires_at, last_login_at, created_at, updated_at)
    SELECT id, tenant_id, username, domain, username_norm, domain_norm, display_name, email, source,
        external_id, enabled, mfa_exempt, failed_attempts, locked_until, enrollment_code_hash,
        enrollment_code_expires_at, last_login_at, created_at, updated_at
    FROM users;
DROP TABLE users;
ALTER TABLE users_new RENAME TO users;
CREATE INDEX users_external_idx ON users (tenant_id, source, external_id);
CREATE UNIQUE INDEX users_account_idx ON users (tenant_id, domain_norm, username_norm) WHERE machine_id IS NULL;
CREATE UNIQUE INDEX users_local_idx ON users (machine_id, sid) WHERE machine_id IS NOT NULL;
COMMIT;
PRAGMA foreign_keys = ON;
-- +goose StatementEnd

-- +goose Down
-- +goose StatementBegin
PRAGMA foreign_keys = OFF;
BEGIN IMMEDIATE;
DELETE FROM mfa_methods WHERE user_id IN (SELECT id FROM users WHERE machine_id IS NOT NULL);
DELETE FROM offline_grants WHERE user_id IN (SELECT id FROM users WHERE machine_id IS NOT NULL);
CREATE TABLE users_old (
    id                          TEXT PRIMARY KEY,
    tenant_id                   TEXT NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
    username                    TEXT NOT NULL,
    domain                      TEXT NOT NULL DEFAULT '',
    username_norm               TEXT NOT NULL,
    domain_norm                 TEXT NOT NULL DEFAULT '',
    display_name                TEXT NOT NULL DEFAULT '',
    email                       TEXT NOT NULL DEFAULT '',
    source                      TEXT NOT NULL,
    external_id                 TEXT,
    enabled                     BOOLEAN NOT NULL DEFAULT TRUE,
    mfa_exempt                  BOOLEAN NOT NULL DEFAULT FALSE,
    failed_attempts             INTEGER NOT NULL DEFAULT 0,
    locked_until                DATETIME,
    enrollment_code_hash        TEXT,
    enrollment_code_expires_at  DATETIME,
    last_login_at               DATETIME,
    created_at                  DATETIME NOT NULL,
    updated_at                  DATETIME NOT NULL,
    UNIQUE (tenant_id, domain_norm, username_norm)
);
INSERT INTO users_old (id, tenant_id, username, domain, username_norm, domain_norm, display_name, email, source,
        external_id, enabled, mfa_exempt, failed_attempts, locked_until, enrollment_code_hash,
        enrollment_code_expires_at, last_login_at, created_at, updated_at)
    SELECT id, tenant_id, username, domain, username_norm, domain_norm, display_name, email, source,
        external_id, enabled, mfa_exempt, failed_attempts, locked_until, enrollment_code_hash,
        enrollment_code_expires_at, last_login_at, created_at, updated_at
    FROM users WHERE machine_id IS NULL;
DROP TABLE users;
ALTER TABLE users_old RENAME TO users;
CREATE INDEX users_external_idx ON users (tenant_id, source, external_id);
COMMIT;
PRAGMA foreign_keys = ON;
-- +goose StatementEnd
