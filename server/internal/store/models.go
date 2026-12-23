package store

import (
	"strings"
	"time"
)

// Tenant kinds.
const (
	TenantDefault  = "default"  // the only tenant in single mode
	TenantCustomer = "customer" // a customer tenant in multi mode
	TenantPlatform = "platform" // holds platform admins in multi mode
)

type Tenant struct {
	ID        string    `db:"id"`
	Slug      string    `db:"slug"`
	Name      string    `db:"name"`
	Kind      string    `db:"kind"`
	Enabled   bool      `db:"enabled"`
	DataKey   string    `db:"data_key"` // tenant data key, encrypted with the master key
	Settings  string    `db:"settings"` // JSON, see app.Settings
	CreatedAt time.Time `db:"created_at"`
	UpdatedAt time.Time `db:"updated_at"`
}

// TenantStats is a tenant with usage counters for the platform console.
type TenantStats struct {
	Tenant
	UserCount    int `db:"user_count"`
	MachineCount int `db:"machine_count"`
}

// Admin roles.
const (
	RoleOwner         = "owner"
	RoleAdmin         = "admin"
	RoleViewer        = "viewer"
	RolePlatformAdmin = "platform_admin"
	// RoleMember is an account in multi mode that is not a platform
	// administrator: it manages the tenants admin_tenants gives it, each
	// with its own role there.
	RoleMember = "member"
)

// AdminTenant is an administrator's access to a customer tenant (multi mode).
type AdminTenant struct {
	AdminID  string `db:"admin_id"`
	TenantID string `db:"tenant_id"`
	Role     string `db:"role"`
	Slug     string `db:"slug"`
	Name     string `db:"name"`
	Enabled  bool   `db:"enabled"`
}

// TenantAdmin is an administrator with access to one tenant: their role there,
// and on how many other tenants they have access.
type TenantAdmin struct {
	Admin
	TenantRole   string `db:"tenant_role"`
	OtherTenants int    `db:"other_tenants"`
}

type Admin struct {
	ID           string  `db:"id"`
	TenantID     string  `db:"tenant_id"`
	Email        string  `db:"email"`
	EmailNorm    string  `db:"email_norm"`
	Name         string  `db:"name"`
	Role         string  `db:"role"`
	PasswordHash string  `db:"password_hash"`
	MFASecret    *string `db:"mfa_secret"` // encrypted
	MFAEnabled   bool    `db:"mfa_enabled"`
	MFALastStep  int64   `db:"mfa_last_step"`
	// Wrong authenticator codes since the last right one, and the lock they caused.
	MFAFailedAttempts int        `db:"mfa_failed_attempts"`
	MFALockedUntil    *time.Time `db:"mfa_locked_until"`
	Disabled          bool       `db:"disabled"`
	LastLoginAt       *time.Time `db:"last_login_at"`
	CreatedAt         time.Time  `db:"created_at"`
	UpdatedAt         time.Time  `db:"updated_at"`
}

type Session struct {
	ID        string `db:"id"`
	TokenHash string `db:"token_hash"`
	AdminID   string `db:"admin_id"`
	TenantID  string `db:"tenant_id"`
	// ActiveTenantID is the tenant the console shows (multi mode); nil: none.
	ActiveTenantID *string   `db:"active_tenant_id"`
	MFAPending     bool      `db:"mfa_pending"`
	IP             string    `db:"ip"`
	UserAgent      string    `db:"user_agent"`
	CreatedAt      time.Time `db:"created_at"`
	LastSeenAt     time.Time `db:"last_seen_at"`
	ExpiresAt      time.Time `db:"expires_at"`
}

// User sources.
const (
	SourceManual      = "manual"
	SourceWorkstation = "workstation"
	SourceLDAP        = "ldap"
	SourceEntra       = "entra"
)

// Account types: how Windows identifies the account.
const (
	AccountDomain = "domain" // Active Directory; one user on every machine
	AccountEntra  = "entra"  // Microsoft Entra ID; one user on every machine
	AccountLocal  = "local"  // exists on one machine only; one user per machine
)

type User struct {
	ID                      string     `db:"id"`
	TenantID                string     `db:"tenant_id"`
	Username                string     `db:"username"`
	Domain                  string     `db:"domain"` // for local accounts: the machine's name
	UsernameNorm            string     `db:"username_norm"`
	DomainNorm              string     `db:"domain_norm"`
	AccountType             string     `db:"account_type"`
	MachineID               *string    `db:"machine_id"` // local accounts only
	SID                     string     `db:"sid"`        // Windows SID of the account; "" until known
	EntraSID                string     `db:"entra_sid"`  // SID of the Entra ID account (S-1-12-1-...); "" until known
	DisplayName             string     `db:"display_name"`
	Email                   string     `db:"email"`
	Source                  string     `db:"source"`
	ExternalID              *string    `db:"external_id"`
	Enabled                 bool       `db:"enabled"`
	MFAExempt               bool       `db:"mfa_exempt"`
	FailedAttempts          int        `db:"failed_attempts"`
	LockedUntil             *time.Time `db:"locked_until"`
	EnrollmentCodeHash      *string    `db:"enrollment_code_hash"`
	EnrollmentCodeExpiresAt *time.Time `db:"enrollment_code_expires_at"`
	LastLoginAt             *time.Time `db:"last_login_at"`
	CreatedAt               time.Time  `db:"created_at"`
	UpdatedAt               time.Time  `db:"updated_at"`
}

// UserWithCounts adds method counters used by list views.
type UserWithCounts struct {
	User
	ActiveMethods int `db:"active_methods"`
	MethodCount   int `db:"method_count"`
}

// Key returns DOMAIN\username (MACHINE\username for local accounts).
func (u *User) Key() string {
	if u.Domain == "" {
		return u.Username
	}
	return u.Domain + `\` + u.Username
}

// IsEntraSID reports whether sid belongs to an Entra ID account.
func IsEntraSID(sid string) bool { return strings.HasPrefix(strings.ToUpper(sid), "S-1-12-1-") }

// SIDLike returns the user's SID of the same kind as sid (Entra ID or Windows).
func (u *User) SIDLike(sid string) string {
	if IsEntraSID(sid) {
		return u.EntraSID
	}
	return u.SID
}

// IsLocked reports whether the user is locked out at time now.
func (u *User) IsLocked(now time.Time) bool {
	return u.LockedUntil != nil && u.LockedUntil.After(now)
}

// Method types.
const (
	MethodTOTP        = "totp"
	MethodYubiKeyTOTP = "yubikey_totp"
	MethodYubiKeyHOTP = "yubikey_hotp"
	MethodYubiKeyOTP  = "yubikey_otp"
	// MethodMicrosoft is Microsoft's own MFA. Policies allow it like the
	// others, but nobody enrolls it here: no mfa_methods row has this type.
	MethodMicrosoft = "microsoft"
)

// Method statuses.
const (
	MethodPending  = "pending"
	MethodActive   = "active"
	MethodDisabled = "disabled"
)

type Method struct {
	ID               string     `db:"id"`
	TenantID         string     `db:"tenant_id"`
	UserID           string     `db:"user_id"`
	Type             string     `db:"type"`
	Name             string     `db:"name"`
	Status           string     `db:"status"`
	IsPrimary        bool       `db:"is_primary"`
	AllowOffline     bool       `db:"allow_offline"`
	TouchPolicy      string     `db:"touch_policy"`
	Secret           string     `db:"secret"`             // encrypted
	YubiKeyPrivateID *string    `db:"yubikey_private_id"` // encrypted
	YubiKeyPublicID  *string    `db:"yubikey_public_id"`
	YubiKeySlot      *int       `db:"yubikey_slot"`
	Counter          int64      `db:"counter"`
	SessionCounter   int64      `db:"session_counter"`
	LastStep         int64      `db:"last_step"`
	CreatedBy        string     `db:"created_by"`
	CreatedAt        time.Time  `db:"created_at"`
	UpdatedAt        time.Time  `db:"updated_at"`
	VerifiedAt       *time.Time `db:"verified_at"`
	LastUsedAt       *time.Time `db:"last_used_at"`
}

type EnrollmentToken struct {
	ID        string     `db:"id"`
	TenantID  string     `db:"tenant_id"`
	Name      string     `db:"name"`
	TokenHash string     `db:"token_hash"`
	Prefix    string     `db:"prefix"`
	MaxUses   *int       `db:"max_uses"`
	Uses      int        `db:"uses"`
	ExpiresAt *time.Time `db:"expires_at"`
	Enabled   bool       `db:"enabled"`
	CreatedBy string     `db:"created_by"`
	CreatedAt time.Time  `db:"created_at"`
}

// Usable reports whether the token can register another machine at now.
func (t *EnrollmentToken) Usable(now time.Time) bool {
	if !t.Enabled {
		return false
	}
	if t.ExpiresAt != nil && !t.ExpiresAt.After(now) {
		return false
	}
	if t.MaxUses != nil && t.Uses >= *t.MaxUses {
		return false
	}
	return true
}

type Machine struct {
	ID                string     `db:"id"`
	TenantID          string     `db:"tenant_id"`
	MachineGUID       string     `db:"machine_guid"`
	Hostname          string     `db:"hostname"`
	OSVersion         string     `db:"os_version"`
	ClientVersion     string     `db:"client_version"`
	IPAddress         string     `db:"ip_address"`
	SecretHash        string     `db:"secret_hash"`
	Enabled           bool       `db:"enabled"`
	Notes             string     `db:"notes"`
	RegisteredVia     string     `db:"registered_via"`
	EnrollmentTokenID *string    `db:"enrollment_token_id"`
	TPMAvailable      bool       `db:"tpm_available"`
	ClockSkewSeconds  *int64     `db:"clock_skew_seconds"` // machine clock minus server clock; nil until the client reports its time
	RecoveryCodeAt    *time.Time `db:"recovery_code_at"`   // when the machine confirmed the recovery code it has; nil without one
	LastSeenAt        *time.Time `db:"last_seen_at"`
	CreatedAt         time.Time  `db:"created_at"`
	UpdatedAt         time.Time  `db:"updated_at"`
	// Updates of the client, see migration 00009
	UpdateCheckedAt     *time.Time `db:"update_checked_at"`
	UpdateRequestedAt   *time.Time `db:"update_requested_at"`
	UpdateFailedAt      *time.Time `db:"update_failed_at"`
	UpdateFailedVersion string     `db:"update_failed_version"`
	UpdateError         string     `db:"update_error"`
}

// RecoveryCode replaces the second factor for one sign-in at a machine.
type RecoveryCode struct {
	ID          string     `db:"id"`
	TenantID    string     `db:"tenant_id"`
	MachineID   string     `db:"machine_id"`
	Code        string     `db:"code"` // encrypted
	CreatedAt   time.Time  `db:"created_at"`
	ConfirmedAt *time.Time `db:"confirmed_at"` // the machine has it
	ShownAt     *time.Time `db:"shown_at"`     // first shown in the console
}

type OfflineGrant struct {
	ID              string     `db:"id"`
	TenantID        string     `db:"tenant_id"`
	UserID          string     `db:"user_id"`
	MachineID       string     `db:"machine_id"`
	MethodID        string     `db:"method_id"`
	TPMProtected    bool       `db:"tpm_protected"`
	GrantedAt       time.Time  `db:"granted_at"`
	RevokedAt       *time.Time `db:"revoked_at"`
	MachineHostname string     `db:"machine_hostname"` // joined
}

type AuditEvent struct {
	ID          string    `db:"id"`
	TenantID    string    `db:"tenant_id"`
	At          time.Time `db:"at"`
	Type        string    `db:"type"`
	Outcome     string    `db:"outcome"`
	ActorType   string    `db:"actor_type"`
	ActorID     *string   `db:"actor_id"`
	ActorName   string    `db:"actor_name"`
	UserID      *string   `db:"user_id"`
	UserName    *string   `db:"user_name"`
	MachineID   *string   `db:"machine_id"`
	MachineName *string   `db:"machine_name"`
	IP          *string   `db:"ip"`
	Message     string    `db:"message"`
	Details     string    `db:"details"` // JSON object
}

type DirectoryConfig struct {
	TenantID        string    `db:"tenant_id"`
	Provider        string    `db:"provider"`
	Enabled         bool      `db:"enabled"`
	IntervalMinutes int       `db:"interval_minutes"`
	DisableMissing  bool      `db:"disable_missing"`
	Config          string    `db:"config"` // JSON: ldap/entra settings without secrets
	Secret          *string   `db:"secret"` // encrypted
	UpdatedAt       time.Time `db:"updated_at"`
}

// Ways to have Microsoft ask for the second factor.
const (
	MicrosoftPhone = "phone" // a sign-in at Microsoft on the user's phone
	MicrosoftNPS   = "nps"   // a Network Policy Server with Microsoft's MFA extension
)

// MicrosoftMFAConfig is how a tenant uses Microsoft MFA.
type MicrosoftMFAConfig struct {
	TenantID       string    `db:"tenant_id"`
	Enabled        bool      `db:"enabled"`
	Mode           string    `db:"mode"`
	EntraTenantID  string    `db:"entra_tenant_id"` // of the app registration (phone)
	ClientID       string    `db:"client_id"`
	Server         string    `db:"server"` // host:port (nps, like the rest)
	TimeoutSeconds int       `db:"timeout_seconds"`
	AllowUnsigned  bool      `db:"allow_unsigned"`
	Secret         *string   `db:"secret"` // encrypted
	UpdatedAt      time.Time `db:"updated_at"`
}

type DirectoryRun struct {
	ID         string     `db:"id"`
	TenantID   string     `db:"tenant_id"`
	Status     string     `db:"status"`
	Trigger    string     `db:"trigger_type"`
	StartedAt  time.Time  `db:"started_at"`
	FinishedAt *time.Time `db:"finished_at"`
	Created    int        `db:"created"`
	Updated    int        `db:"updated"`
	Disabled   int        `db:"disabled"`
	Errors     string     `db:"errors"` // JSON array of strings
}
