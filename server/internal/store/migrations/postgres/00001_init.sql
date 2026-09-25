-- +goose Up
CREATE TABLE tenants (
    id          UUID PRIMARY KEY,
    slug        TEXT NOT NULL UNIQUE,
    name        TEXT NOT NULL,
    kind        TEXT NOT NULL,
    enabled     BOOLEAN NOT NULL DEFAULT TRUE,
    data_key    TEXT NOT NULL,
    settings    TEXT NOT NULL DEFAULT '{}',
    created_at  TIMESTAMPTZ NOT NULL,
    updated_at  TIMESTAMPTZ NOT NULL
);

CREATE TABLE admins (
    id             UUID PRIMARY KEY,
    tenant_id      UUID NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
    email          TEXT NOT NULL,
    email_norm     TEXT NOT NULL,
    name           TEXT NOT NULL,
    role           TEXT NOT NULL,
    password_hash  TEXT NOT NULL,
    mfa_secret     TEXT,
    mfa_enabled    BOOLEAN NOT NULL DEFAULT FALSE,
    mfa_last_step  BIGINT NOT NULL DEFAULT 0,
    disabled       BOOLEAN NOT NULL DEFAULT FALSE,
    last_login_at  TIMESTAMPTZ,
    created_at     TIMESTAMPTZ NOT NULL,
    updated_at     TIMESTAMPTZ NOT NULL,
    UNIQUE (tenant_id, email_norm)
);

CREATE TABLE sessions (
    id            UUID PRIMARY KEY,
    token_hash    TEXT NOT NULL UNIQUE,
    admin_id      UUID NOT NULL REFERENCES admins(id) ON DELETE CASCADE,
    tenant_id     UUID NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
    mfa_pending   BOOLEAN NOT NULL,
    ip            TEXT NOT NULL DEFAULT '',
    user_agent    TEXT NOT NULL DEFAULT '',
    created_at    TIMESTAMPTZ NOT NULL,
    last_seen_at  TIMESTAMPTZ NOT NULL,
    expires_at    TIMESTAMPTZ NOT NULL
);
CREATE INDEX sessions_expires_idx ON sessions (expires_at);
CREATE INDEX sessions_admin_idx ON sessions (admin_id);

CREATE TABLE users (
    id                          UUID PRIMARY KEY,
    tenant_id                   UUID NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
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
    locked_until                TIMESTAMPTZ,
    enrollment_code_hash        TEXT,
    enrollment_code_expires_at  TIMESTAMPTZ,
    last_login_at               TIMESTAMPTZ,
    created_at                  TIMESTAMPTZ NOT NULL,
    updated_at                  TIMESTAMPTZ NOT NULL,
    UNIQUE (tenant_id, domain_norm, username_norm)
);
CREATE INDEX users_external_idx ON users (tenant_id, source, external_id);

CREATE TABLE mfa_methods (
    id                  UUID PRIMARY KEY,
    tenant_id           UUID NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
    user_id             UUID NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    type                TEXT NOT NULL,
    name                TEXT NOT NULL,
    status              TEXT NOT NULL,
    is_primary          BOOLEAN NOT NULL DEFAULT FALSE,
    allow_offline       BOOLEAN NOT NULL DEFAULT TRUE,
    touch_policy        TEXT NOT NULL DEFAULT 'NEVER',
    secret              TEXT NOT NULL,
    yubikey_private_id  TEXT,
    yubikey_public_id   TEXT,
    yubikey_slot        INTEGER,
    counter             BIGINT NOT NULL DEFAULT 0,
    session_counter     BIGINT NOT NULL DEFAULT 0,
    last_step           BIGINT NOT NULL DEFAULT 0,
    created_by          TEXT NOT NULL DEFAULT '',
    created_at          TIMESTAMPTZ NOT NULL,
    updated_at          TIMESTAMPTZ NOT NULL,
    verified_at         TIMESTAMPTZ,
    last_used_at        TIMESTAMPTZ
);
CREATE INDEX mfa_methods_user_idx ON mfa_methods (tenant_id, user_id);

CREATE TABLE enrollment_tokens (
    id          UUID PRIMARY KEY,
    tenant_id   UUID NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
    name        TEXT NOT NULL,
    token_hash  TEXT NOT NULL UNIQUE,
    prefix      TEXT NOT NULL,
    max_uses    INTEGER,
    uses        INTEGER NOT NULL DEFAULT 0,
    expires_at  TIMESTAMPTZ,
    enabled     BOOLEAN NOT NULL DEFAULT TRUE,
    created_by  TEXT NOT NULL DEFAULT '',
    created_at  TIMESTAMPTZ NOT NULL
);
CREATE INDEX enrollment_tokens_tenant_idx ON enrollment_tokens (tenant_id);

CREATE TABLE machines (
    id                   UUID PRIMARY KEY,
    tenant_id            UUID NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
    machine_guid         TEXT NOT NULL,
    hostname             TEXT NOT NULL,
    os_version           TEXT NOT NULL DEFAULT '',
    client_version       TEXT NOT NULL DEFAULT '',
    ip_address           TEXT NOT NULL DEFAULT '',
    secret_hash          TEXT NOT NULL,
    enabled              BOOLEAN NOT NULL DEFAULT TRUE,
    notes                TEXT NOT NULL DEFAULT '',
    registered_via       TEXT NOT NULL,
    enrollment_token_id  UUID REFERENCES enrollment_tokens(id) ON DELETE SET NULL,
    tpm_available        BOOLEAN NOT NULL DEFAULT FALSE,
    last_seen_at         TIMESTAMPTZ,
    created_at           TIMESTAMPTZ NOT NULL,
    updated_at           TIMESTAMPTZ NOT NULL,
    UNIQUE (tenant_id, machine_guid)
);

CREATE TABLE offline_grants (
    id             UUID PRIMARY KEY,
    tenant_id      UUID NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
    user_id        UUID NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    machine_id     UUID NOT NULL REFERENCES machines(id) ON DELETE CASCADE,
    method_id      UUID NOT NULL REFERENCES mfa_methods(id) ON DELETE CASCADE,
    tpm_protected  BOOLEAN NOT NULL DEFAULT FALSE,
    granted_at     TIMESTAMPTZ NOT NULL,
    revoked_at     TIMESTAMPTZ,
    UNIQUE (machine_id, user_id)
);
CREATE INDEX offline_grants_user_idx ON offline_grants (tenant_id, user_id);

CREATE TABLE audit_events (
    id            UUID PRIMARY KEY,
    tenant_id     UUID NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
    at            TIMESTAMPTZ NOT NULL,
    type          TEXT NOT NULL,
    outcome       TEXT NOT NULL,
    actor_type    TEXT NOT NULL,
    actor_id      TEXT,
    actor_name    TEXT NOT NULL,
    user_id       TEXT,
    user_name     TEXT,
    machine_id    TEXT,
    machine_name  TEXT,
    ip            TEXT,
    message       TEXT NOT NULL,
    details       TEXT NOT NULL DEFAULT '{}'
);
CREATE INDEX audit_events_tenant_at_idx ON audit_events (tenant_id, at DESC);
CREATE INDEX audit_events_tenant_type_idx ON audit_events (tenant_id, type, at DESC);

CREATE TABLE directory_configs (
    tenant_id         UUID PRIMARY KEY REFERENCES tenants(id) ON DELETE CASCADE,
    provider          TEXT NOT NULL,
    enabled           BOOLEAN NOT NULL DEFAULT FALSE,
    interval_minutes  INTEGER NOT NULL DEFAULT 60,
    disable_missing   BOOLEAN NOT NULL DEFAULT FALSE,
    config            TEXT NOT NULL DEFAULT '{}',
    secret            TEXT,
    updated_at        TIMESTAMPTZ NOT NULL
);

CREATE TABLE directory_runs (
    id           UUID PRIMARY KEY,
    tenant_id    UUID NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
    status       TEXT NOT NULL,
    trigger_type TEXT NOT NULL,
    started_at   TIMESTAMPTZ NOT NULL,
    finished_at  TIMESTAMPTZ,
    created      INTEGER NOT NULL DEFAULT 0,
    updated      INTEGER NOT NULL DEFAULT 0,
    disabled     INTEGER NOT NULL DEFAULT 0,
    errors       TEXT NOT NULL DEFAULT '[]'
);
CREATE INDEX directory_runs_tenant_idx ON directory_runs (tenant_id, started_at DESC);

CREATE TABLE system_state (
    key    TEXT PRIMARY KEY,
    value  TEXT NOT NULL
);

-- +goose Down
DROP TABLE system_state;
DROP TABLE directory_runs;
DROP TABLE directory_configs;
DROP TABLE audit_events;
DROP TABLE offline_grants;
DROP TABLE machines;
DROP TABLE enrollment_tokens;
DROP TABLE mfa_methods;
DROP TABLE users;
DROP TABLE sessions;
DROP TABLE admins;
DROP TABLE tenants;
