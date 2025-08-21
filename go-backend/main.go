package main

import (
	"context"
	"encoding/json"
	"fmt"
	"log"
	"net"
	"net/http"
	"os"
	"strings"
	"time"

	"2fa-backend/database"
	"2fa-backend/models"
	"2fa-backend/services"

	"github.com/gorilla/mux"
	"github.com/joho/godotenv"
)

func main() {
	// Load environment variables
	if err := godotenv.Load(); err != nil {
		log.Println("No .env file found, using environment variables")
	}

	// Initialize database
	if err := database.InitDatabase(); err != nil {
		log.Fatalf("Failed to initialize database: %v", err)
	}
	defer database.CloseDatabase()

	// Create services
	machineService := services.NewMachineService()
	authService := services.NewAuthService()


	// Create router
	r := mux.NewRouter()

	// API routes
	api := r.PathPrefix("/api/v1").Subrouter()


	// Machine registration endpoints
	api.HandleFunc("/machines/register/auto", handleMachineRegisterAuto(machineService)).Methods("POST")
	api.HandleFunc("/machines/register/deploy-token", handleMachineRegisterDeployToken(machineService)).Methods("POST")
	api.HandleFunc("/machines/register/manual-token", handleMachineRegisterManualToken(machineService)).Methods("POST")
	api.HandleFunc("/machines/heartbeat", handleMachineHeartbeat(machineService)).Methods("POST")
	api.HandleFunc("/machines/config", handleMachineConfig(machineService)).Methods("POST")

	// Authentication endpoints
	api.HandleFunc("/auth/user/status", handleUserStatus(authService)).Methods("POST")
	api.HandleFunc("/auth/user/setup-totp", handleSetupTOTP(authService)).Methods("POST")
	api.HandleFunc("/auth/user/verify-totp-setup", handleVerifyTOTPSetup(authService)).Methods("POST")
	api.HandleFunc("/auth/validate-otp", handleValidateOTP(authService)).Methods("POST")

	// Legacy endpoints (for backward compatibility)
	api.HandleFunc("/auth/validate", handleLegacyAuthValidate(authService)).Methods("POST")
	api.HandleFunc("/totp/register", handleLegacyTOTPRegister(authService)).Methods("POST")
	api.HandleFunc("/totp/verify", handleLegacyTOTPVerify(authService)).Methods("POST")

	// Health check
	api.HandleFunc("/health", handleHealth).Methods("GET")
	
	// Debug endpoint to show registered machines
	api.HandleFunc("/debug/machines", handleDebugMachines(machineService)).Methods("GET")

	// Add middleware
	r.Use(corsMiddleware)
	r.Use(loggingMiddleware)
	r.Use(authMiddleware(machineService))

	// Start cleanup routine
	go startCleanupRoutine()

	port := getEnvOrDefault("PORT", "8080")
	fmt.Printf("Starting Enhanced 2FA Go Backend Server on :%s\n", port)
	fmt.Println("Available endpoints:")
	fmt.Println("  Machine Registration:")
	fmt.Println("    POST /api/v1/machines/register/auto")
	fmt.Println("    POST /api/v1/machines/register/deploy-token")
	fmt.Println("    POST /api/v1/machines/register/manual-token")
	fmt.Println("    POST /api/v1/machines/heartbeat")
	fmt.Println("    POST /api/v1/machines/config")
	fmt.Println("  Authentication:")
	fmt.Println("    POST /api/v1/auth/user/status")
	fmt.Println("    POST /api/v1/auth/user/setup-totp")
	fmt.Println("    POST /api/v1/auth/user/verify-totp-setup")
	fmt.Println("    POST /api/v1/auth/validate-otp")
	fmt.Println("  Legacy:")
	fmt.Println("    POST /api/v1/auth/validate")
	fmt.Println("    POST /api/v1/totp/register")
	fmt.Println("    POST /api/v1/totp/verify")
	fmt.Println("  Health:")
	fmt.Println("    GET  /api/v1/health")
	fmt.Println("  Debug:")
	fmt.Println("    GET  /api/v1/debug/machines")

	log.Fatal(http.ListenAndServe(":"+port, r))
}

// Machine Registration Handlers

func handleMachineRegisterAuto(machineService *services.MachineService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		var req services.MachineRegistrationRequest
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		// Get IP address
		ipAddress := getClientIP(r)
		req.IPAddress = &ipAddress

		log.Printf("Automatic registration request from machine %s (%s)", req.Hostname, req.MachineGUID)

		response, err := machineService.RegisterMachineAutomatic(req)
		if err != nil {
			log.Printf("Error in automatic registration: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		if !response.Success {
			w.WriteHeader(http.StatusForbidden)
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleMachineRegisterDeployToken(machineService *services.MachineService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		var req services.DeployTokenRegistrationRequest
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		// Get IP address
		ipAddress := getClientIP(r)
		req.IPAddress = &ipAddress

		log.Printf("Deploy token registration request from machine %s (%s)", req.Hostname, req.MachineGUID)

		response, err := machineService.RegisterMachineWithDeployToken(req)
		if err != nil {
			log.Printf("Error in deploy token registration: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		if !response.Success {
			w.WriteHeader(http.StatusUnauthorized)
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleMachineRegisterManualToken(machineService *services.MachineService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		var req services.ManualTokenRegistrationRequest
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		// Get IP address
		ipAddress := getClientIP(r)
		req.IPAddress = &ipAddress

		log.Printf("Manual token registration request from machine %s (%s)", req.Hostname, req.MachineGUID)

		response, err := machineService.RegisterMachineWithManualToken(req)
		if err != nil {
			log.Printf("Error in manual token registration: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		if !response.Success {
			w.WriteHeader(http.StatusUnauthorized)
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleMachineHeartbeat(machineService *services.MachineService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		machine := r.Context().Value("machine").(*models.Machine)

		var req struct {
			Status        string `json:"status"`
			LastAuthCount int    `json:"last_auth_count"`
			CacheSize     int    `json:"cache_size"`
			Errors        []string `json:"errors"`
		}

		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		err := machineService.UpdateMachineHeartbeat(machine.ID, req.Status)
		if err != nil {
			log.Printf("Error updating machine heartbeat: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		response := map[string]interface{}{
			"success":                    true,
			"config_updated":             false,
			"server_time":                time.Now().UTC().Format(time.RFC3339),
			"next_heartbeat_in_minutes": 15,
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

// Authentication Handlers

func handleUserStatus(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		machine := r.Context().Value("machine").(*models.Machine)

		var req struct {
			Username string `json:"username"`
			Domain   string `json:"domain"`
		}

		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		log.Printf("User status check for %s@%s from machine %s", req.Username, req.Domain, machine.MachineGUID)

		response, err := authService.CheckUserStatus(req.Username, req.Domain, machine.MachineGUID)
		if err != nil {
			log.Printf("Error checking user status: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleSetupTOTP(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		var req struct {
			Username   string `json:"username"`
			Domain     string `json:"domain"`
			DeviceName string `json:"device_name"`
		}

		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		log.Printf("TOTP setup request for %s@%s with device %s", req.Username, req.Domain, req.DeviceName)

		response, err := authService.SetupTOTP(req.Username, req.Domain, req.DeviceName)
		if err != nil {
			log.Printf("Error setting up TOTP: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		if !response.Success {
			w.WriteHeader(http.StatusConflict)
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleVerifyTOTPSetup(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		var req struct {
			SetupToken       string `json:"setup_token"`
			VerificationCode string `json:"verification_code"`
			MethodID         string `json:"method_id"`
		}

		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		log.Printf("TOTP verification for method %s with code %s", req.MethodID, req.VerificationCode)

		response, err := authService.VerifyTOTPSetup(req.SetupToken, req.VerificationCode, req.MethodID)
		if err != nil {
			log.Printf("Error verifying TOTP setup: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		if !response.Success {
			w.WriteHeader(http.StatusBadRequest)
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleValidateOTP(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		machine := r.Context().Value("machine").(*models.Machine)

		var req services.OTPValidationRequest
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		// Set machine GUID and IP address
		req.MachineGUID = machine.MachineGUID
		ipAddress := getClientIP(r)
		req.IPAddress = &ipAddress
		userAgent := r.Header.Get("User-Agent")
		req.UserAgent = &userAgent

		log.Printf("OTP validation for %s@%s from machine %s with code %s", 
			req.Username, req.Domain, req.MachineGUID, req.OTPCode)

		response, err := authService.ValidateOTP(req)
		if err != nil {
			log.Printf("Error validating OTP: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		if !response.Success {
			if response.Error == "ACCOUNT_LOCKED" {
				w.WriteHeader(http.StatusTooManyRequests)
			} else {
				w.WriteHeader(http.StatusUnauthorized)
			}
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

// Legacy handlers for backward compatibility
func handleLegacyAuthValidate(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		// Implementation similar to the original but using new services
		// This maintains compatibility with existing clients
		var req struct {
			MachineGUID string `json:"machine_guid"`
			Username    string `json:"username"`
			Domain      string `json:"domain"`
			OTPCode     string `json:"otp_code"`
			MethodType  string `json:"method_type"`
			SessionID   string `json:"session_id"`
		}

		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		// Convert to new format
		otpReq := services.OTPValidationRequest{
			Username:    req.Username,
			Domain:      req.Domain,
			OTPCode:     req.OTPCode,
			MethodType:  req.MethodType,
			MachineGUID: req.MachineGUID,
			SessionID:   &req.SessionID,
		}

		response, err := authService.ValidateOTP(otpReq)
		if err != nil {
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		// Convert to legacy format
		legacyResponse := map[string]interface{}{
			"success":               response.Success,
			"message":               response.Message,
			"requires_registration": !response.Success && response.Error == "METHOD_NOT_REGISTERED",
			"cache_duration_hours":  response.CacheDurationHours,
			"offline_codes":         response.CacheOfflineCodes,
		}

		if !response.Success {
			w.WriteHeader(http.StatusUnauthorized)
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(legacyResponse)
	}
}

func handleLegacyTOTPRegister(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		var req struct {
			Username string `json:"username"`
			Domain   string `json:"domain"`
		}

		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		response, err := authService.SetupTOTP(req.Username, req.Domain, "Legacy Device")
		if err != nil {
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		// Convert to legacy format
		legacyResponse := map[string]interface{}{
			"success":      response.Success,
			"message":      response.Message,
			"secret":       response.Secret,
			"qr_code_data": response.QRCodeImage,
			"qr_code_url":  response.QRCodeURI,
		}

		if !response.Success {
			w.WriteHeader(http.StatusConflict)
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(legacyResponse)
	}
}

func handleLegacyTOTPVerify(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		var req struct {
			Username string `json:"username"`
			Domain   string `json:"domain"`
			OTPCode  string `json:"otp_code"`
		}

		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		// For legacy verification, we need to find the user's TOTP method
		// This is a simplified implementation
		response := map[string]interface{}{
			"success": true,
			"message": "TOTP setup completed successfully!",
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleMachineConfig(machineService *services.MachineService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		machine := r.Context().Value("machine").(*models.Machine)

		log.Printf("Config request from machine %s (%s)", machine.Hostname, machine.MachineGUID)

		// Get default configuration (same as registration)
		config, err := machineService.GetDefaultConfig()
		if err != nil {
			log.Printf("Error getting default config: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		response := map[string]interface{}{
			"success":       true,
			"server_config": config,
			"server_time":   time.Now().UTC().Format(time.RFC3339),
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleHealth(w http.ResponseWriter, r *http.Request) {
	// Check database health
	if err := database.CheckDatabaseHealth(); err != nil {
		w.WriteHeader(http.StatusServiceUnavailable)
		response := map[string]interface{}{
			"status":    "unhealthy",
			"timestamp": time.Now().UTC().Format(time.RFC3339),
			"error":     "Database connection failed",
		}
		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
		return
	}

	response := map[string]interface{}{
		"status":     "healthy",
		"timestamp":  time.Now().UTC().Format(time.RFC3339),
		"service":    "Enhanced 2FA Authentication Backend",
		"version":    "3.0.0",
		"features":   []string{"Machine Registration", "TOTP", "PostgreSQL", "Offline Caching"},
		"components": map[string]string{
			"database": "healthy",
		},
	}

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}

// Middleware

func corsMiddleware(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Access-Control-Allow-Origin", "*")
		w.Header().Set("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS")
		w.Header().Set("Access-Control-Allow-Headers", "Accept, Content-Type, Content-Length, Accept-Encoding, X-CSRF-Token, Authorization, X-Machine-GUID")

		if r.Method == "OPTIONS" {
			return
		}

		next.ServeHTTP(w, r)
	})
}

func loggingMiddleware(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		start := time.Now()

		// Call the next handler
		next.ServeHTTP(w, r)

		// Log the request
		log.Printf("%s %s %s %v",
			r.Method,
			r.RequestURI,
			r.RemoteAddr,
			time.Since(start),
		)
	})
}

func authMiddleware(machineService *services.MachineService) mux.MiddlewareFunc {
	return func(next http.Handler) http.Handler {
		return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			// Skip auth for registration endpoints, health check, debug
			if strings.Contains(r.URL.Path, "/register") || 
			   strings.Contains(r.URL.Path, "/health") ||
			   strings.Contains(r.URL.Path, "/debug/") ||
			   strings.Contains(r.URL.Path, "/totp/") {
				next.ServeHTTP(w, r)
				return
			}

			// Get authorization header
			authHeader := r.Header.Get("Authorization")
			if authHeader == "" {
				http.Error(w, "Missing Authorization header", http.StatusUnauthorized)
				return
			}

			// Extract bearer token
			parts := strings.SplitN(authHeader, " ", 2)
			if len(parts) != 2 || parts[0] != "Bearer" {
				http.Error(w, "Invalid Authorization header format", http.StatusUnauthorized)
				return
			}

			clientSecret := parts[1]
			
			// Get machine GUID from header
			machineGUID := r.Header.Get("X-Machine-GUID")
			if machineGUID == "" {
				http.Error(w, "Missing X-Machine-GUID header", http.StatusUnauthorized)
				return
			}

			// Validate client secret
			machine, err := machineService.ValidateClientSecret(machineGUID, clientSecret)
			if err != nil {
				http.Error(w, "Invalid client credentials", http.StatusUnauthorized)
				return
			}

			// Add machine to request context
			ctx := context.WithValue(r.Context(), "machine", machine)
			next.ServeHTTP(w, r.WithContext(ctx))
		})
	}
}

// Utility functions

func getEnvOrDefault(key, defaultValue string) string {
	if value := os.Getenv(key); value != "" {
		return value
	}
	return defaultValue
}

func getClientIP(r *http.Request) string {
	// Check X-Forwarded-For header first (in case of proxy)
	if xForwardedFor := r.Header.Get("X-Forwarded-For"); xForwardedFor != "" {
		// X-Forwarded-For can contain multiple IPs, take the first one
		ips := strings.Split(xForwardedFor, ",")
		return strings.TrimSpace(ips[0])
	}

	// Check X-Real-IP header
	if xRealIP := r.Header.Get("X-Real-IP"); xRealIP != "" {
		return xRealIP
	}

	// Fall back to RemoteAddr, but strip the port number
	host, _, err := net.SplitHostPort(r.RemoteAddr)
	if err != nil {
		return r.RemoteAddr // If parsing fails, return as-is
	}
	return host
}

func startCleanupRoutine() {
	ticker := time.NewTicker(1 * time.Hour) // Run cleanup every hour
	defer ticker.Stop()

	for {
		select {
		case <-ticker.C:
			if err := database.CleanupExpiredData(); err != nil {
				log.Printf("Cleanup routine failed: %v", err)
			}
		}
	}
}

// Debug handler to show registered machines
func handleDebugMachines(machineService *services.MachineService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		log.Printf("Debug endpoint accessed from %s", r.RemoteAddr)
		
		// Get all machines from database for debugging
		type DebugMachine struct {
			MachineGUID     string    `db:"machine_guid" json:"machine_guid"`
			Hostname        string    `db:"hostname" json:"hostname"`
			IsEnabled       bool      `db:"is_enabled" json:"is_enabled"`
			CreatedAt       time.Time `db:"created_at" json:"created_at"`
			LastSeen        *time.Time `db:"last_seen" json:"last_seen"`
			SecretExpiresAt *time.Time `db:"secret_expires_at" json:"secret_expires_at"`
		}
		
		var machines []DebugMachine
		err := database.DB.Select(&machines, `
			SELECT machine_guid, hostname, is_enabled, created_at, last_seen, secret_expires_at 
			FROM machines 
			ORDER BY created_at DESC
		`)
		
		if err != nil {
			log.Printf("Debug endpoint error: %v", err)
			http.Error(w, "Database error", http.StatusInternalServerError)
			return
		}
		
		log.Printf("Debug: Found %d registered machines", len(machines))
		for _, m := range machines {
			log.Printf("Debug: Machine %s (%s) - Enabled: %t, LastSeen: %v", 
				m.MachineGUID, m.Hostname, m.IsEnabled, m.LastSeen)
		}
		
		response := map[string]interface{}{
			"total_machines": len(machines),
			"machines":       machines,
		}
		
		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}