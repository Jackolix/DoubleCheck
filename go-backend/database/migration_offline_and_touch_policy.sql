-- Migration: Add Touch Policy and Enhanced Offline Support
-- Date: 2025-10-21
-- Description: Adds touch policy configuration and improves offline authentication

-- Add touch_policy to user_2fa_methods table
ALTER TABLE user_2fa_methods
ADD COLUMN IF NOT EXISTS touch_policy VARCHAR(10) DEFAULT 'CACHED';  -- 'NEVER', 'CACHED', 'ALWAYS'

COMMENT ON COLUMN user_2fa_methods.touch_policy IS 'YubiKey touch requirement: NEVER (seamless), CACHED (15s cache), ALWAYS (every time)';

-- Update offline_otp_cache table to support pre-generated TOTP codes
-- Add columns for better tracking
ALTER TABLE offline_otp_cache
ADD COLUMN IF NOT EXISTS time_step BIGINT,  -- TOTP time step (for verification)
ADD COLUMN IF NOT EXISTS code_index INTEGER;  -- Index in the sequence (for ordering)

COMMENT ON COLUMN offline_otp_cache.time_step IS 'TOTP time step (timestamp / 30) for this cached code';
COMMENT ON COLUMN offline_otp_cache.code_index IS 'Sequential index of this code in the cache (0-8639 for 72 hours)';

-- Create index for faster offline validation lookups
CREATE INDEX IF NOT EXISTS idx_offline_cache_lookup
ON offline_otp_cache (user_id, machine_id, valid_until DESC);

CREATE INDEX IF NOT EXISTS idx_offline_cache_time_step
ON offline_otp_cache (time_step);

-- Add function to cleanup expired offline codes automatically
CREATE OR REPLACE FUNCTION cleanup_expired_offline_codes()
RETURNS INTEGER AS $$
DECLARE
    deleted_count INTEGER;
BEGIN
    DELETE FROM offline_otp_cache
    WHERE valid_until < NOW() OR used_at IS NOT NULL;

    GET DIAGNOSTICS deleted_count = ROW_COUNT;
    RETURN deleted_count;
END;
$$ LANGUAGE plpgsql;

COMMENT ON FUNCTION cleanup_expired_offline_codes() IS 'Removes expired and used offline OTP codes from cache';

-- Update existing touch_policy to default value for existing methods
UPDATE user_2fa_methods
SET touch_policy = 'CACHED'
WHERE touch_policy IS NULL AND method_type IN ('yubikey_totp', 'yubikey_hotp', 'yubikey_oath', 'yubikey');

UPDATE user_2fa_methods
SET touch_policy = 'NEVER'
WHERE touch_policy IS NULL AND method_type IN ('totp', 'backup_code');

-- Migration complete
SELECT 'Migration completed successfully: Touch policy and enhanced offline support added' AS status;
