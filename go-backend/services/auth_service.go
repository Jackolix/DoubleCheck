package services

import (
	"database/sql"
	"encoding/base64"
	"fmt"
	"log"
	"strings"
	"time"

	"2fa-backend/database"
	"2fa-backend/models"

	"github.com/google/uuid"
	"github.com/pquerna/otp/totp"
	"github.com/pquerna/otp/hotp"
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
	
	log.Printf("CheckUserStatus: Input parameters - username='%s', domain='%s', machineGUID='%s'", username, domain, machineGUID)

	// Use the same domain matching logic as UserService
	// Use case-insensitive matching for usernames (Windows usernames are case-insensitive)
	if domain == "" {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE LOWER(username) = LOWER($1) AND (domain IS NULL OR domain = '')
		`, username)
	} else {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE LOWER(username) = LOWER($1) AND LOWER(domain) = LOWER($2)
		`, username, domain)
	}

	if err != nil {
		// User doesn't exist
		log.Printf("CheckUserStatus: User NOT FOUND - username='%s', domain='%s', error=%v", username, domain, err)
		response := &UserStatusResponse{
			Success:             true,
			UserExists:          false,
			TwoFAEnabled:        false,
			HasRegisteredMethod: false,
			RequireSetup:        true,
			IsLocked:            false,
			EnforcementMode:     "all_users", // All users must be registered
		}
		log.Printf("CheckUserStatus: Returning response for non-existent user: enforcement_mode=%s, %+v",
			response.EnforcementMode, response)
		return response, nil
	}

	// User found in database
	log.Printf("CheckUserStatus: User FOUND - id=%s, username='%s', domain='%s', require_2fa=%t",
		user.ID.String(), user.Username, user.Domain, user.Require2FA)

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
		allowOfflineCache := true
		if method.AllowOfflineCache != nil {
			allowOfflineCache = *method.AllowOfflineCache
		}

		allowLocalSecret := false
		if method.AllowLocalSecretStorage != nil {
			allowLocalSecret = *method.AllowLocalSecretStorage
		}

		availableMethods = append(availableMethods, MethodInfo{
			ID:                      method.ID.String(),
			Type:                    method.MethodType,
			Name:                    method.Name,
			IsPrimary:               method.IsPrimary,
			AllowOfflineCache:       allowOfflineCache,
			AllowLocalSecretStorage: allowLocalSecret,
		})
	}

	hasRegisteredMethod := len(methods) > 0
	requireSetup := user.Require2FA && !hasRegisteredMethod
	
	// Get organization policies
	var org models.Organization
	var policies *models.OrganizationPolicies
	if user.OrganizationID != nil {
		err = database.DB.Get(&org, `SELECT * FROM organizations WHERE id = $1`, *user.OrganizationID)
		if err == nil {
			policies, _ = org.GetPolicies()
		}
	}
	if policies == nil {
		policies = &models.OrganizationPolicies{
			AllowedMethods: []string{models.MethodTypeTOTP, models.MethodTypeYubiKeyTOTP, models.MethodTypeYubiKeyHOTP, models.MethodTypeYubiKeyOTP},
		}
	}
	
	// Determine smart login flow logic
	showOTPField := true
	seamlessAuth := false
	primaryMethodType := ""
	touchPolicy := "NEVER" // Default touch policy

	if hasRegisteredMethod {
		// Get primary method (first in the sorted list)
		primaryMethod := methods[0]
		primaryMethodType = primaryMethod.MethodType

		// Get touch policy from primary method if it's a YubiKey OATH method
		if primaryMethod.TouchPolicy != nil && *primaryMethod.TouchPolicy != "" {
			touchPolicy = *primaryMethod.TouchPolicy
		}

		// Apply smart login flow logic based on primary method type
		switch primaryMethodType {
		case models.MethodTypeYubiKeyOTP:
			// YubiKey OTP: Show OTP field, user presses button to auto-type
			showOTPField = true
			seamlessAuth = false

		case models.MethodTypeYubiKeyTOTP, models.MethodTypeYubiKeyHOTP, models.MethodTypeYubikey:
			// YubiKey OATH methods: Always use seamless authentication (auto-validate in background)
			showOTPField = false
			seamlessAuth = true

		case models.MethodTypeTOTP:
			// Smartphone TOTP: Show OTP field only
			showOTPField = true
			seamlessAuth = false

		default:
			// Default behavior
			showOTPField = true
			seamlessAuth = false
		}
	}

	log.Printf("CheckUserStatus: user=%s@%s, methods_count=%d, primaryMethod=%s, showOTP=%t, seamless=%t, touchPolicy=%s",
		user.Username, user.Domain, len(methods), primaryMethodType, showOTPField, seamlessAuth, touchPolicy)

	// Get offline settings from system config
	offlineEnabled := database.GetSystemSettingBool("offline_cache_hours", true) // Offline cache is enabled if duration is set
	localSecretAllowed := database.GetSystemSettingBool("allow_client_totp_storage", false)

	response := &UserStatusResponse{
		Success:             true,
		UserID:              user.ID.String(),
		UserExists:          true,
		TwoFAEnabled:        user.Require2FA, // User requires 2FA (even if not set up yet)
		HasRegisteredMethod: hasRegisteredMethod,
		AvailableMethods:    availableMethods,
		RequireSetup:        requireSetup,
		IsLocked:            isLocked,
		LockedUntil:         user.LockedUntil,
		EnforcementMode:     "all_users", // TODO: Get from global config
		ShowOTPField:        showOTPField,
		SeamlessAuth:        seamlessAuth,
		PrimaryMethodType:   primaryMethodType,
		TouchPolicy:         touchPolicy,
		OfflineEnabled:      offlineEnabled,
		LocalSecretAllowed:  localSecretAllowed,
	}

	log.Printf("CheckUserStatus: FINAL RESPONSE - user_exists=%t, twofa_enabled=%t, has_methods=%t, require_setup=%t, show_otp=%t, enforcement=%s",
		response.UserExists, response.TwoFAEnabled, response.HasRegisteredMethod, response.RequireSetup, response.ShowOTPField, response.EnforcementMode)

	return response, nil
}

// SetupTOTP initiates TOTP setup for a user
func (as *AuthService) SetupTOTP(username, domain, deviceName string, touchPolicy *string) (*TOTPSetupResponse, error) {
	return as.setupTOTP(username, domain, deviceName, models.MethodTypeTOTP, touchPolicy)
}

// SetupYubiKeyOATH initiates YubiKey OATH-TOTP setup for a user (legacy method)
func (as *AuthService) SetupYubiKeyOATH(username, domain, deviceName string, touchPolicy *string) (*TOTPSetupResponse, error) {
	return as.setupTOTP(username, domain, deviceName, models.MethodTypeYubiKeyOATH, touchPolicy)
}

// SetupYubiKeyTOTP initiates YubiKey TOTP (time-based) setup for a user
func (as *AuthService) SetupYubiKeyTOTP(username, domain, deviceName string, touchPolicy *string) (*TOTPSetupResponse, error) {
	return as.setupTOTP(username, domain, deviceName, models.MethodTypeYubiKeyTOTP, touchPolicy)
}

// SetupYubiKeyHOTP initiates YubiKey HOTP (counter-based) setup for a user
func (as *AuthService) SetupYubiKeyHOTP(username, domain, deviceName string, touchPolicy *string) (*TOTPSetupResponse, error) {
	return as.setupTOTP(username, domain, deviceName, models.MethodTypeYubiKeyHOTP, touchPolicy)
}

// SetupYubiKeyOTP initiates YubiKey OTP (button press) setup for a user
func (as *AuthService) SetupYubiKeyOTP(username, domain, deviceName string, slot int, methodType string) (*YubiKeyOTPSetupResponse, error) {
	log.Printf("SetupYubiKeyOTP called for username='%s', domain='%s', deviceName='%s', slot=%d, methodType='%s'", username, domain, deviceName, slot, methodType)
	
	// Get or create user
	user, err := as.getOrCreateUser(username, domain)
	if err != nil {
		log.Printf("Failed to get or create user: %v", err)
		return nil, err
	}
	
	// Check if user already has YubiKey OTP method
	var existingMethod models.TwoFAMethod
	err = database.DB.Get(&existingMethod, `
		SELECT * FROM user_2fa_methods 
		WHERE user_id = $1 AND method_type = $2 AND is_enabled = true
	`, user.ID, models.MethodTypeYubiKeyOTP)

	if err == nil {
		log.Printf("User already has YubiKey OTP method: %s", existingMethod.ID)
		return &YubiKeyOTPSetupResponse{
			Success: false,
			Error:   "METHOD_ALREADY_EXISTS",
			Message: "User already has a YubiKey OTP method registered.",
		}, nil
	}
	
	// Generate YubiKey OTP credentials
	validator := NewYubiKeyOTPValidator()
	credentials, err := validator.GenerateYubiKeyOTPCredentials()
	if err != nil {
		return nil, fmt.Errorf("failed to generate YubiKey OTP credentials: %v", err)
	}
	
	// Generate setup token
	setupToken, err := database.GenerateSetupToken()
	if err != nil {
		return nil, fmt.Errorf("failed to generate setup token: %v", err)
	}

	// Store method in database (disabled until verified)
	methodID := uuid.New()
	_, err = database.DB.Exec(`
		INSERT INTO user_2fa_methods (
			id, user_id, method_type, name, yubikey_aes_key, yubikey_private_id,
			yubikey_usage_counter, yubikey_session_counter, yubikey_slot, yubikey_method_type,
			is_primary, is_enabled, created_at, updated_at
		) VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9, $10, $11, $12, $13, $14)
	`, methodID, user.ID, models.MethodTypeYubiKeyOTP, deviceName,
		credentials.AESKey, credentials.PrivateID, 0, 0, slot, methodType, true, false, time.Now(), time.Now())

	if err != nil {
		return nil, fmt.Errorf("failed to store YubiKey OTP method: %v", err)
	}

	log.Printf("YubiKey OTP setup successful for user %s, method ID: %s", user.Username, methodID)

	return &YubiKeyOTPSetupResponse{
		Success:    true,
		Message:    "YubiKey OTP setup initiated. Please program your YubiKey.",
		SetupToken: setupToken,
		MethodID:   methodID.String(),
		AESKey:     credentials.AESKey,
		PrivateID:  credentials.PrivateID,
		Slot:       slot,
		MethodType: methodType,
	}, nil
}

// setupTOTP is the shared implementation for TOTP and YubiKey OATH setup
func (as *AuthService) setupTOTP(username, domain, deviceName, methodType string, touchPolicy *string) (*TOTPSetupResponse, error) {
	log.Printf("Setup%s called for username='%s', domain='%s', deviceName='%s', touchPolicy='%v'", methodType, username, domain, deviceName, touchPolicy)
	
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

	// Check if user already has this method type
	var existingMethod models.TwoFAMethod
	err = database.DB.Get(&existingMethod, `
		SELECT * FROM user_2fa_methods 
		WHERE user_id = $1 AND method_type = $2 AND is_enabled = true
	`, user.ID, methodType)

	if err == nil {
		log.Printf("User already has %s method: %s", methodType, existingMethod.ID)
		return &TOTPSetupResponse{
			Success: false,
			Error:   "METHOD_ALREADY_EXISTS",
			Message: fmt.Sprintf("User already has a %s method registered.", methodType),
		}, nil
	}
	
	log.Printf("No existing %s method found (error: %v), proceeding with setup", methodType, err)

	// Generate TOTP secret
	var accountName string
	if domain != "" {
		accountName = fmt.Sprintf("%s@%s", username, domain)
	} else {
		accountName = username
	}
	
	var issuer string
	if methodType == models.MethodTypeYubiKeyOATH {
		issuer = "Enterprise 2FA System (YubiKey)"
	} else {
		issuer = "Enterprise 2FA System"
	}
	
	// Use 20-byte secrets for YubiKey methods to match hardware limitations
	secretSize := uint(32)
	if methodType == models.MethodTypeYubiKeyOATH || methodType == models.MethodTypeYubiKeyTOTP || methodType == models.MethodTypeYubiKeyHOTP {
		secretSize = uint(20)
	}
	
	key, err := totp.Generate(totp.GenerateOpts{
		Issuer:      issuer,
		AccountName: accountName,
		SecretSize:  secretSize,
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
	
	// Initialize HOTP counter for YubiKey OATH methods
	var hotpCounter *int64
	if methodType == models.MethodTypeYubiKeyOATH {
		initialCounter := int64(0)
		hotpCounter = &initialCounter
	}
	
	// Determine default touch policy if not provided
	var finalTouchPolicy *string
	if touchPolicy != nil && *touchPolicy != "" {
		// Validate touch policy value
		if *touchPolicy != models.TouchPolicyNever && *touchPolicy != models.TouchPolicyAlways {
			return nil, fmt.Errorf("invalid touch policy: must be NEVER or ALWAYS")
		}
		finalTouchPolicy = touchPolicy
	} else {
		// Default touch policies: NEVER (seamless) for best UX
		defaultPolicy := models.TouchPolicyNever
		finalTouchPolicy = &defaultPolicy
	}

	_, err = database.DB.Exec(`
		INSERT INTO user_2fa_methods (
			id, user_id, method_type, name, secret_encrypted,
			is_primary, is_enabled, hotp_counter, touch_policy, created_at, updated_at
		) VALUES ($1, $2, $3, $4, $5, $6, $7, $8, $9, $10, $11)
	`, methodID, user.ID, methodType, deviceName,
		encryptedSecret, true, false, hotpCounter, finalTouchPolicy, time.Now(), time.Now())

	if err != nil {
		return nil, fmt.Errorf("failed to create TOTP method: %v", err)
	}

	var qrCodeBase64 string
	// Generate QR code only for smartphone TOTP, not for YubiKey OATH
	if methodType == models.MethodTypeTOTP {
		qrCode, err := qrcode.Encode(key.String(), qrcode.Medium, 256)
		if err != nil {
			return nil, fmt.Errorf("failed to generate QR code: %v", err)
		}
		// Encode QR code as base64
		qrCodeBase64 = fmt.Sprintf("data:image/png;base64,%s",
			base64.StdEncoding.EncodeToString(qrCode))
	}

	// Generate backup codes
	backupCodes := as.generateBackupCodes()

	log.Printf("%s setup successful for user %s, method ID: %s", methodType, user.Username, methodID.String())
	if methodType == models.MethodTypeTOTP {
		qrPreview := qrCodeBase64
		if len(qrPreview) > 100 {
			qrPreview = qrPreview[:100]
		}
		log.Printf("QR code data length: %d, starts with: %s", len(qrCodeBase64), qrPreview)
	}

	return &TOTPSetupResponse{
		Success:     true,
		SetupToken:  setupToken,
		Secret:      key.Secret(),
		QRCodeURI:   key.String(),
		QRCodeImage: qrCodeBase64,
		BackupCodes: backupCodes,
		ExpiresAt:   time.Now().Add(5 * time.Minute),
		MethodID:    methodID.String(),
		TouchPolicy: finalTouchPolicy,
	}, nil
}

// VerifyTOTPSetup completes TOTP setup verification (supports both TOTP and YubiKey OATH)
func (as *AuthService) VerifyTOTPSetup(setupToken, verificationCode, methodID string) (*VerificationResponse, error) {
	log.Printf("VerifyTOTPSetup: Starting verification for method ID %s", methodID)
	
	// For now, we'll skip setup token validation and directly verify the TOTP
	// In production, validate the setup token properly

	methodUUID, err := uuid.Parse(methodID)
	if err != nil {
		log.Printf("VerifyTOTPSetup: Invalid method ID format: %s", methodID)
		return &VerificationResponse{
			Success: false,
			Error:   "INVALID_METHOD_ID",
			Message: "Invalid method ID provided.",
		}, nil
	}

	// Get the method (TOTP, YubiKey HOTP, or YubiKey TOTP)
	var method models.TwoFAMethod
	err = database.DB.Get(&method, `
		SELECT * FROM user_2fa_methods WHERE id = $1 AND method_type IN ($2, $3, $4, $5) AND is_enabled = false
	`, methodUUID, models.MethodTypeTOTP, models.MethodTypeYubiKeyOATH, models.MethodTypeYubiKeyTOTP, models.MethodTypeYubiKeyHOTP)

	if err != nil {
		log.Printf("VerifyTOTPSetup: Method %s not found or database error: %v", methodID, err)
		return &VerificationResponse{
			Success: false,
			Error:   "METHOD_NOT_FOUND",
			Message: "2FA method not found.",
		}, nil
	}
	
	log.Printf("VerifyTOTPSetup: Found method type '%s' for verification", method.MethodType)

	// Validate verification code (TOTP for smartphone apps, HOTP for YubiKey OATH)
	log.Printf("VerifyTOTPSetup: Validating verification code for method %s (type: %s)", methodID, method.MethodType)
	
	var valid bool
	var validCounter *int64
	
	// Check if this is a counter-based method (HOTP)
	if method.MethodType == models.MethodTypeYubiKeyOATH || method.MethodType == models.MethodTypeYubiKeyHOTP {
		// YubiKey HOTP uses counter-based validation - try counters 0-9 for initial setup
		log.Printf("VerifyTOTPSetup: Using HOTP validation for %s method", method.MethodType)
		for counter := uint64(0); counter <= 9; counter++ {
			valid = hotp.Validate(verificationCode, counter, *method.SecretEncrypted)
			if valid {
				counterValue := int64(counter)
				validCounter = &counterValue
				log.Printf("VerifyTOTPSetup: HOTP code valid at counter %d", counter)
				break
			}
		}
	} else {
		// TOTP validation for smartphone apps and YubiKey TOTP
		log.Printf("VerifyTOTPSetup: Using TOTP validation for %s method", method.MethodType)
		valid = totp.Validate(verificationCode, *method.SecretEncrypted)
	}
	
	if !valid {
		log.Printf("VerifyTOTPSetup: Invalid verification code for method %s", methodID)
		return &VerificationResponse{
			Success: false,
			Error:   "INVALID_VERIFICATION_CODE",
			Message: "The verification code is incorrect. Please try again.",
		}, nil
	}
	
	log.Printf("VerifyTOTPSetup: Verification code valid for method %s", methodID)

	// Enable the method and update HOTP counter if applicable
	now := time.Now()
	if (method.MethodType == models.MethodTypeYubiKeyOATH || method.MethodType == models.MethodTypeYubiKeyHOTP) && validCounter != nil {
		// Update HOTP counter to prevent replay attacks
		nextCounter := *validCounter + 1
		_, err = database.DB.Exec(`
			UPDATE user_2fa_methods 
			SET is_enabled = true, last_used = $1, updated_at = $2, hotp_counter = $3
			WHERE id = $4
		`, now, now, nextCounter, methodUUID)
	} else {
		// TOTP methods (smartphone and YubiKey TOTP) - no counter needed
		_, err = database.DB.Exec(`
			UPDATE user_2fa_methods 
			SET is_enabled = true, last_used = $1, updated_at = $2 
			WHERE id = $3
		`, now, now, methodUUID)
	}

	if err != nil {
		log.Printf("VerifyTOTPSetup: Failed to enable method %s: %v", methodID, err)
		return nil, fmt.Errorf("failed to enable method: %v", err)
	}

	log.Printf("VerifyTOTPSetup: Successfully verified and enabled method %s (%s)", methodID, method.MethodType)
	return &VerificationResponse{
		Success: true,
		Message: fmt.Sprintf("%s method successfully registered", method.MethodType),
	}, nil
}

// ValidateOTP validates an OTP code for authentication
func (as *AuthService) ValidateOTP(req OTPValidationRequest) (*OTPValidationResponse, error) {
	// Get user using case-insensitive matching (Windows usernames are case-insensitive)
	var user models.User
	var err error

	if req.Domain == "" {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE LOWER(username) = LOWER($1) AND (domain IS NULL OR domain = '')
		`, req.Username)
	} else {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE LOWER(username) = LOWER($1) AND LOWER(domain) = LOWER($2)
		`, req.Username, req.Domain)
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

	// Get user's 2FA method - try the requested method type first, then any compatible method
	var method models.TwoFAMethod
	var methodTypeToUse string
	
	// Map client method type to server method type
	switch req.MethodType {
	case models.MethodTypeYubiKeyOATH:
		methodTypeToUse = models.MethodTypeYubiKeyOATH
	case models.MethodTypeYubiKeyTOTP:
		methodTypeToUse = models.MethodTypeYubiKeyTOTP
	case models.MethodTypeYubiKeyHOTP:
		methodTypeToUse = models.MethodTypeYubiKeyHOTP
	case models.MethodTypeYubiKeyOTP:
		methodTypeToUse = models.MethodTypeYubiKeyOTP
	default:
		methodTypeToUse = models.MethodTypeTOTP
	}
	
	err = database.DB.Get(&method, `
		SELECT * FROM user_2fa_methods 
		WHERE user_id = $1 AND method_type = $2 AND is_enabled = true
		ORDER BY is_primary DESC LIMIT 1
	`, user.ID, methodTypeToUse)
	
	// If specific method not found, try finding any compatible method
	if err != nil {
		err = database.DB.Get(&method, `
			SELECT * FROM user_2fa_methods 
			WHERE user_id = $1 AND method_type IN ($2, $3, $4, $5, $6) AND is_enabled = true
			ORDER BY is_primary DESC LIMIT 1
		`, user.ID, models.MethodTypeTOTP, models.MethodTypeYubiKeyOATH, models.MethodTypeYubiKeyTOTP, models.MethodTypeYubiKeyHOTP, models.MethodTypeYubiKeyOTP)
	}

	if err != nil {
		return &OTPValidationResponse{
			Success: false,
			Error:   "METHOD_NOT_REGISTERED",
			Message: "User has no registered 2FA methods.",
		}, nil
	}

	// Validate OTP code (TOTP/HOTP/YubiKey OTP)
	var valid bool
	var validCounter *int64
	var newUsageCounter *int64
	var newSessionCounter *int64
	
	// Check method type for validation approach
	if method.MethodType == models.MethodTypeYubiKeyOTP {
		// YubiKey OTP validation with AES decryption
		log.Printf("ValidateOTP: Using YubiKey OTP validation for method %s", method.MethodType)
		
		validator := NewYubiKeyOTPValidator()
		var currentUsage, currentSession int64 = 0, 0
		if method.YubikeyUsageCounter != nil {
			currentUsage = *method.YubikeyUsageCounter
		}
		if method.YubikeySessionCounter != nil {
			currentSession = *method.YubikeySessionCounter
		}
		
		result, err := validator.ValidateOTP(req.OTPCode, *method.YubikeyAESKey, *method.YubikeyPrivateID, currentUsage, currentSession)
		if err != nil {
			log.Printf("ValidateOTP: YubiKey OTP validation error: %v", err)
			valid = false
		} else {
			valid = result.Valid
			if valid {
				newUsageCounter = &result.NewUsageCounter
				newSessionCounter = &result.NewSessionCounter
				log.Printf("ValidateOTP: YubiKey OTP valid, new counters: usage=%d, session=%d", result.NewUsageCounter, result.NewSessionCounter)
			} else {
				log.Printf("ValidateOTP: YubiKey OTP validation failed: %s", result.Error)
			}
		}
	} else if method.MethodType == models.MethodTypeYubiKeyOATH || method.MethodType == models.MethodTypeYubiKeyHOTP {
		// YubiKey HOTP uses counter-based validation - check against current counter + look-ahead window
		var currentCounter uint64 = 0
		if method.HOTPCounter != nil {
			currentCounter = uint64(*method.HOTPCounter)
		}
		
		log.Printf("ValidateOTP: Using HOTP validation for %s method, current counter: %d", method.MethodType, currentCounter)
		// Check current counter + look-ahead window of 10 to handle lost sync
		for counter := currentCounter; counter <= currentCounter+10; counter++ {
			valid = hotp.Validate(req.OTPCode, counter, *method.SecretEncrypted)
			if valid {
				counterValue := int64(counter)
				validCounter = &counterValue
				log.Printf("ValidateOTP: HOTP code valid at counter %d", counter)
				break
			}
		}
	} else {
		// TOTP validation for smartphone methods and YubiKey TOTP
		log.Printf("ValidateOTP: Using TOTP validation for %s method", method.MethodType)
		valid = totp.Validate(req.OTPCode, *method.SecretEncrypted)
	}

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

	// Update method last used and counters if applicable
	now := time.Now()
	if method.MethodType == models.MethodTypeYubiKeyOTP && newUsageCounter != nil && newSessionCounter != nil {
		// Update YubiKey OTP counters to prevent replay attacks
		_, err = database.DB.Exec(`
			UPDATE user_2fa_methods 
			SET last_used = $1, yubikey_usage_counter = $2, yubikey_session_counter = $3 
			WHERE id = $4
		`, now, *newUsageCounter, *newSessionCounter, method.ID)
		if err != nil {
			log.Printf("Failed to update YubiKey OTP counters: %v\n", err)
		} else {
			log.Printf("Updated YubiKey OTP counters to usage=%d, session=%d for method %s", *newUsageCounter, *newSessionCounter, method.ID)
		}
	} else if (method.MethodType == models.MethodTypeYubiKeyOATH || method.MethodType == models.MethodTypeYubiKeyHOTP) && validCounter != nil {
		// Update HOTP counter to prevent replay attacks and track usage
		nextCounter := *validCounter + 1
		_, err = database.DB.Exec(`
			UPDATE user_2fa_methods SET last_used = $1, hotp_counter = $2 WHERE id = $3
		`, now, nextCounter, method.ID)
		if err != nil {
			log.Printf("Failed to update method last_used and HOTP counter: %v\n", err)
		} else {
			log.Printf("Updated HOTP counter to %d for method %s", nextCounter, method.ID)
		}
	} else {
		// TOTP methods (smartphone and YubiKey TOTP) - no counter needed
		_, err = database.DB.Exec(`
			UPDATE user_2fa_methods SET last_used = $1 WHERE id = $2
		`, now, method.ID)
		if err != nil {
			log.Printf("Failed to update method last_used: %v\n", err)
		}
	}

	// OTP validation successful - generate offline cache asynchronously (non-blocking)
	// Client will fetch codes via separate /fetch-offline-cache endpoint
	go func(userID, machineID uuid.UUID) {
		log.Printf("Background: Starting offline cache generation for user %s, machine %s", userID.String(), machineID.String())
		_, err := as.generateOfflineCodes(userID, machineID)
		if err != nil {
			log.Printf("Background: Failed to generate offline codes: %v", err)
		} else {
			log.Printf("Background: Offline cache generation completed successfully")
		}
	}(user.ID, machine.ID)

	// Check if client-side TOTP storage is enabled
	allowClientStorage := database.GetSystemSettingBool("allow_client_totp_storage", false)

	return &OTPValidationResponse{
		Success:                true,
		Message:                "Authentication successful",
		UserID:                 user.ID.String(),
		AllowClientTOTPStorage: allowClientStorage,
		TOTPSecret:             func() *string { if allowClientStorage { return method.SecretEncrypted }; return nil }(),
	}, nil
}

// Helper methods

func (as *AuthService) getOrCreateUser(username, domain string) (*models.User, error) {
	var user models.User
	var err error

	// Use case-insensitive matching for usernames (Windows usernames are case-insensitive)
	if domain == "" {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE LOWER(username) = LOWER($1) AND (domain IS NULL OR domain = '')
		`, username)
	} else {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE LOWER(username) = LOWER($1) AND LOWER(domain) = LOWER($2)
		`, username, domain)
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
	log.Printf("Generating offline codes for user_id=%s, machine_id=%s", userID.String(), machineID.String())

	// OPTIMIZATION 1: Check if valid cache already exists before generating
	var existingCacheCount int
	err := database.DB.Get(&existingCacheCount, `
		SELECT COUNT(*) FROM offline_otp_cache
		WHERE user_id = $1 AND machine_id = $2 AND valid_until > NOW()
	`, userID, machineID)

	if err == nil && existingCacheCount > 0 {
		log.Printf("Valid offline cache already exists (%d codes), skipping regeneration", existingCacheCount)
		// Return empty array to avoid sending codes again - client already has them
		return []OfflineCode{}, nil
	}

	log.Printf("No valid cache found, generating new offline codes...")

	// Get user's TOTP method
	var method models.TwoFAMethod
	err = database.DB.Get(&method, `
		SELECT * FROM user_2fa_methods
		WHERE user_id = $1 AND method_type IN ($2, $3, $4) AND is_enabled = true
		ORDER BY is_primary DESC LIMIT 1
	`, userID, models.MethodTypeTOTP, models.MethodTypeYubiKeyTOTP, models.MethodTypeYubiKeyOATH)

	if err != nil {
		log.Printf("No TOTP method found for offline code generation: %v", err)
		// Return empty array if user doesn't have TOTP method (might use YubiKey OTP which doesn't support offline)
		return []OfflineCode{}, nil
	}

	// Clear existing codes for this user/machine (if any expired ones remain)
	_, err = database.DB.Exec(`
		DELETE FROM offline_otp_cache WHERE user_id = $1 AND machine_id = $2
	`, userID, machineID)
	if err != nil {
		return nil, fmt.Errorf("failed to clear existing offline codes: %v", err)
	}

	// OPTIMIZATION 2: Use system setting for cache duration (configurable by admin)
	cacheDurationHours := database.GetSystemSettingInt("offline_cache_hours", 24)
	const totpPeriod = 30 // seconds
	codeCount := (cacheDurationHours * 3600) / totpPeriod

	log.Printf("Generating %d offline codes for %d hours (from system setting)", codeCount, cacheDurationHours)

	codes := make([]OfflineCode, 0, codeCount)
	currentTime := time.Now()
	validUntil := currentTime.Add(time.Duration(cacheDurationHours) * time.Hour)

	// OPTIMIZATION 3: Use batch insert with transaction for 10-100x performance improvement
	// Build all values first, then insert in single transaction
	type cacheEntry struct {
		id         uuid.UUID
		userID     uuid.UUID
		machineID  uuid.UUID
		otpHash    string
		validUntil time.Time
		timeStep   int64
		codeIndex  int
		createdAt  time.Time
	}

	entries := make([]cacheEntry, 0, codeCount)

	// Generate all codes and hashes first
	for i := 0; i < codeCount; i++ {
		// Calculate future time step
		futureTime := currentTime.Add(time.Duration(i*totpPeriod) * time.Second)
		timeStep := futureTime.Unix() / int64(totpPeriod)

		// Generate TOTP code for this time step
		otpCode, err := totp.GenerateCodeCustom(*method.SecretEncrypted, futureTime, totp.ValidateOpts{
			Period: totpPeriod,
			Digits: 6,
		})
		if err != nil {
			log.Printf("Failed to generate TOTP code at index %d: %v", i, err)
			continue
		}

		// Hash the OTP code for secure storage
		codeHash := database.HashPassword(otpCode)

		entries = append(entries, cacheEntry{
			id:         uuid.New(),
			userID:     userID,
			machineID:  machineID,
			otpHash:    codeHash,
			validUntil: validUntil,
			timeStep:   timeStep,
			codeIndex:  i,
			createdAt:  currentTime,
		})

		codes = append(codes, OfflineCode{
			CodeHash:   codeHash,
			ValidUntil: validUntil,
		})
	}

	log.Printf("Generated %d code hashes, performing batch insert...", len(entries))

	// Batch insert all entries in a single transaction
	tx, err := database.DB.Begin()
	if err != nil {
		return nil, fmt.Errorf("failed to begin transaction: %v", err)
	}
	defer tx.Rollback()

	// Prepare statement for batch insert
	stmt, err := tx.Prepare(`
		INSERT INTO offline_otp_cache (
			id, user_id, machine_id, otp_hash, valid_until, time_step, code_index, created_at
		) VALUES ($1, $2, $3, $4, $5, $6, $7, $8)
	`)
	if err != nil {
		return nil, fmt.Errorf("failed to prepare statement: %v", err)
	}
	defer stmt.Close()

	// Insert all entries
	for _, entry := range entries {
		_, err = stmt.Exec(
			entry.id,
			entry.userID,
			entry.machineID,
			entry.otpHash,
			entry.validUntil,
			entry.timeStep,
			entry.codeIndex,
			entry.createdAt,
		)
		if err != nil {
			return nil, fmt.Errorf("failed to insert offline code: %v", err)
		}
	}

	// Commit transaction
	if err := tx.Commit(); err != nil {
		return nil, fmt.Errorf("failed to commit transaction: %v", err)
	}

	log.Printf("Successfully generated and stored %d offline codes in batch", len(codes))
	return codes, nil
}

// FetchOfflineCache retrieves offline codes for a user/machine (called after successful auth)
func (as *AuthService) FetchOfflineCache(username, domain, machineGUID string) (*OfflineCacheResponse, error) {
	log.Printf("FetchOfflineCache called for username='%s', domain='%s', machine='%s'", username, domain, machineGUID)

	// Get user
	var user models.User
	var err error

	if domain == "" {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE LOWER(username) = LOWER($1) AND (domain IS NULL OR domain = '')
		`, username)
	} else {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE LOWER(username) = LOWER($1) AND LOWER(domain) = LOWER($2)
		`, username, domain)
	}

	if err != nil {
		return nil, fmt.Errorf("user not found: %v", err)
	}

	// Get machine
	var machine models.Machine
	err = database.DB.Get(&machine, `SELECT * FROM machines WHERE machine_guid = $1`, machineGUID)
	if err != nil {
		return nil, fmt.Errorf("machine not found: %v", err)
	}

	// Check if valid codes exist - if yes, always return them (client will decide if it needs them)
	var codes []OfflineCode
	rows, err := database.DB.Query(`
		SELECT otp_hash, valid_until
		FROM offline_otp_cache
		WHERE user_id = $1 AND machine_id = $2 AND valid_until > NOW()
		ORDER BY code_index
	`, user.ID, machine.ID)

	if err != nil {
		log.Printf("Failed to query offline codes: %v", err)
		return &OfflineCacheResponse{
			Ready:              false,
			Message:            "Cache generation in progress or not started",
			CacheOfflineCodes:  []OfflineCode{},
			CacheDurationHours: database.GetSystemSettingInt("offline_cache_hours", 24),
		}, nil
	}
	defer rows.Close()

	for rows.Next() {
		var code OfflineCode
		if err := rows.Scan(&code.CodeHash, &code.ValidUntil); err != nil {
			log.Printf("Failed to scan offline code: %v", err)
			continue
		}
		codes = append(codes, code)
	}

	if len(codes) == 0 {
		log.Printf("No valid codes found - cache not ready yet")
		return &OfflineCacheResponse{
			Ready:              false,
			Message:            "Cache generation in progress or not started",
			CacheOfflineCodes:  []OfflineCode{},
			CacheDurationHours: database.GetSystemSettingInt("offline_cache_hours", 24),
		}, nil
	}

	// Valid codes exist - return them (client decides if it needs to download based on local cache)
	log.Printf("Returning %d offline codes to client (client will check if update needed)", len(codes))

	return &OfflineCacheResponse{
		Ready:              true,
		Message:            "Offline cache available",
		CacheOfflineCodes:  codes,
		CacheDurationHours: database.GetSystemSettingInt("offline_cache_hours", 24),
	}, nil
}

// EnableLocalSecretStorage enables local secret storage for a specific 2FA method
func (as *AuthService) EnableLocalSecretStorage(username, domain, methodID string) error {
	log.Printf("EnableLocalSecretStorage called for username='%s', domain='%s', methodID='%s'", username, domain, methodID)

	// Check if the organization allows local secret storage (global policy)
	if !database.GetSystemSettingBool("allow_client_totp_storage", false) {
		return fmt.Errorf("local secret storage is disabled by organization policy")
	}

	// Check if the user allows local secret storage (user policy)
	var userAllows bool
	err := database.DB.Get(&userAllows, `
		SELECT allow_local_secret_storage FROM users
		WHERE LOWER(username) = LOWER($1)
			AND (
				($2 = '' AND (domain IS NULL OR domain = ''))
				OR LOWER(domain) = LOWER($2)
			)
	`, username, domain)

	if err != nil {
		log.Printf("Failed to retrieve user settings: %v", err)
		return fmt.Errorf("user not found")
	}

	if !userAllows {
		return fmt.Errorf("local secret storage is disabled for this user")
	}

	// Update the method to allow local secret storage
	result, err := database.DB.Exec(`
		UPDATE user_2fa_methods
		SET allow_local_secret_storage = true, updated_at = NOW()
		WHERE id = $1
			AND user_id IN (
				SELECT id FROM users
				WHERE LOWER(username) = LOWER($2)
					AND (
						($3 = '' AND (domain IS NULL OR domain = ''))
						OR LOWER(domain) = LOWER($3)
					)
			)
	`, methodID, username, domain)

	if err != nil {
		log.Printf("Failed to enable local secret storage: %v", err)
		return fmt.Errorf("failed to enable local secret storage: %v", err)
	}

	rowsAffected, _ := result.RowsAffected()
	if rowsAffected == 0 {
		return fmt.Errorf("method not found or does not belong to user")
	}

	log.Printf("Local secret storage enabled successfully for method %s", methodID)
	return nil
}

// DisableLocalSecretStorage disables local secret storage for a specific 2FA method
func (as *AuthService) DisableLocalSecretStorage(username, domain, methodID string) error {
	log.Printf("DisableLocalSecretStorage called for username='%s', domain='%s', methodID='%s'", username, domain, methodID)

	// Update the method to disallow local secret storage
	_, err := database.DB.Exec(`
		UPDATE user_2fa_methods
		SET allow_local_secret_storage = false, updated_at = NOW()
		WHERE id = $1
			AND user_id IN (
				SELECT id FROM users
				WHERE LOWER(username) = LOWER($2)
					AND (
						($3 = '' AND (domain IS NULL OR domain = ''))
						OR LOWER(domain) = LOWER($3)
					)
			)
	`, methodID, username, domain)

	if err != nil {
		log.Printf("Failed to disable local secret storage: %v", err)
		return fmt.Errorf("failed to disable local secret storage: %v", err)
	}

	log.Printf("Local secret storage disabled successfully for method %s", methodID)
	return nil
}

// GetTOTPSecretForLocalStorage retrieves the TOTP secret for local storage (requires permission)
func (as *AuthService) GetTOTPSecretForLocalStorage(username, domain, methodID string) (string, error) {
	log.Printf("GetTOTPSecretForLocalStorage called for username='%s', domain='%s', methodID='%s'", username, domain, methodID)

	// Check if the organization allows local secret storage
	if !database.GetSystemSettingBool("allow_client_totp_storage", false) {
		return "", fmt.Errorf("local secret storage is disabled by organization policy")
	}

	// Get the method and verify permissions (check all 3 levels: global, user, method)
	type methodInfo struct {
		SecretEncrypted              string `db:"secret_encrypted"`
		MethodAllowLocalSecret       bool   `db:"method_allow_local_secret"`
		UserAllowLocalSecret         bool   `db:"user_allow_local_secret"`
	}

	var method methodInfo
	err := database.DB.Get(&method, `
		SELECT
			m.secret_encrypted,
			m.allow_local_secret_storage as method_allow_local_secret,
			u.allow_local_secret_storage as user_allow_local_secret
		FROM user_2fa_methods m
		JOIN users u ON m.user_id = u.id
		WHERE m.id = $1
			AND m.method_type = 'totp'
			AND LOWER(u.username) = LOWER($2)
			AND (
				($3 = '' AND (u.domain IS NULL OR u.domain = ''))
				OR LOWER(u.domain) = LOWER($3)
			)
	`, methodID, username, domain)

	if err != nil {
		log.Printf("Failed to retrieve method: %v", err)
		return "", fmt.Errorf("method not found or not a TOTP method")
	}

	// Check 3-level hierarchy: user setting must also allow it
	if !method.UserAllowLocalSecret {
		return "", fmt.Errorf("local secret storage is disabled for this user")
	}

	// Check if local secret storage is allowed for this method
	if !method.MethodAllowLocalSecret {
		return "", fmt.Errorf("local secret storage is not enabled for this method")
	}

	// Return the secret (stored as base32-encoded TOTP secret)
	// Note: The field is named "encrypted" but it's actually just the base32 secret
	if method.SecretEncrypted == "" {
		return "", fmt.Errorf("secret not found for this method")
	}

	log.Printf("TOTP secret retrieved successfully for method %s", methodID)
	return method.SecretEncrypted, nil
}

// ValidateOfflineOTP validates an OTP code against cached offline codes
func (as *AuthService) ValidateOfflineOTP(req OTPValidationRequest) (*OTPValidationResponse, error) {
	log.Printf("ValidateOfflineOTP called for username='%s', domain='%s', machine='%s'", req.Username, req.Domain, req.MachineGUID)

	// Get user
	var user models.User
	var err error

	if req.Domain == "" {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE LOWER(username) = LOWER($1) AND (domain IS NULL OR domain = '')
		`, req.Username)
	} else {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE LOWER(username) = LOWER($1) AND LOWER(domain) = LOWER($2)
		`, req.Username, req.Domain)
	}

	if err != nil {
		log.Printf("User not found for offline validation: %v", err)
		return &OTPValidationResponse{
			Success: false,
			Error:   "USER_NOT_FOUND",
			Message: "User not found.",
		}, nil
	}

	// Check if user is locked
	if user.IsLocked() {
		return &OTPValidationResponse{
			Success: false,
			Error:   "ACCOUNT_LOCKED",
			Message: "Account temporarily locked.",
		}, nil
	}

	// Get machine
	var machine models.Machine
	err = database.DB.Get(&machine, `SELECT * FROM machines WHERE machine_guid = $1`, req.MachineGUID)
	if err != nil {
		return &OTPValidationResponse{
			Success: false,
			Error:   "MACHINE_NOT_FOUND",
			Message: "Machine not registered.",
		}, nil
	}

	// Hash the entered OTP code
	enteredCodeHash := database.HashPassword(req.OTPCode)

	// Find matching cached code
	var cachedCode models.OfflineOTPCache
	err = database.DB.Get(&cachedCode, `
		SELECT * FROM offline_otp_cache
		WHERE user_id = $1 AND machine_id = $2 AND otp_hash = $3
		  AND valid_until > NOW() AND used_at IS NULL
		LIMIT 1
	`, user.ID, machine.ID, enteredCodeHash)

	if err != nil {
		log.Printf("No matching offline code found: %v", err)

		// Log failed offline attempt
		_ = as.logAuthAttempt(user.ID, machine.ID, "offline_otp",
			models.MethodTypeTOTP, false, req.IPAddress, req.UserAgent, req.SessionID, "no_matching_code")

		return &OTPValidationResponse{
			Success: false,
			Error:   "INVALID_OTP",
			Message: "Invalid OTP code or code already used.",
		}, nil
	}

	// Mark code as used
	now := time.Now()
	_, err = database.DB.Exec(`
		UPDATE offline_otp_cache SET used_at = $1 WHERE id = $2
	`, now, cachedCode.ID)

	if err != nil {
		log.Printf("Failed to mark offline code as used: %v", err)
		return nil, fmt.Errorf("failed to mark code as used: %v", err)
	}

	// Log successful offline authentication
	_ = as.logAuthAttempt(user.ID, machine.ID, "offline_otp",
		models.MethodTypeTOTP, true, req.IPAddress, req.UserAgent, req.SessionID, "")

	log.Printf("Offline OTP validation successful for user %s", user.Username)

	return &OTPValidationResponse{
		Success: true,
		Message: "Offline authentication successful",
		UserID:  user.ID.String(),
	}, nil
}

// SeamlessYubiKeyAuth validates client-generated YubiKey OATH codes for seamless authentication
func (as *AuthService) SeamlessYubiKeyAuth(username, domain, otpCode, machineGUID string) (*OTPValidationResponse, error) {
	log.Printf("SeamlessYubiKeyAuth called for username='%s', domain='%s', otpCode='%s', machineGUID='%s'", username, domain, otpCode, machineGUID)

	// Get user using case-insensitive matching (Windows usernames are case-insensitive)
	var user models.User
	var err error

	if domain == "" {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE LOWER(username) = LOWER($1) AND (domain IS NULL OR domain = '')
		`, username)
	} else {
		err = database.DB.Get(&user, `
			SELECT * FROM users WHERE LOWER(username) = LOWER($1) AND LOWER(domain) = LOWER($2)
		`, username, domain)
	}

	if err != nil {
		log.Printf("User not found for seamless auth: %v", err)
		return &OTPValidationResponse{
			Success: false,
			Error:   "USER_NOT_FOUND",
			Message: "User not found.",
		}, nil
	}

	// Check if user is locked
	if user.IsLocked() {
		return &OTPValidationResponse{
			Success: false,
			Error:   "USER_LOCKED",
			Message: "Account is temporarily locked.",
		}, nil
	}

	// Get user's YubiKey OATH method
	var method models.TwoFAMethod
	err = database.DB.Get(&method, `
		SELECT * FROM user_2fa_methods 
		WHERE user_id = $1 AND is_enabled = true 
		AND method_type IN ($2, $3, $4) 
		ORDER BY is_primary DESC, created_at ASC 
		LIMIT 1
	`, user.ID, models.MethodTypeYubiKeyTOTP, models.MethodTypeYubiKeyHOTP, models.MethodTypeYubikey)

	if err != nil {
		log.Printf("No YubiKey OATH method found for seamless auth: %v", err)
		return &OTPValidationResponse{
			Success: false,
			Error:   "NO_YUBIKEY_METHOD",
			Message: "No YubiKey OATH method registered.",
		}, nil
	}

	// Get machine
	var machine models.Machine
	err = database.DB.Get(&machine, "SELECT * FROM machines WHERE machine_guid = $1", machineGUID)
	if err != nil {
		return &OTPValidationResponse{
			Success: false,
			Error:   "MACHINE_NOT_FOUND", 
			Message: "Machine not registered.",
		}, nil
	}

	// Validate client-provided OATH code
	if otpCode == "" {
		log.Printf("No OTP code provided for seamless auth")
		return &OTPValidationResponse{
			Success: false,
			Error:   "NO_OTP_CODE",
			Message: "No OTP code provided for seamless authentication.",
		}, nil
	}

	log.Printf("Validating client-provided OATH code for seamless auth: %s", otpCode)

	// Validate the client-provided code
	var valid bool
	var validCounter *int64
	
	if method.MethodType == models.MethodTypeYubiKeyHOTP || method.MethodType == models.MethodTypeYubikey {
		// HOTP validation
		var currentCounter uint64 = 0
		if method.HOTPCounter != nil {
			currentCounter = uint64(*method.HOTPCounter)
		}
		
		for counter := currentCounter; counter <= currentCounter+10; counter++ {
			valid = hotp.Validate(otpCode, counter, *method.SecretEncrypted)
			if valid {
				counterValue := int64(counter)
				validCounter = &counterValue
				log.Printf("SeamlessYubiKeyAuth: HOTP code valid at counter %d", counter)
				break
			}
		}
	} else {
		// TOTP validation
		valid = totp.Validate(otpCode, *method.SecretEncrypted)
		log.Printf("SeamlessYubiKeyAuth: TOTP validation result: %t", valid)
	}

	// Log authentication attempt
	err = as.logAuthAttempt(user.ID, machine.ID, models.AttemptTypeOTP,
		method.MethodType, valid, nil, nil, nil, "")
	if err != nil {
		fmt.Printf("Failed to log seamless auth attempt: %v\n", err)
	}

	if !valid {
		return &OTPValidationResponse{
			Success: false,
			Error:   "INVALID_OTP",
			Message: "Client-provided YubiKey code validation failed.",
		}, nil
	}

	// Update method last used and counter if applicable
	now := time.Now()
	if validCounter != nil {
		_, err = database.DB.Exec(`
			UPDATE user_2fa_methods 
			SET last_used = $1, hotp_counter = $2, updated_at = $3
			WHERE id = $4
		`, now, *validCounter+1, now, method.ID)
	} else {
		_, err = database.DB.Exec(`
			UPDATE user_2fa_methods 
			SET last_used = $1, updated_at = $2
			WHERE id = $3
		`, now, now, method.ID)
	}

	if err != nil {
		log.Printf("Failed to update method after seamless validation: %v", err)
	}

	log.Printf("SeamlessYubiKeyAuth successful for user %s", user.Username)

	return &OTPValidationResponse{
		Success: true,
		Message: "YubiKey authentication successful.",
		UserID:  user.ID.String(),
	}, nil
}

// generateYubiKeyOATHCode connects to YubiKey and generates an OATH code
func (as *AuthService) generateYubiKeyOATHCode(methodType, credentialName string) (string, error) {
	log.Printf("Generating YubiKey OATH code for method=%s, credential=%s", methodType, credentialName)
	
	// This is a placeholder implementation - in production, this would:
	// 1. Connect to YubiKey via PC/SC
	// 2. Select OATH application
	// 3. Send CALCULATE command for the credential
	// 4. Return the generated code
	
	// For now, return a simulated error to indicate YubiKey is not connected
	return "", fmt.Errorf("YubiKey not detected or credential not found")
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
	// Enforcement configuration
	EnforcementMode     string       `json:"enforcement_mode"`         // "all_users", "registered_only", "disabled"
	// Smart login flow controls
	ShowOTPField        bool         `json:"show_otp_field"`           // Whether to show OTP input field
	SeamlessAuth        bool         `json:"seamless_auth"`            // Skip OTP field entirely
	PrimaryMethodType   string       `json:"primary_method_type"`      // Type of user's primary method
	TouchPolicy         string       `json:"touch_policy,omitempty"`   // Touch policy for YubiKey OATH: "NEVER" or "ALWAYS"
	// Offline authentication settings
	OfflineEnabled      bool         `json:"offline_enabled"`          // Whether offline authentication is enabled
	LocalSecretAllowed  bool         `json:"local_secret_allowed"`     // Whether local secret storage is allowed by policy
}

type MethodInfo struct {
	ID                      string `json:"id"`
	Type                    string `json:"type"`
	Name                    string `json:"name"`
	IsPrimary               bool   `json:"is_primary"`
	AllowOfflineCache       bool   `json:"allow_offline_cache"`        // Whether this method allows offline OTP cache
	AllowLocalSecretStorage bool   `json:"allow_local_secret_storage"` // Whether this method allows local secret storage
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
	TouchPolicy *string   `json:"touch_policy,omitempty"` // NEVER (seamless), ALWAYS (require touch)
}

type YubiKeyOTPSetupResponse struct {
	Success       bool   `json:"success"`
	Error         string `json:"error,omitempty"`
	Message       string `json:"message,omitempty"`
	SetupToken    string `json:"setup_token,omitempty"`
	MethodID      string `json:"method_id,omitempty"`
	AESKey        string `json:"aes_key,omitempty"`     // For YubiKey programming
	PrivateID     string `json:"private_id,omitempty"`  // For YubiKey programming
	PublicID      string `json:"public_id,omitempty"`   // After programming (ModHex)
	Slot          int    `json:"slot,omitempty"`        // YubiKey slot (1 or 2)
	MethodType    string `json:"method_type,omitempty"` // "otp" or "oath"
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
	TOTPSecret              *string       `json:"totp_secret,omitempty"`             // TOTP secret for client-side generation (when allowed)
	AllowClientTOTPStorage  bool          `json:"allow_client_totp_storage"`         // Whether client can store TOTP secret
	RemainingAttempts       *int          `json:"remaining_attempts,omitempty"`
	LockoutInSeconds        int           `json:"lockout_in_seconds"`
	LockedUntil             *time.Time    `json:"locked_until,omitempty"`
	LockoutRemainingSeconds *int          `json:"lockout_remaining_seconds,omitempty"`
}

type OfflineCode struct {
	CodeHash   string    `json:"code_hash"`
	ValidUntil time.Time `json:"valid_until"`
}

type OfflineCacheResponse struct {
	Ready              bool          `json:"ready"`                           // Whether cache is ready for download
	Message            string        `json:"message"`                         // Status message
	CacheOfflineCodes  []OfflineCode `json:"cache_offline_codes,omitempty"`   // Offline codes (only if ready)
	CacheDurationHours int           `json:"cache_duration_hours,omitempty"`  // Cache duration
}

type TwoFAMethodInfo struct {
	ID                      string    `json:"id" db:"id"`
	MethodType              string    `json:"method_type" db:"method_type"`
	Name                    string    `json:"name" db:"name"`
	IsPrimary               bool      `json:"is_primary" db:"is_primary"`
	IsEnabled               bool      `json:"is_enabled" db:"is_enabled"`
	AllowLocalSecretStorage *bool     `json:"allow_local_secret_storage,omitempty" db:"allow_local_secret_storage"`
	CreatedAt               time.Time `json:"created_at" db:"created_at"`
	UpdatedAt               time.Time `json:"updated_at" db:"updated_at"`
}

// 2FA Management Methods
func (as *AuthService) GetUser2FAMethods(userID string) ([]TwoFAMethodInfo, error) {
	log.Printf("GetUser2FAMethods called for user ID: %s", userID)

	var methods []TwoFAMethodInfo
	err := database.DB.Select(&methods, `
		SELECT
			id,
			method_type,
			name,
			is_primary,
			is_enabled,
			allow_local_secret_storage,
			created_at,
			updated_at
		FROM user_2fa_methods
		WHERE user_id = $1
		ORDER BY created_at DESC
	`, userID)

	if err != nil {
		log.Printf("Error fetching 2FA methods for user %s: %v", userID, err)
		return nil, fmt.Errorf("failed to fetch 2FA methods: %v", err)
	}

	log.Printf("Found %d 2FA methods for user %s", len(methods), userID)
	return methods, nil
}

func (as *AuthService) DeleteUser2FAMethod(userID, methodID string) error {
	log.Printf("DeleteUser2FAMethod called for user ID: %s, method ID: %s", userID, methodID)

	result, err := database.DB.Exec(`
		DELETE FROM user_2fa_methods 
		WHERE user_id = $1 AND id = $2
	`, userID, methodID)

	if err != nil {
		log.Printf("Error deleting 2FA method %s for user %s: %v", methodID, userID, err)
		return fmt.Errorf("failed to delete 2FA method: %v", err)
	}

	rowsAffected, err := result.RowsAffected()
	if err != nil {
		log.Printf("Error checking rows affected: %v", err)
		return fmt.Errorf("failed to verify deletion: %v", err)
	}

	if rowsAffected == 0 {
		log.Printf("No 2FA method found with ID %s for user %s", methodID, userID)
		return fmt.Errorf("method not found")
	}

	log.Printf("Successfully deleted 2FA method %s for user %s", methodID, userID)
	return nil
}

func (as *AuthService) SetUser2FAMethodEnabled(userID, methodID string, enabled bool) error {
	log.Printf("SetUser2FAMethodEnabled called for user ID: %s, method ID: %s, enabled: %v", userID, methodID, enabled)

	result, err := database.DB.Exec(`
		UPDATE user_2fa_methods 
		SET is_enabled = $1, updated_at = $2
		WHERE user_id = $3 AND id = $4
	`, enabled, time.Now(), userID, methodID)

	if err != nil {
		log.Printf("Error updating 2FA method %s for user %s: %v", methodID, userID, err)
		return fmt.Errorf("failed to update 2FA method: %v", err)
	}

	rowsAffected, err := result.RowsAffected()
	if err != nil {
		log.Printf("Error checking rows affected: %v", err)
		return fmt.Errorf("failed to verify update: %v", err)
	}

	if rowsAffected == 0 {
		log.Printf("No 2FA method found with ID %s for user %s", methodID, userID)
		return fmt.Errorf("method not found")
	}

	status := "disabled"
	if enabled {
		status = "enabled"
	}
	log.Printf("Successfully %s 2FA method %s for user %s", status, methodID, userID)
	return nil
}

func (as *AuthService) SetOfflineCacheEnabled(userID, methodID string, enabled bool) error {
	log.Printf("SetOfflineCacheEnabled called for user ID: %s, method ID: %s, enabled: %v", userID, methodID, enabled)

	// First check if the method is TOTP
	var methodType string
	err := database.DB.Get(&methodType, `
		SELECT method_type
		FROM user_2fa_methods
		WHERE user_id = $1 AND id = $2
	`, userID, methodID)

	if err == sql.ErrNoRows {
		log.Printf("No 2FA method found with ID %s for user %s", methodID, userID)
		return fmt.Errorf("method not found")
	}

	if err != nil {
		log.Printf("Error querying 2FA method %s for user %s: %v", methodID, userID, err)
		return fmt.Errorf("failed to query 2FA method: %v", err)
	}

	if methodType != "totp" {
		log.Printf("Method %s is not a TOTP method (type: %s)", methodID, methodType)
		return fmt.Errorf("only TOTP methods support offline cache")
	}

	// Update the allow_offline_cache flag
	result, err := database.DB.Exec(`
		UPDATE user_2fa_methods
		SET allow_offline_cache = $1, updated_at = $2
		WHERE user_id = $3 AND id = $4
	`, enabled, time.Now(), userID, methodID)

	if err != nil {
		log.Printf("Error updating offline cache for method %s (user %s): %v", methodID, userID, err)
		return fmt.Errorf("failed to update offline cache: %v", err)
	}

	rowsAffected, err := result.RowsAffected()
	if err != nil {
		log.Printf("Error getting rows affected for method %s (user %s): %v", methodID, userID, err)
		return fmt.Errorf("failed to verify update: %v", err)
	}

	if rowsAffected == 0 {
		log.Printf("No rows affected when updating offline cache for method %s (user %s)", methodID, userID)
		return fmt.Errorf("method not found")
	}

	log.Printf("Successfully updated offline cache to %v for method %s (user %s)", enabled, methodID, userID)
	return nil
}

func (as *AuthService) SetLocalSecretStorageEnabled(userID, methodID string, enabled bool) error {
	log.Printf("SetLocalSecretStorageEnabled called for user ID: %s, method ID: %s, enabled: %v", userID, methodID, enabled)

	// First check if the method is TOTP
	var methodType string
	err := database.DB.Get(&methodType, `
		SELECT method_type
		FROM user_2fa_methods
		WHERE user_id = $1 AND id = $2
	`, userID, methodID)

	if err == sql.ErrNoRows {
		log.Printf("No 2FA method found with ID %s for user %s", methodID, userID)
		return fmt.Errorf("method not found")
	}

	if err != nil {
		log.Printf("Error querying 2FA method %s for user %s: %v", methodID, userID, err)
		return fmt.Errorf("failed to query 2FA method: %v", err)
	}

	if methodType != "totp" {
		log.Printf("Method %s is not a TOTP method (type: %s)", methodID, methodType)
		return fmt.Errorf("only TOTP methods support local secret storage")
	}

	// Update the allow_local_secret_storage flag
	result, err := database.DB.Exec(`
		UPDATE user_2fa_methods
		SET allow_local_secret_storage = $1, updated_at = $2
		WHERE user_id = $3 AND id = $4
	`, enabled, time.Now(), userID, methodID)

	if err != nil {
		log.Printf("Error updating local secret storage for method %s (user %s): %v", methodID, userID, err)
		return fmt.Errorf("failed to update local secret storage: %v", err)
	}

	rowsAffected, err := result.RowsAffected()
	if err != nil {
		log.Printf("Error checking rows affected: %v", err)
		return fmt.Errorf("failed to verify update: %v", err)
	}

	if rowsAffected == 0 {
		log.Printf("No 2FA method found with ID %s for user %s", methodID, userID)
		return fmt.Errorf("method not found")
	}

	status := "disabled"
	if enabled {
		status = "enabled"
	}
	log.Printf("Successfully %s local secret storage for method %s (user %s)", status, methodID, userID)
	return nil
}

// StartCacheMaintenanceTask runs a background task that regenerates offline caches before they expire
func (as *AuthService) StartCacheMaintenanceTask() {
	log.Println("Starting offline cache maintenance task (runs every hour)")

	ticker := time.NewTicker(1 * time.Hour)
	defer ticker.Stop()

	// Run immediately on startup, then hourly
	as.performCacheMaintenance()

	for range ticker.C {
		as.performCacheMaintenance()
	}
}

// performCacheMaintenance checks for caches expiring soon and regenerates them
func (as *AuthService) performCacheMaintenance() {
	log.Println("Running cache maintenance check...")

	cacheDurationHours := database.GetSystemSettingInt("offline_cache_hours", 24)
	regenerateThresholdHours := cacheDurationHours / 4 // Regenerate when 75% expired (e.g., 6 hours for 24h cache)

	log.Printf("Cache maintenance: Checking for caches expiring within %d hours", regenerateThresholdHours)

	// Find all caches that will expire within the threshold
	type cacheEntry struct {
		UserID     uuid.UUID `db:"user_id"`
		MachineID  uuid.UUID `db:"machine_id"`
		ValidUntil time.Time `db:"valid_until"`
	}

	var expiringCaches []cacheEntry
	err := database.DB.Select(&expiringCaches, `
		SELECT DISTINCT user_id, machine_id, MAX(valid_until) as valid_until
		FROM offline_otp_cache
		WHERE valid_until > NOW() AND valid_until < NOW() + INTERVAL '1 hour' * $1
		GROUP BY user_id, machine_id
	`, regenerateThresholdHours)

	if err != nil {
		log.Printf("Cache maintenance: Error querying expiring caches: %v", err)
		return
	}

	if len(expiringCaches) == 0 {
		log.Println("Cache maintenance: No caches expiring soon")
		return
	}

	log.Printf("Cache maintenance: Found %d caches expiring soon, regenerating...", len(expiringCaches))

	for _, cache := range expiringCaches {
		timeUntilExpiry := time.Until(cache.ValidUntil)
		log.Printf("Cache maintenance: Regenerating cache for user=%s machine=%s (expires in %v)",
			cache.UserID.String(), cache.MachineID.String(), timeUntilExpiry)

		// Delete old cache
		_, err := database.DB.Exec(`
			DELETE FROM offline_otp_cache
			WHERE user_id = $1 AND machine_id = $2
		`, cache.UserID, cache.MachineID)

		if err != nil {
			log.Printf("Cache maintenance: Failed to delete old cache: %v", err)
			continue
		}

		// Generate new cache
		_, err = as.generateOfflineCodes(cache.UserID, cache.MachineID)
		if err != nil {
			log.Printf("Cache maintenance: Failed to generate new cache: %v", err)
			continue
		}

		log.Printf("Cache maintenance: Successfully regenerated cache for user=%s", cache.UserID.String())
	}

	log.Printf("Cache maintenance: Completed - regenerated %d caches", len(expiringCaches))
}
