-- +goose Up
-- How far the machine's clock is from the server's, in seconds (positive: the
-- machine is ahead), as of its last request. NULL until the client reports
-- its time. Codes checked on the machine itself (offline sign-in) need a
-- correct clock.
ALTER TABLE machines ADD COLUMN clock_skew_seconds INTEGER;

-- +goose Down
ALTER TABLE machines DROP COLUMN clock_skew_seconds;
