-- Migration to remove per-user security fields and make domain optional
-- Run this against your existing database

-- First, make domain column nullable and remove security fields
ALTER TABLE users 
    ALTER COLUMN domain DROP NOT NULL;

-- Remove the old unique constraint that required domain
ALTER TABLE users 
    DROP CONSTRAINT IF EXISTS users_username_domain_key;

-- Add new unique constraint that handles null domains properly
ALTER TABLE users 
    ADD CONSTRAINT users_username_domain_unique 
    UNIQUE (username, COALESCE(domain, ''));

-- Remove the security fields
ALTER TABLE users 
    DROP COLUMN IF EXISTS max_failed_attempts,
    DROP COLUMN IF EXISTS lockout_duration_minutes;

-- Update any existing records with empty domain to NULL
UPDATE users SET domain = NULL WHERE domain = '';

-- Verification queries (run these to check the migration worked):
-- SELECT column_name, is_nullable, data_type FROM information_schema.columns 
-- WHERE table_name = 'users' AND table_schema = 'public';

-- SELECT username, domain, is_enabled, require_2fa FROM users LIMIT 5;