package services

import (
	"fmt"
	"log"
	"time"

	"2fa-backend/database"
	"2fa-backend/models"

	"github.com/google/uuid"
	"github.com/jmoiron/sqlx"
)

type MachineService struct{}

func NewMachineService() *MachineService {
	return &MachineService{}
}

// RegisterMachineAutomatic handles automatic machine registration
func (ms *MachineService) RegisterMachineAutomatic(req MachineRegistrationRequest) (*MachineRegistrationResponse, error) {
	// Check if automatic registration is enabled
	enabled, err := ms.isAutoRegistrationEnabled()
	if err != nil {
		return nil, fmt.Errorf("failed to check auto registration setting: %v", err)
	}
	if !enabled {
		return &MachineRegistrationResponse{
			Success: false,
			Error:   "AUTO_REGISTRATION_DISABLED",
			Message: "Automatic registration is disabled. Contact administrator.",
		}, nil
	}

	// Check if machine already exists
	if exists, err := ms.machineExists(req.MachineGUID); err != nil {
		return nil, err
	} else if exists {
		return &MachineRegistrationResponse{
			Success: false,
			Error:   "MACHINE_ALREADY_REGISTERED",
			Message: "Machine is already registered.",
		}, nil
	}

	// Generate client secret
	clientSecret, err := database.GenerateClientSecret()
	if err != nil {
		return nil, fmt.Errorf("failed to generate client secret: %v", err)
	}

	// Create machine record
	machine, err := ms.createMachine(req, clientSecret, models.RegistrationMethodAutomatic)
	if err != nil {
		return nil, err
	}

	// Get default configuration
	config, err := ms.getDefaultConfig()
	if err != nil {
		return nil, err
	}

	// Log registration attempt
	err = ms.logRegistrationAttempt(machine.ID, models.AttemptTypeRegistration, true, req.IPAddress, "automatic_registration")
	if err != nil {
		// Log error but don't fail the registration
		fmt.Printf("Failed to log registration attempt: %v\n", err)
	}

	return &MachineRegistrationResponse{
		Success:         true,
		ClientSecret:    clientSecret,
		SecretExpiresAt: machine.SecretExpiresAt,
		MachineID:       machine.ID.String(),
		ServerConfig:    config,
	}, nil
}

// RegisterMachineWithDeployToken handles deploy token registration
func (ms *MachineService) RegisterMachineWithDeployToken(req DeployTokenRegistrationRequest) (*MachineRegistrationResponse, error) {
	// Validate deploy token
	deployToken, err := ms.validateDeployToken(req.DeployToken)
	if err != nil {
		return nil, err
	}
	if deployToken == nil {
		return &MachineRegistrationResponse{
			Success: false,
			Error:   "INVALID_DEPLOY_TOKEN",
			Message: "Deploy token is invalid, expired, or exhausted.",
		}, nil
	}

	// Check if machine already exists
	if exists, err := ms.machineExists(req.MachineGUID); err != nil {
		return nil, err
	} else if exists {
		return &MachineRegistrationResponse{
			Success: false,
			Error:   "MACHINE_ALREADY_REGISTERED",
			Message: "Machine is already registered.",
		}, nil
	}

	// Generate client secret
	clientSecret, err := database.GenerateClientSecret()
	if err != nil {
		return nil, fmt.Errorf("failed to generate client secret: %v", err)
	}

	// Create machine record and increment token usage in transaction
	var machine *models.Machine
	err = database.Transaction(func(tx *sqlx.Tx) error {
		// Create machine
		var createErr error
		machine, createErr = ms.createMachineInTx(tx, MachineRegistrationRequest{
			MachineGUID:               req.MachineGUID,
			Hostname:                  req.Hostname,
			IPAddress:                 req.IPAddress,
			OSVersion:                 req.OSVersion,
			CredentialProviderVersion: req.CredentialProviderVersion,
		}, clientSecret, models.RegistrationMethodDeployToken)
		if createErr != nil {
			return createErr
		}

		// Increment deploy token usage
		_, updateErr := tx.Exec(
			"UPDATE deploy_tokens SET used_count = used_count + 1 WHERE id = $1",
			deployToken.ID,
		)
		return updateErr
	})
	if err != nil {
		return nil, err
	}

	// Get default configuration
	config, err := ms.getDefaultConfig()
	if err != nil {
		return nil, err
	}

	// Log registration attempt
	err = ms.logRegistrationAttempt(machine.ID, models.AttemptTypeRegistration, true, req.IPAddress, "deploy_token_registration")
	if err != nil {
		fmt.Printf("Failed to log registration attempt: %v\n", err)
	}

	// Calculate remaining uses
	remainingUses := 0
	if deployToken.MaxUses != nil {
		remainingUses = *deployToken.MaxUses - (deployToken.UsedCount + 1)
	}

	return &MachineRegistrationResponse{
		Success:            true,
		ClientSecret:       clientSecret,
		SecretExpiresAt:    machine.SecretExpiresAt,
		MachineID:          machine.ID.String(),
		TokenRemainingUses: &remainingUses,
		ServerConfig:       config,
	}, nil
}

// RegisterMachineWithManualToken handles manual token registration
func (ms *MachineService) RegisterMachineWithManualToken(req ManualTokenRegistrationRequest) (*MachineRegistrationResponse, error) {
	// Validate manual token
	manualToken, err := ms.validateManualToken(req.ManualToken, req.MachineGUID)
	if err != nil {
		return nil, err
	}
	if manualToken == nil {
		return &MachineRegistrationResponse{
			Success: false,
			Error:   "INVALID_MANUAL_TOKEN",
			Message: "Manual token is invalid, expired, or for wrong machine.",
		}, nil
	}

	// Check if machine already exists
	if exists, err := ms.machineExists(req.MachineGUID); err != nil {
		return nil, err
	} else if exists {
		return &MachineRegistrationResponse{
			Success: false,
			Error:   "MACHINE_ALREADY_REGISTERED",
			Message: "Machine is already registered.",
		}, nil
	}

	// Generate client secret
	clientSecret, err := database.GenerateClientSecret()
	if err != nil {
		return nil, fmt.Errorf("failed to generate client secret: %v", err)
	}

	// Create machine record and mark token as used in transaction
	var machine *models.Machine
	err = database.Transaction(func(tx *sqlx.Tx) error {
		// Create machine
		var createErr error
		machine, createErr = ms.createMachineInTx(tx, MachineRegistrationRequest{
			MachineGUID:               req.MachineGUID,
			Hostname:                  req.Hostname,
			IPAddress:                 req.IPAddress,
			OSVersion:                 req.OSVersion,
			CredentialProviderVersion: req.CredentialProviderVersion,
		}, clientSecret, models.RegistrationMethodManualToken)
		if createErr != nil {
			return createErr
		}

		// Mark manual token as used
		now := time.Now()
		_, updateErr := tx.Exec(
			"UPDATE manual_tokens SET is_used = true, used_at = $1 WHERE id = $2",
			now, manualToken.ID,
		)
		return updateErr
	})
	if err != nil {
		return nil, err
	}

	// Get default configuration
	config, err := ms.getDefaultConfig()
	if err != nil {
		return nil, err
	}

	// Log registration attempt
	err = ms.logRegistrationAttempt(machine.ID, models.AttemptTypeRegistration, true, req.IPAddress, "manual_token_registration")
	if err != nil {
		fmt.Printf("Failed to log registration attempt: %v\n", err)
	}

	return &MachineRegistrationResponse{
		Success:         true,
		ClientSecret:    clientSecret,
		SecretExpiresAt: machine.SecretExpiresAt,
		MachineID:       machine.ID.String(),
		ServerConfig:    config,
	}, nil
}

// ValidateClientSecret validates a machine's client secret
func (ms *MachineService) ValidateClientSecret(machineGUID, clientSecret string) (*models.Machine, error) {
	log.Printf("MachineService: Validating client secret for machine %s", machineGUID)
	log.Printf("MachineService: Client secret length: %d chars", len(clientSecret))
	
	// Check if machine exists first (without secret validation)
	var machineCount int
	err := database.DB.Get(&machineCount, `SELECT COUNT(*) FROM machines WHERE machine_guid = $1`, machineGUID)
	if err != nil {
		log.Printf("MachineService: Error checking machine existence: %v", err)
		return nil, fmt.Errorf("database error checking machine: %v", err)
	}
	
	if machineCount == 0 {
		log.Printf("MachineService: Machine with GUID %s not found in database", machineGUID)
		return nil, fmt.Errorf("machine not registered")
	}
	
	log.Printf("MachineService: Machine %s exists in database, validating secret", machineGUID)
	
	hashedSecret := database.HashPassword(clientSecret)
	log.Printf("MachineService: Hashed secret length: %d chars", len(hashedSecret))

	var machine models.Machine
	err = database.DB.Get(&machine, `
		SELECT * FROM machines 
		WHERE machine_guid = $1 AND client_secret_hash = $2 AND is_enabled = true
	`, machineGUID, hashedSecret)

	if err != nil {
		log.Printf("MachineService: Secret validation failed for machine %s: %v", machineGUID, err)
		
		// Check if it's just wrong secret vs other error
		var machineWithGUID models.Machine
		guidErr := database.DB.Get(&machineWithGUID, `SELECT * FROM machines WHERE machine_guid = $1`, machineGUID)
		if guidErr == nil {
			log.Printf("MachineService: Machine exists but secret doesn't match. Is enabled: %t", machineWithGUID.IsEnabled)
		}
		
		return nil, fmt.Errorf("invalid client secret")
	}
	
	log.Printf("MachineService: Secret validation successful for machine %s (%s)", machineGUID, machine.Hostname)

	// Check if secret is expired
	if machine.IsSecretExpired() {
		return nil, fmt.Errorf("client secret expired")
	}

	// Update last seen
	now := time.Now()
	machine.LastSeen = &now
	_, err = database.DB.Exec(
		"UPDATE machines SET last_seen = $1 WHERE id = $2",
		now, machine.ID,
	)
	if err != nil {
		fmt.Printf("Failed to update machine last_seen: %v\n", err)
	}

	return &machine, nil
}

// UpdateMachineHeartbeat updates machine heartbeat
func (ms *MachineService) UpdateMachineHeartbeat(machineID uuid.UUID, status string) error {
	now := time.Now()
	_, err := database.DB.Exec(
		"UPDATE machines SET last_seen = $1 WHERE id = $2",
		now, machineID,
	)
	return err
}

// GetMachineById retrieves a machine by its ID
func (ms *MachineService) GetMachineById(machineID string) (*models.Machine, error) {
	var machine models.Machine
	err := database.DB.Get(&machine, "SELECT * FROM machines WHERE id = $1", machineID)
	if err != nil {
		return nil, fmt.Errorf("machine not found: %v", err)
	}
	return &machine, nil
}

// Helper methods

func (ms *MachineService) isAutoRegistrationEnabled() (bool, error) {
	var setting models.SystemSettings
	err := database.DB.Get(&setting, "SELECT * FROM system_settings WHERE key = 'auto_registration_enabled'")
	if err != nil {
		return false, err
	}
	return setting.Value == "true", nil
}

func (ms *MachineService) machineExists(machineGUID string) (bool, error) {
	var count int
	err := database.DB.Get(&count, "SELECT COUNT(*) FROM machines WHERE machine_guid = $1", machineGUID)
	return count > 0, err
}

func (ms *MachineService) createMachine(req MachineRegistrationRequest, clientSecret, registrationMethod string) (*models.Machine, error) {
	// Get default organization
	var orgID uuid.UUID
	err := database.DB.Get(&orgID, "SELECT id FROM organizations WHERE domain = 'default.local' LIMIT 1")
	if err != nil {
		return nil, fmt.Errorf("failed to get default organization: %v", err)
	}

	// Hash the client secret
	hashedSecret := database.HashPassword(clientSecret)

	// Calculate expiry (90 days from now)
	expiresAt := time.Now().Add(90 * 24 * time.Hour)

	// Handle optional hostname
	hostname := ""
	if req.Hostname != nil {
		hostname = *req.Hostname
	}

	machine := &models.Machine{
		ID:                        uuid.New(),
		OrganizationID:            &orgID,
		MachineGUID:               req.MachineGUID,
		Hostname:                  hostname,
		IPAddress:                 req.IPAddress,
		OSVersion:                 req.OSVersion,
		CredentialProviderVersion: req.CredentialProviderVersion,
		ClientSecretHash:          &hashedSecret,
		SecretExpiresAt:           &expiresAt,
		IsEnabled:                 true,
		RegistrationMethod:        registrationMethod,
		Settings:                  "{}",
		CreatedAt:                 time.Now(),
		UpdatedAt:                 time.Now(),
	}

	_, err = database.DB.NamedExec(`
		INSERT INTO machines (
			id, organization_id, machine_guid, hostname, ip_address, os_version,
			credential_provider_version, client_secret_hash, secret_expires_at,
			is_enabled, registration_method, settings, created_at, updated_at
		) VALUES (
			:id, :organization_id, :machine_guid, :hostname, :ip_address, :os_version,
			:credential_provider_version, :client_secret_hash, :secret_expires_at,
			:is_enabled, :registration_method, :settings, :created_at, :updated_at
		)
	`, machine)

	if err != nil {
		return nil, fmt.Errorf("failed to insert machine: %v", err)
	}

	return machine, nil
}

func (ms *MachineService) createMachineInTx(tx *sqlx.Tx, req MachineRegistrationRequest, clientSecret, registrationMethod string) (*models.Machine, error) {
	// Get default organization
	var orgID uuid.UUID
	err := tx.Get(&orgID, "SELECT id FROM organizations WHERE domain = 'default.local' LIMIT 1")
	if err != nil {
		return nil, fmt.Errorf("failed to get default organization: %v", err)
	}

	// Hash the client secret
	hashedSecret := database.HashPassword(clientSecret)

	// Calculate expiry (90 days from now)
	expiresAt := time.Now().Add(90 * 24 * time.Hour)

	// Handle optional hostname
	hostname := ""
	if req.Hostname != nil {
		hostname = *req.Hostname
	}

	machine := &models.Machine{
		ID:                        uuid.New(),
		OrganizationID:            &orgID,
		MachineGUID:               req.MachineGUID,
		Hostname:                  hostname,
		IPAddress:                 req.IPAddress,
		OSVersion:                 req.OSVersion,
		CredentialProviderVersion: req.CredentialProviderVersion,
		ClientSecretHash:          &hashedSecret,
		SecretExpiresAt:           &expiresAt,
		IsEnabled:                 true,
		RegistrationMethod:        registrationMethod,
		Settings:                  "{}",
		CreatedAt:                 time.Now(),
		UpdatedAt:                 time.Now(),
	}

	_, err = tx.NamedExec(`
		INSERT INTO machines (
			id, organization_id, machine_guid, hostname, ip_address, os_version,
			credential_provider_version, client_secret_hash, secret_expires_at,
			is_enabled, registration_method, settings, created_at, updated_at
		) VALUES (
			:id, :organization_id, :machine_guid, :hostname, :ip_address, :os_version,
			:credential_provider_version, :client_secret_hash, :secret_expires_at,
			:is_enabled, :registration_method, :settings, :created_at, :updated_at
		)
	`, machine)

	if err != nil {
		return nil, fmt.Errorf("failed to insert machine: %v", err)
	}

	return machine, nil
}

func (ms *MachineService) validateDeployToken(token string) (*models.DeployToken, error) {
	if !database.ValidateTokenPrefix(token, "dt_") {
		return nil, nil
	}

	hashedToken := database.HashPassword(token)
	var deployToken models.DeployToken
	err := database.DB.Get(&deployToken, `
		SELECT * FROM deploy_tokens 
		WHERE token_hash = $1 AND is_enabled = true
	`, hashedToken)

	if err != nil {
		return nil, err
	}

	if !deployToken.CanBeUsed() {
		return nil, nil
	}

	return &deployToken, nil
}

func (ms *MachineService) validateManualToken(token, machineGUID string) (*models.ManualToken, error) {
	if !database.ValidateTokenPrefix(token, "mt_") {
		return nil, nil
	}

	hashedToken := database.HashPassword(token)
	var manualToken models.ManualToken
	err := database.DB.Get(&manualToken, `
		SELECT * FROM manual_tokens 
		WHERE token_hash = $1 AND machine_guid = $2
	`, hashedToken, machineGUID)

	if err != nil {
		return nil, err
	}

	if !manualToken.CanBeUsed() {
		return nil, nil
	}

	return &manualToken, nil
}

func (ms *MachineService) getDefaultConfig() (map[string]interface{}, error) {
	var template models.ConfigTemplate
	err := database.DB.Get(&template, `
		SELECT * FROM config_templates 
		WHERE is_default = true 
		LIMIT 1
	`)
	if err != nil {
		return nil, fmt.Errorf("failed to get default config template: %v", err)
	}

	// Parse the JSON config
	// For now, return a basic config structure
	return map[string]interface{}{
		"2fa_enforcement":            "all_users",
		"offline_cache_hours":        72,
		"heartbeat_interval_minutes": 15,
		"max_otp_attempts":           3,
		"lockout_duration_minutes":   30,
	}, nil
}

// GetDefaultConfig is a public wrapper for getDefaultConfig
func (ms *MachineService) GetDefaultConfig() (map[string]interface{}, error) {
	return ms.getDefaultConfig()
}

func (ms *MachineService) logRegistrationAttempt(machineID uuid.UUID, attemptType string, success bool, ipAddress *string, method string) error {
	attempt := models.AuthAttempt{
		ID:          uuid.New(),
		MachineID:   &machineID,
		AttemptType: attemptType,
		MethodUsed:  &method,
		Success:     success,
		IPAddress:   ipAddress,
		Timestamp:   time.Now(),
	}

	_, err := database.DB.NamedExec(`
		INSERT INTO auth_attempts (
			id, machine_id, attempt_type, method_used, success, ip_address, timestamp
		) VALUES (
			:id, :machine_id, :attempt_type, :method_used, :success, :ip_address, :timestamp
		)
	`, attempt)

	return err
}

// Request/Response types

type MachineRegistrationRequest struct {
	MachineGUID               string  `json:"machine_guid"`
	Hostname                  *string `json:"hostname"`
	IPAddress                 *string `json:"ip_address"`
	OSVersion                 *string `json:"os_version"`
	CredentialProviderVersion *string `json:"credential_provider_version"`
}

// HostnameOrEmpty returns the reported hostname, or "" if the client omitted it.
func (r *MachineRegistrationRequest) HostnameOrEmpty() string {
	if r.Hostname == nil {
		return ""
	}
	return *r.Hostname
}

type DeployTokenRegistrationRequest struct {
	DeployToken string `json:"deploy_token"`
	MachineRegistrationRequest
}

type ManualTokenRegistrationRequest struct {
	ManualToken string `json:"manual_token"`
	MachineRegistrationRequest
}

type MachineRegistrationResponse struct {
	Success            bool                   `json:"success"`
	Error              string                 `json:"error,omitempty"`
	Message            string                 `json:"message,omitempty"`
	ClientSecret       string                 `json:"client_secret,omitempty"`
	SecretExpiresAt    *time.Time             `json:"secret_expires_at,omitempty"`
	MachineID          string                 `json:"machine_id,omitempty"`
	TokenRemainingUses *int                   `json:"token_remaining_uses,omitempty"`
	ServerConfig       map[string]interface{} `json:"server_config,omitempty"`
}
