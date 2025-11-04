-- Fix schema for offline login functionality
-- Run this SQL to add missing columns to your database

-- Add missing columns to auth_attempts table
DO $$
BEGIN
    -- Add username column if it doesn't exist
    IF NOT EXISTS (
        SELECT 1 FROM information_schema.columns
        WHERE table_name = 'auth_attempts' AND column_name = 'username'
    ) THEN
        ALTER TABLE auth_attempts ADD COLUMN username VARCHAR(255);
        RAISE NOTICE 'Added username column to auth_attempts';
    ELSE
        RAISE NOTICE 'username column already exists in auth_attempts';
    END IF;

    -- Add domain column if it doesn't exist
    IF NOT EXISTS (
        SELECT 1 FROM information_schema.columns
        WHERE table_name = 'auth_attempts' AND column_name = 'domain'
    ) THEN
        ALTER TABLE auth_attempts ADD COLUMN domain VARCHAR(255);
        RAISE NOTICE 'Added domain column to auth_attempts';
    ELSE
        RAISE NOTICE 'domain column already exists in auth_attempts';
    END IF;
END $$;

-- Add missing columns to offline_otp_cache table
DO $$
BEGIN
    -- Add time_step column if it doesn't exist
    IF NOT EXISTS (
        SELECT 1 FROM information_schema.columns
        WHERE table_name = 'offline_otp_cache' AND column_name = 'time_step'
    ) THEN
        ALTER TABLE offline_otp_cache ADD COLUMN time_step BIGINT;
        RAISE NOTICE 'Added time_step column to offline_otp_cache';
    ELSE
        RAISE NOTICE 'time_step column already exists in offline_otp_cache';
    END IF;

    -- Add code_index column if it doesn't exist
    IF NOT EXISTS (
        SELECT 1 FROM information_schema.columns
        WHERE table_name = 'offline_otp_cache' AND column_name = 'code_index'
    ) THEN
        ALTER TABLE offline_otp_cache ADD COLUMN code_index INTEGER;
        RAISE NOTICE 'Added code_index column to offline_otp_cache';
    ELSE
        RAISE NOTICE 'code_index column already exists in offline_otp_cache';
    END IF;
END $$;

-- Add unique constraint if it doesn't exist
DO $$
BEGIN
    IF NOT EXISTS (
        SELECT 1 FROM pg_constraint
        WHERE conname = 'offline_otp_cache_user_id_machine_id_time_step_key'
    ) THEN
        ALTER TABLE offline_otp_cache
        ADD CONSTRAINT offline_otp_cache_user_id_machine_id_time_step_key
        UNIQUE(user_id, machine_id, time_step);
        RAISE NOTICE 'Added unique constraint to offline_otp_cache';
    ELSE
        RAISE NOTICE 'Unique constraint already exists on offline_otp_cache';
    END IF;
EXCEPTION
    WHEN duplicate_table THEN
        RAISE NOTICE 'Constraint already exists';
END $$;

-- Verify the changes
SELECT 'auth_attempts columns:' as info;
SELECT column_name, data_type
FROM information_schema.columns
WHERE table_name = 'auth_attempts'
ORDER BY ordinal_position;

SELECT 'offline_otp_cache columns:' as info;
SELECT column_name, data_type
FROM information_schema.columns
WHERE table_name = 'offline_otp_cache'
ORDER BY ordinal_position;
