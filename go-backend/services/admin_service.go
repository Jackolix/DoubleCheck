package services

import (
	"errors"
	"fmt"
	"time"

	"2fa-backend/database"
	"2fa-backend/models"

	"github.com/golang-jwt/jwt/v5"
	"github.com/google/uuid"
	"golang.org/x/crypto/bcrypt"
)

type AdminService struct {
	jwtSecret []byte
}

func NewAdminService() *AdminService {
	// In production, this should come from environment variables
	jwtSecret := database.GetEnvOrDefault("JWT_SECRET", "your-super-secret-jwt-key-change-in-production")
	return &AdminService{
		jwtSecret: []byte(jwtSecret),
	}
}

type AdminLoginRequest struct {
	Username string `json:"username"`
	Password string `json:"password"`
}

type AdminLoginResponse struct {
	Success   bool            `json:"success"`
	Message   string          `json:"message"`
	Token     *string         `json:"token,omitempty"`
	ExpiresAt *time.Time      `json:"expires_at,omitempty"`
	Admin     *models.AdminUser `json:"admin,omitempty"`
}

type CreateAdminRequest struct {
	Username string `json:"username"`
	Email    string `json:"email"`
	Password string `json:"password"`
	Role     string `json:"role"`
}

type UpdateAdminRequest struct {
	Email     *string `json:"email"`
	Role      *string `json:"role"`
	IsEnabled *bool   `json:"is_enabled"`
}

type ChangePasswordRequest struct {
	CurrentPassword string `json:"current_password"`
	NewPassword     string `json:"new_password"`
}

type JWTClaims struct {
	AdminID   string `json:"admin_id"`
	Username  string `json:"username"`
	Role      string `json:"role"`
	IsEnabled bool   `json:"is_enabled"`
	jwt.RegisteredClaims
}

func (s *AdminService) CreateAdmin(req CreateAdminRequest) (*models.AdminUser, error) {
	// Validate role
	if req.Role != models.AdminRoleSuperAdmin && req.Role != models.AdminRoleAdmin && req.Role != models.AdminRoleOperator {
		return nil, errors.New("invalid role")
	}

	// Check if admin already exists
	existingAdmin, err := s.GetAdminByUsername(req.Username)
	if err == nil && existingAdmin != nil {
		return nil, errors.New("admin user already exists")
	}

	// Hash password
	hashedPassword, err := bcrypt.GenerateFromPassword([]byte(req.Password), bcrypt.DefaultCost)
	if err != nil {
		return nil, fmt.Errorf("failed to hash password: %w", err)
	}

	admin := models.AdminUser{
		ID:           uuid.New(),
		Username:     req.Username,
		Email:        req.Email,
		PasswordHash: string(hashedPassword),
		Role:         req.Role,
		IsEnabled:    true,
		CreatedAt:    time.Now().UTC(),
		UpdatedAt:    time.Now().UTC(),
	}

	query := `
		INSERT INTO admin_users (id, username, email, password_hash, role, is_enabled, created_at, updated_at)
		VALUES ($1, $2, $3, $4, $5, $6, $7, $8)
	`

	_, err = database.DB.Exec(query, admin.ID, admin.Username, admin.Email, admin.PasswordHash,
		admin.Role, admin.IsEnabled, admin.CreatedAt, admin.UpdatedAt)
	if err != nil {
		return nil, fmt.Errorf("failed to create admin: %w", err)
	}

	// Don't return password hash
	admin.PasswordHash = ""
	return &admin, nil
}

func (s *AdminService) GetAdminByUsername(username string) (*models.AdminUser, error) {
	var admin models.AdminUser
	query := `SELECT id, username, email, password_hash, role, is_enabled, last_login, created_at, updated_at 
	          FROM admin_users WHERE username = $1`
	
	err := database.DB.Get(&admin, query, username)
	if err != nil {
		return nil, fmt.Errorf("failed to get admin by username: %w", err)
	}

	return &admin, nil
}

func (s *AdminService) GetAdminByID(adminID uuid.UUID) (*models.AdminUser, error) {
	var admin models.AdminUser
	query := `SELECT id, username, email, password_hash, role, is_enabled, last_login, created_at, updated_at 
	          FROM admin_users WHERE id = $1`
	
	err := database.DB.Get(&admin, query, adminID)
	if err != nil {
		return nil, fmt.Errorf("failed to get admin by ID: %w", err)
	}

	return &admin, nil
}

func (s *AdminService) Login(req AdminLoginRequest, ipAddress, userAgent string) (*AdminLoginResponse, error) {
	// Get admin by username
	admin, err := s.GetAdminByUsername(req.Username)
	if err != nil {
		return &AdminLoginResponse{
			Success: false,
			Message: "Invalid username or password",
		}, nil
	}

	// Check if admin is enabled
	if !admin.IsEnabled {
		return &AdminLoginResponse{
			Success: false,
			Message: "Account is disabled",
		}, nil
	}

	// Verify password
	err = bcrypt.CompareHashAndPassword([]byte(admin.PasswordHash), []byte(req.Password))
	if err != nil {
		return &AdminLoginResponse{
			Success: false,
			Message: "Invalid username or password",
		}, nil
	}

	// Generate JWT token
	expiresAt := time.Now().Add(24 * time.Hour) // 24 hours
	claims := JWTClaims{
		AdminID:   admin.ID.String(),
		Username:  admin.Username,
		Role:      admin.Role,
		IsEnabled: admin.IsEnabled,
		RegisteredClaims: jwt.RegisteredClaims{
			ExpiresAt: jwt.NewNumericDate(expiresAt),
			IssuedAt:  jwt.NewNumericDate(time.Now()),
			NotBefore: jwt.NewNumericDate(time.Now()),
			Issuer:    "2fa-backend",
		},
	}

	token := jwt.NewWithClaims(jwt.SigningMethodHS256, claims)
	tokenString, err := token.SignedString(s.jwtSecret)
	if err != nil {
		return nil, fmt.Errorf("failed to generate token: %w", err)
	}

	// Store session in database
	session := models.AdminSession{
		ID:        uuid.New(),
		AdminID:   admin.ID,
		TokenHash: database.HashPassword(tokenString),
		ExpiresAt: expiresAt,
		CreatedAt: time.Now().UTC(),
		IPAddress: &ipAddress,
		UserAgent: &userAgent,
	}

	sessionQuery := `
		INSERT INTO admin_sessions (id, admin_id, token_hash, expires_at, created_at, ip_address, user_agent)
		VALUES ($1, $2, $3, $4, $5, $6, $7)
	`
	_, err = database.DB.Exec(sessionQuery, session.ID, session.AdminID, session.TokenHash,
		session.ExpiresAt, session.CreatedAt, session.IPAddress, session.UserAgent)
	if err != nil {
		return nil, fmt.Errorf("failed to store session: %w", err)
	}

	// Update last login
	_, err = database.DB.Exec("UPDATE admin_users SET last_login = $1 WHERE id = $2", time.Now().UTC(), admin.ID)
	if err != nil {
		// Log error but don't fail the login
		fmt.Printf("Failed to update last login: %v\n", err)
	}

	// Remove password hash from response
	admin.PasswordHash = ""

	return &AdminLoginResponse{
		Success:   true,
		Message:   "Login successful",
		Token:     &tokenString,
		ExpiresAt: &expiresAt,
		Admin:     admin,
	}, nil
}

func (s *AdminService) ValidateToken(tokenString string) (*models.AdminUser, error) {
	// Parse token
	token, err := jwt.ParseWithClaims(tokenString, &JWTClaims{}, func(token *jwt.Token) (interface{}, error) {
		if _, ok := token.Method.(*jwt.SigningMethodHMAC); !ok {
			return nil, fmt.Errorf("unexpected signing method: %v", token.Header["alg"])
		}
		return s.jwtSecret, nil
	})

	if err != nil {
		return nil, fmt.Errorf("invalid token: %w", err)
	}

	claims, ok := token.Claims.(*JWTClaims)
	if !ok || !token.Valid {
		return nil, errors.New("invalid token claims")
	}

	// Check if session exists in database
	tokenHash := database.HashPassword(tokenString)
	var sessionCount int
	err = database.DB.Get(&sessionCount, `
		SELECT COUNT(*) FROM admin_sessions 
		WHERE token_hash = $1 AND expires_at > NOW()
	`, tokenHash)
	if err != nil {
		return nil, fmt.Errorf("failed to validate session: %w", err)
	}

	if sessionCount == 0 {
		return nil, errors.New("session not found or expired")
	}

	// Get admin user
	adminID, err := uuid.Parse(claims.AdminID)
	if err != nil {
		return nil, fmt.Errorf("invalid admin ID in token: %w", err)
	}

	admin, err := s.GetAdminByID(adminID)
	if err != nil {
		return nil, fmt.Errorf("admin not found: %w", err)
	}

	// Check if admin is still enabled
	if !admin.IsEnabled {
		return nil, errors.New("admin account is disabled")
	}

	// Remove password hash
	admin.PasswordHash = ""
	return admin, nil
}

func (s *AdminService) Logout(tokenString string) error {
	tokenHash := database.HashPassword(tokenString)
	_, err := database.DB.Exec("DELETE FROM admin_sessions WHERE token_hash = $1", tokenHash)
	if err != nil {
		return fmt.Errorf("failed to logout: %w", err)
	}
	return nil
}

func (s *AdminService) ListAdmins() ([]models.AdminUser, error) {
	var admins []models.AdminUser
	query := `SELECT id, username, email, role, is_enabled, last_login, created_at, updated_at 
	          FROM admin_users ORDER BY created_at DESC`
	
	err := database.DB.Select(&admins, query)
	if err != nil {
		return nil, fmt.Errorf("failed to list admins: %w", err)
	}

	return admins, nil
}

func (s *AdminService) UpdateAdmin(adminID uuid.UUID, req UpdateAdminRequest) (*models.AdminUser, error) {
	admin, err := s.GetAdminByID(adminID)
	if err != nil {
		return nil, err
	}

	// Update fields if provided
	if req.Email != nil {
		admin.Email = *req.Email
	}
	if req.Role != nil {
		// Validate role
		if *req.Role != models.AdminRoleSuperAdmin && *req.Role != models.AdminRoleAdmin && *req.Role != models.AdminRoleOperator {
			return nil, errors.New("invalid role")
		}
		admin.Role = *req.Role
	}
	if req.IsEnabled != nil {
		admin.IsEnabled = *req.IsEnabled
	}

	admin.UpdatedAt = time.Now().UTC()

	query := `
		UPDATE admin_users 
		SET email = $1, role = $2, is_enabled = $3, updated_at = $4
		WHERE id = $5
	`

	_, err = database.DB.Exec(query, admin.Email, admin.Role, admin.IsEnabled, admin.UpdatedAt, adminID)
	if err != nil {
		return nil, fmt.Errorf("failed to update admin: %w", err)
	}

	// Remove password hash
	admin.PasswordHash = ""
	return admin, nil
}

func (s *AdminService) ChangePassword(adminID uuid.UUID, req ChangePasswordRequest) error {
	admin, err := s.GetAdminByID(adminID)
	if err != nil {
		return err
	}

	// Verify current password
	err = bcrypt.CompareHashAndPassword([]byte(admin.PasswordHash), []byte(req.CurrentPassword))
	if err != nil {
		return errors.New("current password is incorrect")
	}

	// Hash new password
	hashedPassword, err := bcrypt.GenerateFromPassword([]byte(req.NewPassword), bcrypt.DefaultCost)
	if err != nil {
		return fmt.Errorf("failed to hash new password: %w", err)
	}

	// Update password
	_, err = database.DB.Exec("UPDATE admin_users SET password_hash = $1, updated_at = $2 WHERE id = $3",
		string(hashedPassword), time.Now().UTC(), adminID)
	if err != nil {
		return fmt.Errorf("failed to update password: %w", err)
	}

	return nil
}

func (s *AdminService) DeleteAdmin(adminID uuid.UUID) error {
	// Check if admin exists
	_, err := s.GetAdminByID(adminID)
	if err != nil {
		return err
	}

	// Delete admin sessions first
	_, err = database.DB.Exec("DELETE FROM admin_sessions WHERE admin_id = $1", adminID)
	if err != nil {
		return fmt.Errorf("failed to delete admin sessions: %w", err)
	}

	// Delete admin
	_, err = database.DB.Exec("DELETE FROM admin_users WHERE id = $1", adminID)
	if err != nil {
		return fmt.Errorf("failed to delete admin: %w", err)
	}

	return nil
}

func (s *AdminService) CleanupExpiredSessions() error {
	_, err := database.DB.Exec("DELETE FROM admin_sessions WHERE expires_at < NOW()")
	if err != nil {
		return fmt.Errorf("failed to cleanup expired sessions: %w", err)
	}
	return nil
}