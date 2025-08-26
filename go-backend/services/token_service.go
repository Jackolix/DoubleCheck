package services

import (
	"fmt"
	"log"
	"time"

	"2fa-backend/database"
	"2fa-backend/models"

	"github.com/google/uuid"
)

type TokenService struct{}

func NewTokenService() *TokenService {
	return &TokenService{}
}

// Deploy Token Management

func (ts *TokenService) GetDeployTokens() ([]models.DeployToken, error) {
	var tokens []models.DeployToken
	err := database.DB.Select(&tokens, `
		SELECT id, token_hash, name, max_uses, used_count, expires_at, is_enabled, created_by, created_at
		FROM deploy_tokens 
		ORDER BY created_at DESC
	`)
	if err != nil {
		return nil, fmt.Errorf("failed to fetch deploy tokens: %v", err)
	}

	return tokens, nil
}

func (ts *TokenService) CreateDeployToken(req CreateDeployTokenRequest) (*CreateDeployTokenResponse, error) {
	// Generate the token
	token, err := database.GenerateDeployToken()
	if err != nil {
		return nil, fmt.Errorf("failed to generate deploy token: %v", err)
	}

	// Hash the token for storage
	hashedToken := database.HashPassword(token)

	// Create the deploy token record
	deployToken := &models.DeployToken{
		ID:        uuid.New(),
		TokenHash: hashedToken,
		Name:      req.Name,
		MaxUses:   req.MaxUses,
		UsedCount: 0,
		ExpiresAt: req.ExpiresAt,
		IsEnabled: req.IsEnabled,
		CreatedBy: req.CreatedBy,
		CreatedAt: time.Now(),
	}

	_, err = database.DB.NamedExec(`
		INSERT INTO deploy_tokens (
			id, token_hash, name, max_uses, used_count, expires_at, is_enabled, created_by, created_at
		) VALUES (
			:id, :token_hash, :name, :max_uses, :used_count, :expires_at, :is_enabled, :created_by, :created_at
		)
	`, deployToken)

	if err != nil {
		return nil, fmt.Errorf("failed to create deploy token: %v", err)
	}

	log.Printf("Deploy token '%s' created by %s", req.Name, *req.CreatedBy)

	return &CreateDeployTokenResponse{
		ID:        deployToken.ID.String(),
		Token:     token, // Return the plain token only once
		Name:      deployToken.Name,
		MaxUses:   deployToken.MaxUses,
		ExpiresAt: deployToken.ExpiresAt,
		IsEnabled: deployToken.IsEnabled,
		CreatedBy: deployToken.CreatedBy,
		CreatedAt: deployToken.CreatedAt,
	}, nil
}

func (ts *TokenService) UpdateDeployToken(id string, req UpdateDeployTokenRequest) (*models.DeployToken, error) {
	tokenID, err := uuid.Parse(id)
	if err != nil {
		return nil, fmt.Errorf("invalid token ID: %v", err)
	}

	// Build update query dynamically
	updates := []string{}
	params := map[string]interface{}{"id": tokenID}

	if req.Name != nil {
		updates = append(updates, "name = :name")
		params["name"] = *req.Name
	}
	if req.MaxUses != nil {
		updates = append(updates, "max_uses = :max_uses")
		params["max_uses"] = *req.MaxUses
	}
	if req.ExpiresAt != nil {
		updates = append(updates, "expires_at = :expires_at")
		params["expires_at"] = *req.ExpiresAt
	}
	if req.IsEnabled != nil {
		updates = append(updates, "is_enabled = :is_enabled")
		params["is_enabled"] = *req.IsEnabled
	}

	if len(updates) == 0 {
		return nil, fmt.Errorf("no fields to update")
	}

	query := fmt.Sprintf(`
		UPDATE deploy_tokens 
		SET %s
		WHERE id = :id
	`, joinStrings(updates, ", "))

	_, err = database.DB.NamedExec(query, params)
	if err != nil {
		return nil, fmt.Errorf("failed to update deploy token: %v", err)
	}

	// Fetch and return updated token
	var token models.DeployToken
	err = database.DB.Get(&token, "SELECT * FROM deploy_tokens WHERE id = $1", tokenID)
	if err != nil {
		return nil, fmt.Errorf("failed to fetch updated token: %v", err)
	}

	log.Printf("Deploy token '%s' updated", token.Name)
	return &token, nil
}

func (ts *TokenService) DeleteDeployToken(id string) error {
	tokenID, err := uuid.Parse(id)
	if err != nil {
		return fmt.Errorf("invalid token ID: %v", err)
	}

	// Get token name for logging
	var tokenName string
	err = database.DB.Get(&tokenName, "SELECT name FROM deploy_tokens WHERE id = $1", tokenID)
	if err != nil {
		return fmt.Errorf("deploy token not found: %v", err)
	}

	_, err = database.DB.Exec("DELETE FROM deploy_tokens WHERE id = $1", tokenID)
	if err != nil {
		return fmt.Errorf("failed to delete deploy token: %v", err)
	}

	log.Printf("Deploy token '%s' deleted", tokenName)
	return nil
}

// Manual Token Management

func (ts *TokenService) GetManualTokens() ([]models.ManualToken, error) {
	var tokens []models.ManualToken
	err := database.DB.Select(&tokens, `
		SELECT id, token_hash, machine_guid, expires_at, is_used, used_at, created_by, created_at
		FROM manual_tokens 
		ORDER BY created_at DESC
	`)
	if err != nil {
		return nil, fmt.Errorf("failed to fetch manual tokens: %v", err)
	}

	return tokens, nil
}

func (ts *TokenService) CreateManualToken(req CreateManualTokenRequest) (*CreateManualTokenResponse, error) {
	// Generate the token
	token, err := database.GenerateManualToken()
	if err != nil {
		return nil, fmt.Errorf("failed to generate manual token: %v", err)
	}

	// Hash the token for storage
	hashedToken := database.HashPassword(token)

	// Create the manual token record
	manualToken := &models.ManualToken{
		ID:          uuid.New(),
		TokenHash:   hashedToken,
		MachineGUID: req.MachineGUID,
		ExpiresAt:   req.ExpiresAt,
		IsUsed:      false,
		UsedAt:      nil,
		CreatedBy:   req.CreatedBy,
		CreatedAt:   time.Now(),
	}

	_, err = database.DB.NamedExec(`
		INSERT INTO manual_tokens (
			id, token_hash, machine_guid, expires_at, is_used, used_at, created_by, created_at
		) VALUES (
			:id, :token_hash, :machine_guid, :expires_at, :is_used, :used_at, :created_by, :created_at
		)
	`, manualToken)

	if err != nil {
		return nil, fmt.Errorf("failed to create manual token: %v", err)
	}

	log.Printf("Manual token created for machine %s by %s", req.MachineGUID, *req.CreatedBy)

	return &CreateManualTokenResponse{
		ID:          manualToken.ID.String(),
		Token:       token, // Return the plain token only once
		MachineGUID: manualToken.MachineGUID,
		ExpiresAt:   manualToken.ExpiresAt,
		CreatedBy:   manualToken.CreatedBy,
		CreatedAt:   manualToken.CreatedAt,
	}, nil
}

func (ts *TokenService) DeleteManualToken(id string) error {
	tokenID, err := uuid.Parse(id)
	if err != nil {
		return fmt.Errorf("invalid token ID: %v", err)
	}

	// Get token info for logging
	var machineGUID string
	err = database.DB.Get(&machineGUID, "SELECT machine_guid FROM manual_tokens WHERE id = $1", tokenID)
	if err != nil {
		return fmt.Errorf("manual token not found: %v", err)
	}

	_, err = database.DB.Exec("DELETE FROM manual_tokens WHERE id = $1", tokenID)
	if err != nil {
		return fmt.Errorf("failed to delete manual token: %v", err)
	}

	log.Printf("Manual token for machine %s deleted", machineGUID)
	return nil
}

// Helper function to join strings
func joinStrings(strs []string, sep string) string {
	if len(strs) == 0 {
		return ""
	}
	if len(strs) == 1 {
		return strs[0]
	}
	
	result := strs[0]
	for i := 1; i < len(strs); i++ {
		result += sep + strs[i]
	}
	return result
}

// Request/Response types

type CreateDeployTokenRequest struct {
	Name      string     `json:"name"`
	MaxUses   *int       `json:"max_uses"`
	ExpiresAt *time.Time `json:"expires_at"`
	IsEnabled bool       `json:"is_enabled"`
	CreatedBy *string    `json:"created_by"`
}

type CreateDeployTokenResponse struct {
	ID        string     `json:"id"`
	Token     string     `json:"token"`
	Name      string     `json:"name"`
	MaxUses   *int       `json:"max_uses"`
	ExpiresAt *time.Time `json:"expires_at"`
	IsEnabled bool       `json:"is_enabled"`
	CreatedBy *string    `json:"created_by"`
	CreatedAt time.Time  `json:"created_at"`
}

type UpdateDeployTokenRequest struct {
	Name      *string    `json:"name"`
	MaxUses   *int       `json:"max_uses"`
	ExpiresAt *time.Time `json:"expires_at"`
	IsEnabled *bool      `json:"is_enabled"`
}

type CreateManualTokenRequest struct {
	MachineGUID string     `json:"machine_guid"`
	ExpiresAt   *time.Time `json:"expires_at"`
	CreatedBy   *string    `json:"created_by"`
}

type CreateManualTokenResponse struct {
	ID          string     `json:"id"`
	Token       string     `json:"token"`
	MachineGUID string     `json:"machine_guid"`
	ExpiresAt   *time.Time `json:"expires_at"`
	CreatedBy   *string    `json:"created_by"`
	CreatedAt   time.Time  `json:"created_at"`
}