-- AD Sync tracking tables

-- Sync jobs tracking
CREATE TABLE ad_sync_jobs (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    sync_mode VARCHAR(50) NOT NULL, -- 'ldap' or 'entra'
    status VARCHAR(50) NOT NULL DEFAULT 'running', -- 'running', 'completed', 'failed'
    started_at TIMESTAMP DEFAULT NOW(),
    completed_at TIMESTAMP,
    duration_seconds INTEGER,
    users_found INTEGER DEFAULT 0,
    users_created INTEGER DEFAULT 0,
    users_updated INTEGER DEFAULT 0,
    errors_count INTEGER DEFAULT 0,
    error_details TEXT[],
    config_snapshot JSONB,
    created_at TIMESTAMP DEFAULT NOW()
);

-- Sync configuration storage
CREATE TABLE ad_sync_config (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    config_name VARCHAR(100) UNIQUE NOT NULL DEFAULT 'default',
    config_data JSONB NOT NULL,
    is_active BOOLEAN DEFAULT true,
    created_by VARCHAR(255),
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Index for performance
CREATE INDEX idx_ad_sync_jobs_started_at ON ad_sync_jobs(started_at DESC);
CREATE INDEX idx_ad_sync_jobs_status ON ad_sync_jobs(status);

-- Initial default configuration
INSERT INTO ad_sync_config (config_name, config_data, is_active) VALUES (
    'default',
    '{
        "enabled": false,
        "sync_mode": "ldap",
        "schedule": "0 */6 * * *",
        "default_org": "default.local",
        "ldap_server": "",
        "ldap_port": 389,
        "ldap_base_dn": "",
        "ldap_bind_user": "",
        "ldap_bind_pass": "",
        "ldap_filter": "(&(objectClass=user)(!(objectClass=computer))(!(userAccountControl:1.2.840.113556.1.4.803:=2)))",
        "ldap_tls_skip_verify": false,
        "entra_tenant_id": "",
        "entra_client_id": "",
        "entra_client_secret": "",
        "entra_filter": "accountEnabled eq true",
        "attribute_map": {
            "username": "sAMAccountName",
            "domain": "",
            "display_name": "displayName",
            "email": "mail",
            "user_sid": "objectSid",
            "department": "department",
            "title": "title"
        }
    }',
    true
);