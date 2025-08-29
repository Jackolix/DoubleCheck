package services

import (
	"encoding/base64"
	"fmt"
	"log"
	"strings"
	"time"

	"2fa-backend/database"
	"2fa-backend/models"

	"github.com/google/uuid"
	"github.com/pquerna/otp/totp"
	"github.com/skip2/go-qrcode"
)

type AuthService struct{}

func NewAuthService() *AuthService {
	return &AuthService{}
}

// CheckUserStatus checks if user exists and their 2FA status
func (as *AuthService) CheckUserStatus(username, domain, machineGUID string) (*UserStatusResponse, error) {
	var user models.User
	var err error
	
	// Use the same domain matching logic as UserService
	if domain == "" {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE username = $1 AND (domain IS NULL OR domain = '')
		`, strings.ToLower(username))
	} else {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE username = $1 AND domain = $2
		`, strings.ToLower(username), strings.ToLower(domain))
	}

	if err != nil {
		// User doesn't exist
		return &UserStatusResponse{
			Success:             true,
			UserExists:          false,
			TwoFAEnabled:        false,
			HasRegisteredMethod: false,
			RequireSetup:        true,
			IsLocked:            false,
		}, nil
	}

	// Check if user is locked
	isLocked := user.IsLocked()

	// Get user's 2FA methods
	var methods []models.TwoFAMethod
	err = database.DB.Select(&methods, `
		SELECT * FROM user_2fa_methods 
		WHERE user_id = $1 AND is_enabled = true
		ORDER BY is_primary DESC, created_at ASC
	`, user.ID)
	
	log.Printf("CheckUserStatus: Looking for 2FA methods for user_id=%s", user.ID.String())
	if err != nil {
		return nil, fmt.Errorf("failed to get user 2FA methods: %v", err)
	}

	// Convert to response format
	var availableMethods []MethodInfo
	for _, method := range methods {
		availableMethods = append(availableMethods, MethodInfo{
			ID:        method.ID.String(),
			Type:      method.MethodType,
			Name:      method.Name,
			IsPrimary: method.IsPrimary,
		})
	}

	hasRegisteredMethod := len(methods) > 0
	requireSetup := user.Require2FA && !hasRegisteredMethod
	
	log.Printf("CheckUserStatus: user=%s@%s, methods_count=%d, hasRegisteredMethod=%t, require2FA=%t, requireSetup=%t", 
		user.Username, user.Domain, len(methods), hasRegisteredMethod, user.Require2FA, requireSetup)

	return &UserStatusResponse{
		Success:             true,
		UserID:              user.ID.String(),
		UserExists:          true,
		TwoFAEnabled:        user.Require2FA,
		HasRegisteredMethod: hasRegisteredMethod,
		AvailableMethods:    availableMethods,
		RequireSetup:        requireSetup,
		IsLocked:            isLocked,
		LockedUntil:         user.LockedUntil,
	}, nil
}

// SetupTOTP initiates TOTP setup for a user
func (as *AuthService) SetupTOTP(username, domain, deviceName string) (*TOTPSetupResponse, error) {
	log.Printf("SetupTOTP called for username='%s', domain='%s', deviceName='%s'", username, domain, deviceName)
	
	// Get or create user
	user, err := as.getOrCreateUser(username, domain)
	if err != nil {
		log.Printf("Failed to get or create user: %v", err)
		return nil, err
	}
	
	domainStr := "nil"
	if user.Domain != nil {
		domainStr = *user.Domain
	}
	log.Printf("User retrieved/created: ID=%s, Username=%s, Domain=%s", user.ID, user.Username, domainStr)

	// Check if user already has TOTP method
	var existingMethod models.TwoFAMethod
	err = database.DB.Get(&existingMethod, `
		SELECT * FROM user_2fa_methods 
		WHERE user_id = $1 AND method_type = $2 AND is_enabled = true
	`, user.ID, models.MethodTypeTOTP)

	if err == nil {
		log.Printf("User already has TOTP method: %s", existingMethod.ID)
		return &TOTPSetupResponse{
			Success: false,
			Error:   "METHOD_ALREADY_EXISTS",
			Message: "User already has a TOTP method registered.",
		}, nil
	}
	
	log.Printf("No existing TOTP method found (error: %v), proceeding with setup", err)

	// Generate TOTP secret
	var accountName string
	if domain != "" {
		accountName = fmt.Sprintf("%s@%s", username, domain)
	} else {
		accountName = username
	}
	
	key, err := totp.Generate(totp.GenerateOpts{
		Issuer:      "Enterprise 2FA System",
		AccountName: accountName,
		SecretSize:  32,
	})
	if err != nil {
		return nil, fmt.Errorf("failed to generate TOTP secret: %v", err)
	}

	// Encrypt the secret (for now, we'll store it base64 encoded)
	// In production, use proper encryption
	encryptedSecret := key.Secret()

	// Generate setup token
	setupToken, err := database.GenerateSetupToken()
	if err != nil {
		return nil, fmt.Errorf("failed to generate setup token: %v", err)
	}

	// Store temporary setup data in memory or cache
	// For now, we'll create the method record but mark it as disabled
	methodID := uuid.New()
	_, err = database.DB.Exec(`
		INSERT INTO user_2fa_methods (
			id, user_id, method_type, name, secret_encrypted, 
			is_primary, is_enabled, created_at, updated_at
		) VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9)
	`, methodID, user.ID, models.MethodTypeTOTP, deviceName,
		encryptedSecret, true, false, time.Now(), time.Now())

	if err != nil {
		return nil, fmt.Errorf("failed to create TOTP method: %v", err)
	}

	// Generate QR code
	qrCode, err := qrcode.Encode(key.String(), qrcode.Medium, 256)
	if err != nil {
		return nil, fmt.Errorf("failed to generate QR code: %v", err)
	}

	// Encode QR code as base64
	qrCodeBase64 := fmt.Sprintf("data:image/png;base64,%s",
		base64.StdEncoding.EncodeToString(qrCode))

	// Generate backup codes
	backupCodes := as.generateBackupCodes()

	log.Printf("TOTP setup successful for user %s, method ID: %s", user.Username, methodID.String())
	qrPreview := qrCodeBase64
	if len(qrPreview) > 100 {
		qrPreview = qrPreview[:100]
	}
	log.Printf("QR code data length: %d, starts with: %s", len(qrCodeBase64), qrPreview)

	return &TOTPSetupResponse{
		Success:     true,
		SetupToken:  setupToken,
		Secret:      key.Secret(),
		QRCodeURI:   key.String(),
		QRCodeImage: qrCodeBase64,
		BackupCodes: backupCodes,
		ExpiresAt:   time.Now().Add(5 * time.Minute),
		MethodID:    methodID.String(),
	}, nil
}

// VerifyTOTPSetup completes TOTP setup verification
func (as *AuthService) VerifyTOTPSetup(setupToken, verificationCode, methodID string) (*VerificationResponse, error) {
	// For now, we'll skip setup token validation and directly verify the TOTP
	// In production, validate the setup token properly

	methodUUID, err := uuid.Parse(methodID)
	if err != nil {
		return &VerificationResponse{
			Success: false,
			Error:   "INVALID_METHOD_ID",
			Message: "Invalid method ID provided.",
		}, nil
	}

	// Get the TOTP method
	var method models.TwoFAMethod
	err = database.DB.Get(&method, `
		SELECT * FROM user_2fa_methods WHERE id = $1 AND method_type = $2
	`, methodUUID, models.MethodTypeTOTP)

	if err != nil {
		return &VerificationResponse{
			Success: false,
			Error:   "METHOD_NOT_FOUND",
			Message: "2FA method not found.",
		}, nil
	}

	// Validate TOTP code
	valid := totp.Validate(verificationCode, *method.SecretEncrypted)
	if !valid {
		return &VerificationResponse{
			Success: false,
			Error:   "INVALID_VERIFICATION_CODE",
			Message: "The verification code is incorrect. Please try again.",
		}, nil
	}

	// Enable the method
	now := time.Now()
	_, err = database.DB.Exec(`
		UPDATE user_2fa_methods 
		SET is_enabled = true, last_used = $1, updated_at = $2 
		WHERE id = $3
	`, now, now, methodUUID)

	if err != nil {
		return nil, fmt.Errorf("failed to enable TOTP method: %v", err)
	}

	return &VerificationResponse{
		Success: true,
		Message: "TOTP method successfully registered",
	}, nil
}

// ValidateOTP validates an OTP code for authentication
func (as *AuthService) ValidateOTP(req OTPValidationRequest) (*OTPValidationResponse, error) {
	// Get user using consistent domain matching logic
	var user models.User
	var err error
	
	if req.Domain == "" {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE username = $1 AND (domain IS NULL OR domain = '')
		`, strings.ToLower(req.Username))
	} else {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE username = $1 AND domain = $2
		`, strings.ToLower(req.Username), strings.ToLower(req.Domain))
	}

	if err != nil {
		return &OTPValidationResponse{
			Success: false,
			Error:   "USER_NOT_FOUND",
			Message: "User not found.",
		}, nil
	}

	// Check if user is locked
	if user.IsLocked() {
		lockoutRemaining := int(user.LockedUntil.Sub(time.Now()).Seconds())
		return &OTPValidationResponse{
			Success:                 false,
			Error:                   "ACCOUNT_LOCKED",
			Message:                 "Account temporarily locked due to too many failed attempts.",
			LockedUntil:             user.LockedUntil,
			LockoutRemainingSeconds: &lockoutRemaining,
		}, nil
	}

	// Get machine
	var machine models.Machine
	err = database.DB.Get(&machine, `
		SELECT * FROM machines WHERE machine_guid = $1
	`, req.MachineGUID)

	if err != nil {
		return nil, fmt.Errorf("machine not found: %v", err)
	}

	// Get user's TOTP method
	var method models.TwoFAMethod
	err = database.DB.Get(&method, `
		SELECT * FROM user_2fa_methods 
		WHERE user_id = $1 AND method_type = $2 AND is_enabled = true
		ORDER BY is_primary DESC LIMIT 1
	`, user.ID, models.MethodTypeTOTP)

	if err != nil {
		return &OTPValidationResponse{
			Success: false,
			Error:   "METHOD_NOT_REGISTERED",
			Message: "User has no registered 2FA methods.",
		}, nil
	}

	// Validate TOTP code
	valid := totp.Validate(req.OTPCode, *method.SecretEncrypted)

	// Log authentication attempt
	err = as.logAuthAttempt(user.ID, machine.ID, models.AttemptTypeOTP,
		method.MethodType, valid, req.IPAddress, req.UserAgent, req.SessionID, "")
	if err != nil {
		fmt.Printf("Failed to log auth attempt: %v\n", err)
	}

	if !valid {
		// Handle failed attempt
		return as.handleFailedOTPAttempt(user)
	}

	// Update method last used
	now := time.Now()
	_, err = database.DB.Exec(`
		UPDATE user_2fa_methods SET last_used = $1 WHERE id = $2
	`, now, method.ID)
	if err != nil {
		fmt.Printf("Failed to update method last_used: %v\n", err)
	}

	// Generate offline codes
	offlineCodes, err := as.generateOfflineCodes(user.ID, machine.ID)
	if err != nil {
		fmt.Printf("Failed to generate offline codes: %v\n", err)
		offlineCodes = []OfflineCode{} // Empty array if generation fails
	}

	return &OTPValidationResponse{
		Success:            true,
		Message:            "Authentication successful",
		UserID:             user.ID.String(),
		CacheOfflineCodes:  offlineCodes,
		CacheDurationHours: 72,
	}, nil
}

// Helper methods

func (as *AuthService) getOrCreateUser(username, domain string) (*models.User, error) {
	var user models.User
	var err error
	
	// Use the same domain matching logic as UserService
	if domain == "" {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE username = $1 AND (domain IS NULL OR domain = '')
		`, strings.ToLower(username))
	} else {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE username = $1 AND domain = $2
		`, strings.ToLower(username), strings.ToLower(domain))
	}

	if err == nil {
		return &user, nil
	}

	// User doesn't exist, create new one
	// Get default organization
	var orgID uuid.UUID
	err = database.DB.Get(&orgID, "SELECT id FROM organizations WHERE domain = 'default.local' LIMIT 1")
	if err != nil {
		return nil, fmt.Errorf("failed to get default organization: %v", err)
	}

	var domainPtr *string
	if domain != "" {
		lowercaseDomain := strings.ToLower(domain)
		domainPtr = &lowercaseDomain
	}
	
	user = models.User{
		ID:             uuid.New(),
		OrganizationID: &orgID,
		Username:       strings.ToLower(username),
		Domain:         domainPtr,
		DisplayName:    &username,
		IsEnabled:      true,
		Require2FA:     true,
		CreatedAt:      time.Now(),
		UpdatedAt:      time.Now(),
	}

	_, err = database.DB.NamedExec(`
		INSERT INTO users (
			id, organization_id, username, domain, display_name, is_enabled,
			require_2fa, created_at, updated_at
		) VALUES (
			:id, :organization_id, :username, :domain, :display_name, :is_enabled,
			:require_2fa, :created_at, :updated_at
		)
	`, user)

	if err != nil {
		return nil, fmt.Errorf("failed to create user: %v", err)
	}

	return &user, nil
}

func (as *AuthService) handleFailedOTPAttempt(user models.User) (*OTPValidationResponse, error) {
	// Use global security settings instead of per-user settings
	const maxFailedAttempts = 3
	const lockoutDurationMinutes = 30

	// Count recent failed attempts
	var failedCount int
	err := database.DB.Get(&failedCount, `
		SELECT COUNT(*) FROM auth_attempts 
		WHERE user_id = $1 AND success = false AND timestamp > $2
	`, user.ID, time.Now().Add(-time.Duration(lockoutDurationMinutes)*time.Minute))

	if err != nil {
		failedCount = 0
	}

	remainingAttempts := maxFailedAttempts - (failedCount + 1)

	if remainingAttempts <= 0 {
		// Lock the account
		lockUntil := time.Now().Add(time.Duration(lockoutDurationMinutes) * time.Minute)
		_, err := database.DB.Exec(`
			UPDATE users SET locked_until = $1 WHERE id = $2
		`, lockUntil, user.ID)

		if err != nil {
			return nil, fmt.Errorf("failed to lock user account: %v", err)
		}

		lockoutRemaining := int(lockUntil.Sub(time.Now()).Seconds())
		return &OTPValidationResponse{
			Success:                 false,
			Error:                   "ACCOUNT_LOCKED",
			Message:                 "Account temporarily locked due to too many failed attempts.",
			LockedUntil:             &lockUntil,
			LockoutRemainingSeconds: &lockoutRemaining,
		}, nil
	}

	return &OTPValidationResponse{
		Success:           false,
		Error:             "INVALID_OTP",
		Message:           "The OTP code is incorrect.",
		RemainingAttempts: &remainingAttempts,
		LockoutInSeconds:  0,
	}, nil
}

func (as *AuthService) logAuthAttempt(userID, machineID uuid.UUID, attemptType, methodUsed string,
	success bool, ipAddress, userAgent, sessionID *string, failureReason string) error {

	// Get username for logging
	var user models.User
	err := database.DB.Get(&user, "SELECT username, domain FROM users WHERE id = $1", userID)
	if err != nil {
		return fmt.Errorf("failed to get user for auth attempt logging: %v", err)
	}

	var failureReasonPtr *string
	if !success && failureReason != "" {
		failureReasonPtr = &failureReason
	}

	attempt := models.AuthAttempt{
		ID:            uuid.New(),
		UserID:        &userID,
		MachineID:     &machineID,
		Username:      user.Username,
		Domain:        user.Domain,
		AttemptType:   attemptType,
		MethodUsed:    &methodUsed,
		Success:       success,
		FailureReason: failureReasonPtr,
		IPAddress:     ipAddress,
		UserAgent:     userAgent,
		SessionID:     sessionID,
		Timestamp:     time.Now(),
	}

	_, err = database.DB.NamedExec(`
		INSERT INTO auth_attempts (
			id, user_id, machine_id, username, domain, attempt_type, method_used, success,
			failure_reason, ip_address, user_agent, session_id, timestamp
		) VALUES (
			:id, :user_id, :machine_id, :username, :domain, :attempt_type, :method_used, :success,
			:failure_reason, :ip_address, :user_agent, :session_id, :timestamp
		)
	`, attempt)

	return err
}

func (as *AuthService) generateBackupCodes() []string {
	codes := make([]string, 10)
	for i := range codes {
		// Generate 8-digit backup codes
		token, _ := database.GenerateSecureToken(4) // 8 character hex
		codes[i] = strings.ToUpper(token[:8])
	}
	return codes
}

func (as *AuthService) generateOfflineCodes(userID, machineID uuid.UUID) ([]OfflineCode, error) {
	// Clear existing codes for this user/machine
	_, err := database.DB.Exec(`
		DELETE FROM offline_otp_cache WHERE user_id = $1 AND machine_id = $2
	`, userID, machineID)
	if err != nil {
		return nil, err
	}

	// Generate new codes (next 24 hours of valid TOTP codes)
	codes := make([]OfflineCode, 0, 48) // 30-second intervals for 24 hours

	for i := 0; i < 48; i++ {
		// Generate hash for a future TOTP code
		futureTime := time.Now().Add(time.Duration(i*30) * time.Second)
		codeHash := fmt.Sprintf("offline_%d_%s_%s",
			futureTime.Unix(), userID.String(), machineID.String())

		finalHash := database.HashPassword(codeHash)
		validUntil := futureTime.Add(72 * time.Hour) // Valid for 72 hours

		// Store in database
		_, err := database.DB.Exec(`
			INSERT INTO offline_otp_cache (id, user_id, machine_id, otp_hash, valid_until, created_at)
			VALUES ($1, $2, $3, $4, $5, $6)
		`, uuid.New(), userID, machineID, finalHash, validUntil, time.Now())

		if err != nil {
			return nil, err
		}

		codes = append(codes, OfflineCode{
			CodeHash:   finalHash,
			ValidUntil: validUntil,
		})
	}

	return codes, nil
}

// Request/Response types

type UserStatusResponse struct {
	Success             bool         `json:"success"`
	UserID              string       `json:"user_id,omitempty"`
	UserExists          bool         `json:"user_exists"`
	TwoFAEnabled        bool         `json:"twofa_enabled"`
	HasRegisteredMethod bool         `json:"has_registered_method"`
	AvailableMethods    []MethodInfo `json:"available_methods,omitempty"`
	RequireSetup        bool         `json:"require_setup"`
	IsLocked            bool         `json:"is_locked"`
	LockedUntil         *time.Time   `json:"locked_until,omitempty"`
}

type MethodInfo struct {
	ID        string `json:"id"`
	Type      string `json:"type"`
	Name      string `json:"name"`
	IsPrimary bool   `json:"is_primary"`
}

type TOTPSetupResponse struct {
	Success     bool      `json:"success"`
	Error       string    `json:"error,omitempty"`
	Message     string    `json:"message,omitempty"`
	SetupToken  string    `json:"setup_token,omitempty"`
	Secret      string    `json:"secret,omitempty"`
	QRCodeURI   string    `json:"qr_code_uri,omitempty"`
	QRCodeImage string    `json:"qr_code_image,omitempty"`
	BackupCodes []string  `json:"backup_codes,omitempty"`
	ExpiresAt   time.Time `json:"expires_at,omitempty"`
	MethodID    string    `json:"method_id,omitempty"`
}

type VerificationResponse struct {
	Success bool   `json:"success"`
	Error   string `json:"error,omitempty"`
	Message string `json:"message"`
}

type OTPValidationRequest struct {
	Username    string  `json:"username"`
	Domain      string  `json:"domain"`
	OTPCode     string  `json:"otp_code"`
	MethodType  string  `json:"method_type"`
	MachineGUID string  `json:"machine_guid"`
	SessionID   *string `json:"session_id"`
	IPAddress   *string `json:"ip_address"`
	UserAgent   *string `json:"user_agent"`
}

type OTPValidationResponse struct {
	Success                 bool          `json:"success"`
	Error                   string        `json:"error,omitempty"`
	Message                 string        `json:"message,omitempty"`
	UserID                  string        `json:"user_id,omitempty"`
	CacheOfflineCodes       []OfflineCode `json:"cache_offline_codes,omitempty"`
	CacheDurationHours      int           `json:"cache_duration_hours,omitempty"`
	RemainingAttempts       *int          `json:"remaining_attempts,omitempty"`
	LockoutInSeconds        int           `json:"lockout_in_seconds"`
	LockedUntil             *time.Time    `json:"locked_until,omitempty"`
	LockoutRemainingSeconds *int          `json:"lockout_remaining_seconds,omitempty"`
}

type OfflineCode struct {
	CodeHash   string    `json:"code_hash"`
	ValidUntil time.Time `json:"valid_until"`
}
