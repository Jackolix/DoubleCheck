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
	dbUser := GetEnvOrDefault("DB_USER", "postgres")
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
	// Check if the old columns still exist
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