-- +goose Up
-- Wrong authenticator codes at console sign-in, counted per administrator
-- (not per IP address or replica): after too many, sign-in with a code is
-- refused until mfa_locked_until.
ALTER TABLE admins ADD COLUMN mfa_failed_attempts INTEGER NOT NULL DEFAULT 0;
ALTER TABLE admins ADD COLUMN mfa_locked_until TIMESTAMPTZ;

-- +goose Down
ALTER TABLE admins DROP COLUMN mfa_locked_until;
ALTER TABLE admins DROP COLUMN mfa_failed_attempts;
