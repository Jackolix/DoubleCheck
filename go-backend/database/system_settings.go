package database

import (
	"fmt"
	"log"
	"strings"
)

// GetSystemSettingInt retrieves an integer system setting value
func GetSystemSettingInt(key string, defaultValue int) int {
	var valueStr string
	err := DB.Get(&valueStr, `SELECT value FROM system_settings WHERE key = $1`, key)
	if err != nil {
		log.Printf("Failed to get system setting %s, using default %d: %v", key, defaultValue, err)
		return defaultValue
	}

	// Parse JSON number
	var value int
	_, err = fmt.Sscanf(valueStr, "%d", &value)
	if err != nil {
		log.Printf("Failed to parse system setting %s value '%s', using default %d: %v", key, valueStr, defaultValue, err)
		return defaultValue
	}

	return value
}

// GetSystemSettingBool retrieves a boolean system setting value
func GetSystemSettingBool(key string, defaultValue bool) bool {
	var valueStr string
	err := DB.Get(&valueStr, `SELECT value FROM system_settings WHERE key = $1`, key)
	if err != nil {
		log.Printf("Failed to get system setting %s, using default %v: %v", key, defaultValue, err)
		return defaultValue
	}

	// Parse JSON boolean or string
	valueStr = strings.Trim(valueStr, "\"") // Remove quotes if present
	value := strings.ToLower(valueStr) == "true"

	return value
}

// GetSystemSettingString retrieves a string system setting value
func GetSystemSettingString(key string, defaultValue string) string {
	var valueStr string
	err := DB.Get(&valueStr, `SELECT value FROM system_settings WHERE key = $1`, key)
	if err != nil {
		log.Printf("Failed to get system setting %s, using default '%s': %v", key, defaultValue, err)
		return defaultValue
	}

	// Remove quotes if it's a JSON string
	valueStr = strings.Trim(valueStr, "\"")
	return valueStr
}
