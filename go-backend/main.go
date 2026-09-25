package main

import (
	"context"
	"encoding/json"
	"fmt"
	"log"
	"net"
	"net/http"
	"os"
	"strconv"
	"strings"
	"time"

	"2fa-backend/database"
	"2fa-backend/handlers"
	"2fa-backend/models"
	"2fa-backend/services"

	"github.com/google/uuid"
	"github.com/gorilla/mux"
	"github.com/joho/godotenv"
)

func main() {
	// Check for command line arguments
	if len(os.Args) > 1 && os.Args[1] == "--rebuild-db" {
		log.Println("Force rebuilding database schema...")
		
		// Load environment variables
		if err := godotenv.Load(); err != nil {
			log.Println("No .env file found, using environment variables")
		}
		
		// Initialize database connection only (no migrations)
		if err := database.InitDatabaseWithoutMigrations(); err != nil {
			log.Fatalf("Failed to initialize database: %v", err)
		}
		defer database.CloseDatabase()
		
		// Force rebuild
		if err := database.ForceRebuildDatabase(); err != nil {
			log.Fatalf("Failed to rebuild database: %v", err)
		}
		
		log.Println("Database rebuild completed successfully!")
		return
	}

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
	userService := services.NewUserService()
	adminService := services.NewAdminService()
	tokenService := services.NewTokenService()

	// Initialize AD sync scheduler
	if err := services.InitializeSyncScheduler(); err != nil {
		log.Printf("Warning: Failed to initialize AD sync scheduler: %v", err)
	}

	// Create router
	r := mux.NewRouter()

	// API routes
	api := r.PathPrefix("/api/v1").Subrouter()

	// Client/Machine endpoints (machine authentication required)
	api.HandleFunc("/client/register/auto", handleMachineRegisterAuto(machineService)).Methods("POST")
	api.HandleFunc("/client/register/deploy-token", handleMachineRegisterDeployToken(machineService)).Methods("POST")
	api.HandleFunc("/client/register/manual-token", handleMachineRegisterManualToken(machineService)).Methods("POST")
	api.HandleFunc("/client/heartbeat", handleMachineHeartbeat(machineService)).Methods("POST")
	api.HandleFunc("/client/config", handleMachineConfig(machineService)).Methods("POST")
	
	// Legacy machine endpoints (for backward compatibility)
	api.HandleFunc("/machines/register/auto", handleMachineRegisterAuto(machineService)).Methods("POST")
	api.HandleFunc("/machines/register/deploy-token", handleMachineRegisterDeployToken(machineService)).Methods("POST")
	api.HandleFunc("/machines/register/manual-token", handleMachineRegisterManualToken(machineService)).Methods("POST")
	api.HandleFunc("/machines/heartbeat", handleMachineHeartbeat(machineService)).Methods("POST")
	api.HandleFunc("/machines/config", handleMachineConfig(machineService)).Methods("POST")
	api.HandleFunc("/machines/logs", handleMachineLogs(machineService)).Methods("POST")

	// Authentication endpoints
	api.HandleFunc("/auth/user/status", handleUserStatus(authService)).Methods("POST")
	api.HandleFunc("/auth/user/setup-totp", handleSetupTOTP(authService)).Methods("POST")
	api.HandleFunc("/auth/user/setup-yubikey-oath", handleSetupYubiKeyOATH(authService)).Methods("POST")
	api.HandleFunc("/auth/user/setup-yubikey-otp", handleSetupYubiKeyOTP(authService)).Methods("POST")
	api.HandleFunc("/auth/user/verify-totp-setup", handleVerifyTOTPSetup(authService)).Methods("POST")
	api.HandleFunc("/auth/validate-otp", handleValidateOTP(authService)).Methods("POST")
	api.HandleFunc("/auth/fetch-offline-cache", handleFetchOfflineCache(authService)).Methods("POST")
	api.HandleFunc("/auth/validate-offline", handleValidateOfflineOTP(authService)).Methods("POST")
	api.HandleFunc("/auth/seamless-yubikey", handleSeamlessYubiKeyAuth(authService)).Methods("POST")

	// Offline local secret storage endpoints (requires machine auth)
	api.HandleFunc("/auth/offline/enable-local-secret", handleEnableLocalSecret(authService)).Methods("POST")
	api.HandleFunc("/auth/offline/disable-local-secret", handleDisableLocalSecret(authService)).Methods("POST")
	api.HandleFunc("/auth/offline/get-secret", handleGetLocalSecret(authService)).Methods("POST")

	// 2FA Management endpoints (admin)
	api.HandleFunc("/users/{user_id}/2fa-methods", handleGetUser2FAMethods(authService)).Methods("GET")
	api.HandleFunc("/users/{user_id}/2fa-methods", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/users/{user_id}/2fa-methods/{method_id}", handleDeleteUser2FAMethod(authService)).Methods("DELETE")
	api.HandleFunc("/users/{user_id}/2fa-methods/{method_id}", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/users/{user_id}/2fa-methods/{method_id}/disable", handleDisableUser2FAMethod(authService)).Methods("POST")
	api.HandleFunc("/users/{user_id}/2fa-methods/{method_id}/disable", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/users/{user_id}/2fa-methods/{method_id}/enable", handleEnableUser2FAMethod(authService)).Methods("POST")
	api.HandleFunc("/users/{user_id}/2fa-methods/{method_id}/enable", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/users/{user_id}/2fa-methods/{method_id}/enable-offline-cache", handleAdminEnableOfflineCache(authService)).Methods("POST")
	api.HandleFunc("/users/{user_id}/2fa-methods/{method_id}/enable-offline-cache", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/users/{user_id}/2fa-methods/{method_id}/disable-offline-cache", handleAdminDisableOfflineCache(authService)).Methods("POST")
	api.HandleFunc("/users/{user_id}/2fa-methods/{method_id}/disable-offline-cache", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/users/{user_id}/2fa-methods/{method_id}/enable-local-secret", handleAdminEnableLocalSecret(authService)).Methods("POST")
	api.HandleFunc("/users/{user_id}/2fa-methods/{method_id}/enable-local-secret", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/users/{user_id}/2fa-methods/{method_id}/disable-local-secret", handleAdminDisableLocalSecret(authService)).Methods("POST")
	api.HandleFunc("/users/{user_id}/2fa-methods/{method_id}/disable-local-secret", handleOptions).Methods("OPTIONS")

	// Admin authentication endpoints (no auth required)
	api.HandleFunc("/admin/login", handleAdminLogin(adminService)).Methods("POST")
	api.HandleFunc("/admin/login", handleOptions).Methods("OPTIONS")
	
	// Setup status endpoint (no auth required)
	api.HandleFunc("/setup/status", handleSetupStatus(adminService)).Methods("GET")
	api.HandleFunc("/setup/status", handleOptions).Methods("OPTIONS")
	
	// Initial setup endpoint (no auth required, only when no admins exist)
	api.HandleFunc("/setup/initialize", handleInitialSetup(adminService)).Methods("POST")
	api.HandleFunc("/setup/initialize", handleOptions).Methods("OPTIONS")
	
	// User management endpoints (admin auth required)
	// Note: Specific routes must come before parameterized routes
	api.HandleFunc("/users/stats", handleUserStats(userService)).Methods("GET")
	api.HandleFunc("/users/stats", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/users/activity", handleRecentActivity(userService)).Methods("GET")
	api.HandleFunc("/users/activity", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/users", handleCreateUser(userService)).Methods("POST")
	api.HandleFunc("/users", handleListUsers(userService)).Methods("GET")
	api.HandleFunc("/users", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/users/{id}", handleGetUser(userService)).Methods("GET")
	api.HandleFunc("/users/{id}", handleUpdateUser(userService)).Methods("PUT")
	api.HandleFunc("/users/{id}", handleDeleteUser(userService)).Methods("DELETE")
	api.HandleFunc("/users/{id}", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/users/{id}/lock", handleLockUser(userService)).Methods("POST")
	api.HandleFunc("/users/{id}/lock", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/users/{id}/unlock", handleUnlockUser(userService)).Methods("POST")
	api.HandleFunc("/users/{id}/unlock", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/users/{id}/enable", handleEnableUser(userService)).Methods("POST")
	api.HandleFunc("/users/{id}/enable", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/users/{id}/disable", handleDisableUser(userService)).Methods("POST")
	api.HandleFunc("/users/{id}/disable", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/users/{id}/enable-local-secret", handleEnableUserLocalSecret(userService)).Methods("POST")
	api.HandleFunc("/users/{id}/enable-local-secret", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/users/{id}/disable-local-secret", handleDisableUserLocalSecret(userService)).Methods("POST")
	api.HandleFunc("/users/{id}/disable-local-secret", handleOptions).Methods("OPTIONS")

	// Admin management endpoints (super admin auth required)
	api.HandleFunc("/admin/logout", handleAdminLogout(adminService)).Methods("POST")
	api.HandleFunc("/admin/logout", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/admin/profile", handleAdminProfile(adminService)).Methods("GET")
	api.HandleFunc("/admin/profile", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/admin/change-password", handleAdminChangePassword(adminService)).Methods("POST")
	api.HandleFunc("/admin/change-password", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/admin/admins", handleCreateAdmin(adminService)).Methods("POST")
	api.HandleFunc("/admin/admins", handleListAdmins(adminService)).Methods("GET")
	api.HandleFunc("/admin/admins", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/admin/admins/{id}", handleUpdateAdmin(adminService)).Methods("PUT")
	api.HandleFunc("/admin/admins/{id}", handleDeleteAdmin(adminService)).Methods("DELETE")
	api.HandleFunc("/admin/admins/{id}", handleOptions).Methods("OPTIONS")

	// Global settings endpoints (admin auth required)
	api.HandleFunc("/admin/settings/global", handleGetGlobalSettings()).Methods("GET")
	api.HandleFunc("/admin/settings/global", handleUpdateGlobalSettings()).Methods("PUT")
	api.HandleFunc("/admin/settings/global", handleOptions).Methods("OPTIONS")

	// Token management endpoints (admin auth required)
	api.HandleFunc("/admin/tokens/deploy", handleGetDeployTokens(tokenService)).Methods("GET")
	api.HandleFunc("/admin/tokens/deploy", handleCreateDeployToken(tokenService)).Methods("POST")
	api.HandleFunc("/admin/tokens/deploy", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/admin/tokens/deploy/{id}", handleUpdateDeployToken(tokenService)).Methods("PUT")
	api.HandleFunc("/admin/tokens/deploy/{id}", handleDeleteDeployToken(tokenService)).Methods("DELETE")
	api.HandleFunc("/admin/tokens/deploy/{id}", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/admin/tokens/manual", handleGetManualTokens(tokenService)).Methods("GET")
	api.HandleFunc("/admin/tokens/manual", handleCreateManualToken(tokenService)).Methods("POST")
	api.HandleFunc("/admin/tokens/manual", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/admin/tokens/manual/{id}", handleDeleteManualToken(tokenService)).Methods("DELETE")
	api.HandleFunc("/admin/tokens/manual/{id}", handleOptions).Methods("OPTIONS")

	// AD Sync endpoints (admin auth required)
	api.HandleFunc("/ad-sync/config", handleGetADSyncConfig).Methods("GET")
	api.HandleFunc("/ad-sync/config", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/ad-sync/config", handleUpdateADSyncConfig).Methods("PUT")
	api.HandleFunc("/ad-sync/test-connection", handleTestADConnection).Methods("POST")
	api.HandleFunc("/ad-sync/test-connection", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/ad-sync/start", handleStartADSync).Methods("POST")
	api.HandleFunc("/ad-sync/start", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/ad-sync/jobs/{jobId}", handleGetADSyncJobStatus).Methods("GET")
	api.HandleFunc("/ad-sync/jobs/{jobId}", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/ad-sync/history", handleGetADSyncHistory).Methods("GET")
	api.HandleFunc("/ad-sync/history", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/ad-sync/stats", handleGetADSyncStats).Methods("GET")
	api.HandleFunc("/ad-sync/stats", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/ad-sync/groups", handleListEntraGroups).Methods("POST")
	api.HandleFunc("/ad-sync/groups", handleOptions).Methods("OPTIONS")

	// Admin machine management endpoints (no authentication required)
	api.HandleFunc("/admin/machines", handleDebugMachines(machineService)).Methods("GET")
	api.HandleFunc("/admin/machines", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/admin/machines/{id}", handleGetMachine(machineService)).Methods("GET")
	api.HandleFunc("/admin/machines/{id}", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/admin/machines/{id}/config", handleGetMachineConfig(machineService)).Methods("GET")
	api.HandleFunc("/admin/machines/{id}/config", handleUpdateMachineConfig(machineService)).Methods("PUT")
	api.HandleFunc("/admin/machines/{id}/config", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/admin/machines/{id}/config/enable", handleEnableMachineConfig()).Methods("POST")
	api.HandleFunc("/admin/machines/{id}/config/enable", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/admin/machines/{id}/config/disable", handleDisableMachineConfig()).Methods("POST")
	api.HandleFunc("/admin/machines/{id}/config/disable", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/admin/machines/{id}/logs", handleGetMachineLogs(machineService)).Methods("GET")
	api.HandleFunc("/admin/machines/{id}/logs", handleOptions).Methods("OPTIONS")
	
	// Legacy machine management endpoints (for backward compatibility)
	api.HandleFunc("/machines/{id}", handleGetMachine(machineService)).Methods("GET")
	api.HandleFunc("/machines/{id}", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/machines/{id}/config", handleGetMachineConfig(machineService)).Methods("GET")
	api.HandleFunc("/machines/{id}/config", handleUpdateMachineConfig(machineService)).Methods("PUT")
	api.HandleFunc("/machines/{id}/config", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/machines/{id}/config/enable", handleEnableMachineConfig()).Methods("POST")
	api.HandleFunc("/machines/{id}/config/enable", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/machines/{id}/config/disable", handleDisableMachineConfig()).Methods("POST")
	api.HandleFunc("/machines/{id}/config/disable", handleOptions).Methods("OPTIONS")
	api.HandleFunc("/machines/{id}/logs", handleGetMachineLogs(machineService)).Methods("GET")
	api.HandleFunc("/machines/{id}/logs", handleOptions).Methods("OPTIONS")

	// Health check
	api.HandleFunc("/health", handleHealth).Methods("GET")

	// Debug endpoint to show registered machines
	api.HandleFunc("/debug/machines", handleDebugMachines(machineService)).Methods("GET")

	// Add middleware
	r.Use(corsMiddleware)
	r.Use(loggingMiddleware)
	r.Use(authMiddleware(machineService))
	r.Use(adminMiddleware(adminService))

	// Start cleanup routine
	go startCleanupRoutine()

	// Cleanup AD sync scheduler on exit
	defer services.ShutdownSyncScheduler()

	port := getEnvOrDefault("PORT", "8080")
	fmt.Printf("Starting Enhanced 2FA Go Backend Server on :%s\n", port)
	fmt.Println("Available endpoints:")
	fmt.Println("  Machine Registration:")
	fmt.Println("    POST /api/v1/machines/register/auto")
	fmt.Println("    POST /api/v1/machines/register/deploy-token")
	fmt.Println("    POST /api/v1/machines/register/manual-token")
	fmt.Println("    POST /api/v1/machines/heartbeat")
	fmt.Println("    POST /api/v1/machines/config")
	fmt.Println("    POST /api/v1/machines/logs")
	fmt.Println("  Authentication:")
	fmt.Println("    POST /api/v1/auth/user/status")
	fmt.Println("    POST /api/v1/auth/user/setup-totp")
	fmt.Println("    POST /api/v1/auth/user/setup-yubikey-oath")
	fmt.Println("    POST /api/v1/auth/user/verify-totp-setup")
	fmt.Println("    POST /api/v1/auth/validate-otp")
	fmt.Println("    GET  /api/v1/users/{user_id}/2fa-methods")
	fmt.Println("    DELETE /api/v1/users/{user_id}/2fa-methods/{method_id}")
	fmt.Println("    POST /api/v1/users/{user_id}/2fa-methods/{method_id}/disable")
	fmt.Println("    POST /api/v1/users/{user_id}/2fa-methods/{method_id}/enable")
	fmt.Println("  Admin Authentication:")
	fmt.Println("    POST /api/v1/admin/login")
	fmt.Println("    POST /api/v1/admin/logout")
	fmt.Println("    GET  /api/v1/admin/profile")
	fmt.Println("    POST /api/v1/admin/change-password")
	fmt.Println("  Admin Management:")
	fmt.Println("    POST /api/v1/admin/admins")
	fmt.Println("    GET  /api/v1/admin/admins")
	fmt.Println("    PUT  /api/v1/admin/admins/{id}")
	fmt.Println("    DELETE /api/v1/admin/admins/{id}")
	fmt.Println("  User Management:")
	fmt.Println("    POST /api/v1/users")
	fmt.Println("    GET  /api/v1/users")
	fmt.Println("    GET  /api/v1/users/{id}")
	fmt.Println("    PUT  /api/v1/users/{id}")
	fmt.Println("    DELETE /api/v1/users/{id}")
	fmt.Println("    POST /api/v1/users/{id}/lock")
	fmt.Println("    POST /api/v1/users/{id}/unlock")
	fmt.Println("    POST /api/v1/users/{id}/enable")
	fmt.Println("    POST /api/v1/users/{id}/disable")
	fmt.Println("    GET  /api/v1/users/stats")
	fmt.Println("    GET  /api/v1/users/activity")
	fmt.Println("  Token Management:")
	fmt.Println("    GET  /api/v1/admin/tokens/deploy")
	fmt.Println("    POST /api/v1/admin/tokens/deploy")
	fmt.Println("    PUT  /api/v1/admin/tokens/deploy/{id}")
	fmt.Println("    DELETE /api/v1/admin/tokens/deploy/{id}")
	fmt.Println("    GET  /api/v1/admin/tokens/manual")
	fmt.Println("    POST /api/v1/admin/tokens/manual")
	fmt.Println("    DELETE /api/v1/admin/tokens/manual/{id}")
	fmt.Println("  AD Sync:")
	fmt.Println("    GET  /api/v1/ad-sync/config")
	fmt.Println("    PUT  /api/v1/ad-sync/config")
	fmt.Println("    POST /api/v1/ad-sync/test-connection")
	fmt.Println("    POST /api/v1/ad-sync/start")
	fmt.Println("    GET  /api/v1/ad-sync/jobs/{jobId}")
	fmt.Println("    GET  /api/v1/ad-sync/history")
	fmt.Println("    GET  /api/v1/ad-sync/stats")
	fmt.Println("    POST /api/v1/ad-sync/groups")
	fmt.Println("  Health:")
	fmt.Println("    GET  /api/v1/health")
	fmt.Println("  Debug:")
	fmt.Println("    GET  /api/v1/debug/machines")

	// Start background task for cache maintenance (regenerate before expiry)
	go authService.StartCacheMaintenanceTask()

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

		log.Printf("Automatic registration request from machine %s (%s)", req.HostnameOrEmpty(), req.MachineGUID)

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

		log.Printf("Deploy token registration request from machine %s (%s)", req.HostnameOrEmpty(), req.MachineGUID)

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

		log.Printf("Manual token registration request from machine %s (%s)", req.HostnameOrEmpty(), req.MachineGUID)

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
			Status        string   `json:"status"`
			LastAuthCount int      `json:"last_auth_count"`
			CacheSize     int      `json:"cache_size"`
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
			"success":                   true,
			"config_updated":            false,
			"server_time":               time.Now().UTC().Format(time.RFC3339),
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

		if req.Domain != "" {
			log.Printf("User status check for %s@%s from machine %s", req.Username, req.Domain, machine.MachineGUID)
		} else {
			log.Printf("User status check for %s from machine %s", req.Username, machine.MachineGUID)
		}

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
		log.Printf("handleSetupTOTP: Handler called")
		
		machine := r.Context().Value("machine").(*models.Machine)
		log.Printf("handleSetupTOTP: Machine context retrieved: %s", machine.MachineGUID)

		var req struct {
			Username    string  `json:"username"`
			Domain      string  `json:"domain"`
			DeviceName  string  `json:"device_name"`
			TouchPolicy *string `json:"touch_policy"` // Optional: NEVER, CACHED, ALWAYS
		}

		log.Printf("handleSetupTOTP: About to decode JSON request body")
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			log.Printf("handleSetupTOTP: JSON decode error: %v", err)
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		log.Printf("handleSetupTOTP: JSON decoded successfully: username='%s', domain='%s', device_name='%s', touch_policy='%v'",
			req.Username, req.Domain, req.DeviceName, req.TouchPolicy)

		if req.Domain != "" {
			log.Printf("TOTP setup request for %s@%s with device %s from machine %s", req.Username, req.Domain, req.DeviceName, machine.MachineGUID)
		} else {
			log.Printf("TOTP setup request for %s with device %s from machine %s", req.Username, req.DeviceName, machine.MachineGUID)
		}

		response, err := authService.SetupTOTP(req.Username, req.Domain, req.DeviceName, req.TouchPolicy)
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

func handleSetupYubiKeyOATH(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		log.Printf("handleSetupYubiKeyOATH: Handler called")
		
		machine := r.Context().Value("machine").(*models.Machine)
		log.Printf("handleSetupYubiKeyOATH: Machine context retrieved: %s", machine.MachineGUID)

		var req struct {
			Username    string  `json:"username"`
			Domain      string  `json:"domain"`
			DeviceName  string  `json:"device_name"`
			Slot        int     `json:"slot,omitempty"`        // YubiKey OATH slot (1 or 2)
			OathType    string  `json:"oath_type,omitempty"`   // "hotp" or "totp"
			TouchPolicy *string `json:"touch_policy,omitempty"` // NEVER, CACHED, ALWAYS
		}

		log.Printf("handleSetupYubiKeyOATH: About to decode JSON request body")
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			log.Printf("handleSetupYubiKeyOATH: JSON decode error: %v", err)
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		// If no slot specified, default to slot 1
		if req.Slot == 0 {
			req.Slot = 1
		}

		// If no oath type specified, default to HOTP for backward compatibility
		if req.OathType == "" {
			req.OathType = "hotp"
		}

		// Validate slot number (YubiKey supports slots 1-64, but commonly 1-2)
		if req.Slot < 1 || req.Slot > 64 {
			http.Error(w, "Invalid slot number. Must be between 1 and 64", http.StatusBadRequest)
			return
		}

		// Validate oath type
		if req.OathType != "hotp" && req.OathType != "totp" {
			http.Error(w, "Invalid oath_type. Must be 'hotp' or 'totp'", http.StatusBadRequest)
			return
		}

		// Include slot in device name for identification
		deviceName := fmt.Sprintf("%s (Slot %d)", req.DeviceName, req.Slot)

		log.Printf("handleSetupYubiKeyOATH: JSON decoded successfully: username='%s', domain='%s', device_name='%s', slot=%d, oath_type='%s', touch_policy='%v'",
			req.Username, req.Domain, req.DeviceName, req.Slot, req.OathType, req.TouchPolicy)

		if req.Domain != "" {
			log.Printf("YubiKey OATH setup request for %s@%s with device %s slot %d (%s) from machine %s", req.Username, req.Domain, req.DeviceName, req.Slot, req.OathType, machine.MachineGUID)
		} else {
			log.Printf("YubiKey OATH setup request for %s with device %s slot %d (%s) from machine %s", req.Username, req.DeviceName, req.Slot, req.OathType, machine.MachineGUID)
		}

		// Call appropriate setup method based on oath_type
		var response *services.TOTPSetupResponse
		var err error

		if req.OathType == "totp" {
			response, err = authService.SetupYubiKeyTOTP(req.Username, req.Domain, deviceName, req.TouchPolicy)
		} else {
			response, err = authService.SetupYubiKeyHOTP(req.Username, req.Domain, deviceName, req.TouchPolicy)
		}
		if err != nil {
			log.Printf("Error setting up YubiKey OATH: %v", err)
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

func handleSetupYubiKeyOTP(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		log.Printf("handleSetupYubiKeyOTP: Handler called")
		
		machine := r.Context().Value("machine").(*models.Machine)
		log.Printf("handleSetupYubiKeyOTP: Machine context retrieved: %s", machine.MachineGUID)

		var req struct {
			Username   string `json:"username"`
			Domain     string `json:"domain"`
			DeviceName string `json:"device_name"`
			Slot       int    `json:"slot,omitempty"`       // YubiKey slot (1 or 2)
			MethodType string `json:"method_type,omitempty"` // "otp" or "oath"
		}

		log.Printf("handleSetupYubiKeyOTP: About to decode JSON request body")
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			log.Printf("handleSetupYubiKeyOTP: JSON decode error: %v", err)
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}
		
		// If no slot specified, default to slot 1
		if req.Slot == 0 {
			req.Slot = 1
		}
		
		// If no method type specified, default to "otp"
		if req.MethodType == "" {
			req.MethodType = "otp"
		}
		
		log.Printf("handleSetupYubiKeyOTP: JSON decoded successfully: username='%s', domain='%s', device_name='%s', slot=%d, method_type='%s'", req.Username, req.Domain, req.DeviceName, req.Slot, req.MethodType)

		if req.Domain != "" {
			log.Printf("YubiKey setup request for %s@%s with device %s slot %d type %s from machine %s", req.Username, req.Domain, req.DeviceName, req.Slot, req.MethodType, machine.MachineGUID)
		} else {
			log.Printf("YubiKey setup request for %s with device %s slot %d type %s from machine %s", req.Username, req.DeviceName, req.Slot, req.MethodType, machine.MachineGUID)
		}

		response, err := authService.SetupYubiKeyOTP(req.Username, req.Domain, req.DeviceName, req.Slot, req.MethodType)
		if err != nil {
			log.Printf("Error setting up YubiKey OTP: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		log.Printf("SetupYubiKeyOTP response: Success=%t, Message='%s', Error='%s'", response.Success, response.Message, response.Error)

		if !response.Success {
			log.Printf("YubiKey OTP setup failed - returning 400 status")
			w.WriteHeader(http.StatusBadRequest)
		} else {
			log.Printf("YubiKey OTP setup successful - returning 200 status")
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleVerifyTOTPSetup(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		log.Printf("handleVerifyTOTPSetup: Handler called")
		
		machine := r.Context().Value("machine").(*models.Machine)
		log.Printf("handleVerifyTOTPSetup: Machine context retrieved: %s", machine.MachineGUID)

		var req struct {
			SetupToken       string `json:"setup_token"`
			VerificationCode string `json:"verification_code"`
			MethodID         string `json:"method_id"`
		}

		log.Printf("handleVerifyTOTPSetup: About to decode JSON request body")
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			log.Printf("handleVerifyTOTPSetup: JSON decode error: %v", err)
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}
		
		log.Printf("handleVerifyTOTPSetup: JSON decoded successfully: verification_code='%s', method_id='%s', setup_token='%s'", req.VerificationCode, req.MethodID, req.SetupToken)

		log.Printf("TOTP verification for method %s with code %s from machine %s", req.MethodID, req.VerificationCode, machine.MachineGUID)

		response, err := authService.VerifyTOTPSetup(req.SetupToken, req.VerificationCode, req.MethodID)
		if err != nil {
			log.Printf("Error verifying TOTP setup: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		log.Printf("VerifyTOTPSetup response: Success=%t, Message='%s', Error='%s'", response.Success, response.Message, response.Error)

		if !response.Success {
			log.Printf("TOTP verification failed - returning 400 status")
			w.WriteHeader(http.StatusBadRequest)
		} else {
			log.Printf("TOTP verification successful - returning 200 status")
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

func handleFetchOfflineCache(authService *services.AuthService) http.HandlerFunc {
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

		log.Printf("Fetch offline cache for %s@%s from machine %s",
			req.Username, req.Domain, machine.MachineGUID)

		response, err := authService.FetchOfflineCache(req.Username, req.Domain, machine.MachineGUID)
		if err != nil {
			log.Printf("Error fetching offline cache: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleValidateOfflineOTP(authService *services.AuthService) http.HandlerFunc {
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

		log.Printf("Offline OTP validation for %s@%s from machine %s",
			req.Username, req.Domain, req.MachineGUID)

		response, err := authService.ValidateOfflineOTP(req)
		if err != nil {
			log.Printf("Error validating offline OTP: %v", err)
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

// Handler to enable local secret storage for a 2FA method
func handleEnableLocalSecret(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		machine := r.Context().Value("machine").(*models.Machine)

		var req struct {
			Username string `json:"username"`
			Domain   string `json:"domain"`
			MethodID string `json:"method_id"` // UUID of the 2FA method
		}

		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		log.Printf("Enable local secret storage for user %s@%s, method %s from machine %s",
			req.Username, req.Domain, req.MethodID, machine.MachineGUID)

		err := authService.EnableLocalSecretStorage(req.Username, req.Domain, req.MethodID)
		if err != nil {
			log.Printf("Error enabling local secret storage: %v", err)
			w.Header().Set("Content-Type", "application/json")
			json.NewEncoder(w).Encode(map[string]interface{}{
				"success": false,
				"message": fmt.Sprintf("Failed to enable local secret storage: %v", err),
			})
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(map[string]interface{}{
			"success": true,
			"message": "Local secret storage enabled successfully",
		})
	}
}

// Handler to disable local secret storage for a 2FA method
func handleDisableLocalSecret(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		machine := r.Context().Value("machine").(*models.Machine)

		var req struct {
			Username string `json:"username"`
			Domain   string `json:"domain"`
			MethodID string `json:"method_id"`
		}

		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		log.Printf("Disable local secret storage for user %s@%s, method %s from machine %s",
			req.Username, req.Domain, req.MethodID, machine.MachineGUID)

		err := authService.DisableLocalSecretStorage(req.Username, req.Domain, req.MethodID)
		if err != nil {
			log.Printf("Error disabling local secret storage: %v", err)
			w.Header().Set("Content-Type", "application/json")
			json.NewEncoder(w).Encode(map[string]interface{}{
				"success": false,
				"message": fmt.Sprintf("Failed to disable local secret storage: %v", err),
			})
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(map[string]interface{}{
			"success": true,
			"message": "Local secret storage disabled successfully",
		})
	}
}

// Handler to retrieve TOTP secret for local storage
func handleGetLocalSecret(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		machine := r.Context().Value("machine").(*models.Machine)

		var req struct {
			Username string `json:"username"`
			Domain   string `json:"domain"`
			MethodID string `json:"method_id"`
		}

		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		log.Printf("Get TOTP secret for user %s@%s, method %s from machine %s",
			req.Username, req.Domain, req.MethodID, machine.MachineGUID)

		secret, err := authService.GetTOTPSecretForLocalStorage(req.Username, req.Domain, req.MethodID)
		if err != nil {
			log.Printf("Error retrieving TOTP secret: %v", err)
			w.Header().Set("Content-Type", "application/json")
			json.NewEncoder(w).Encode(map[string]interface{}{
				"success": false,
				"message": fmt.Sprintf("Failed to retrieve secret: %v", err),
			})
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(map[string]interface{}{
			"success": true,
			"message": "Secret retrieved successfully",
			"secret":  secret,
		})
	}
}

func handleSeamlessYubiKeyAuth(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		machine := r.Context().Value("machine").(*models.Machine)

		var req struct {
			Username string `json:"username"`
			Domain   string `json:"domain"`
			OTPCode  string `json:"otp_code"`
		}
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		log.Printf("Seamless YubiKey auth for %s@%s from machine %s with OTP code: %s",
			req.Username, req.Domain, machine.MachineGUID, req.OTPCode)

		response, err := authService.SeamlessYubiKeyAuth(req.Username, req.Domain, req.OTPCode, machine.MachineGUID)
		if err != nil {
			log.Printf("Error in seamless YubiKey auth: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		if !response.Success {
			if response.Error == "USER_LOCKED" {
				w.WriteHeader(http.StatusTooManyRequests)
			} else if response.Error == "YUBIKEY_NOT_FOUND" {
				w.WriteHeader(http.StatusServiceUnavailable)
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

		response, err := authService.SetupTOTP(req.Username, req.Domain, "Legacy Device", nil)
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

		// Always default to global config unless explicitly overridden
		// Check if there's an active machine-specific configuration that should override global
		var machineConfig models.MachineConfig
		err := database.DB.Get(&machineConfig, `
			SELECT config_json FROM machine_configs 
			WHERE machine_id = $1 AND is_active = true 
			ORDER BY version DESC LIMIT 1
		`, machine.ID)

		// Default behavior: use global config
		// Only use machine-specific config if it exists AND admin has enabled custom config
		if err != nil {
			// No custom config exists or not active - use global default
			var configTemplate models.ConfigTemplate
			err = database.DB.Get(&configTemplate, `
				SELECT config_json FROM config_templates 
				WHERE is_default = true 
				LIMIT 1
			`)
			
			if err != nil {
				log.Printf("Error fetching configuration: %v", err)
				http.Error(w, "Failed to fetch configuration", http.StatusInternalServerError)
				return
			}

			// Parse and return global config
			var config map[string]interface{}
			if err := json.Unmarshal([]byte(configTemplate.ConfigJSON), &config); err != nil {
				log.Printf("Error parsing global config: %v", err)
				http.Error(w, "Failed to parse configuration", http.StatusInternalServerError)
				return
			}

			response := map[string]interface{}{
				"success":       true,
				"server_config": config,
				"server_time":   time.Now().UTC().Format(time.RFC3339),
			}

			w.Header().Set("Content-Type", "application/json")
			json.NewEncoder(w).Encode(response)
			return
		}

		// Parse and return machine-specific config
		var config map[string]interface{}
		if err := json.Unmarshal([]byte(machineConfig.ConfigJSON), &config); err != nil {
			log.Printf("Error parsing machine config: %v", err)
			http.Error(w, "Failed to parse configuration", http.StatusInternalServerError)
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

func handleMachineLogs(machineService *services.MachineService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		machine := r.Context().Value("machine").(*models.Machine)
		
		var req struct {
			Logs        []map[string]interface{} `json:"logs"`
			MachineGUID string                   `json:"machine_guid"`
		}
		
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}
		
		log.Printf("Received %d log entries from machine %s (%s)", len(req.Logs), machine.Hostname, machine.MachineGUID)
		
		// For now, just log the entries (in production, you might want to store them in database)
		for _, logEntry := range req.Logs {
			timestamp, _ := logEntry["timestamp"].(string)
			level, _ := logEntry["level"].(string)
			component, _ := logEntry["component"].(string)
			message, _ := logEntry["message"].(string)
			
			log.Printf("[%s] [%s] [%s] [%s] %s", machine.Hostname, timestamp, level, component, message)
		}
		
		response := map[string]interface{}{
			"success": true,
			"message": fmt.Sprintf("Received %d log entries", len(req.Logs)),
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
		"status":    "healthy",
		"timestamp": time.Now().UTC().Format(time.RFC3339),
		"service":   "Enhanced 2FA Authentication Backend",
		"version":   "3.0.0",
		"features":  []string{"Machine Registration", "TOTP", "PostgreSQL", "Offline Caching"},
		"components": map[string]string{
			"database": "healthy",
		},
	}

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}

// 2FA Management Handlers
func handleGetUser2FAMethods(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID := vars["user_id"]

		if userID == "" {
			http.Error(w, "User ID is required", http.StatusBadRequest)
			return
		}

		log.Printf("Getting 2FA methods for user ID: %s", userID)

		methods, err := authService.GetUser2FAMethods(userID)
		if err != nil {
			log.Printf("Error getting 2FA methods: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		response := map[string]interface{}{
			"success": true,
			"methods": methods,
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleDeleteUser2FAMethod(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID := vars["user_id"]
		methodID := vars["method_id"]

		if userID == "" || methodID == "" {
			http.Error(w, "User ID and Method ID are required", http.StatusBadRequest)
			return
		}

		log.Printf("Deleting 2FA method %s for user %s", methodID, userID)

		err := authService.DeleteUser2FAMethod(userID, methodID)
		if err != nil {
			log.Printf("Error deleting 2FA method: %v", err)
			if err.Error() == "method not found" {
				http.Error(w, "2FA method not found", http.StatusNotFound)
			} else {
				http.Error(w, "Internal server error", http.StatusInternalServerError)
			}
			return
		}

		response := map[string]interface{}{
			"success": true,
			"message": "2FA method deleted successfully",
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleDisableUser2FAMethod(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID := vars["user_id"]
		methodID := vars["method_id"]

		if userID == "" || methodID == "" {
			http.Error(w, "User ID and Method ID are required", http.StatusBadRequest)
			return
		}

		log.Printf("Disabling 2FA method %s for user %s", methodID, userID)

		err := authService.SetUser2FAMethodEnabled(userID, methodID, false)
		if err != nil {
			log.Printf("Error disabling 2FA method: %v", err)
			if err.Error() == "method not found" {
				http.Error(w, "2FA method not found", http.StatusNotFound)
			} else {
				http.Error(w, "Internal server error", http.StatusInternalServerError)
			}
			return
		}

		response := map[string]interface{}{
			"success": true,
			"message": "2FA method disabled successfully",
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleEnableUser2FAMethod(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID := vars["user_id"]
		methodID := vars["method_id"]

		if userID == "" || methodID == "" {
			http.Error(w, "User ID and Method ID are required", http.StatusBadRequest)
			return
		}

		log.Printf("Enabling 2FA method %s for user %s", methodID, userID)

		err := authService.SetUser2FAMethodEnabled(userID, methodID, true)
		if err != nil {
			log.Printf("Error enabling 2FA method: %v", err)
			if err.Error() == "method not found" {
				http.Error(w, "2FA method not found", http.StatusNotFound)
			} else {
				http.Error(w, "Internal server error", http.StatusInternalServerError)
			}
			return
		}

		response := map[string]interface{}{
			"success": true,
			"message": "2FA method enabled successfully",
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleAdminEnableOfflineCache(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID := vars["user_id"]
		methodID := vars["method_id"]

		if userID == "" || methodID == "" {
			http.Error(w, "User ID and Method ID are required", http.StatusBadRequest)
			return
		}

		log.Printf("Admin enabling offline cache for method %s (user %s)", methodID, userID)

		err := authService.SetOfflineCacheEnabled(userID, methodID, true)
		if err != nil {
			log.Printf("Error enabling offline cache: %v", err)
			if err.Error() == "method not found" {
				http.Error(w, "2FA method not found", http.StatusNotFound)
			} else if err.Error() == "only TOTP methods support offline cache" {
				http.Error(w, err.Error(), http.StatusBadRequest)
			} else {
				http.Error(w, "Internal server error", http.StatusInternalServerError)
			}
			return
		}

		response := map[string]interface{}{
			"success": true,
			"message": "Offline cache enabled successfully",
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleAdminDisableOfflineCache(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID := vars["user_id"]
		methodID := vars["method_id"]

		if userID == "" || methodID == "" {
			http.Error(w, "User ID and Method ID are required", http.StatusBadRequest)
			return
		}

		log.Printf("Admin disabling offline cache for method %s (user %s)", methodID, userID)

		err := authService.SetOfflineCacheEnabled(userID, methodID, false)
		if err != nil {
			log.Printf("Error disabling offline cache: %v", err)
			if err.Error() == "method not found" {
				http.Error(w, "2FA method not found", http.StatusNotFound)
			} else {
				http.Error(w, "Internal server error", http.StatusInternalServerError)
			}
			return
		}

		response := map[string]interface{}{
			"success": true,
			"message": "Offline cache disabled successfully",
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleAdminEnableLocalSecret(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID := vars["user_id"]
		methodID := vars["method_id"]

		if userID == "" || methodID == "" {
			http.Error(w, "User ID and Method ID are required", http.StatusBadRequest)
			return
		}

		log.Printf("Admin enabling local secret storage for method %s (user %s)", methodID, userID)

		err := authService.SetLocalSecretStorageEnabled(userID, methodID, true)
		if err != nil {
			log.Printf("Error enabling local secret storage: %v", err)
			if err.Error() == "method not found" {
				http.Error(w, "2FA method not found", http.StatusNotFound)
			} else if err.Error() == "only TOTP methods support local secret storage" {
				http.Error(w, err.Error(), http.StatusBadRequest)
			} else {
				http.Error(w, "Internal server error", http.StatusInternalServerError)
			}
			return
		}

		response := map[string]interface{}{
			"success": true,
			"message": "Local secret storage enabled successfully",
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleAdminDisableLocalSecret(authService *services.AuthService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID := vars["user_id"]
		methodID := vars["method_id"]

		if userID == "" || methodID == "" {
			http.Error(w, "User ID and Method ID are required", http.StatusBadRequest)
			return
		}

		log.Printf("Admin disabling local secret storage for method %s (user %s)", methodID, userID)

		err := authService.SetLocalSecretStorageEnabled(userID, methodID, false)
		if err != nil {
			log.Printf("Error disabling local secret storage: %v", err)
			if err.Error() == "method not found" {
				http.Error(w, "2FA method not found", http.StatusNotFound)
			} else {
				http.Error(w, "Internal server error", http.StatusInternalServerError)
			}
			return
		}

		response := map[string]interface{}{
			"success": true,
			"message": "Local secret storage disabled successfully",
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleOptions(w http.ResponseWriter, r *http.Request) {
	// CORS headers are already set by corsMiddleware
	w.WriteHeader(http.StatusOK)
}

// Middleware

func corsMiddleware(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Access-Control-Allow-Origin", "*")
		w.Header().Set("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS")
		w.Header().Set("Access-Control-Allow-Headers", "Accept, Content-Type, Content-Length, Accept-Encoding, X-CSRF-Token, Authorization, X-Machine-GUID")

		if r.Method == "OPTIONS" {
			w.WriteHeader(http.StatusOK)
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
			// Skip auth for registration endpoints, health check, debug, admin endpoints, setup endpoints, user management, AD sync, and legacy machine endpoints
			if strings.Contains(r.URL.Path, "/register") ||
				strings.Contains(r.URL.Path, "/health") ||
				strings.Contains(r.URL.Path, "/debug/") ||
				strings.Contains(r.URL.Path, "/totp/") ||
				strings.Contains(r.URL.Path, "/admin/") ||
				strings.Contains(r.URL.Path, "/setup/") ||
				strings.Contains(r.URL.Path, "/users") ||
				strings.Contains(r.URL.Path, "/ad-sync") ||
				(strings.HasPrefix(r.URL.Path, "/machines/") && r.URL.Path != "/machines/config" && r.URL.Path != "/machines/heartbeat") {
				next.ServeHTTP(w, r)
				return
			}

			// Check if this is a client/machine authentication endpoint
			if strings.HasPrefix(r.URL.Path, "/client/") || strings.HasPrefix(r.URL.Path, "/auth/") || r.URL.Path == "/machines/config" || r.URL.Path == "/machines/heartbeat" || r.URL.Path == "/machines/logs" {
				// Machine authentication required
				authHeader := r.Header.Get("Authorization")
				if authHeader == "" {
					http.Error(w, "Missing Authorization header", http.StatusUnauthorized)
					return
				}
				
				parts := strings.SplitN(authHeader, " ", 2)
				if len(parts) != 2 || parts[0] != "Bearer" {
					http.Error(w, "Invalid Authorization header format", http.StatusUnauthorized)
					return
				}
				clientSecret := parts[1]
				
				machineGUID := r.Header.Get("X-Machine-GUID")
				if machineGUID == "" {
					http.Error(w, "Missing X-Machine-GUID header", http.StatusUnauthorized)
					return
				}
				
				machine, err := machineService.ValidateClientSecret(machineGUID, clientSecret)
				if err != nil {
					http.Error(w, "Invalid client credentials", http.StatusUnauthorized)
					return
				}
				
				// Set machine context for handlers
				ctx := context.WithValue(r.Context(), "machine", machine)
				next.ServeHTTP(w, r.WithContext(ctx))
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

func adminMiddleware(adminService *services.AdminService) mux.MiddlewareFunc {
	return func(next http.Handler) http.Handler {
		return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			// Only apply to admin, user management, and AD sync endpoints
			if !strings.Contains(r.URL.Path, "/admin/") && !strings.Contains(r.URL.Path, "/users") && !strings.Contains(r.URL.Path, "/ad-sync") {
				next.ServeHTTP(w, r)
				return
			}

			// Skip auth for admin login only
			if strings.Contains(r.URL.Path, "/admin/login") {
				next.ServeHTTP(w, r)
				return
			}

			// Get authorization header
			authHeader := r.Header.Get("Authorization")
			if authHeader == "" || !strings.HasPrefix(authHeader, "Bearer ") {
				http.Error(w, "Missing or invalid Authorization header", http.StatusUnauthorized)
				return
			}

			token := strings.TrimPrefix(authHeader, "Bearer ")

			// Validate admin token
			admin, err := adminService.ValidateToken(token)
			if err != nil {
				http.Error(w, "Invalid or expired token", http.StatusUnauthorized)
				return
			}

			// Check permissions based on endpoint
			if strings.Contains(r.URL.Path, "/admin/admins") && !admin.IsSuperAdmin() {
				http.Error(w, "Insufficient permissions - super admin required", http.StatusForbidden)
				return
			}

			if strings.Contains(r.URL.Path, "/users") && !admin.CanManageUsers() {
				// For view-only operations (GET), check if user can view
				if r.Method == "GET" && admin.CanViewUsers() {
					// Allow viewing
				} else if r.Method != "GET" {
					http.Error(w, "Insufficient permissions - admin role required for user management", http.StatusForbidden)
					return
				} else {
					http.Error(w, "Insufficient permissions", http.StatusForbidden)
					return
				}
			}

			// Add admin to request context
			ctx := context.WithValue(r.Context(), "admin", admin)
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

// User Management Handlers

func handleCreateUser(userService *services.UserService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		var req services.CreateUserRequest
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		if req.Username == "" {
			http.Error(w, "Username is required", http.StatusBadRequest)
			return
		}

		if req.Domain != nil && *req.Domain != "" {
			log.Printf("Creating user %s@%s", req.Username, *req.Domain)
		} else {
			log.Printf("Creating user %s", req.Username)
		}

		user, err := userService.CreateUser(req)
		if err != nil {
			log.Printf("Error creating user: %v", err)
			if err.Error() == "user already exists" {
				http.Error(w, "User already exists", http.StatusConflict)
			} else {
				http.Error(w, "Internal server error", http.StatusInternalServerError)
			}
			return
		}

		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusCreated)
		json.NewEncoder(w).Encode(user)
	}
}

func handleGetUser(userService *services.UserService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID, err := uuid.Parse(vars["id"])
		if err != nil {
			http.Error(w, "Invalid user ID", http.StatusBadRequest)
			return
		}

		user, err := userService.GetUserByID(userID)
		if err != nil {
			log.Printf("Error getting user: %v", err)
			http.Error(w, "User not found", http.StatusNotFound)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(user)
	}
}

func handleListUsers(userService *services.UserService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		var req services.UserListRequest

		// Parse query parameters
		page := r.URL.Query().Get("page")
		if page != "" {
			if p, err := strconv.Atoi(page); err == nil {
				req.Page = p
			}
		}

		limit := r.URL.Query().Get("limit")
		if limit != "" {
			if l, err := strconv.Atoi(limit); err == nil {
				req.Limit = l
			}
		}

		req.Search = r.URL.Query().Get("search")
		req.Domain = r.URL.Query().Get("domain")

		if enabled := r.URL.Query().Get("is_enabled"); enabled != "" {
			if e, err := strconv.ParseBool(enabled); err == nil {
				req.IsEnabled = &e
			}
		}

		if require2fa := r.URL.Query().Get("require_2fa"); require2fa != "" {
			if r2fa, err := strconv.ParseBool(require2fa); err == nil {
				req.Require2FA = &r2fa
			}
		}

		if showLocked := r.URL.Query().Get("show_locked"); showLocked != "" {
			if sl, err := strconv.ParseBool(showLocked); err == nil {
				req.ShowLocked = &sl
			}
		}

		response, err := userService.ListUsers(req)
		if err != nil {
			log.Printf("Error listing users: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleUpdateUser(userService *services.UserService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID, err := uuid.Parse(vars["id"])
		if err != nil {
			http.Error(w, "Invalid user ID", http.StatusBadRequest)
			return
		}

		var req services.UpdateUserRequest
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		user, err := userService.UpdateUser(userID, req)
		if err != nil {
			log.Printf("Error updating user: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(user)
	}
}

func handleDeleteUser(userService *services.UserService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID, err := uuid.Parse(vars["id"])
		if err != nil {
			http.Error(w, "Invalid user ID", http.StatusBadRequest)
			return
		}

		err = userService.DeleteUser(userID)
		if err != nil {
			log.Printf("Error deleting user: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		w.WriteHeader(http.StatusNoContent)
	}
}

func handleLockUser(userService *services.UserService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID, err := uuid.Parse(vars["id"])
		if err != nil {
			http.Error(w, "Invalid user ID", http.StatusBadRequest)
			return
		}

		var req struct {
			DurationMinutes int `json:"duration_minutes"`
		}

		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		if req.DurationMinutes <= 0 {
			req.DurationMinutes = 30 // Default 30 minutes
		}

		err = userService.LockUser(userID, req.DurationMinutes)
		if err != nil {
			log.Printf("Error locking user: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		response := map[string]interface{}{
			"success": true,
			"message": fmt.Sprintf("User locked for %d minutes", req.DurationMinutes),
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleUnlockUser(userService *services.UserService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID, err := uuid.Parse(vars["id"])
		if err != nil {
			http.Error(w, "Invalid user ID", http.StatusBadRequest)
			return
		}

		err = userService.UnlockUser(userID)
		if err != nil {
			log.Printf("Error unlocking user: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		response := map[string]interface{}{
			"success": true,
			"message": "User unlocked successfully",
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleEnableUser(userService *services.UserService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID, err := uuid.Parse(vars["id"])
		if err != nil {
			http.Error(w, "Invalid user ID", http.StatusBadRequest)
			return
		}

		err = userService.EnableUser(userID)
		if err != nil {
			log.Printf("Error enabling user: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		response := map[string]interface{}{
			"success": true,
			"message": "User enabled successfully",
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleDisableUser(userService *services.UserService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID, err := uuid.Parse(vars["id"])
		if err != nil {
			http.Error(w, "Invalid user ID", http.StatusBadRequest)
			return
		}

		err = userService.DisableUser(userID)
		if err != nil {
			log.Printf("Error disabling user: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		response := map[string]interface{}{
			"success": true,
			"message": "User disabled successfully",
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleEnableUserLocalSecret(userService *services.UserService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID, err := uuid.Parse(vars["id"])
		if err != nil {
			http.Error(w, "Invalid user ID", http.StatusBadRequest)
			return
		}

		err = userService.EnableLocalSecretStorage(userID)
		if err != nil {
			log.Printf("Error enabling local secret storage for user: %v", err)
			http.Error(w, err.Error(), http.StatusBadRequest)
			return
		}

		response := map[string]interface{}{
			"success": true,
			"message": "Local secret storage enabled for user",
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleDisableUserLocalSecret(userService *services.UserService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		userID, err := uuid.Parse(vars["id"])
		if err != nil {
			http.Error(w, "Invalid user ID", http.StatusBadRequest)
			return
		}

		err = userService.DisableLocalSecretStorage(userID)
		if err != nil {
			log.Printf("Error disabling local secret storage for user: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		response := map[string]interface{}{
			"success": true,
			"message": "Local secret storage disabled for user",
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleUserStats(userService *services.UserService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		stats, err := userService.GetUserStats()
		if err != nil {
			log.Printf("Error getting user stats: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(stats)
	}
}

func handleRecentActivity(userService *services.UserService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		// Parse limit from query parameter
		limit := 10 // default
		if limitStr := r.URL.Query().Get("limit"); limitStr != "" {
			if l, err := strconv.Atoi(limitStr); err == nil && l > 0 {
				limit = l
			}
		}

		activities, err := userService.GetRecentActivity(limit)
		if err != nil {
			log.Printf("Error getting recent activity: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(activities)
	}
}

// Admin Authentication Handlers

func handleAdminLogin(adminService *services.AdminService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		var req services.AdminLoginRequest
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		if req.Username == "" || req.Password == "" {
			http.Error(w, "Username and password are required", http.StatusBadRequest)
			return
		}

		// Get client info
		ipAddress := getClientIP(r)
		userAgent := r.Header.Get("User-Agent")

		log.Printf("Admin login attempt for username: %s from IP: %s", req.Username, ipAddress)

		response, err := adminService.Login(req, ipAddress, userAgent)
		if err != nil {
			log.Printf("Error during admin login: %v", err)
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

func handleAdminLogout(adminService *services.AdminService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		// Get token from Authorization header
		authHeader := r.Header.Get("Authorization")
		if authHeader == "" || !strings.HasPrefix(authHeader, "Bearer ") {
			http.Error(w, "Missing or invalid Authorization header", http.StatusUnauthorized)
			return
		}

		token := strings.TrimPrefix(authHeader, "Bearer ")

		err := adminService.Logout(token)
		if err != nil {
			log.Printf("Error during admin logout: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		response := map[string]interface{}{
			"success": true,
			"message": "Logout successful",
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleAdminProfile(adminService *services.AdminService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		admin := r.Context().Value("admin").(*models.AdminUser)

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(admin)
	}
}

func handleAdminChangePassword(adminService *services.AdminService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		admin := r.Context().Value("admin").(*models.AdminUser)

		var req services.ChangePasswordRequest
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		if req.CurrentPassword == "" || req.NewPassword == "" {
			http.Error(w, "Current password and new password are required", http.StatusBadRequest)
			return
		}

		err := adminService.ChangePassword(admin.ID, req)
		if err != nil {
			log.Printf("Error changing admin password: %v", err)
			if err.Error() == "current password is incorrect" {
				http.Error(w, "Current password is incorrect", http.StatusBadRequest)
			} else {
				http.Error(w, "Internal server error", http.StatusInternalServerError)
			}
			return
		}

		response := map[string]interface{}{
			"success": true,
			"message": "Password changed successfully",
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleCreateAdmin(adminService *services.AdminService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		admin := r.Context().Value("admin").(*models.AdminUser)

		// Only super admins can create other admins
		if !admin.IsSuperAdmin() {
			http.Error(w, "Insufficient permissions", http.StatusForbidden)
			return
		}

		var req services.CreateAdminRequest
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		if req.Username == "" || req.Email == "" || req.Password == "" || req.Role == "" {
			http.Error(w, "Username, email, password, and role are required", http.StatusBadRequest)
			return
		}

		log.Printf("Creating admin user %s with role %s", req.Username, req.Role)

		newAdmin, err := adminService.CreateAdmin(req)
		if err != nil {
			log.Printf("Error creating admin: %v", err)
			if err.Error() == "admin user already exists" {
				http.Error(w, "Admin user already exists", http.StatusConflict)
			} else if err.Error() == "invalid role" {
				http.Error(w, "Invalid role", http.StatusBadRequest)
			} else {
				http.Error(w, "Internal server error", http.StatusInternalServerError)
			}
			return
		}

		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusCreated)
		json.NewEncoder(w).Encode(newAdmin)
	}
}

func handleListAdmins(adminService *services.AdminService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		admin := r.Context().Value("admin").(*models.AdminUser)

		// Only super admins can list other admins
		if !admin.IsSuperAdmin() {
			http.Error(w, "Insufficient permissions", http.StatusForbidden)
			return
		}

		admins, err := adminService.ListAdmins()
		if err != nil {
			log.Printf("Error listing admins: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(admins)
	}
}

func handleUpdateAdmin(adminService *services.AdminService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		admin := r.Context().Value("admin").(*models.AdminUser)

		// Only super admins can update other admins
		if !admin.IsSuperAdmin() {
			http.Error(w, "Insufficient permissions", http.StatusForbidden)
			return
		}

		vars := mux.Vars(r)
		adminID, err := uuid.Parse(vars["id"])
		if err != nil {
			http.Error(w, "Invalid admin ID", http.StatusBadRequest)
			return
		}

		var req services.UpdateAdminRequest
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		updatedAdmin, err := adminService.UpdateAdmin(adminID, req)
		if err != nil {
			log.Printf("Error updating admin: %v", err)
			if err.Error() == "invalid role" {
				http.Error(w, "Invalid role", http.StatusBadRequest)
			} else {
				http.Error(w, "Internal server error", http.StatusInternalServerError)
			}
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(updatedAdmin)
	}
}

func handleDeleteAdmin(adminService *services.AdminService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		admin := r.Context().Value("admin").(*models.AdminUser)

		// Only super admins can delete other admins
		if !admin.IsSuperAdmin() {
			http.Error(w, "Insufficient permissions", http.StatusForbidden)
			return
		}

		vars := mux.Vars(r)
		adminID, err := uuid.Parse(vars["id"])
		if err != nil {
			http.Error(w, "Invalid admin ID", http.StatusBadRequest)
			return
		}

		// Prevent self-deletion
		if adminID == admin.ID {
			http.Error(w, "Cannot delete your own account", http.StatusBadRequest)
			return
		}

		err = adminService.DeleteAdmin(adminID)
		if err != nil {
			log.Printf("Error deleting admin: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		w.WriteHeader(http.StatusNoContent)
	}
}

// Setup Handlers

func handleSetupStatus(adminService *services.AdminService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		// Check if any admin users exist
		admins, err := adminService.ListAdmins()
		if err != nil {
			log.Printf("Error checking admin users: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		response := map[string]interface{}{
			"requires_setup": len(admins) == 0,
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
	}
}

func handleInitialSetup(adminService *services.AdminService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		// First check if setup is still needed
		admins, err := adminService.ListAdmins()
		if err != nil {
			log.Printf("Error checking admin users during setup: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		if len(admins) > 0 {
			http.Error(w, "Setup already completed", http.StatusConflict)
			return
		}

		var req services.CreateAdminRequest
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		// Validate required fields
		if req.Username == "" || req.Email == "" || req.Password == "" {
			http.Error(w, "Username, email, and password are required", http.StatusBadRequest)
			return
		}

		// Force super admin role for initial setup
		req.Role = "super_admin"

		log.Printf("Creating initial admin user %s", req.Username)

		newAdmin, err := adminService.CreateAdmin(req)
		if err != nil {
			log.Printf("Error creating initial admin: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusCreated)
		json.NewEncoder(w).Encode(map[string]interface{}{
			"success": true,
			"message": "Initial setup completed successfully",
			"admin":   newAdmin,
		})
	}
}

// Debug handler to show registered machines
func handleDebugMachines(machineService *services.MachineService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		log.Printf("Debug endpoint accessed from %s", r.RemoteAddr)

		// Get all machines from database for debugging
		type DebugMachine struct {
			ID              string     `db:"id" json:"id"`
			MachineGUID     string     `db:"machine_guid" json:"machine_guid"`
			Hostname        string     `db:"hostname" json:"hostname"`
			IPAddress       *string    `db:"ip_address" json:"ip_address"`
			OSVersion       *string    `db:"os_version" json:"os_version"`
			CredentialProviderVersion *string `db:"credential_provider_version" json:"credential_provider_version"`
			IsEnabled       bool       `db:"is_enabled" json:"is_enabled"`
			RegistrationMethod string  `db:"registration_method" json:"registration_method"`
			CreatedAt       time.Time  `db:"created_at" json:"created_at"`
			UpdatedAt       time.Time  `db:"updated_at" json:"updated_at"`
			LastSeen        *time.Time `db:"last_seen" json:"last_seen"`
			SecretExpiresAt *time.Time `db:"secret_expires_at" json:"secret_expires_at"`
		}

		var machines []DebugMachine
		err := database.DB.Select(&machines, `
			SELECT id, machine_guid, hostname, ip_address, os_version, credential_provider_version, 
			       is_enabled, registration_method, created_at, updated_at, last_seen, secret_expires_at 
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

// Global Settings Handlers
func handleGetGlobalSettings() http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		log.Printf("Getting global settings")

		// Get the default configuration template
		var configTemplate models.ConfigTemplate
		err := database.DB.Get(&configTemplate, `
			SELECT config_json FROM config_templates
			WHERE is_default = true
			LIMIT 1
		`)

		if err != nil {
			log.Printf("Error fetching global settings: %v", err)
			http.Error(w, "Failed to fetch global settings", http.StatusInternalServerError)
			return
		}

		// Parse the config JSON
		var config map[string]interface{}
		if err := json.Unmarshal([]byte(configTemplate.ConfigJSON), &config); err != nil {
			log.Printf("Error parsing config JSON: %v", err)
			http.Error(w, "Failed to parse configuration", http.StatusInternalServerError)
			return
		}

		// Get the allow_client_totp_storage system setting and merge it into offline config
		allowLocalSecret := database.GetSystemSettingBool("allow_client_totp_storage", false)

		// Ensure offline section exists
		if config["offline"] == nil {
			config["offline"] = make(map[string]interface{})
		}

		offlineConfig, ok := config["offline"].(map[string]interface{})
		if !ok {
			offlineConfig = make(map[string]interface{})
			config["offline"] = offlineConfig
		}

		offlineConfig["allow_local_secret_storage"] = allowLocalSecret

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(config)
	}
}

func handleUpdateGlobalSettings() http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		log.Printf("Updating global settings")

		// Parse request body
		var config map[string]interface{}
		if err := json.NewDecoder(r.Body).Decode(&config); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		// Extract and save the allow_local_secret_storage system setting
		if offlineConfig, ok := config["offline"].(map[string]interface{}); ok {
			if allowLocalSecret, exists := offlineConfig["allow_local_secret_storage"]; exists {
				// Save to system_settings table
				allowValue := "false"
				if allow, ok := allowLocalSecret.(bool); ok && allow {
					allowValue = "true"
				}

				_, err := database.DB.Exec(`
					INSERT INTO system_settings (key, value, description, updated_at)
					VALUES ('allow_client_totp_storage', $1, 'Allow clients to store TOTP secrets locally', NOW())
					ON CONFLICT (key) DO UPDATE SET value = $1, updated_at = NOW()
				`, allowValue)

				if err != nil {
					log.Printf("Error updating allow_client_totp_storage: %v", err)
				}

				// Remove from config before storing in config_templates
				delete(offlineConfig, "allow_local_secret_storage")
			}
		}

		// Convert back to JSON string for storage
		configJSON, err := json.Marshal(config)
		if err != nil {
			http.Error(w, "Failed to process configuration", http.StatusInternalServerError)
			return
		}

		// Update the default configuration template
		_, err = database.DB.Exec(`
			UPDATE config_templates
			SET config_json = $1, updated_at = NOW()
			WHERE is_default = true
		`, string(configJSON))

		if err != nil {
			log.Printf("Error updating global settings: %v", err)
			http.Error(w, "Failed to update global settings", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(map[string]interface{}{
			"success": true,
			"message": "Global settings updated successfully",
		})
	}
}

// Machine Configuration Handlers
func handleGetMachineConfig(machineService *services.MachineService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		machineID := vars["id"]
		
		log.Printf("Getting configuration for machine %s", machineID)

		// First check if machine exists
		var machine models.Machine
		err := database.DB.Get(&machine, "SELECT * FROM machines WHERE id = $1", machineID)
		if err != nil {
			log.Printf("Machine not found: %v", err)
			http.Error(w, "Machine not found", http.StatusNotFound)
			return
		}

		// Get machine-specific configuration if it exists
		var machineConfig models.MachineConfig
		err = database.DB.Get(&machineConfig, `
			SELECT config_json FROM machine_configs 
			WHERE machine_id = $1 AND is_active = true 
			ORDER BY version DESC LIMIT 1
		`, machineID)

		if err != nil {
			// If no machine-specific config exists, fall back to global default
			var configTemplate models.ConfigTemplate
			err = database.DB.Get(&configTemplate, `
				SELECT config_json FROM config_templates 
				WHERE is_default = true 
				LIMIT 1
			`)
			
			if err != nil {
				log.Printf("Error fetching configuration: %v", err)
				http.Error(w, "Failed to fetch configuration", http.StatusInternalServerError)
				return
			}

			w.Header().Set("Content-Type", "application/json")
			w.Write([]byte(configTemplate.ConfigJSON))
			return
		}

		w.Header().Set("Content-Type", "application/json")
		w.Write([]byte(machineConfig.ConfigJSON))
	}
}

func handleUpdateMachineConfig(machineService *services.MachineService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		machineID := vars["id"]
		
		log.Printf("Updating configuration for machine %s", machineID)

		// Parse request body
		var config map[string]interface{}
		if err := json.NewDecoder(r.Body).Decode(&config); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		// Validate machine exists
		var machine models.Machine
		err := database.DB.Get(&machine, "SELECT * FROM machines WHERE id = $1", machineID)
		if err != nil {
			log.Printf("Machine not found: %v", err)
			http.Error(w, "Machine not found", http.StatusNotFound)
			return
		}

		// Convert back to JSON string for storage
		configJSON, err := json.Marshal(config)
		if err != nil {
			http.Error(w, "Failed to process configuration", http.StatusInternalServerError)
			return
		}

		// Deactivate existing configurations
		_, err = database.DB.Exec(`
			UPDATE machine_configs 
			SET is_active = false 
			WHERE machine_id = $1
		`, machineID)

		if err != nil {
			log.Printf("Error deactivating old configs: %v", err)
			http.Error(w, "Failed to update configuration", http.StatusInternalServerError)
			return
		}

		// Get next version number
		var maxVersion int
		err = database.DB.Get(&maxVersion, `
			SELECT COALESCE(MAX(version), 0) 
			FROM machine_configs 
			WHERE machine_id = $1
		`, machineID)

		if err != nil {
			maxVersion = 0
		}

		// Insert new configuration (inactive by default - admin must explicitly enable)
		machineUUID, err := uuid.Parse(machineID)
		if err != nil {
			http.Error(w, "Invalid machine ID format", http.StatusBadRequest)
			return
		}

		_, err = database.DB.Exec(`
			INSERT INTO machine_configs (machine_id, config_json, version, deployed_at, is_active, created_at)
			VALUES ($1, $2, $3, NOW(), false, NOW())
		`, machineUUID, string(configJSON), maxVersion+1)

		if err != nil {
			log.Printf("Error inserting machine config: %v", err)
			http.Error(w, "Failed to update configuration", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(map[string]interface{}{
			"success": true,
			"message": "Machine configuration updated successfully",
			"version": maxVersion + 1,
		})
	}
}

// Machine Logs Handler
func handleGetMachineLogs(machineService *services.MachineService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		machineID := vars["id"]
		
		log.Printf("Getting logs for machine %s", machineID)

		// Validate machine exists
		var machine models.Machine
		err := database.DB.Get(&machine, "SELECT * FROM machines WHERE id = $1", machineID)
		if err != nil {
			log.Printf("Machine not found: %v", err)
			http.Error(w, "Machine not found", http.StatusNotFound)
			return
		}

		// Get limit from query parameter
		limit := 100
		if limitParam := r.URL.Query().Get("limit"); limitParam != "" {
			if parsedLimit, err := strconv.Atoi(limitParam); err == nil && parsedLimit > 0 && parsedLimit <= 1000 {
				limit = parsedLimit
			}
		}

		// For now, we'll return mock log data since we haven't implemented log storage yet
		// In a real implementation, you'd fetch from a logs table or log aggregation system
		type LogEntry struct {
			ID        string    `json:"id"`
			Timestamp time.Time `json:"timestamp"`
			Level     string    `json:"level"`
			Component string    `json:"component"`
			Message   string    `json:"message"`
		}

		// Generate mock logs
		logs := make([]LogEntry, 0, limit)
		levels := []string{"info", "warn", "error", "debug"}
		components := []string{"ConfigService", "AuthenticationService", "RegistrationService", "NetworkService"}
		messages := []string{
			"Machine heartbeat sent successfully",
			"Configuration updated from server",
			"User authentication attempt",
			"Failed to connect to server",
			"OTP validation successful",
			"Machine registration completed",
			"Client secret updated",
			"Cache cleared due to timeout",
			"Log file rotated",
			"Service started successfully",
		}

		for i := 0; i < limit; i++ {
			logs = append(logs, LogEntry{
				ID:        fmt.Sprintf("log-%d", i),
				Timestamp: time.Now().Add(-time.Duration(i) * time.Minute),
				Level:     levels[i%len(levels)],
				Component: components[i%len(components)],
				Message:   messages[i%len(messages)],
			})
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(logs)
	}
}

// Machine Management Handlers
func handleGetMachine(machineService *services.MachineService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		machineID := vars["id"]
		
		log.Printf("Getting machine %s", machineID)

		machine, err := machineService.GetMachineById(machineID)
		if err != nil {
			log.Printf("Machine not found: %v", err)
			http.Error(w, "Machine not found", http.StatusNotFound)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(machine)
	}
}

// Machine Configuration Management Handlers
func handleEnableMachineConfig() http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		machineID := vars["id"]
		
		log.Printf("Enabling custom configuration for machine %s", machineID)

		// Validate machine exists
		var machine models.Machine
		err := database.DB.Get(&machine, "SELECT * FROM machines WHERE id = $1", machineID)
		if err != nil {
			log.Printf("Machine not found: %v", err)
			http.Error(w, "Machine not found", http.StatusNotFound)
			return
		}

		// Check if machine has any configurations
		var configCount int
		err = database.DB.Get(&configCount, `
			SELECT COUNT(*) FROM machine_configs 
			WHERE machine_id = $1
		`, machineID)
		
		if err != nil || configCount == 0 {
			http.Error(w, "No custom configuration found for this machine. Please create a configuration first.", http.StatusBadRequest)
			return
		}

		// Enable the latest configuration
		_, err = database.DB.Exec(`
			UPDATE machine_configs 
			SET is_active = true 
			WHERE machine_id = $1 
			AND id = (
				SELECT id FROM machine_configs 
				WHERE machine_id = $1 
				ORDER BY version DESC 
				LIMIT 1
			)
		`, machineID)

		if err != nil {
			log.Printf("Error enabling machine config: %v", err)
			http.Error(w, "Failed to enable custom configuration", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(map[string]interface{}{
			"success": true,
			"message": "Custom configuration enabled for machine",
		})
	}
}

func handleDisableMachineConfig() http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		machineID := vars["id"]
		
		log.Printf("Disabling custom configuration for machine %s", machineID)

		// Validate machine exists
		var machine models.Machine
		err := database.DB.Get(&machine, "SELECT * FROM machines WHERE id = $1", machineID)
		if err != nil {
			log.Printf("Machine not found: %v", err)
			http.Error(w, "Machine not found", http.StatusNotFound)
			return
		}

		// Disable all configurations for this machine (machine will use global config)
		_, err = database.DB.Exec(`
			UPDATE machine_configs 
			SET is_active = false 
			WHERE machine_id = $1
		`, machineID)

		if err != nil {
			log.Printf("Error disabling machine config: %v", err)
			http.Error(w, "Failed to disable custom configuration", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(map[string]interface{}{
			"success": true,
			"message": "Custom configuration disabled for machine. Machine will use global configuration.",
		})
	}
}

// Token Management Handlers

func handleGetDeployTokens(tokenService *services.TokenService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		log.Printf("Getting deploy tokens")

		tokens, err := tokenService.GetDeployTokens()
		if err != nil {
			log.Printf("Error getting deploy tokens: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(tokens)
	}
}

func handleCreateDeployToken(tokenService *services.TokenService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		admin := r.Context().Value("admin").(*models.AdminUser)

		var req services.CreateDeployTokenRequest
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		if req.Name == "" {
			http.Error(w, "Token name is required", http.StatusBadRequest)
			return
		}

		// Set created by
		createdBy := admin.Username
		req.CreatedBy = &createdBy

		log.Printf("Creating deploy token '%s' by %s", req.Name, admin.Username)

		response, err := tokenService.CreateDeployToken(req)
		if err != nil {
			log.Printf("Error creating deploy token: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusCreated)
		json.NewEncoder(w).Encode(response)
	}
}

func handleUpdateDeployToken(tokenService *services.TokenService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		tokenID := vars["id"]

		var req services.UpdateDeployTokenRequest
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		log.Printf("Updating deploy token %s", tokenID)

		token, err := tokenService.UpdateDeployToken(tokenID, req)
		if err != nil {
			log.Printf("Error updating deploy token: %v", err)
			if err.Error() == "invalid token ID: invalid UUID length" {
				http.Error(w, "Invalid token ID", http.StatusBadRequest)
			} else {
				http.Error(w, "Internal server error", http.StatusInternalServerError)
			}
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(token)
	}
}

func handleDeleteDeployToken(tokenService *services.TokenService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		tokenID := vars["id"]

		log.Printf("Deleting deploy token %s", tokenID)

		err := tokenService.DeleteDeployToken(tokenID)
		if err != nil {
			log.Printf("Error deleting deploy token: %v", err)
			if err.Error() == "invalid token ID: invalid UUID length" {
				http.Error(w, "Invalid token ID", http.StatusBadRequest)
			} else if err.Error() == "deploy token not found" {
				http.Error(w, "Deploy token not found", http.StatusNotFound)
			} else {
				http.Error(w, "Internal server error", http.StatusInternalServerError)
			}
			return
		}

		w.WriteHeader(http.StatusNoContent)
	}
}

func handleGetManualTokens(tokenService *services.TokenService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		log.Printf("Getting manual tokens")

		tokens, err := tokenService.GetManualTokens()
		if err != nil {
			log.Printf("Error getting manual tokens: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(tokens)
	}
}

func handleCreateManualToken(tokenService *services.TokenService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		admin := r.Context().Value("admin").(*models.AdminUser)

		var req services.CreateManualTokenRequest
		if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
			http.Error(w, "Invalid JSON", http.StatusBadRequest)
			return
		}

		if req.MachineGUID == "" {
			http.Error(w, "Machine GUID is required", http.StatusBadRequest)
			return
		}

		// Validate GUID format
		if _, err := uuid.Parse(req.MachineGUID); err != nil {
			http.Error(w, "Invalid machine GUID format", http.StatusBadRequest)
			return
		}

		// Set created by
		createdBy := admin.Username
		req.CreatedBy = &createdBy

		log.Printf("Creating manual token for machine %s by %s", req.MachineGUID, admin.Username)

		response, err := tokenService.CreateManualToken(req)
		if err != nil {
			log.Printf("Error creating manual token: %v", err)
			http.Error(w, "Internal server error", http.StatusInternalServerError)
			return
		}

		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusCreated)
		json.NewEncoder(w).Encode(response)
	}
}

func handleDeleteManualToken(tokenService *services.TokenService) http.HandlerFunc {
	return func(w http.ResponseWriter, r *http.Request) {
		vars := mux.Vars(r)
		tokenID := vars["id"]

		log.Printf("Deleting manual token %s", tokenID)

		err := tokenService.DeleteManualToken(tokenID)
		if err != nil {
			log.Printf("Error deleting manual token: %v", err)
			if err.Error() == "invalid token ID: invalid UUID length" {
				http.Error(w, "Invalid token ID", http.StatusBadRequest)
			} else if err.Error() == "manual token not found" {
				http.Error(w, "Manual token not found", http.StatusNotFound)
			} else {
				http.Error(w, "Internal server error", http.StatusInternalServerError)
			}
			return
		}

		w.WriteHeader(http.StatusNoContent)
	}
}

// AD Sync Handler Wrappers

func handleGetADSyncConfig(w http.ResponseWriter, r *http.Request) {
	handlers.HandleGetADSyncConfig(w, r)
}

func handleUpdateADSyncConfig(w http.ResponseWriter, r *http.Request) {
	handlers.HandleUpdateADSyncConfig(w, r)
}

func handleTestADConnection(w http.ResponseWriter, r *http.Request) {
	handlers.HandleTestADConnection(w, r)
}

func handleStartADSync(w http.ResponseWriter, r *http.Request) {
	handlers.HandleStartADSync(w, r)
}

func handleGetADSyncJobStatus(w http.ResponseWriter, r *http.Request) {
	handlers.HandleGetADSyncJobStatus(w, r)
}

func handleGetADSyncHistory(w http.ResponseWriter, r *http.Request) {
	handlers.HandleGetADSyncHistory(w, r)
}

func handleGetADSyncStats(w http.ResponseWriter, r *http.Request) {
	handlers.HandleGetADSyncStats(w, r)
}

func handleListEntraGroups(w http.ResponseWriter, r *http.Request) {
	handlers.HandleListEntraGroups(w, r)
}
