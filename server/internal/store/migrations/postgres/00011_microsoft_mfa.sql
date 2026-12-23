-- +goose Up
-- Microsoft MFA as a second factor. mode 'phone': a sign-in at Microsoft on the
-- user's phone, through an app registration (entra_tenant_id, client_id).
-- mode 'nps': the customer's Network Policy Server (RADIUS) with Microsoft's
-- MFA extension.
CREATE TABLE microsoft_mfa_configs (
    tenant_id        UUID PRIMARY KEY REFERENCES tenants(id) ON DELETE CASCADE,
    enabled          BOOLEAN NOT NULL DEFAULT FALSE,
    mode             TEXT NOT NULL DEFAULT 'phone' CHECK (mode IN ('phone', 'nps')),
    entra_tenant_id  TEXT NOT NULL DEFAULT '',
    client_id        TEXT NOT NULL DEFAULT '',
    server           TEXT NOT NULL DEFAULT '',
    timeout_seconds  INTEGER NOT NULL DEFAULT 75,
    allow_unsigned   BOOLEAN NOT NULL DEFAULT FALSE,
    secret           TEXT,
    updated_at       TIMESTAMPTZ NOT NULL
);

-- +goose Down
DROP TABLE microsoft_mfa_configs;
