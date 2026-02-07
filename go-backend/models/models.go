package models

import (
	"time"

	"github.com/google/uuid"
)

// Organization represents an organization in the system
type Organization struct {
	ID        uuid.UUID `json:"id" db:"id"`
	Name      string    `json:"name" db:"name"`
	Domain    string    `json:"domain" db:"domain"`
	Settings  string    `json:"settings" db:"settings"` // JSONB as string
	CreatedAt time.Time `json:"created_at" db:"created_at"`
	UpdatedAt time.Time `json:"updated_at" db:"updated_at"`
}

// Machine represents a registered client machine
type Machine struct {
	ID                         uuid.UUID  `json:"id" db:"id"`
	OrganizationID             *uuid.UUID `json:"organization_id" db:"organization_id"`
	MachineGUID                string     `json:"machine_guid" db:"machine_guid"`
	Hostname                   string     `json:"hostname" db:"hostname"`
	IPAddress                  *string    `json:"ip_address" db:"ip_address"`
	OSVersion                  *string    `json:"os_version" db:"os_version"`
	CredentialProviderVersion  *string    `json:"credential_provider_version" db:"credential_provider_version"`
	ClientSecretHash           *string    `json:"-" db:"client_secret_hash"` // Never expose in JSON
	SecretExpiresAt            *time.Time `json:"secret_expires_at" db:"secret_expires_at"`
	LastSeen                   *time.Time `json:"last_seen" db:"last_seen"`
	IsEnabled                  bool       `json:"is_enabled" db:"is_enabled"`
	RegistrationMethod         string     `json:"registration_method" db:"registration_method"`
	Settings                   string     `json:"settings" db:"settings"` // JSONB as string
	CreatedAt                  time.Time  `json:"created_at" db:"created_at"`
	UpdatedAt                  time.Time  `json:"updated_at" db:"updated_at"`
}

// User represents a user in the system
type User struct {
	ID             uuid.UUID  `json:"id" db:"id"`
	OrganizationID *uuid.UUID `json:"organization_id" db:"organization_id"`
	Username       string     `json:"username" db:"username"`
	Domain         *string    `json:"domain" db:"domain"`
	DisplayName    *string    `json:"display_name" db:"display_name"`
	Email          *string    `json:"email" db:"email"`
	UserSID        *string    `json:"user_sid" db:"user_sid"`
	IsEnabled              bool       `json:"is_enabled" db:"is_enabled"`
	Require2FA             bool       `json:"require_2fa" db:"require_2fa"`
	AllowLocalSecretStorage bool       `json:"allow_local_secret_storage" db:"allow_local_secret_storage"`
	LockedUntil            *time.Time `json:"locked_until" db:"locked_until"`
	CreatedAt              time.Time  `json:"created_at" db:"created_at"`
	UpdatedAt              time.Time  `json:"updated_at" db:"updated_at"`
}

// TwoFAMethod represents a 2FA method registered by a user
type TwoFAMethod struct {
	ID                   uuid.UUID  `json:"id" db:"id"`
	UserID               uuid.UUID  `json:"user_id" db:"user_id"`
	MethodType           string     `json:"method_type" db:"method_type"`
	Name                 string     `json:"name" db:"name"`
	SecretEncrypted      *string    `json:"-" db:"secret_encrypted"` // Never expose in JSON
	YubikeyPublicID      *string    `json:"yubikey_public_id" db:"yubikey_public_id"`
	BackupCodesEncrypted *string    `json:"-" db:"backup_codes_encrypted"` // Never expose in JSON
	IsPrimary            bool       `json:"is_primary" db:"is_primary"`
	IsEnabled            bool       `json:"is_enabled" db:"is_enabled"`
	LastUsed             *time.Time `json:"last_used" db:"last_used"`
	HOTPCounter          *int64     `json:"hotp_counter,omitempty" db:"hotp_counter"` // For HOTP methods only
	// YubiKey OTP specific fields
	YubikeyAESKey        *string    `json:"-" db:"yubikey_aes_key"`        // AES-128 key for YubiKey OTP validation
	YubikeyPrivateID     *string    `json:"-" db:"yubikey_private_id"`     // Private ID for YubiKey OTP validation
	YubikeyUsageCounter  *int64     `json:"-" db:"yubikey_usage_counter"`  // Usage counter for YubiKey OTP
	YubikeySessionCounter *int64    `json:"-" db:"yubikey_session_counter"` // Session counter for YubiKey OTP
	YubikeySlot          *int       `json:"yubikey_slot,omitempty" db:"yubikey_slot"` // YubiKey slot (1 or 2)
	YubikeyMethodType    *string    `json:"yubikey_method_type,omitempty" db:"yubikey_method_type"` // "otp" or "oath"
	TouchPolicy          *string    `json:"touch_policy,omitempty" db:"touch_policy"` // Touch policy: NEVER (seamless), ALWAYS (require touch)
	AllowOfflineCache       *bool   `json:"allow_offline_cache,omitempty" db:"allow_offline_cache"` // Allow pre-computed offline OTP cache
	AllowLocalSecretStorage *bool   `json:"allow_local_secret_storage,omitempty" db:"allow_local_secret_storage"` // Allow secret to be stored locally on client
	CreatedAt            time.Time  `json:"created_at" db:"created_at"`
	UpdatedAt            time.Time  `json:"updated_at" db:"updated_at"`
}

// DeployToken represents a token for mass machine deployment
type DeployToken struct {
	ID        uuid.UUID  `json:"id" db:"id"`
	TokenHash string     `json:"-" db:"token_hash"` // Never expose in JSON
	Name      string     `json:"name" db:"name"`
	MaxUses   *int       `json:"max_uses" db:"max_uses"`
	UsedCount int        `json:"used_count" db:"used_count"`
	ExpiresAt *time.Time `json:"expires_at" db:"expires_at"`
	IsEnabled bool       `json:"is_enabled" db:"is_enabled"`
	CreatedBy *string    `json:"created_by" db:"created_by"`
	CreatedAt time.Time  `json:"created_at" db:"created_at"`
}

// ManualToken represents a token for individual machine registration
type ManualToken struct {
	ID          uuid.UUID  `json:"id" db:"id"`
	TokenHash   string     `json:"-" db:"token_hash"` // Never expose in JSON
	MachineGUID string     `json:"machine_guid" db:"machine_guid"`
	ExpiresAt   *time.Time `json:"expires_at" db:"expires_at"`
	IsUsed      bool       `json:"is_used" db:"is_used"`
	UsedAt      *time.Time `json:"used_at" db:"used_at"`
	CreatedBy   *string    `json:"created_by" db:"created_by"`
	CreatedAt   time.Time  `json:"created_at" db:"created_at"`
}

// AuthAttempt represents an authentication attempt log
type AuthAttempt struct {
	ID            uuid.UUID  `json:"id" db:"id"`
	UserID        *uuid.UUID `json:"user_id" db:"user_id"`
	MachineID     *uuid.UUID `json:"machine_id" db:"machine_id"`
	Username      string     `json:"username" db:"username"`
	Domain        *string    `json:"domain" db:"domain"`
	AttemptType   string     `json:"attempt_type" db:"attempt_type"`
	MethodUsed    *string    `json:"method_used" db:"method_used"`
	Success       bool       `json:"success" db:"success"`
	FailureReason *string    `json:"failure_reason" db:"failure_reason"`
	IPAddress     *string    `json:"ip_address" db:"ip_address"`
	UserAgent     *string    `json:"user_agent" db:"user_agent"`
	SessionID     *string    `json:"session_id" db:"session_id"`
	Timestamp     time.Time  `json:"timestamp" db:"timestamp"`
}

// OfflineOTPCache represents cached OTP codes for offline validation
type OfflineOTPCache struct {
	ID         uuid.UUID  `json:"id" db:"id"`
	UserID     uuid.UUID  `json:"user_id" db:"user_id"`
	MachineID  uuid.UUID  `json:"machine_id" db:"machine_id"`
	OTPHash    string     `json:"otp_hash" db:"otp_hash"`
	ValidUntil time.Time  `json:"valid_until" db:"valid_until"`
	TimeStep   *int64     `json:"time_step,omitempty" db:"time_step"` // TOTP time step for this code
	CodeIndex  *int       `json:"code_index,omitempty" db:"code_index"` // Sequential index in cache
	UsedAt     *time.Time `json:"used_at" db:"used_at"`
	CreatedAt  time.Time  `json:"created_at" db:"created_at"`
}

// ConfigTemplate represents a configuration template
type ConfigTemplate struct {
	ID             uuid.UUID  `json:"id" db:"id"`
	OrganizationID *uuid.UUID `json:"organization_id" db:"organization_id"`
	Name           string     `json:"name" db:"name"`
	Description    *string    `json:"description" db:"description"`
	ConfigJSON     string     `json:"config_json" db:"config_json"` // JSONB as string
	IsDefault      bool       `json:"is_default" db:"is_default"`
	CreatedAt      time.Time  `json:"created_at" db:"created_at"`
	UpdatedAt      time.Time  `json:"updated_at" db:"updated_at"`
}

// MachineConfig represents the actual configuration deployed to a machine
type MachineConfig struct {
	ID         uuid.UUID  `json:"id" db:"id"`
	MachineID  uuid.UUID  `json:"machine_id" db:"machine_id"`
	TemplateID *uuid.UUID `json:"template_id" db:"template_id"`
	ConfigJSON string     `json:"config_json" db:"config_json"` // JSONB as string
	Version    int        `json:"version" db:"version"`
	DeployedAt *time.Time `json:"deployed_at" db:"deployed_at"`
	IsActive   bool       `json:"is_active" db:"is_active"`
	CreatedAt  time.Time  `json:"created_at" db:"created_at"`
}

// SystemSettings represents global system settings
type SystemSettings struct {
	ID          uuid.UUID `json:"id" db:"id"`
	Key         string    `json:"key" db:"key"`
	Value       string    `json:"value" db:"value"` // JSONB as string
	Description *string   `json:"description" db:"description"`
	UpdatedAt   time.Time `json:"updated_at" db:"updated_at"`
}

// AdminUser represents an administrative user
type AdminUser struct {
	ID           uuid.UUID  `json:"id" db:"id"`
	Username     string     `json:"username" db:"username"`
	Email        string     `json:"email" db:"email"`
	PasswordHash string     `json:"-" db:"password_hash"` // Never expose in JSON
	Role         string     `json:"role" db:"role"`
	IsEnabled    bool       `json:"is_enabled" db:"is_enabled"`
	LastLogin    *time.Time `json:"last_login" db:"last_login"`
	CreatedAt    time.Time  `json:"created_at" db:"created_at"`
	UpdatedAt    time.Time  `json:"updated_at" db:"updated_at"`
}

// AdminSession represents an admin session/token
type AdminSession struct {
	ID        uuid.UUID  `json:"id" db:"id"`
	AdminID   uuid.UUID  `json:"admin_id" db:"admin_id"`
	TokenHash string     `json:"-" db:"token_hash"` // Never expose in JSON
	ExpiresAt time.Time  `json:"expires_at" db:"expires_at"`
	CreatedAt time.Time  `json:"created_at" db:"created_at"`
	IPAddress *string    `json:"ip_address" db:"ip_address"`
	UserAgent *string    `json:"user_agent" db:"user_agent"`
}

// RegistrationMethod constants
const (
	RegistrationMethodAutomatic   = "automatic"
	RegistrationMethodDeployToken = "deploy_token"
	RegistrationMethodManualToken = "manual_token"
)

// AttemptType constants
const (
	AttemptTypePassword     = "password"
	AttemptTypeOTP          = "otp"
	AttemptTypeRegistration = "registration"
	AttemptTypeSetup        = "setup"
)

// MethodType constants
const (
	MethodTypeTOTP           = "totp"
	MethodTypeYubikey        = "yubikey"
	MethodTypeYubiKeyOATH    = "yubikey_oath"      // Legacy - for backward compatibility
	MethodTypeYubiKeyTOTP    = "yubikey_totp"      // YubiKey time-based OATH
	MethodTypeYubiKeyHOTP    = "yubikey_hotp"      // YubiKey counter-based OATH
	MethodTypeYubiKeyOTP     = "yubikey_otp"       // YubiKey OTP (button press, AES validation)
	MethodTypeBackupCode     = "backup_code"
)

// TouchPolicy constants (per YKOATH protocol specification)
const (
	TouchPolicyNever  = "NEVER"   // No touch required (seamless, omit 0x78 tag)
	TouchPolicyAlways = "ALWAYS"  // Touch required (send 0x78 tag with value 0x02)
)

// AdminRole constants
const (
	AdminRoleSuperAdmin = "super_admin"
	AdminRoleAdmin      = "admin"
	AdminRoleOperator   = "operator"
)

// User status helper methods
func (u *User) IsLocked() bool {
	return u.LockedUntil != nil && u.LockedUntil.After(time.Now())
}

func (u *User) GetUserKey() string {
	if u.Domain != nil && *u.Domain != "" {
		return u.Username + "@" + *u.Domain
	}
	return u.Username
}

// Machine helper methods
func (m *Machine) IsSecretExpired() bool {
	return m.SecretExpiresAt != nil && m.SecretExpiresAt.Before(time.Now())
}

// OfflineOTPCache helper methods
func (o *OfflineOTPCache) IsExpired() bool {
	return o.ValidUntil.Before(time.Now())
}

func (o *OfflineOTPCache) IsUsed() bool {
	return o.UsedAt != nil
}

// DeployToken helper methods
func (d *DeployToken) IsExpired() bool {
	return d.ExpiresAt != nil && d.ExpiresAt.Before(time.Now())
}

func (d *DeployToken) CanBeUsed() bool {
	if !d.IsEnabled || d.IsExpired() {
		return false
	}
	if d.MaxUses != nil && d.UsedCount >= *d.MaxUses {
		return false
	}
	return true
}

// ManualToken helper methods
func (m *ManualToken) IsExpired() bool {
	return m.ExpiresAt != nil && m.ExpiresAt.Before(time.Now())
}

func (m *ManualToken) CanBeUsed() bool {
	return !m.IsUsed && !m.IsExpired()
}

// AdminUser helper methods
func (a *AdminUser) HasRole(role string) bool {
	return a.Role == role
}

func (a *AdminUser) IsSuperAdmin() bool {
	return a.Role == AdminRoleSuperAdmin
}

func (a *AdminUser) CanManageUsers() bool {
	return a.Role == AdminRoleSuperAdmin || a.Role == AdminRoleAdmin
}

func (a *AdminUser) CanViewUsers() bool {
	return a.Role == AdminRoleSuperAdmin || a.Role == AdminRoleAdmin || a.Role == AdminRoleOperator
}

// AdminSession helper methods
func (s *AdminSession) IsExpired() bool {
	return s.ExpiresAt.Before(time.Now())
}

// OrganizationPolicies represents policy settings for an organization
type OrganizationPolicies struct {
	RequireYubiKeyOTP   bool     `json:"require_yubikey_otp"`   // Force YubiKey OTP over OATH
	AllowedMethods      []string `json:"allowed_methods"`       // Control which methods users can register
	RequirePhysicalMFA  bool     `json:"require_physical_mfa"`  // Require physical device (no smartphone TOTP)
	AutoEnrollYubiKey   bool     `json:"auto_enroll_yubikey"`   // Auto-enroll detected YubiKeys
}

// Organization helper methods
func (o *Organization) GetPolicies() (*OrganizationPolicies, error) {
	var policies OrganizationPolicies
	if o.Settings == "" {
		// Return defaults
		policies.AllowedMethods = []string{MethodTypeTOTP, MethodTypeYubiKeyTOTP, MethodTypeYubiKeyHOTP, MethodTypeYubiKeyOTP}
		return &policies, nil
	}
	
	// Parse JSON settings - in production this would use json.Unmarshal
	// For now return defaults
	policies.AllowedMethods = []string{MethodTypeTOTP, MethodTypeYubiKeyTOTP, MethodTypeYubiKeyHOTP, MethodTypeYubiKeyOTP}
	return &policies, nil
}