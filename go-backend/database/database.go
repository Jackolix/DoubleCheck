package database

import (
	"context"
	"crypto/rand"
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"log"
	"os"
	"time"

	"github.com/jmoiron/sqlx"
	_ "github.com/lib/pq"
)

var DB *sqlx.DB

// InitDatabase initializes the database connection
func InitDatabase() error {
	// Get database configuration from environment variables
	dbHost := GetEnvOrDefault("DB_HOST", "localhost")
	dbPort := GetEnvOrDefault("DB_PORT", "5432")
	dbUser := GetEnvOrDefault("DB_USERNAME", GetEnvOrDefault("DB_USER", "postgres"))
	dbPassword := GetEnvOrDefault("DB_PASSWORD", "password")
	dbName := GetEnvOrDefault("DB_NAME", "twofa_db")
	sslMode := GetEnvOrDefault("DB_SSL_MODE", "disable")

	// Build connection string
	connStr := fmt.Sprintf(
		"host=%s port=%s user=%s password=%s dbname=%s sslmode=%s",
		dbHost, dbPort, dbUser, dbPassword, dbName, sslMode,
	)

	// Connect to database
	var err error
	DB, err = sqlx.Connect("postgres", connStr)
	if err != nil {
		return fmt.Errorf("failed to connect to database: %v", err)
	}

	// Configure connection pool
	DB.SetMaxOpenConns(25)
	DB.SetMaxIdleConns(25)
	DB.SetConnMaxLifetime(5 * time.Minute)

	// Test the connection
	if err := DB.Ping(); err != nil {
		return fmt.Errorf("failed to ping database: %v", err)
	}

	log.Println("Database connection established successfully")
	
	// Run migrations if needed
	log.Println("Starting database migrations...")
	if err := runMigrations(); err != nil {
		log.Printf("ERROR: Migration failed: %v", err)
		// Don't fail startup for migration errors, just log them
	} else {
		log.Println("Database migrations completed successfully")
	}
	
	return nil
}

// InitDatabaseWithoutMigrations initializes the database connection without running migrations
func InitDatabaseWithoutMigrations() error {
	// Get database configuration from environment variables
	dbHost := GetEnvOrDefault("DB_HOST", "localhost")
	dbPort := GetEnvOrDefault("DB_PORT", "5432")
	dbUser := GetEnvOrDefault("DB_USERNAME", GetEnvOrDefault("DB_USER", "postgres"))
	dbPassword := GetEnvOrDefault("DB_PASSWORD", "password")
	dbName := GetEnvOrDefault("DB_NAME", "twofa_db")
	sslMode := GetEnvOrDefault("DB_SSL_MODE", "disable")

	// Build connection string
	connStr := fmt.Sprintf(
		"host=%s port=%s user=%s password=%s dbname=%s sslmode=%s",
		dbHost, dbPort, dbUser, dbPassword, dbName, sslMode,
	)

	// Connect to database
	var err error
	DB, err = sqlx.Connect("postgres", connStr)
	if err != nil {
		return fmt.Errorf("failed to connect to database: %v", err)
	}

	// Configure connection pool
	DB.SetMaxOpenConns(25)
	DB.SetMaxIdleConns(25)
	DB.SetConnMaxLifetime(5 * time.Minute)

	// Test the connection
	if err := DB.Ping(); err != nil {
		return fmt.Errorf("failed to ping database: %v", err)
	}

	log.Println("Database connection established successfully (no migrations)")
	return nil
}

// CloseDatabase closes the database connection
func CloseDatabase() error {
	if DB != nil {
		return DB.Close()
	}
	return nil
}

// Transaction wraps a function in a database transaction
func Transaction(fn func(*sqlx.Tx) error) error {
	tx, err := DB.Beginx()
	if err != nil {
		return err
	}

	defer func() {
		if p := recover(); p != nil {
			tx.Rollback()
			panic(p)
		} else if err != nil {
			tx.Rollback()
		} else {
			err = tx.Commit()
		}
	}()

	err = fn(tx)
	return err
}

// Utility functions

// GetEnvOrDefault returns the environment variable value or a default value
func GetEnvOrDefault(key, defaultValue string) string {
	if value := os.Getenv(key); value != "" {
		return value
	}
	return defaultValue
}

// HashPassword creates a SHA-256 hash of a password/token
func HashPassword(password string) string {
	hash := sha256.Sum256([]byte(password))
	return hex.EncodeToString(hash[:])
}

// GenerateSecureToken generates a cryptographically secure random token
func GenerateSecureToken(length int) (string, error) {
	bytes := make([]byte, length)
	if _, err := rand.Read(bytes); err != nil {
		return "", err
	}
	return hex.EncodeToString(bytes), nil
}

// GenerateClientSecret generates a client secret with prefix
func GenerateClientSecret() (string, error) {
	token, err := GenerateSecureToken(32) // 64 character hex string
	if err != nil {
		return "", err
	}
	return "cs_" + token, nil
}

// GenerateManualToken generates a manual token with prefix
func GenerateManualToken() (string, error) {
	// Generate 32 random bytes
	randomBytes := make([]byte, 32)
	_, err := rand.Read(randomBytes)
	if err != nil {
		return "", err
	}
	
	// Encode as hex and add prefix
	return "mt_" + hex.EncodeToString(randomBytes), nil
}

// GenerateDeployToken generates a deploy token with prefix
func GenerateDeployToken() (string, error) {
	token, err := GenerateSecureToken(32) // 64 character hex string
	if err != nil {
		return "", err
	}
	return "dt_" + token, nil
}


// GenerateSetupToken generates a setup token with prefix
func GenerateSetupToken() (string, error) {
	token, err := GenerateSecureToken(16) // 32 character hex string
	if err != nil {
		return "", err
	}
	return "st_" + token, nil
}

// ValidateTokenPrefix validates that a token has the correct prefix
func ValidateTokenPrefix(token, expectedPrefix string) bool {
	if len(token) < len(expectedPrefix)+1 {
		return false
	}
	return token[:len(expectedPrefix)] == expectedPrefix
}

// Health check function
func CheckDatabaseHealth() error {
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	
	return DB.PingContext(ctx)
}

// Cleanup function to run periodic maintenance
func CleanupExpiredData() error {
	_, err := DB.Exec(`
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
	`)
	
	if err != nil {
		log.Printf("Error cleaning up expired data: %v", err)
		return err
	}
	
	log.Println("Expired data cleanup completed successfully")
	return nil
}

// runMigrations checks if migrations need to be run and executes them
func runMigrations() error {
	// Check and create all required tables
	if err := ensureAllTablesExist(); err != nil {
		return fmt.Errorf("failed to ensure all tables exist: %v", err)
	}
	
	// Update existing tables with any missing columns
	if err := updateExistingTables(); err != nil {
		log.Printf("Warning: failed to update existing tables: %v", err)
	}
	
	// Check if the old columns still exist (existing migration)
	var columnExists bool
	err := DB.Get(&columnExists, `
		SELECT EXISTS (
			SELECT 1 FROM information_schema.columns 
			WHERE table_name = 'users' 
			AND column_name = 'max_failed_attempts'
			AND table_schema = 'public'
		)
	`)
	
	if err != nil {
		return fmt.Errorf("failed to check for old columns: %v", err)
	}
	
	if !columnExists {
		// Check if AD sync tables exist
		var adSyncConfigExists bool
		err = DB.Get(&adSyncConfigExists, `
			SELECT EXISTS (
				SELECT 1 FROM information_schema.tables 
				WHERE table_name = 'ad_sync_config'
				AND table_schema = 'public'
			)
		`)
		
		if err != nil {
			return fmt.Errorf("failed to check for ad_sync_config table: %v", err)
		}
		
		if !adSyncConfigExists {
			log.Println("Creating missing AD sync tables...")
			if err := createADSyncTables(); err != nil {
				return fmt.Errorf("failed to create AD sync tables: %v", err)
			}
			log.Println("AD sync tables created successfully")
		}
		
		// Check if config templates table exists
		var configTemplatesExists bool
		err = DB.Get(&configTemplatesExists, `
			SELECT EXISTS (
				SELECT 1 FROM information_schema.tables 
				WHERE table_name = 'config_templates'
				AND table_schema = 'public'
			)
		`)
		
		if err != nil {
			return fmt.Errorf("failed to check for config_templates table: %v", err)
		}
		
		if !configTemplatesExists {
			log.Println("Creating missing config and token tables...")
			if err := createConfigTables(); err != nil {
				return fmt.Errorf("failed to create config tables: %v", err)
			}
			log.Println("Config and token tables created successfully")
		}
		
		log.Println("Database schema is already up to date")
		return nil
	}
	
	log.Println("Running database migration to remove user security fields...")
	
	// Run each migration step individually to handle errors better
	
	// Step 1: Make domain column nullable
	_, err = DB.Exec("ALTER TABLE users ALTER COLUMN domain DROP NOT NULL")
	if err != nil {
		log.Printf("Note: domain column may already be nullable: %v", err)
	}
	
	// Step 2: Remove old unique constraint
	_, err = DB.Exec("ALTER TABLE users DROP CONSTRAINT IF EXISTS users_username_domain_key")
	if err != nil {
		log.Printf("Note: old constraint may not exist: %v", err)
	}
	
	// Step 3: Remove security fields
	_, err = DB.Exec("ALTER TABLE users DROP COLUMN IF EXISTS max_failed_attempts")
	if err != nil {
		log.Printf("Warning: failed to drop max_failed_attempts column: %v", err)
	}
	
	_, err = DB.Exec("ALTER TABLE users DROP COLUMN IF EXISTS lockout_duration_minutes")
	if err != nil {
		log.Printf("Warning: failed to drop lockout_duration_minutes column: %v", err)
	}
	
	// Step 4: Update empty domains to NULL
	_, err = DB.Exec("UPDATE users SET domain = NULL WHERE domain = ''")
	if err != nil {
		log.Printf("Warning: failed to update empty domains: %v", err)
	}
	
	// Step 5: Create partial unique index (handles null domains properly)
	_, err = DB.Exec(`
		CREATE UNIQUE INDEX IF NOT EXISTS users_username_domain_unique_idx 
		ON users (username, domain)
	`)
	if err != nil {
		log.Printf("Note: unique index creation failed (may already exist): %v", err)
	}
	
	log.Println("Database migration completed successfully")
	return nil
}

// createInitialSchema creates all the database tables and indexes
func createInitialSchema() error {
	// Read the schema.sql file
	schemaSQL := `
-- Create UUID extension if not exists
CREATE EXTENSION IF NOT EXISTS "uuid-ossp";

-- Organizations table
CREATE TABLE IF NOT EXISTS organizations (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    name VARCHAR(255) UNIQUE NOT NULL,
    domain VARCHAR(255),
    is_enabled BOOLEAN DEFAULT true,
    max_users INTEGER,
    max_machines INTEGER,
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Users table
CREATE TABLE IF NOT EXISTS users (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    organization_id UUID REFERENCES organizations(id) ON DELETE SET NULL,
    username VARCHAR(255) NOT NULL,
    domain VARCHAR(255),
    display_name VARCHAR(255),
    email VARCHAR(255),
    user_sid VARCHAR(255),
    is_enabled BOOLEAN DEFAULT true,
    require_2fa BOOLEAN DEFAULT true,
    locked_until TIMESTAMP,
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Admin Users table
CREATE TABLE IF NOT EXISTS admin_users (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    username VARCHAR(255) UNIQUE NOT NULL,
    email VARCHAR(255) UNIQUE NOT NULL,
    password_hash VARCHAR(255) NOT NULL,
    role VARCHAR(50) DEFAULT 'operator',
    is_enabled BOOLEAN DEFAULT true,
    last_login TIMESTAMP,
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Admin Sessions table
CREATE TABLE IF NOT EXISTS admin_sessions (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    admin_id UUID REFERENCES admin_users(id) ON DELETE CASCADE,
    token_hash VARCHAR(255) NOT NULL,
    expires_at TIMESTAMP NOT NULL,
    created_at TIMESTAMP DEFAULT NOW(),
    ip_address VARCHAR(45),
    user_agent TEXT
);

-- Machines table
CREATE TABLE IF NOT EXISTS machines (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    organization_id UUID REFERENCES organizations(id) ON DELETE SET NULL,
    machine_guid VARCHAR(255) UNIQUE NOT NULL,
    hostname VARCHAR(255) NOT NULL,
    ip_address VARCHAR(45),
    os_version VARCHAR(255),
    credential_provider_version VARCHAR(255),
    client_secret VARCHAR(255),
    secret_expires_at TIMESTAMP,
    is_enabled BOOLEAN DEFAULT true,
    registration_method VARCHAR(50) DEFAULT 'automatic',
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW(),
    last_seen TIMESTAMP
);

-- User 2FA Methods table
CREATE TABLE IF NOT EXISTS user_2fa_methods (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    user_id UUID REFERENCES users(id) ON DELETE CASCADE,
    method_type VARCHAR(50) NOT NULL,
    secret VARCHAR(255),
    backup_codes TEXT[],
    is_enabled BOOLEAN DEFAULT true,
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Auth Attempts table
CREATE TABLE IF NOT EXISTS auth_attempts (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    user_id UUID REFERENCES users(id) ON DELETE SET NULL,
    machine_id UUID REFERENCES machines(id) ON DELETE SET NULL,
    username VARCHAR(255) NOT NULL,
    domain VARCHAR(255),
    success BOOLEAN NOT NULL,
    failure_reason VARCHAR(255),
    otp_code VARCHAR(10),
    ip_address VARCHAR(45),
    user_agent TEXT,
    timestamp TIMESTAMP DEFAULT NOW()
);

-- Offline OTP Cache table
CREATE TABLE IF NOT EXISTS offline_otp_cache (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    user_id UUID REFERENCES users(id) ON DELETE CASCADE,
    otp_code VARCHAR(10) NOT NULL,
    used_at TIMESTAMP,
    expires_at TIMESTAMP NOT NULL,
    created_at TIMESTAMP DEFAULT NOW()
);

-- Deployment Tokens table
CREATE TABLE IF NOT EXISTS deployment_tokens (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    name VARCHAR(255) NOT NULL,
    token_hash VARCHAR(255) UNIQUE NOT NULL,
    used_count INTEGER DEFAULT 0,
    max_uses INTEGER,
    expires_at TIMESTAMP,
    is_enabled BOOLEAN DEFAULT true,
    created_by_admin_id UUID REFERENCES admin_users(id),
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Manual Registration Tokens table
CREATE TABLE IF NOT EXISTS manual_registration_tokens (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    machine_guid VARCHAR(255) UNIQUE NOT NULL,
    token_hash VARCHAR(255) UNIQUE NOT NULL,
    expires_at TIMESTAMP NOT NULL,
    is_used BOOLEAN DEFAULT false,
    used_at TIMESTAMP,
    created_by_admin_id UUID REFERENCES admin_users(id),
    created_at TIMESTAMP DEFAULT NOW()
);

-- Configuration Templates table
CREATE TABLE IF NOT EXISTS config_templates (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    name VARCHAR(255) UNIQUE NOT NULL,
    config_json TEXT NOT NULL,
    is_default BOOLEAN DEFAULT false,
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Machine Configurations table
CREATE TABLE IF NOT EXISTS machine_configs (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    machine_id UUID REFERENCES machines(id) ON DELETE CASCADE,
    config_json TEXT NOT NULL,
    version INTEGER DEFAULT 1,
    deployed_at TIMESTAMP DEFAULT NOW(),
    is_active BOOLEAN DEFAULT false,
    created_at TIMESTAMP DEFAULT NOW()
);

-- Deploy Tokens table (updated name)
CREATE TABLE IF NOT EXISTS deploy_tokens (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    name VARCHAR(255) NOT NULL,
    token_hash VARCHAR(255) UNIQUE NOT NULL,
    used_count INTEGER DEFAULT 0,
    max_uses INTEGER,
    expires_at TIMESTAMP,
    is_enabled BOOLEAN DEFAULT true,
    created_by VARCHAR(255),
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- Manual Tokens table (updated name)
CREATE TABLE IF NOT EXISTS manual_tokens (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    machine_guid VARCHAR(255) UNIQUE NOT NULL,
    token_hash VARCHAR(255) UNIQUE NOT NULL,
    expires_at TIMESTAMP NOT NULL,
    is_used BOOLEAN DEFAULT false,
    used_at TIMESTAMP,
    created_by VARCHAR(255),
    created_at TIMESTAMP DEFAULT NOW()
);

-- Create indexes
CREATE INDEX IF NOT EXISTS idx_users_organization_id ON users(organization_id);
CREATE INDEX IF NOT EXISTS idx_users_username ON users(username);
CREATE INDEX IF NOT EXISTS idx_users_domain ON users(domain);
CREATE INDEX IF NOT EXISTS idx_users_email ON users(email);
CREATE INDEX IF NOT EXISTS idx_admin_sessions_admin_id ON admin_sessions(admin_id);
CREATE INDEX IF NOT EXISTS idx_admin_sessions_expires_at ON admin_sessions(expires_at);
CREATE INDEX IF NOT EXISTS idx_machines_organization_id ON machines(organization_id);
CREATE INDEX IF NOT EXISTS idx_machines_machine_guid ON machines(machine_guid);
CREATE INDEX IF NOT EXISTS idx_machines_hostname ON machines(hostname);
CREATE INDEX IF NOT EXISTS idx_user_2fa_methods_user_id ON user_2fa_methods(user_id);
CREATE INDEX IF NOT EXISTS idx_auth_attempts_user_id ON auth_attempts(user_id);
CREATE INDEX IF NOT EXISTS idx_auth_attempts_machine_id ON auth_attempts(machine_id);
CREATE INDEX IF NOT EXISTS idx_auth_attempts_timestamp ON auth_attempts(timestamp);
CREATE INDEX IF NOT EXISTS idx_offline_otp_cache_user_id ON offline_otp_cache(user_id);
CREATE INDEX IF NOT EXISTS idx_offline_otp_cache_expires_at ON offline_otp_cache(expires_at);
CREATE INDEX IF NOT EXISTS idx_deployment_tokens_token_hash ON deployment_tokens(token_hash);
CREATE INDEX IF NOT EXISTS idx_manual_registration_tokens_token_hash ON manual_registration_tokens(token_hash);

-- Create unique constraint for users (username + domain combination)
CREATE UNIQUE INDEX IF NOT EXISTS users_username_domain_unique_idx ON users (username, domain);

-- AD Sync tables
-- Sync jobs tracking
CREATE TABLE IF NOT EXISTS ad_sync_jobs (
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
CREATE TABLE IF NOT EXISTS ad_sync_config (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    config_name VARCHAR(100) UNIQUE NOT NULL DEFAULT 'default',
    config_data JSONB NOT NULL,
    is_active BOOLEAN DEFAULT true,
    created_by VARCHAR(255),
    created_at TIMESTAMP DEFAULT NOW(),
    updated_at TIMESTAMP DEFAULT NOW()
);

-- AD Sync indexes
CREATE INDEX IF NOT EXISTS idx_ad_sync_jobs_started_at ON ad_sync_jobs(started_at DESC);
CREATE INDEX IF NOT EXISTS idx_ad_sync_jobs_status ON ad_sync_jobs(status);

-- System settings table
CREATE TABLE IF NOT EXISTS system_settings (
    id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
    key VARCHAR(255) UNIQUE NOT NULL,
    value JSONB NOT NULL,
    description TEXT,
    updated_at TIMESTAMP DEFAULT NOW()
);
`

	// Execute the schema
	_, err := DB.Exec(schemaSQL)
	if err != nil {
		return fmt.Errorf("failed to execute initial schema: %v", err)
	}

	// Insert default AD sync config if it doesn't exist
	_, err = DB.Exec(`
		INSERT INTO ad_sync_config (config_name, config_data, is_active) VALUES (
			'default',
			$1,
			true
		) ON CONFLICT (config_name) DO NOTHING
	`, `{
		"enabled": false,
		"sync_mode": "ldap",
		"schedule": "0 */6 * * *",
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
		"entra_filter": "",
		"entra_group_id": "",
		"entra_group_name": "",
		"attribute_map": {
			"username": "sAMAccountName",
			"domain": "",
			"display_name": "displayName",
			"email": "mail",
			"user_sid": "objectSid",
			"department": "department",
			"title": "title"
		}
	}`)
	if err != nil {
		log.Printf("Warning: failed to insert default AD sync config: %v", err)
	}

	// Insert default config template if it doesn't exist
	_, err = DB.Exec(`
		INSERT INTO config_templates (name, config_json, is_default) VALUES (
			'default',
			$1,
			true
		) ON CONFLICT (name) DO NOTHING
	`, `{
		"server_name": "Enterprise 2FA Server",
		"cache_duration_hours": 24,
		"offline_codes_count": 10,
		"lockout_threshold": 5,
		"lockout_duration_minutes": 30,
		"require_2fa": true,
		"allow_backup_codes": true,
		"session_timeout_minutes": 60
	}`)
	if err != nil {
		log.Printf("Warning: failed to insert default config template: %v", err)
	}

	// Insert default system settings
	systemSettings := []struct {
		key   string
		value string
		desc  string
	}{
		{"auto_registration_enabled", "true", "Allow automatic machine registration"},
		{"deploy_token_enabled", "true", "Allow deploy token registration"},
		{"manual_token_enabled", "true", "Allow manual token registration"},
		{"2fa_enforcement", `"all_users"`, "2FA enforcement mode: all_users, registered_only, disabled"},
		{"offline_cache_hours", "72", "Default offline cache duration in hours"},
		{"max_failed_attempts", "3", "Maximum failed authentication attempts before lockout"},
		{"lockout_duration_minutes", "30", "Account lockout duration in minutes"},
		{"secret_expiry_days", "90", "Client secret expiry duration in days"},
	}

	for _, setting := range systemSettings {
		_, err = DB.Exec(`
			INSERT INTO system_settings (key, value, description) VALUES ($1, $2, $3)
			ON CONFLICT (key) DO NOTHING
		`, setting.key, setting.value, setting.desc)
		if err != nil {
			log.Printf("Warning: failed to insert system setting %s: %v", setting.key, err)
		}
	}

	return nil
}

// createADSyncTables creates the AD sync related tables
func createADSyncTables() error {
	adSyncSQL := `
	-- AD Sync tables
	-- Sync jobs tracking
	CREATE TABLE IF NOT EXISTS ad_sync_jobs (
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
	CREATE TABLE IF NOT EXISTS ad_sync_config (
		id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
		config_name VARCHAR(100) UNIQUE NOT NULL DEFAULT 'default',
		config_data JSONB NOT NULL,
		is_active BOOLEAN DEFAULT true,
		created_by VARCHAR(255),
		created_at TIMESTAMP DEFAULT NOW(),
		updated_at TIMESTAMP DEFAULT NOW()
	);

	-- AD Sync indexes
	CREATE INDEX IF NOT EXISTS idx_ad_sync_jobs_started_at ON ad_sync_jobs(started_at DESC);
	CREATE INDEX IF NOT EXISTS idx_ad_sync_jobs_status ON ad_sync_jobs(status);
	`

	_, err := DB.Exec(adSyncSQL)
	if err != nil {
		return fmt.Errorf("failed to execute AD sync schema: %v", err)
	}

	// Insert default AD sync config
	_, err = DB.Exec(`
		INSERT INTO ad_sync_config (config_name, config_data, is_active) VALUES (
			'default',
			$1,
			true
		) ON CONFLICT (config_name) DO NOTHING
	`, `{
		"enabled": false,
		"sync_mode": "ldap",
		"schedule": "0 */6 * * *",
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
		"entra_filter": "",
		"entra_group_id": "",
		"entra_group_name": "",
		"attribute_map": {
			"username": "sAMAccountName",
			"domain": "",
			"display_name": "displayName",
			"email": "mail",
			"user_sid": "objectSid",
			"department": "department",
			"title": "title"
		}
	}`)
	if err != nil {
		log.Printf("Warning: failed to insert default AD sync config: %v", err)
	}

	return nil
}

// createConfigTables creates the configuration and token related tables
func createConfigTables() error {
	configSQL := `
	-- Configuration Templates table
	CREATE TABLE IF NOT EXISTS config_templates (
		id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
		name VARCHAR(255) UNIQUE NOT NULL,
		config_json TEXT NOT NULL,
		is_default BOOLEAN DEFAULT false,
		created_at TIMESTAMP DEFAULT NOW(),
		updated_at TIMESTAMP DEFAULT NOW()
	);

	-- Machine Configurations table
	CREATE TABLE IF NOT EXISTS machine_configs (
		id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
		machine_id UUID REFERENCES machines(id) ON DELETE CASCADE,
		config_json TEXT NOT NULL,
		version INTEGER DEFAULT 1,
		deployed_at TIMESTAMP DEFAULT NOW(),
		is_active BOOLEAN DEFAULT false,
		created_at TIMESTAMP DEFAULT NOW()
	);

	-- Deploy Tokens table (updated name)
	CREATE TABLE IF NOT EXISTS deploy_tokens (
		id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
		name VARCHAR(255) NOT NULL,
		token_hash VARCHAR(255) UNIQUE NOT NULL,
		used_count INTEGER DEFAULT 0,
		max_uses INTEGER,
		expires_at TIMESTAMP,
		is_enabled BOOLEAN DEFAULT true,
		created_by VARCHAR(255),
		created_at TIMESTAMP DEFAULT NOW(),
		updated_at TIMESTAMP DEFAULT NOW()
	);

	-- Manual Tokens table (updated name)
	CREATE TABLE IF NOT EXISTS manual_tokens (
		id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
		machine_guid VARCHAR(255) UNIQUE NOT NULL,
		token_hash VARCHAR(255) UNIQUE NOT NULL,
		expires_at TIMESTAMP NOT NULL,
		is_used BOOLEAN DEFAULT false,
		used_at TIMESTAMP,
		created_by VARCHAR(255),
		created_at TIMESTAMP DEFAULT NOW()
	);
	`

	_, err := DB.Exec(configSQL)
	if err != nil {
		return fmt.Errorf("failed to execute config schema: %v", err)
	}

	// Insert default config template
	_, err = DB.Exec(`
		INSERT INTO config_templates (name, config_json, is_default) VALUES (
			'default',
			$1,
			true
		) ON CONFLICT (name) DO NOTHING
	`, `{
		"server_name": "Enterprise 2FA Server",
		"cache_duration_hours": 24,
		"offline_codes_count": 10,
		"lockout_threshold": 5,
		"lockout_duration_minutes": 30,
		"require_2fa": true,
		"allow_backup_codes": true,
		"session_timeout_minutes": 60
	}`)
	if err != nil {
		log.Printf("Warning: failed to insert default config template: %v", err)
	}

	return nil
}

// ForceRebuildDatabase completely rebuilds the database schema (use with caution!)
func ForceRebuildDatabase() error {
	log.Println("WARNING: Force rebuilding entire database schema...")
	
	// Enable UUID extension first
	_, err := DB.Exec("CREATE EXTENSION IF NOT EXISTS \"uuid-ossp\";")
	if err != nil {
		log.Printf("Warning: failed to create UUID extension: %v", err)
	}
	
	// First update existing tables to match the schema
	if err := updateExistingTables(); err != nil {
		return fmt.Errorf("failed to update existing tables: %v", err)
	}
	
	// Then call our comprehensive migration system
	return ensureAllTablesExist()
}

// updateExistingTables adds missing columns to existing tables
func updateExistingTables() error {
	log.Println("Updating existing tables with missing columns...")

	// Define column updates for each table
	updates := []struct {
		table  string
		column string
		definition string
	}{
		// Organizations table updates
		{"organizations", "settings", "JSONB DEFAULT '{}'"},
		{"organizations", "yubikey_policies", "JSONB DEFAULT '{}'"},
		
		// Machines table updates
		{"machines", "organization_id", "UUID REFERENCES organizations(id)"},
		{"machines", "ip_address", "INET"},
		{"machines", "os_version", "VARCHAR(100)"},
		{"machines", "credential_provider_version", "VARCHAR(50)"},
		{"machines", "client_secret_hash", "VARCHAR(255)"},
		{"machines", "secret_expires_at", "TIMESTAMP"},
		{"machines", "last_seen", "TIMESTAMP"},
		{"machines", "registration_method", "VARCHAR(50) DEFAULT 'automatic'"},
		{"machines", "settings", "JSONB DEFAULT '{}'"},
		{"machines", "updated_at", "TIMESTAMP DEFAULT NOW()"},
		
		// Users table updates
		{"users", "organization_id", "UUID REFERENCES organizations(id)"},
		{"users", "display_name", "VARCHAR(255)"},
		{"users", "email", "VARCHAR(255)"},
		{"users", "user_sid", "VARCHAR(255)"},
		{"users", "locked_until", "TIMESTAMP"},
		{"users", "updated_at", "TIMESTAMP DEFAULT NOW()"},
		
		// User 2FA methods table updates
		{"user_2fa_methods", "name", "VARCHAR(255)"},
		{"user_2fa_methods", "secret_encrypted", "TEXT"},
		{"user_2fa_methods", "yubikey_public_id", "VARCHAR(255)"},
		{"user_2fa_methods", "backup_codes_encrypted", "TEXT"},
		{"user_2fa_methods", "is_primary", "BOOLEAN DEFAULT false"},
		{"user_2fa_methods", "last_used", "TIMESTAMP"},
		{"user_2fa_methods", "hotp_counter", "BIGINT DEFAULT NULL"},
		{"user_2fa_methods", "updated_at", "TIMESTAMP DEFAULT NOW()"},
		// YubiKey OTP specific columns
		{"user_2fa_methods", "yubikey_aes_key", "TEXT"},
		{"user_2fa_methods", "yubikey_private_id", "VARCHAR(32)"},
		{"user_2fa_methods", "yubikey_usage_counter", "BIGINT DEFAULT 0"},
		{"user_2fa_methods", "yubikey_session_counter", "BIGINT DEFAULT 0"},
		{"user_2fa_methods", "yubikey_slot", "INTEGER"},
		{"user_2fa_methods", "yubikey_method_type", "VARCHAR(20)"},
		
		// Auth attempts table updates
		{"auth_attempts", "attempt_type", "VARCHAR(50) DEFAULT 'password'"},
		{"auth_attempts", "method_used", "VARCHAR(50)"},
		{"auth_attempts", "session_id", "VARCHAR(255)"},
		
		// Offline OTP cache table updates
		{"offline_otp_cache", "machine_id", "UUID REFERENCES machines(id) ON DELETE CASCADE"},
		{"offline_otp_cache", "otp_hash", "VARCHAR(255) DEFAULT ''"},
		{"offline_otp_cache", "valid_until", "TIMESTAMP DEFAULT NOW()"},
		{"offline_otp_cache", "used_at", "TIMESTAMP"},
		
		// Config templates table updates
		{"config_templates", "organization_id", "UUID REFERENCES organizations(id)"},
		{"config_templates", "description", "TEXT"},
		{"config_templates", "config_json", "JSONB DEFAULT '{}'"},
		{"config_templates", "is_default", "BOOLEAN DEFAULT false"},
		{"config_templates", "updated_at", "TIMESTAMP DEFAULT NOW()"},
		
		// Machine configs table updates
		{"machine_configs", "template_id", "UUID REFERENCES config_templates(id)"},
		{"machine_configs", "config_json", "JSONB DEFAULT '{}'"},
		{"machine_configs", "version", "INTEGER DEFAULT 1"},
		{"machine_configs", "deployed_at", "TIMESTAMP"},
		{"machine_configs", "is_active", "BOOLEAN DEFAULT true"},
		
		// Admin sessions table updates
		{"admin_sessions", "ip_address", "INET"},
		{"admin_sessions", "user_agent", "TEXT"},
		
		// System settings table updates
		{"system_settings", "description", "TEXT"},
		{"system_settings", "updated_at", "TIMESTAMP DEFAULT NOW()"},
	}

	// Apply each column addition
	for _, update := range updates {
		if err := addColumnIfNotExists(update.table, update.column, update.definition); err != nil {
			log.Printf("Warning: failed to add column %s.%s: %v", update.table, update.column, err)
		}
	}

	// Remove old columns that might conflict
	if err := removeOldColumns(); err != nil {
		log.Printf("Warning: failed to remove old columns: %v", err)
	}

	log.Println("Table schema updates completed")
	return nil
}

// removeOldColumns removes old columns that might conflict with new schema
func removeOldColumns() error {
	log.Println("Removing old conflicting columns...")

	// Define columns to remove
	columnsToRemove := []struct {
		table  string
		column string
	}{
		// Remove old client_secret column if it exists (we use client_secret_hash now)
		{"machines", "client_secret"},
		// Remove old secret column from user_2fa_methods (we use secret_encrypted now)
		{"user_2fa_methods", "secret"},
		// Remove old backup_codes column from user_2fa_methods (we use backup_codes_encrypted now)
		{"user_2fa_methods", "backup_codes"},
		// Remove any other old columns that might conflict
		{"offline_otp_cache", "otp_code"}, // We use otp_hash now
		{"offline_otp_cache", "expires_at"}, // We use valid_until now
	}

	// Remove each column
	for _, col := range columnsToRemove {
		if err := dropColumnIfExists(col.table, col.column); err != nil {
			log.Printf("Warning: failed to drop column %s.%s: %v", col.table, col.column, err)
		}
	}

	return nil
}

// dropColumnIfExists drops a column from a table if it exists
func dropColumnIfExists(tableName, columnName string) error {
	// Check if column exists
	var exists bool
	err := DB.Get(&exists, `
		SELECT EXISTS (
			SELECT 1 FROM information_schema.columns 
			WHERE table_name = $1 
			AND column_name = $2
			AND table_schema = 'public'
		)
	`, tableName, columnName)
	
	if err != nil {
		return fmt.Errorf("failed to check column existence: %v", err)
	}
	
	if exists {
		log.Printf("Dropping old column: %s.%s", tableName, columnName)
		_, err = DB.Exec(fmt.Sprintf("ALTER TABLE %s DROP COLUMN %s", tableName, columnName))
		if err != nil {
			return fmt.Errorf("failed to drop column: %v", err)
		}
	}
	
	return nil
}

// addColumnIfNotExists adds a column to a table if it doesn't already exist
func addColumnIfNotExists(tableName, columnName, columnDefinition string) error {
	// Check if column exists
	var exists bool
	err := DB.Get(&exists, `
		SELECT EXISTS (
			SELECT 1 FROM information_schema.columns 
			WHERE table_name = $1 
			AND column_name = $2
			AND table_schema = 'public'
		)
	`, tableName, columnName)
	
	if err != nil {
		return fmt.Errorf("failed to check column existence: %v", err)
	}
	
	if !exists {
		log.Printf("Adding missing column: %s.%s", tableName, columnName)
		_, err = DB.Exec(fmt.Sprintf("ALTER TABLE %s ADD COLUMN %s %s", tableName, columnName, columnDefinition))
		if err != nil {
			return fmt.Errorf("failed to add column: %v", err)
		}
	}
	
	return nil
}

// ensureAllTablesExist checks for each table individually and creates any that are missing
func ensureAllTablesExist() error {
	log.Println("Checking database schema completeness...")

	// Define all required tables and their creation functions
	tables := map[string]func() error{
		"organizations":               createOrganizationsTable,
		"admin_users":                createAdminUsersTable,
		"admin_sessions":             createAdminSessionsTable,
		"machines":                   createMachinesTable,
		"users":                      createUsersTable,
		"user_2fa_methods":           createUser2FAMethodsTable,
		"auth_attempts":              createAuthAttemptsTable,
		"offline_otp_cache":          createOfflineOTPCacheTable,
		"deploy_tokens":              createDeployTokensTable,
		"manual_tokens":              createManualTokensTable,
		"config_templates":           createConfigTemplatesTable,
		"machine_configs":            createMachineConfigsTable,
		"system_settings":            createSystemSettingsTable,
		"ad_sync_jobs":              createADSyncJobsTable,
		"ad_sync_config":            createADSyncConfigTable,
	}

	// Check each table and create if missing
	for tableName, createFunc := range tables {
		exists, err := tableExists(tableName)
		if err != nil {
			return fmt.Errorf("failed to check if table %s exists: %v", tableName, err)
		}
		
		if !exists {
			log.Printf("Creating missing table: %s", tableName)
			if err := createFunc(); err != nil {
				return fmt.Errorf("failed to create table %s: %v", tableName, err)
			}
			log.Printf("Successfully created table: %s", tableName)
		} else {
			log.Printf("Table already exists: %s", tableName)
		}
	}

	// Create indexes
	if err := createIndexes(); err != nil {
		return fmt.Errorf("failed to create indexes: %v", err)
	}

	// Insert default data
	if err := insertDefaultData(); err != nil {
		return fmt.Errorf("failed to insert default data: %v", err)
	}

	// Ensure default organization exists (critical for machine registration)
	if err := ensureDefaultOrganizationExists(); err != nil {
		return fmt.Errorf("failed to ensure default organization exists: %v", err)
	}

	log.Println("Database schema check completed successfully")
	return nil
}

// tableExists checks if a specific table exists in the database
func tableExists(tableName string) (bool, error) {
	var exists bool
	err := DB.Get(&exists, `
		SELECT EXISTS (
			SELECT 1 FROM information_schema.tables 
			WHERE table_name = $1
			AND table_schema = 'public'
		)
	`, tableName)
	return exists, err
}

// Individual table creation functions

func createOrganizationsTable() error {
	// Ensure UUID extension exists
	_, err := DB.Exec("CREATE EXTENSION IF NOT EXISTS \"uuid-ossp\";")
	if err != nil {
		log.Printf("Warning: failed to create UUID extension: %v", err)
	}
	
	_, err = DB.Exec(`
		CREATE TABLE IF NOT EXISTS organizations (
			id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
			name VARCHAR(255) NOT NULL,
			domain VARCHAR(255) UNIQUE,
			settings JSONB DEFAULT '{}',
			created_at TIMESTAMP DEFAULT NOW(),
			updated_at TIMESTAMP DEFAULT NOW()
		);
	`)
	return err
}

func createAdminUsersTable() error {
	_, err := DB.Exec(`
		CREATE TABLE IF NOT EXISTS admin_users (
			id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
			username VARCHAR(255) UNIQUE NOT NULL,
			email VARCHAR(255) UNIQUE NOT NULL,
			password_hash VARCHAR(255) NOT NULL,
			role VARCHAR(50) DEFAULT 'operator',
			is_enabled BOOLEAN DEFAULT true,
			last_login TIMESTAMP,
			created_at TIMESTAMP DEFAULT NOW(),
			updated_at TIMESTAMP DEFAULT NOW()
		);
	`)
	return err
}

func createAdminSessionsTable() error {
	_, err := DB.Exec(`
		CREATE TABLE IF NOT EXISTS admin_sessions (
			id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
			admin_id UUID REFERENCES admin_users(id) ON DELETE CASCADE,
			token_hash VARCHAR(255) UNIQUE NOT NULL,
			expires_at TIMESTAMP NOT NULL,
			created_at TIMESTAMP DEFAULT NOW(),
			ip_address INET,
			user_agent TEXT
		);
	`)
	return err
}

func createMachinesTable() error {
	_, err := DB.Exec(`
		CREATE TABLE IF NOT EXISTS machines (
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
			registration_method VARCHAR(50) DEFAULT 'automatic',
			settings JSONB DEFAULT '{}',
			created_at TIMESTAMP DEFAULT NOW(),
			updated_at TIMESTAMP DEFAULT NOW()
		);
	`)
	return err
}

func createUsersTable() error {
	_, err := DB.Exec(`
		CREATE TABLE IF NOT EXISTS users (
			id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
			organization_id UUID REFERENCES organizations(id),
			username VARCHAR(255) NOT NULL,
			domain VARCHAR(255),
			display_name VARCHAR(255),
			email VARCHAR(255),
			user_sid VARCHAR(255),
			is_enabled BOOLEAN DEFAULT true,
			require_2fa BOOLEAN DEFAULT true,
			locked_until TIMESTAMP,
			created_at TIMESTAMP DEFAULT NOW(),
			updated_at TIMESTAMP DEFAULT NOW(),
			UNIQUE(username, COALESCE(domain, ''))
		);
	`)
	return err
}

func createUser2FAMethodsTable() error {
	_, err := DB.Exec(`
		CREATE TABLE IF NOT EXISTS user_2fa_methods (
			id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
			user_id UUID REFERENCES users(id) ON DELETE CASCADE,
			method_type VARCHAR(50) NOT NULL,
			name VARCHAR(255),
			secret_encrypted TEXT,
			yubikey_public_id VARCHAR(255),
			backup_codes_encrypted TEXT,
			is_primary BOOLEAN DEFAULT false,
			is_enabled BOOLEAN DEFAULT true,
			last_used TIMESTAMP,
			hotp_counter BIGINT DEFAULT NULL,
			created_at TIMESTAMP DEFAULT NOW(),
			updated_at TIMESTAMP DEFAULT NOW()
		);
	`)
	return err
}

func createAuthAttemptsTable() error {
	_, err := DB.Exec(`
		CREATE TABLE IF NOT EXISTS auth_attempts (
			id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
			user_id UUID REFERENCES users(id),
			machine_id UUID REFERENCES machines(id),
			attempt_type VARCHAR(50) NOT NULL,
			method_used VARCHAR(50),
			success BOOLEAN NOT NULL,
			failure_reason VARCHAR(255),
			ip_address INET,
			user_agent TEXT,
			session_id VARCHAR(255),
			timestamp TIMESTAMP DEFAULT NOW()
		);
	`)
	return err
}

func createOfflineOTPCacheTable() error {
	_, err := DB.Exec(`
		CREATE TABLE IF NOT EXISTS offline_otp_cache (
			id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
			user_id UUID REFERENCES users(id) ON DELETE CASCADE,
			machine_id UUID REFERENCES machines(id) ON DELETE CASCADE,
			otp_hash VARCHAR(255) NOT NULL,
			valid_until TIMESTAMP NOT NULL,
			used_at TIMESTAMP,
			created_at TIMESTAMP DEFAULT NOW(),
			UNIQUE(user_id, machine_id, otp_hash)
		);
	`)
	return err
}

func createDeployTokensTable() error {
	_, err := DB.Exec(`
		CREATE TABLE IF NOT EXISTS deploy_tokens (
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
	`)
	return err
}

func createManualTokensTable() error {
	_, err := DB.Exec(`
		CREATE TABLE IF NOT EXISTS manual_tokens (
			id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
			token_hash VARCHAR(255) UNIQUE NOT NULL,
			machine_guid VARCHAR(255) NOT NULL,
			expires_at TIMESTAMP,
			is_used BOOLEAN DEFAULT false,
			used_at TIMESTAMP,
			created_by VARCHAR(255),
			created_at TIMESTAMP DEFAULT NOW()
		);
	`)
	return err
}

func createConfigTemplatesTable() error {
	_, err := DB.Exec(`
		CREATE TABLE IF NOT EXISTS config_templates (
			id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
			organization_id UUID REFERENCES organizations(id),
			name VARCHAR(255) NOT NULL,
			description TEXT,
			config_json JSONB NOT NULL,
			is_default BOOLEAN DEFAULT false,
			created_at TIMESTAMP DEFAULT NOW(),
			updated_at TIMESTAMP DEFAULT NOW()
		);
	`)
	return err
}

func createMachineConfigsTable() error {
	_, err := DB.Exec(`
		CREATE TABLE IF NOT EXISTS machine_configs (
			id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
			machine_id UUID REFERENCES machines(id) ON DELETE CASCADE,
			template_id UUID REFERENCES config_templates(id),
			config_json JSONB NOT NULL,
			version INTEGER DEFAULT 1,
			deployed_at TIMESTAMP,
			is_active BOOLEAN DEFAULT true,
			created_at TIMESTAMP DEFAULT NOW()
		);
	`)
	return err
}

func createADSyncJobsTable() error {
	_, err := DB.Exec(`
		CREATE TABLE IF NOT EXISTS ad_sync_jobs (
			id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
			sync_mode VARCHAR(50) NOT NULL,
			status VARCHAR(50) NOT NULL DEFAULT 'running',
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
	`)
	return err
}

func createADSyncConfigTable() error {
	_, err := DB.Exec(`
		CREATE TABLE IF NOT EXISTS ad_sync_config (
			id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
			config_name VARCHAR(100) UNIQUE NOT NULL DEFAULT 'default',
			config_data JSONB NOT NULL,
			is_active BOOLEAN DEFAULT true,
			created_by VARCHAR(255),
			created_at TIMESTAMP DEFAULT NOW(),
			updated_at TIMESTAMP DEFAULT NOW()
		);
	`)
	return err
}

// createIndexes creates all necessary indexes
func createIndexes() error {
	indexes := []string{
		"CREATE INDEX IF NOT EXISTS idx_auth_attempts_timestamp ON auth_attempts (timestamp);",
		"CREATE INDEX IF NOT EXISTS idx_auth_attempts_user_machine ON auth_attempts (user_id, machine_id);",
		"CREATE INDEX IF NOT EXISTS idx_machines_organization ON machines (organization_id);",
		"CREATE INDEX IF NOT EXISTS idx_machines_guid ON machines (machine_guid);",
		"CREATE INDEX IF NOT EXISTS idx_users_organization ON users (organization_id);",
		"CREATE INDEX IF NOT EXISTS idx_users_username_domain ON users (username, domain);",
		"CREATE INDEX IF NOT EXISTS idx_offline_cache_user_machine ON offline_otp_cache (user_id, machine_id);",
		"CREATE INDEX IF NOT EXISTS idx_offline_cache_valid_until ON offline_otp_cache (valid_until);",
		"CREATE INDEX IF NOT EXISTS idx_2fa_methods_user ON user_2fa_methods (user_id);",
		"CREATE INDEX IF NOT EXISTS idx_deploy_tokens_hash ON deploy_tokens (token_hash);",
		"CREATE INDEX IF NOT EXISTS idx_manual_tokens_hash ON manual_tokens (token_hash);",
		"CREATE INDEX IF NOT EXISTS idx_manual_tokens_machine ON manual_tokens (machine_guid);",
		"CREATE INDEX IF NOT EXISTS idx_admin_users_username ON admin_users (username);",
		"CREATE INDEX IF NOT EXISTS idx_admin_sessions_admin_id ON admin_sessions (admin_id);",
		"CREATE INDEX IF NOT EXISTS idx_admin_sessions_token_hash ON admin_sessions (token_hash);",
		"CREATE INDEX IF NOT EXISTS idx_admin_sessions_expires_at ON admin_sessions (expires_at);",
		"CREATE INDEX IF NOT EXISTS idx_ad_sync_jobs_started_at ON ad_sync_jobs(started_at DESC);",
		"CREATE INDEX IF NOT EXISTS idx_ad_sync_jobs_status ON ad_sync_jobs(status);",
	}

	for _, indexSQL := range indexes {
		if _, err := DB.Exec(indexSQL); err != nil {
			log.Printf("Warning: failed to create index: %v", err)
		}
	}

	return nil
}

// insertDefaultData inserts default data into tables that need it
func insertDefaultData() error {
	// Ensure UUID extension is available
	_, err := DB.Exec("CREATE EXTENSION IF NOT EXISTS \"uuid-ossp\";")
	if err != nil {
		log.Printf("Warning: failed to create UUID extension: %v", err)
	}

	// Insert default organization
	_, err = DB.Exec(`
		INSERT INTO organizations (id, name, domain, settings) 
		VALUES (
			uuid_generate_v4(),
			'Default Organization',
			'default.local',
			'{"auto_registration_enabled": true, "2fa_enforcement": "all_users", "offline_cache_hours": 72}'
		)
		ON CONFLICT (domain) DO NOTHING
	`)
	if err != nil {
		log.Printf("Warning: failed to insert default organization: %v", err)
	} else {
		log.Println("Default organization created successfully")
	}

	// Insert default admin user (username: admin, password: admin123 - CHANGE THIS!)
	_, err = DB.Exec(`
		INSERT INTO admin_users (id, username, email, password_hash, role, is_enabled, created_at, updated_at)
		VALUES (
			uuid_generate_v4(),
			'admin',
			'admin@localhost',
			'$2a$10$92IXUNpkjO0rOQ5byMi.Ye4oKoEa3Ro9llC/.og/at2.uheWG/igi',
			'super_admin',
			true,
			NOW(),
			NOW()
		)
		ON CONFLICT (username) DO NOTHING
	`)
	if err != nil {
		log.Printf("Warning: failed to insert default admin user: %v", err)
	} else {
		log.Println("Default admin user ensured (username: admin, password: admin123)")
	}

	// Insert default system settings (already implemented in createSystemSettingsTable)

	// Insert default AD sync config
	_, err = DB.Exec(`
		INSERT INTO ad_sync_config (config_name, config_data, is_active) VALUES (
			'default',
			$1,
			true
		) ON CONFLICT (config_name) DO NOTHING
	`, `{
		"enabled": false,
		"sync_mode": "ldap",
		"schedule": "0 */6 * * *",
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
		"entra_filter": "",
		"entra_group_id": "",
		"entra_group_name": "",
		"attribute_map": {
			"username": "sAMAccountName",
			"domain": "",
			"display_name": "displayName",
			"email": "mail",
			"user_sid": "objectSid",
			"department": "department",
			"title": "title"
		}
	}`)
	if err != nil {
		log.Printf("Warning: failed to insert default AD sync config: %v", err)
	}

	// Insert default config template
	_, err = DB.Exec(`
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
					"local_file": "C:\\ProgramData\\YourCompany\\2FA\\logs\\credprov.log",
					"send_to_server": true,
					"buffer_size": 100
				}
			}',
			true
		FROM organizations 
		WHERE domain = 'default.local'
		LIMIT 1
		ON CONFLICT DO NOTHING
	`)
	if err != nil {
		log.Printf("Warning: failed to insert default config template: %v", err)
	}

	return nil
}

// ensureDefaultOrganizationExists specifically ensures the default organization exists
func ensureDefaultOrganizationExists() error {
	// Check if default organization exists
	var count int
	err := DB.Get(&count, "SELECT COUNT(*) FROM organizations WHERE domain = 'default.local'")
	if err != nil {
		return fmt.Errorf("failed to check for default organization: %v", err)
	}
	
	if count == 0 {
		log.Println("Default organization missing, creating it now...")
		
		// Ensure UUID extension is available
		_, err := DB.Exec("CREATE EXTENSION IF NOT EXISTS \"uuid-ossp\";")
		if err != nil {
			log.Printf("Warning: failed to create UUID extension: %v", err)
		}
		
		// Insert default organization
		_, err = DB.Exec(`
			INSERT INTO organizations (id, name, domain, settings) 
			VALUES (
				uuid_generate_v4(),
				'Default Organization',
				'default.local',
				'{"auto_registration_enabled": true, "2fa_enforcement": "all_users", "offline_cache_hours": 72}'
			)
		`)
		if err != nil {
			return fmt.Errorf("failed to create default organization: %v", err)
		}
		
		log.Println("Default organization created successfully")
	} else {
		log.Println("Default organization already exists")
	}
	
	return nil
}

// createSystemSettingsTable creates just the system_settings table with default values
func createSystemSettingsTable() error {
	// Create the table
	_, err := DB.Exec(`
		CREATE TABLE IF NOT EXISTS system_settings (
			id UUID PRIMARY KEY DEFAULT uuid_generate_v4(),
			key VARCHAR(255) UNIQUE NOT NULL,
			value JSONB NOT NULL,
			description TEXT,
			updated_at TIMESTAMP DEFAULT NOW()
		);
	`)
	if err != nil {
		return fmt.Errorf("failed to create system_settings table: %v", err)
	}

	// Insert default system settings
	systemSettings := []struct {
		key   string
		value string
		desc  string
	}{
		{"auto_registration_enabled", "true", "Allow automatic machine registration"},
		{"deploy_token_enabled", "true", "Allow deploy token registration"},
		{"manual_token_enabled", "true", "Allow manual token registration"},
		{"2fa_enforcement", `"all_users"`, "2FA enforcement mode: all_users, registered_only, disabled"},
		{"offline_cache_hours", "72", "Default offline cache duration in hours"},
		{"max_failed_attempts", "3", "Maximum failed authentication attempts before lockout"},
		{"lockout_duration_minutes", "30", "Account lockout duration in minutes"},
		{"secret_expiry_days", "90", "Client secret expiry duration in days"},
	}

	for _, setting := range systemSettings {
		_, err = DB.Exec(`
			INSERT INTO system_settings (key, value, description) VALUES ($1, $2, $3)
			ON CONFLICT (key) DO NOTHING
		`, setting.key, setting.value, setting.desc)
		if err != nil {
			log.Printf("Warning: failed to insert system setting %s: %v", setting.key, err)
		}
	}

	return nil
}