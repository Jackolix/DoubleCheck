-- +goose Up
-- One-time codes that replace the second factor for one sign-in at a machine,
-- also while it cannot reach the server. The machine only gets a hash of the
-- code. A machine has one code, and a second one between the moment it is
-- offered a new code and the moment it confirms that it has it.
CREATE TABLE recovery_codes (
    id            UUID PRIMARY KEY,
    tenant_id     UUID NOT NULL REFERENCES tenants(id) ON DELETE CASCADE,
    machine_id    UUID NOT NULL REFERENCES machines(id) ON DELETE CASCADE,
    code          TEXT NOT NULL, -- encrypted with the tenant's key
    created_at    TIMESTAMPTZ NOT NULL,
    confirmed_at  TIMESTAMPTZ,       -- the machine has it
    shown_at      TIMESTAMPTZ        -- first shown in the console
);
CREATE INDEX recovery_codes_machine_idx ON recovery_codes (tenant_id, machine_id);

-- When the machine confirmed the code it has now; NULL while it has none.
ALTER TABLE machines ADD COLUMN recovery_code_at TIMESTAMPTZ;

-- +goose Down
ALTER TABLE machines DROP COLUMN recovery_code_at;
DROP TABLE recovery_codes;
