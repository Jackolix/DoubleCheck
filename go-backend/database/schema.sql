-- 2FA Database Schema
-- PostgreSQL implementation

-- Enable UUID extension
CREATE EXTENSION IF NOT EXISTS "uuid-ossp";

-- Organizations table (for multi-tenancy in future)
CREATE TABLE organizations (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    name VARCHAR(255) NOT NULL,
    domain VARCHAR(255) UNIQUE,
    settings JSONB DEFAULT '{}',
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Machines/Endpoints table
CREATE TABLE machines (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    organization_id UUID REFERENCES organizations(id),
    machine_guid VARCHAR(255) UNIQUE NOT NULL,
    hostname VARCHAR(255) NOT NULL,
    ip_address INET,
    os_version VARCHAR(100),
    credential_provider_version VARCHAR(50),
    client_secret_hash VARCHAR(255),
    secret_expires_at TIMESTAMP,
    last_seen TIMESTAMP,
    is_enabled BOOLEAN DEFAULT true,
    registration_method VARCHAR(50) DEFAULT 'automatic', -- 'automatic', 'deploy_token', 'manual_token'
    settings JSONB DEFAULT '{}',
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Users table (minimal info, main data from AD/Entra)
CREATE TABLE users (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    organization_id UUID REFERENCES organizations(id),
    username VARCHAR(255) NOT NULL,
    domain VARCHAR(255), -- Optional, can be NULL for workgroup users
    display_name VARCHAR(255),
    email VARCHAR(255),
    user_sid VARCHAR(255), -- Windows SID
    is_enabled BOOLEAN DEFAULT true,
    require_2fa BOOLEAN DEFAULT true,
    allow_local_secret_storage BOOLEAN DEFAULT false, -- Allow user to store TOTP secrets locally for offline validation
    locked_until TIMESTAMP,
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- 2FA Methods table
CREATE TABLE user_2fa_methods (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    user_id UUID REFERENCES users(id) ON DELETE CASCADE,
    method_type VARCHAR(50) NOT NULL, -- 'totp', 'yubikey', 'backup_code'
    name VARCHAR(255), -- User-friendly name "iPhone Authenticator"
    secret_encrypted TEXT, -- Encrypted TOTP secret
    yubikey_public_id VARCHAR(255), -- YubiKey public ID
    backup_codes_encrypted TEXT, -- Encrypted JSON array of backup codes
    is_primary BOOLEAN DEFAULT false,
    is_enabled BOOLEAN DEFAULT true,
    last_used TIMESTAMP,
    hotp_counter BIGINT DEFAULT NULL, -- HOTP counter for YubiKey HOTP
    touch_policy VARCHAR(10) DEFAULT 'NEVER', -- 'NEVER', 'CACHED', 'ALWAYS' for YubiKey touch requirement
    allow_offline_cache BOOLEAN DEFAULT true, -- Allow pre-computed offline OTP cache for this method
    allow_local_secret_storage BOOLEAN DEFAULT false, -- Allow this secret to be stored locally on client machines
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Deploy tokens table (for mass deployment)
CREATE TABLE deploy_tokens (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    token_hash VARCHAR(255) UNIQUE NOT NULL,
    name VARCHAR(255) NOT NULL,
    max_uses INTEGER,
    used_count INTEGER DEFAULT 0,
    expires_at TIMESTAMP,
    is_enabled BOOLEAN DEFAULT true,
    created_by VARCHAR(255),
    created_at TIMESTAMP DEFAULT NOW()
);

-- Manual tokens table (for individual machine registration)
CREATE TABLE manual_tokens (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    token_hash VARCHAR(255) UNIQUE NOT NULL,
    machine_guid VARCHAR(255) NOT NULL,
    expires_at TIMESTAMP,
    is_used BOOLEAN DEFAULT false,
    used_at TIMESTAMP,
    created_by VARCHAR(255),
    created_at TIMESTAMP DEFAULT NOW()
);

-- Authentication attempts table (time-series)
CREATE TABLE auth_attempts (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    user_id UUID REFERENCES users(id),
    machine_id UUID REFERENCES machines(id),
    username VARCHAR(255),
    domain VARCHAR(255),
    attempt_type VARCHAR(50) NOT NULL, -- 'password', 'otp', 'registration', 'setup'
    method_used VARCHAR(50), -- 'totp', 'yubikey', 'backup_code'
    success BOOLEAN NOT NULL,
    failure_reason VARCHAR(255),
    ip_address INET,
    user_agent TEXT,
    session_id VARCHAR(255),
    timestamp TIMESTAMP DEFAULT NOW()
);

-- Offline OTP cache table (for machines to validate when offline)
CREATE TABLE offline_otp_cache (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    user_id UUID REFERENCES users(id) ON DELETE CASCADE,
    machine_id UUID REFERENCES machines(id) ON DELETE CASCADE,
    otp_hash VARCHAR(255) NOT NULL,
    valid_until TIMESTAMP NOT NULL,
    used_at TIMESTAMP,
    time_step BIGINT, -- TOTP time step (timestamp / 30) for this cached code
    code_index INTEGER, -- Sequential index of this code in the cache (0-8639 for 72 hours)
    created_at TIMESTAMP DEFAULT NOW(),
    UNIQUE(user_id, machine_id, time_step) -- Unique constraint on time_step instead of otp_hash to allow repeating codes
);

-- Configuration templates table (for pushing configs to machines)
CREATE TABLE config_templates (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    organization_id UUID REFERENCES organizations(id),
    name VARCHAR(255) NOT NULL,
    description TEXT,
    config_json JSONB NOT NULL,
    is_default BOOLEAN DEFAULT false,
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Machine configurations table (actual configs deployed)
CREATE TABLE machine_configs (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    machine_id UUID REFERENCES machines(id) ON DELETE CASCADE,
    template_id UUID REFERENCES config_templates(id),
    config_json JSONB NOT NULL,
    version INTEGER DEFAULT 1,
    deployed_at TIMESTAMP,
    is_active BOOLEAN DEFAULT true,
    created_at TIMESTAMP DEFAULT NOW()
);

-- System settings table
CREATE TABLE system_settings (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    key VARCHAR(255) UNIQUE NOT NULL,
    value JSONB NOT NULL,
    description TEXT,
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Admin users table
CREATE TABLE admin_users (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    username VARCHAR(255) UNIQUE NOT NULL,
    email VARCHAR(255) UNIQUE NOT NULL,
    password_hash VARCHAR(255) NOT NULL,
    role VARCHAR(50) DEFAULT 'operator', -- 'super_admin', 'admin', 'operator'
    is_enabled BOOLEAN DEFAULT true,
    last_login TIMESTAMP,
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Admin sessions table (for token management)
CREATE TABLE admin_sessions (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    admin_id UUID REFERENCES admin_users(id) ON DELETE CASCADE,
    token_hash VARCHAR(255) UNIQUE NOT NULL,
    expires_at TIMESTAMP NOT NULL,
    created_at TIMESTAMP DEFAULT NOW(),
    ip_address INET,
    user_agent TEXT
);

-- Indexes for performance
CREATE INDEX idx_auth_attempts_timestamp ON auth_attempts (timestamp);
CREATE INDEX idx_auth_attempts_user_machine ON auth_attempts (user_id, machine_id);
CREATE INDEX idx_machines_organization ON machines (organization_id);
CREATE INDEX idx_machines_guid ON machines (machine_guid);
CREATE INDEX idx_users_organization ON users (organization_id);
CREATE INDEX idx_users_username_domain ON users (username, domain);
CREATE INDEX idx_offline_cache_user_machine ON offline_otp_cache (user_id, machine_id);
CREATE INDEX idx_offline_cache_valid_until ON offline_otp_cache (valid_until);
CREATE INDEX idx_2fa_methods_user ON user_2fa_methods (user_id);
CREATE INDEX idx_deploy_tokens_hash ON deploy_tokens (token_hash);
CREATE INDEX idx_manual_tokens_hash ON manual_tokens (token_hash);
CREATE INDEX idx_manual_tokens_machine ON manual_tokens (machine_guid);
CREATE INDEX idx_admin_users_username ON admin_users (username);
CREATE INDEX idx_admin_sessions_admin_id ON admin_sessions (admin_id);
CREATE INDEX idx_admin_sessions_token_hash ON admin_sessions (token_hash);
CREATE INDEX idx_admin_sessions_expires_at ON admin_sessions (expires_at);

-- Create default organization
INSERT INTO organizations (id, name, domain, settings) 
VALUES (
    uuid_generate_v4(),
    'Default Organization',
    'default.local',
    '{"auto_registration_enabled": true, "2fa_enforcement": "all_users", "offline_cache_hours": 72}'
);

-- Insert default system settings
INSERT INTO system_settings (key, value, description) VALUES
('auto_registration_enabled', 'true', 'Allow automatic machine registration'),
('deploy_token_enabled', 'true', 'Allow deploy token registration'),
('manual_token_enabled', 'true', 'Allow manual token registration'),
('2fa_enforcement', '"all_users"', '2FA enforcement mode: all_users, registered_only, disabled'),
('offline_cache_hours', '72', 'Default offline cache duration in hours'),
('max_failed_attempts', '3', 'Maximum failed authentication attempts before lockout'),
('lockout_duration_minutes', '30', 'Account lockout duration in minutes'),
('secret_expiry_days', '90', 'Client secret expiry duration in days');


-- Create default configuration template
INSERT INTO config_templates (organization_id, name, description, config_json, is_default)
SELECT 
    id,
    'Default Configuration',
    'Default configuration template for all machines',
    '{
        "server": {
            "endpoint": "https://localhost:8443/api/v1",
            "timeout_seconds": 30,
            "retry_attempts": 3,
            "tls_verify": true,
            "port": 8443,
            "protocol": "https"
        },
        "2fa": {
            "enabled": true,
            "enforcement_mode": "all_users",
            "require_for_rdp": true
        },
        "offline": {
            "enabled": true,
            "cache_duration_hours": 72,
            "max_cached_codes": 50
        },
        "logging": {
            "level": "info",
            "local_file": "C:\\ProgramData\\DoubleCheck\\logs\\credprov.log",
            "send_to_server": true,
            "buffer_size": 100
        }
    }',
    true
FROM organizations 
WHERE domain = 'default.local'
LIMIT 1;

-- Function to update timestamps
CREATE OR REPLACE FUNCTION update_updated_at_column()
RETURNS TRIGGER AS $$
BEGIN
    NEW.updated_at = NOW();
    RETURN NEW;
END;
$$ language 'plpgsql';

-- Triggers for automatic timestamp updates
CREATE TRIGGER update_organizations_updated_at BEFORE UPDATE ON organizations FOR EACH ROW EXECUTE FUNCTION update_updated_at_column();
CREATE TRIGGER update_machines_updated_at BEFORE UPDATE ON machines FOR EACH ROW EXECUTE FUNCTION update_updated_at_column();
CREATE TRIGGER update_users_updated_at BEFORE UPDATE ON users FOR EACH ROW EXECUTE FUNCTION update_updated_at_column();
CREATE TRIGGER update_user_2fa_methods_updated_at BEFORE UPDATE ON user_2fa_methods FOR EACH ROW EXECUTE FUNCTION update_updated_at_column();
CREATE TRIGGER update_config_templates_updated_at BEFORE UPDATE ON config_templates FOR EACH ROW EXECUTE FUNCTION update_updated_at_column();
CREATE TRIGGER update_system_settings_updated_at BEFORE UPDATE ON system_settings FOR EACH ROW EXECUTE FUNCTION update_updated_at_column();
CREATE TRIGGER update_admin_users_updated_at BEFORE UPDATE ON admin_users FOR EACH ROW EXECUTE FUNCTION update_updated_at_column();

-- Function to clean up expired tokens and cache
CREATE OR REPLACE FUNCTION cleanup_expired_data()
RETURNS void AS $$
BEGIN
    -- Delete expired deploy tokens
    DELETE FROM deploy_tokens WHERE expires_at < NOW() AND is_enabled = false;
    
    -- Delete expired manual tokens
    DELETE FROM manual_tokens WHERE expires_at < NOW();
    
    -- Delete expired offline cache
    DELETE FROM offline_otp_cache WHERE valid_until < NOW();
    
    -- Unlock expired user lockouts
    UPDATE users SET locked_until = NULL WHERE locked_until < NOW();
    
    -- Delete old auth attempts (keep 90 days)
    DELETE FROM auth_attempts WHERE timestamp < NOW() - INTERVAL '90 days';
    
    -- Delete expired admin sessions
    DELETE FROM admin_sessions WHERE expires_at < NOW();
END;
$$ LANGUAGE plpgsql;

-- Comments for documentation
COMMENT ON TABLE organizations IS 'Organizations for multi-tenancy support';
COMMENT ON TABLE machines IS 'Registered client machines with authentication credentials';
COMMENT ON TABLE users IS 'Users registered for 2FA authentication';
COMMENT ON TABLE user_2fa_methods IS '2FA methods registered by users (TOTP, YubiKey, etc.)';
COMMENT ON TABLE deploy_tokens IS 'Tokens for mass machine deployment via GPO/Intune';
COMMENT ON TABLE manual_tokens IS 'Manual tokens for individual machine registration';
COMMENT ON TABLE auth_attempts IS 'Authentication attempt logs for security monitoring';
COMMENT ON TABLE offline_otp_cache IS 'Cached OTP codes for offline validation';
COMMENT ON TABLE config_templates IS 'Configuration templates for machine deployment';
COMMENT ON TABLE machine_configs IS 'Actual configurations deployed to machines';
COMMENT ON TABLE system_settings IS 'Global system configuration settings';

COMMENT ON COLUMN machines.client_secret_hash IS 'Hashed client secret for machine authentication';
COMMENT ON COLUMN machines.registration_method IS 'How the machine was registered: automatic, deploy_token, manual_token';
COMMENT ON COLUMN users.locked_until IS 'Timestamp until which the user account is locked';
COMMENT ON COLUMN user_2fa_methods.secret_encrypted IS 'Encrypted TOTP secret key';
COMMENT ON COLUMN user_2fa_methods.backup_codes_encrypted IS 'Encrypted backup codes as JSON array';
COMMENT ON COLUMN deploy_tokens.token_hash IS 'Hashed deploy token for security';
COMMENT ON COLUMN manual_tokens.token_hash IS 'Hashed manual token for security';
COMMENT ON COLUMN offline_otp_cache.otp_hash IS 'Hashed OTP code for secure offline validation';