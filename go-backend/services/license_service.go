package services

import (
	"crypto/ed25519"
	"crypto/rand"
	"encoding/base64"
	"encoding/json"
	"fmt"
	"net/http"
	"os"
	"time"
)

type LicenseService struct {
	publicKey      ed25519.PublicKey
	licenseKey     string
	validationURL  string
	cachedLicense  *LicenseInfo
	lastValidation time.Time
}

type LicenseInfo struct {
	Type           string    `json:"type"`           // "community", "commercial", "enterprise"
	Features       []string  `json:"features"`       // enabled features
	ExpiresAt      time.Time `json:"expires_at"`     // license expiration
	MaxUsers       int       `json:"max_users"`      // user limit (0 = unlimited)
	MaxMachines    int       `json:"max_machines"`   // machine limit (0 = unlimited)
	Organization   string    `json:"organization"`   // licensed organization
	ContactEmail   string    `json:"contact_email"`  // contact for license issues
	IsValid        bool      `json:"is_valid"`       // overall validity
	ValidationTime time.Time `json:"validation_time"` // last validation timestamp
}

// Community license with AGPL restrictions
var communityLicense = &LicenseInfo{
	Type:         "community",
	Features:     []string{"basic_auth", "audit_logs", "api_rate_limiting"},
	ExpiresAt:    time.Now().AddDate(100, 0, 0), // Effectively never expires
	MaxUsers:     0, // Unlimited
	MaxMachines:  0, // Unlimited
	Organization: "Self-Hosted",
	ContactEmail: "",
	IsValid:      true,
}

func NewLicenseService() *LicenseService {
	// Embedded public key for license validation
	publicKeyStr := os.Getenv("LICENSE_PUBLIC_KEY")
	var publicKey ed25519.PublicKey
	
	if publicKeyStr != "" {
		keyBytes, err := base64.StdEncoding.DecodeString(publicKeyStr)
		if err == nil && len(keyBytes) == ed25519.PublicKeySize {
			publicKey = keyBytes
		}
	}

	return &LicenseService{
		publicKey:     publicKey,
		licenseKey:    os.Getenv("LICENSE_KEY"),
		validationURL: os.Getenv("LICENSE_VALIDATION_URL"),
		cachedLicense: communityLicense, // Default to community
	}
}

func (ls *LicenseService) GetLicenseInfo() *LicenseInfo {
	// If no license key provided, return community license
	if ls.licenseKey == "" {
		return communityLicense
	}

	// Check if we need to revalidate (every 24 hours)
	if time.Since(ls.lastValidation) < 24*time.Hour && ls.cachedLicense != nil {
		return ls.cachedLicense
	}

	// Validate license
	license, err := ls.validateLicense()
	if err != nil {
		// On validation failure, fall back to community license
		return communityLicense
	}

	ls.cachedLicense = license
	ls.lastValidation = time.Now()
	return license
}

func (ls *LicenseService) IsFeatureEnabled(feature string) bool {
	license := ls.GetLicenseInfo()
	
	for _, enabledFeature := range license.Features {
		if enabledFeature == feature {
			return true
		}
	}
	return false
}

func (ls *LicenseService) IsCommercialLicense() bool {
	license := ls.GetLicenseInfo()
	return license.Type == "commercial" || license.Type == "enterprise"
}

func (ls *LicenseService) CanUseCloudFeatures() bool {
	if !ls.IsCommercialLicense() {
		return false
	}
	
	license := ls.GetLicenseInfo()
	return license.IsValid && time.Now().Before(license.ExpiresAt)
}

func (ls *LicenseService) GetResourceLimits() (maxUsers, maxMachines int) {
	license := ls.GetLicenseInfo()
	return license.MaxUsers, license.MaxMachines
}

func (ls *LicenseService) validateLicense() (*LicenseInfo, error) {
	if ls.licenseKey == "" || ls.publicKey == nil {
		return nil, fmt.Errorf("no license key or public key configured")
	}

	// First, try to validate the license signature locally
	if err := ls.verifyLicenseSignature(); err != nil {
		return nil, fmt.Errorf("license signature invalid: %v", err)
	}

	// If validation URL is provided, validate with license server
	if ls.validationURL != "" {
		return ls.validateWithServer()
	}

	// If no validation server, decode the license locally
	return ls.decodeLicense()
}

func (ls *LicenseService) verifyLicenseSignature() error {
	// License format: base64(license_json).base64(signature)
	parts := splitLicenseKey(ls.licenseKey)
	if len(parts) != 2 {
		return fmt.Errorf("invalid license format")
	}

	licenseData, err := base64.StdEncoding.DecodeString(parts[0])
	if err != nil {
		return fmt.Errorf("failed to decode license data: %v", err)
	}

	signature, err := base64.StdEncoding.DecodeString(parts[1])
	if err != nil {
		return fmt.Errorf("failed to decode signature: %v", err)
	}

	// Verify signature
	if !ed25519.Verify(ls.publicKey, licenseData, signature) {
		return fmt.Errorf("invalid license signature")
	}

	return nil
}

func (ls *LicenseService) decodeLicense() (*LicenseInfo, error) {
	parts := splitLicenseKey(ls.licenseKey)
	if len(parts) != 2 {
		return nil, fmt.Errorf("invalid license format")
	}

	licenseData, err := base64.StdEncoding.DecodeString(parts[0])
	if err != nil {
		return nil, fmt.Errorf("failed to decode license data: %v", err)
	}

	var license LicenseInfo
	if err := json.Unmarshal(licenseData, &license); err != nil {
		return nil, fmt.Errorf("failed to parse license: %v", err)
	}

	license.ValidationTime = time.Now()
	return &license, nil
}

func (ls *LicenseService) validateWithServer() (*LicenseInfo, error) {
	client := &http.Client{Timeout: 10 * time.Second}
	
	req, err := http.NewRequest("POST", ls.validationURL, nil)
	if err != nil {
		return nil, err
	}
	
	req.Header.Set("Authorization", "Bearer "+ls.licenseKey)
	req.Header.Set("Content-Type", "application/json")
	
	resp, err := client.Do(req)
	if err != nil {
		return nil, err
	}
	defer resp.Body.Close()
	
	if resp.StatusCode != http.StatusOK {
		return nil, fmt.Errorf("license validation failed with status: %d", resp.StatusCode)
	}
	
	var license LicenseInfo
	if err := json.NewDecoder(resp.Body).Decode(&license); err != nil {
		return nil, err
	}
	
	return &license, nil
}

// Generate a new license (used by your license server)
func GenerateLicense(licenseInfo *LicenseInfo, privateKey ed25519.PrivateKey) (string, error) {
	licenseData, err := json.Marshal(licenseInfo)
	if err != nil {
		return "", err
	}

	signature := ed25519.Sign(privateKey, licenseData)
	
	licenseB64 := base64.StdEncoding.EncodeToString(licenseData)
	signatureB64 := base64.StdEncoding.EncodeToString(signature)
	
	return licenseB64 + "." + signatureB64, nil
}

// Generate key pair for license signing (run once to set up)
func GenerateKeyPair() (ed25519.PublicKey, ed25519.PrivateKey, error) {
	return ed25519.GenerateKey(rand.Reader)
}

func splitLicenseKey(key string) []string {
	// Simple split on dot
	result := []string{}
	start := 0
	
	for i, char := range key {
		if char == '.' {
			result = append(result, key[start:i])
			start = i + 1
		}
	}
	if start < len(key) {
		result = append(result, key[start:])
	}
	
	return result
}