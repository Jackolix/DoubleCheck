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
	dbHost := getEnvOrDefault("DB_HOST", "localhost")
	dbPort := getEnvOrDefault("DB_PORT", "5432")
	dbUser := getEnvOrDefault("DB_USER", "postgres")
	dbPassword := getEnvOrDefault("DB_PASSWORD", "password")
	dbName := getEnvOrDefault("DB_NAME", "twofa_db")
	sslMode := getEnvOrDefault("DB_SSL_MODE", "disable")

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

// getEnvOrDefault returns the environment variable value or a default value
func getEnvOrDefault(key, defaultValue string) string {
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

// GenerateDeployToken generates a deploy token with prefix
func GenerateDeployToken() (string, error) {
	token, err := GenerateSecureToken(32) // 64 character hex string
	if err != nil {
		return "", err
	}
	return "dt_" + token, nil
}

// GenerateManualToken generates a manual token with prefix
func GenerateManualToken() (string, error) {
	token, err := GenerateSecureToken(24) // 48 character hex string
	if err != nil {
		return "", err
	}
	return "mt_" + token, nil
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