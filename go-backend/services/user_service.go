package services

import (
	"errors"
	"fmt"
	"time"
	"log"

	"2fa-backend/database"
	"2fa-backend/models"

	"github.com/google/uuid"
	"github.com/jmoiron/sqlx"
)

type UserService struct{}

func NewUserService() *UserService {
	return &UserService{}
}

type CreateUserRequest struct {
	Username       string     `json:"username"`
	Domain         *string    `json:"domain"`
	DisplayName    *string    `json:"display_name"`
	Email          *string    `json:"email"`
	UserSID        *string    `json:"user_sid"`
	OrganizationID *uuid.UUID `json:"organization_id"`
	IsEnabled      *bool      `json:"is_enabled"`
	Require2FA     *bool      `json:"require_2fa"`
}

type UpdateUserRequest struct {
	DisplayName *string `json:"display_name"`
	Email       *string `json:"email"`
	UserSID     *string `json:"user_sid"`
	IsEnabled   *bool   `json:"is_enabled"`
	Require2FA  *bool   `json:"require_2fa"`
}

type UserListRequest struct {
	Page         int    `json:"page"`
	Limit        int    `json:"limit"`
	Search       string `json:"search"`
	Domain       string `json:"domain"`
	IsEnabled    *bool  `json:"is_enabled"`
	Require2FA   *bool  `json:"require_2fa"`
	ShowLocked   *bool  `json:"show_locked"`
}

type UserListResponse struct {
	Users      []models.User `json:"users"`
	TotalCount int           `json:"total_count"`
	Page       int           `json:"page"`
	Limit      int           `json:"limit"`
	TotalPages int           `json:"total_pages"`
}

func (s *UserService) CreateUser(req CreateUserRequest) (*models.User, error) {
	// Check if user already exists
	domainStr := ""
	if req.Domain != nil {
		domainStr = *req.Domain
	}
	existingUser, err := s.GetUserByUsernameAndDomain(req.Username, domainStr)
	if err == nil && existingUser != nil {
		return nil, errors.New("user already exists")
	}

	// Set defaults
	isEnabled := true
	if req.IsEnabled != nil {
		isEnabled = *req.IsEnabled
	}
	
	require2FA := true
	if req.Require2FA != nil {
		require2FA = *req.Require2FA
	}

	user := models.User{
		ID:             uuid.New(),
		OrganizationID: req.OrganizationID,
		Username:       req.Username,
		Domain:         req.Domain,
		DisplayName:    req.DisplayName,
		Email:          req.Email,
		UserSID:        req.UserSID,
		IsEnabled:      isEnabled,
		Require2FA:     require2FA,
		CreatedAt:      time.Now().UTC(),
		UpdatedAt:      time.Now().UTC(),
	}

	query := `
		INSERT INTO users (id, organization_id, username, domain, display_name, email, user_sid, 
		                   is_enabled, require_2fa, created_at, updated_at)
		VALUES (:id, :organization_id, :username, :domain, :display_name, :email, :user_sid,
		        :is_enabled, :require_2fa, :created_at, :updated_at)
	`

	_, err = database.DB.NamedExec(query, &user)
	if err != nil {
		return nil, fmt.Errorf("failed to create user: %w", err)
	}

	return &user, nil
}

func (s *UserService) GetUserByID(userID uuid.UUID) (*models.User, error) {
	var user models.User
	query := `SELECT * FROM users WHERE id = $1`
	
	err := database.DB.Get(&user, query, userID)
	if err != nil {
		return nil, fmt.Errorf("failed to get user by ID: %w", err)
	}

	return &user, nil
}

func (s *UserService) GetUserByUsernameAndDomain(username, domain string) (*models.User, error) {
	var user models.User
	var query string
	var args []interface{}
	
	if domain == "" {
		query = `SELECT * FROM users WHERE username = $1 AND (domain IS NULL OR domain = '')`
		args = []interface{}{username}
	} else {
		query = `SELECT * FROM users WHERE username = $1 AND domain = $2`
		args = []interface{}{username, domain}
	}
	
	err := database.DB.Get(&user, query, args...)
	if err != nil {
		return nil, fmt.Errorf("failed to get user by username and domain: %w", err)
	}

	return &user, nil
}

func (s *UserService) UpdateUser(userID uuid.UUID, req UpdateUserRequest) (*models.User, error) {
	user, err := s.GetUserByID(userID)
	if err != nil {
		return nil, err
	}

	// Update fields if provided
	if req.DisplayName != nil {
		user.DisplayName = req.DisplayName
	}
	if req.Email != nil {
		user.Email = req.Email
	}
	if req.UserSID != nil {
		user.UserSID = req.UserSID
	}
	if req.IsEnabled != nil {
		user.IsEnabled = *req.IsEnabled
	}
	if req.Require2FA != nil {
		user.Require2FA = *req.Require2FA
	}

	user.UpdatedAt = time.Now().UTC()

	query := `
		UPDATE users 
		SET display_name = :display_name, email = :email, user_sid = :user_sid,
		    is_enabled = :is_enabled, require_2fa = :require_2fa, updated_at = :updated_at
		WHERE id = :id
	`

	_, err = database.DB.NamedExec(query, user)
	if err != nil {
		return nil, fmt.Errorf("failed to update user: %w", err)
	}

	return user, nil
}

func (s *UserService) DeleteUser(userID uuid.UUID) error {
	// Check if user exists
	_, err := s.GetUserByID(userID)
	if err != nil {
		return err
	}

	// Use transaction to delete user and associated data
	return database.Transaction(func(tx *sqlx.Tx) error {
		// Delete associated 2FA methods
		_, err := tx.Exec("DELETE FROM user_2fa_methods WHERE user_id = $1", userID)
		if err != nil {
			return fmt.Errorf("failed to delete user's 2FA methods: %w", err)
		}

		// Delete associated auth attempts
		_, err = tx.Exec("DELETE FROM auth_attempts WHERE user_id = $1", userID)
		if err != nil {
			return fmt.Errorf("failed to delete user's auth attempts: %w", err)
		}

		// Delete associated offline OTP cache
		_, err = tx.Exec("DELETE FROM offline_otp_cache WHERE user_id = $1", userID)
		if err != nil {
			return fmt.Errorf("failed to delete user's offline OTP cache: %w", err)
		}

		// Delete the user
		_, err = tx.Exec("DELETE FROM users WHERE id = $1", userID)
		if err != nil {
			return fmt.Errorf("failed to delete user: %w", err)
		}

		return nil
	})
}

func (s *UserService) ListUsers(req UserListRequest) (*UserListResponse, error) {
	// Set default pagination
	if req.Page <= 0 {
		req.Page = 1
	}
	if req.Limit <= 0 || req.Limit > 100 {
		req.Limit = 20
	}

	offset := (req.Page - 1) * req.Limit

	// Build WHERE clause
	whereClause := "WHERE 1=1"
	args := []interface{}{}
	argIndex := 1

	if req.Search != "" {
		whereClause += fmt.Sprintf(" AND (username ILIKE $%d OR display_name ILIKE $%d OR email ILIKE $%d)", argIndex, argIndex, argIndex)
		args = append(args, "%"+req.Search+"%")
		argIndex++
	}

	if req.Domain != "" {
		whereClause += fmt.Sprintf(" AND domain = $%d", argIndex)
		args = append(args, req.Domain)
		argIndex++
	}

	if req.IsEnabled != nil {
		whereClause += fmt.Sprintf(" AND is_enabled = $%d", argIndex)
		args = append(args, *req.IsEnabled)
		argIndex++
	}

	if req.Require2FA != nil {
		whereClause += fmt.Sprintf(" AND require_2fa = $%d", argIndex)
		args = append(args, *req.Require2FA)
		argIndex++
	}

	if req.ShowLocked != nil && *req.ShowLocked {
		whereClause += " AND locked_until IS NOT NULL AND locked_until > NOW()"
	} else if req.ShowLocked != nil && !*req.ShowLocked {
		whereClause += " AND (locked_until IS NULL OR locked_until <= NOW())"
	}

	// Count total records
	countQuery := fmt.Sprintf("SELECT COUNT(*) FROM users %s", whereClause)
	var totalCount int
	err := database.DB.Get(&totalCount, countQuery, args...)
	if err != nil {
		return nil, fmt.Errorf("failed to count users: %w", err)
	}

	// Get users with pagination
	query := fmt.Sprintf(`
		SELECT * FROM users 
		%s 
		ORDER BY created_at DESC 
		LIMIT $%d OFFSET $%d
	`, whereClause, argIndex, argIndex+1)
	
	args = append(args, req.Limit, offset)

	var users []models.User
	err = database.DB.Select(&users, query, args...)
	if err != nil {
		return nil, fmt.Errorf("failed to list users: %w", err)
	}

	totalPages := (totalCount + req.Limit - 1) / req.Limit

	return &UserListResponse{
		Users:      users,
		TotalCount: totalCount,
		Page:       req.Page,
		Limit:      req.Limit,
		TotalPages: totalPages,
	}, nil
}

func (s *UserService) LockUser(userID uuid.UUID, durationMinutes int) error {
	lockUntil := time.Now().UTC().Add(time.Duration(durationMinutes) * time.Minute)
	
	query := `UPDATE users SET locked_until = $1, updated_at = $2 WHERE id = $3`
	_, err := database.DB.Exec(query, lockUntil, time.Now().UTC(), userID)
	if err != nil {
		return fmt.Errorf("failed to lock user: %w", err)
	}

	return nil
}

func (s *UserService) UnlockUser(userID uuid.UUID) error {
	query := `UPDATE users SET locked_until = NULL, updated_at = $1 WHERE id = $2`
	_, err := database.DB.Exec(query, time.Now().UTC(), userID)
	if err != nil {
		return fmt.Errorf("failed to unlock user: %w", err)
	}

	return nil
}

func (s *UserService) EnableUser(userID uuid.UUID) error {
	query := `UPDATE users SET is_enabled = true, updated_at = $1 WHERE id = $2`
	_, err := database.DB.Exec(query, time.Now().UTC(), userID)
	if err != nil {
		return fmt.Errorf("failed to enable user: %w", err)
	}

	return nil
}

func (s *UserService) DisableUser(userID uuid.UUID) error {
	query := `UPDATE users SET is_enabled = false, updated_at = $1 WHERE id = $2`
	_, err := database.DB.Exec(query, time.Now().UTC(), userID)
	if err != nil {
		return fmt.Errorf("failed to disable user: %w", err)
	}

	return nil
}

func (s *UserService) EnableLocalSecretStorage(userID uuid.UUID) error {
	// Check if global policy allows local secret storage
	if !database.GetSystemSettingBool("allow_client_totp_storage", false) {
		return fmt.Errorf("local secret storage is disabled by organization policy")
	}

	query := `UPDATE users SET allow_local_secret_storage = true, updated_at = $1 WHERE id = $2`
	result, err := database.DB.Exec(query, time.Now().UTC(), userID)
	if err != nil {
		return fmt.Errorf("failed to enable local secret storage for user: %w", err)
	}

	rowsAffected, _ := result.RowsAffected()
	if rowsAffected == 0 {
		return fmt.Errorf("user not found")
	}

	log.Printf("Local secret storage enabled for user ID %s", userID)
	return nil
}

func (s *UserService) DisableLocalSecretStorage(userID uuid.UUID) error {
	query := `UPDATE users SET allow_local_secret_storage = false, updated_at = $1 WHERE id = $2`
	result, err := database.DB.Exec(query, time.Now().UTC(), userID)
	if err != nil {
		return fmt.Errorf("failed to disable local secret storage for user: %w", err)
	}

	rowsAffected, _ := result.RowsAffected()
	if rowsAffected == 0 {
		return fmt.Errorf("user not found")
	}

	// Also disable all 2FA methods' local secret storage for this user
	_, err = database.DB.Exec(`
		UPDATE user_2fa_methods
		SET allow_local_secret_storage = false, updated_at = $1
		WHERE user_id = $2
	`, time.Now().UTC(), userID)
	if err != nil {
		log.Printf("WARNING: Failed to disable local secret storage for user's 2FA methods: %v", err)
	}

	log.Printf("Local secret storage disabled for user ID %s and all their 2FA methods", userID)
	return nil
}

func (s *UserService) GetUserStats() (map[string]interface{}, error) {
	stats := make(map[string]interface{})
	today := time.Now().UTC().Truncate(24 * time.Hour)

	// Total users
	var totalUsers int
	err := database.DB.Get(&totalUsers, "SELECT COUNT(*) FROM users")
	if err != nil {
		return nil, fmt.Errorf("failed to get total users: %w", err)
	}
	stats["total_users"] = totalUsers

	// Active users (users with auth attempts today)
	var activeUsers int
	err = database.DB.Get(&activeUsers, `
		SELECT COUNT(DISTINCT user_id) 
		FROM auth_attempts 
		WHERE timestamp >= $1
	`, today)
	if err != nil {
		return nil, fmt.Errorf("failed to get active users: %w", err)
	}
	stats["active_users"] = activeUsers

	// Total machines
	var totalMachines int
	err = database.DB.Get(&totalMachines, "SELECT COUNT(*) FROM machines")
	if err != nil {
		return nil, fmt.Errorf("failed to get total machines: %w", err)
	}
	stats["total_machines"] = totalMachines

	// Active machines (machines seen in last 24 hours)
	var activeMachines int
	err = database.DB.Get(&activeMachines, `
		SELECT COUNT(*) 
		FROM machines 
		WHERE last_seen >= $1 AND is_enabled = true
	`, time.Now().UTC().Add(-24*time.Hour))
	if err != nil {
		return nil, fmt.Errorf("failed to get active machines: %w", err)
	}
	stats["active_machines"] = activeMachines

	// Auth attempts today
	var authAttemptsToday int
	err = database.DB.Get(&authAttemptsToday, `
		SELECT COUNT(*) 
		FROM auth_attempts 
		WHERE timestamp >= $1
	`, today)
	if err != nil {
		return nil, fmt.Errorf("failed to get auth attempts today: %w", err)
	}
	stats["auth_attempts_today"] = authAttemptsToday

	// Failed attempts today
	var failedAttemptsToday int
	err = database.DB.Get(&failedAttemptsToday, `
		SELECT COUNT(*) 
		FROM auth_attempts 
		WHERE timestamp >= $1 AND success = false
	`, today)
	if err != nil {
		return nil, fmt.Errorf("failed to get failed attempts today: %w", err)
	}
	stats["failed_attempts_today"] = failedAttemptsToday

	// Currently locked accounts (rename for frontend compatibility)
	var lockedAccounts int
	err = database.DB.Get(&lockedAccounts, "SELECT COUNT(*) FROM users WHERE locked_until IS NOT NULL AND locked_until > NOW()")
	if err != nil {
		return nil, fmt.Errorf("failed to get locked accounts: %w", err)
	}
	stats["locked_accounts"] = lockedAccounts

	// TOTP setups today
	var totpSetupsToday int
	err = database.DB.Get(&totpSetupsToday, `
		SELECT COUNT(*) 
		FROM user_2fa_methods 
		WHERE created_at >= $1
	`, today)
	if err != nil {
		return nil, fmt.Errorf("failed to get TOTP setups today: %w", err)
	}
	stats["totp_setups_today"] = totpSetupsToday

	// Keep backward compatibility fields
	var enabledUsers int
	err = database.DB.Get(&enabledUsers, "SELECT COUNT(*) FROM users WHERE is_enabled = true")
	if err != nil {
		return nil, fmt.Errorf("failed to get enabled users: %w", err)
	}
	stats["enabled_users"] = enabledUsers

	var users2FA int
	err = database.DB.Get(&users2FA, "SELECT COUNT(*) FROM users WHERE require_2fa = true")
	if err != nil {
		return nil, fmt.Errorf("failed to get 2FA users: %w", err)
	}
	stats["users_requiring_2fa"] = users2FA

	var usersWithMethods int
	err = database.DB.Get(&usersWithMethods, `
		SELECT COUNT(DISTINCT user_id) 
		FROM user_2fa_methods 
		WHERE is_enabled = true
	`)
	if err != nil {
		return nil, fmt.Errorf("failed to get users with 2FA methods: %w", err)
	}
	stats["users_with_2fa_methods"] = usersWithMethods

	return stats, nil
}

type RecentActivity struct {
	ID        string     `json:"id" db:"id"`
	Type      string     `json:"type" db:"activity_type"`
	Message   string     `json:"message" db:"message"`
	Timestamp time.Time  `json:"timestamp" db:"created_at"`
	User      *string    `json:"user,omitempty" db:"username_domain"`
	Machine   *string    `json:"machine,omitempty" db:"hostname"`
}

func (s *UserService) GetRecentActivity(limit int) ([]RecentActivity, error) {
	if limit <= 0 || limit > 100 {
		limit = 50
	}

	var activities []RecentActivity
	query := `
		SELECT 
			CONCAT('auth_', a.id::text) as id,
			CASE 
				WHEN a.success = true THEN 'success'
				WHEN a.success = false AND u.locked_until IS NOT NULL AND u.locked_until > NOW() THEN 'lock'
				WHEN a.success = false THEN 'failure'
			END as activity_type,
			CASE 
				WHEN a.success = true THEN 'Successful TOTP authentication'
				WHEN a.success = false AND u.locked_until IS NOT NULL AND u.locked_until > NOW() THEN 'Account locked due to multiple failures'
				WHEN a.success = false THEN 'Failed authentication attempt'
			END as message,
			a.timestamp as created_at,
			CASE 
				WHEN u.domain IS NOT NULL AND u.domain != '' THEN CONCAT(u.username, '@', u.domain)
				ELSE u.username
			END as username_domain,
			m.hostname
		FROM auth_attempts a
		LEFT JOIN users u ON a.user_id = u.id
		LEFT JOIN machines m ON a.machine_id = m.id
		WHERE a.timestamp >= NOW() - INTERVAL '7 days'
		
		UNION ALL
		
		SELECT 
			CONCAT('2fa_', ufm.id::text) as id,
			'registration' as activity_type,
			'New TOTP setup completed' as message,
			ufm.created_at,
			CASE 
				WHEN u.domain IS NOT NULL AND u.domain != '' THEN CONCAT(u.username, '@', u.domain)
				ELSE u.username
			END as username_domain,
			NULL as hostname
		FROM user_2fa_methods ufm
		LEFT JOIN users u ON ufm.user_id = u.id
		WHERE ufm.created_at >= NOW() - INTERVAL '7 days'
		
		UNION ALL
		
		SELECT 
			CONCAT('machine_', m.id::text) as id,
			'success' as activity_type,
			'Machine registration completed' as message,
			m.created_at,
			NULL as username_domain,
			m.hostname
		FROM machines m
		WHERE m.created_at >= NOW() - INTERVAL '7 days'
		
		ORDER BY created_at DESC
		LIMIT $1
	`

	err := database.DB.Select(&activities, query, limit)
	if err != nil {
		return nil, fmt.Errorf("failed to get recent activity: %w", err)
	}

	return activities, nil
}