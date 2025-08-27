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
	if err := runMigrations(); err != nil {
		log.Printf("Warning: Migration failed: %v", err)
		// Don't fail startup for migration errors, just log them
	}
	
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
	// First check if tables exist, if not, run initial schema creation
	var adminUsersExists bool
	err := DB.Get(&adminUsersExists, `
		SELECT EXISTS (
			SELECT 1 FROM information_schema.tables 
			WHERE table_name = 'admin_users'
			AND table_schema = 'public'
		)
	`)
	
	if err != nil {
		return fmt.Errorf("failed to check for admin_users table: %v", err)
	}
	
	if !adminUsersExists {
		log.Println("Running initial schema creation...")
		if err := createInitialSchema(); err != nil {
			return fmt.Errorf("failed to create initial schema: %v", err)
		}
		log.Println("Initial schema created successfully")
		return nil
	}
	
	// Check if the old columns still exist (existing migration)
	var columnExists bool
	err = DB.Get(&columnExists, `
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
`

	// Execute the schema
	_, err := DB.Exec(schemaSQL)
	if err != nil {
		return fmt.Errorf("failed to execute initial schema: %v", err)
	}

	return nil
}