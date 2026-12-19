-- +goose Up
-- Updates of the Windows client. Its updater sets update_checked_at each time
-- it asks for one; NULL is a client without an updater. update_requested_at is
-- an administrator's "Update now", until the machine is up to date or the
-- update failed. The other columns describe the last failure.
ALTER TABLE machines ADD COLUMN update_checked_at TIMESTAMPTZ;
ALTER TABLE machines ADD COLUMN update_requested_at TIMESTAMPTZ;
ALTER TABLE machines ADD COLUMN update_failed_at TIMESTAMPTZ;
ALTER TABLE machines ADD COLUMN update_failed_version TEXT NOT NULL DEFAULT '';
ALTER TABLE machines ADD COLUMN update_error TEXT NOT NULL DEFAULT '';

-- +goose Down
ALTER TABLE machines DROP COLUMN update_error;
ALTER TABLE machines DROP COLUMN update_failed_version;
ALTER TABLE machines DROP COLUMN update_failed_at;
ALTER TABLE machines DROP COLUMN update_requested_at;
ALTER TABLE machines DROP COLUMN update_checked_at;
