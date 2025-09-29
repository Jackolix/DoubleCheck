package handlers

import (
	"database/sql"
	"encoding/json"
	"log"
	"net/http"
	"strconv"
	"time"

	"2fa-backend/database"
	"2fa-backend/services"

	"github.com/gorilla/mux"
	"github.com/google/uuid"
)

// GetADSyncConfig returns the current AD sync configuration
func HandleGetADSyncConfig(w http.ResponseWriter, r *http.Request) {
	var config services.ADSyncConfig
	var configData string
	
	err := database.DB.Get(&configData, `
		SELECT config_data FROM ad_sync_config 
		WHERE config_name = 'default' AND is_active = true
	`)
	
	if err != nil {
		if err == sql.ErrNoRows {
			// Return default configuration
			config = services.ADSyncConfig{
				Enabled:  false,
				SyncMode: "ldap",
				AttributeMap: services.ADAttributeMap{
					Username:    "sAMAccountName",
					DisplayName: "displayName",
					Email:       "mail",
					UserSID:     "objectSid",
					Department:  "department",
					Title:       "title",
				},
			}
		} else {
			http.Error(w, "Failed to get sync configuration", http.StatusInternalServerError)
			return
		}
	} else {
		err = json.Unmarshal([]byte(configData), &config)
		if err != nil {
			http.Error(w, "Failed to parse sync configuration", http.StatusInternalServerError)
			return
		}
	}
	
	response := map[string]interface{}{
		"success": true,
		"data":    config,
	}
	
	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}

// UpdateADSyncConfig updates the AD sync configuration
func HandleUpdateADSyncConfig(w http.ResponseWriter, r *http.Request) {
	var config services.ADSyncConfig
	
	if err := json.NewDecoder(r.Body).Decode(&config); err != nil {
		http.Error(w, "Invalid configuration format", http.StatusBadRequest)
		return
	}
	
	// Validate configuration
	if config.Enabled {
		if config.SyncMode != "ldap" && config.SyncMode != "entra" {
			http.Error(w, "Invalid sync mode: must be 'ldap' or 'entra'", http.StatusBadRequest)
			return
		}
		
		// Validate LDAP configuration
		if config.SyncMode == "ldap" {
			if config.LDAPServer == "" || config.LDAPBaseDN == "" || config.LDAPBindUser == "" {
				http.Error(w, "Incomplete LDAP configuration: server, base DN, and bind user are required", http.StatusBadRequest)
				return
			}
		}
		
		// Validate Entra configuration
		if config.SyncMode == "entra" {
			if config.EntraTenantID == "" || config.EntraClientID == "" || config.EntraClientSecret == "" {
				http.Error(w, "Incomplete Entra configuration: tenant ID, client ID, and client secret are required", http.StatusBadRequest)
				return
			}
		}
	}
	
	// Serialize configuration
	configData, err := json.Marshal(config)
	if err != nil {
		http.Error(w, "Failed to serialize configuration", http.StatusInternalServerError)
		return
	}
	
	// Update or insert configuration
	_, err = database.DB.Exec(`
		INSERT INTO ad_sync_config (config_name, config_data, is_active, updated_at)
		VALUES ('default', $1, true, NOW())
		ON CONFLICT (config_name)
		DO UPDATE SET config_data = $1, updated_at = NOW()
	`, string(configData))
	
	if err != nil {
		http.Error(w, "Failed to save configuration", http.StatusInternalServerError)
		return
	}
	
	// Update scheduler configuration
	if scheduler := services.GetSyncScheduler(); scheduler != nil {
		scheduler.UpdateConfig(&config)
	}
	
	response := map[string]interface{}{
		"success": true,
		"message": "AD sync configuration updated successfully",
		"data":    config,
	}
	
	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}

// TestADConnection tests the AD connection without syncing
func HandleTestADConnection(w http.ResponseWriter, r *http.Request) {
	var config services.ADSyncConfig
	
	if err := json.NewDecoder(r.Body).Decode(&config); err != nil {
		http.Error(w, "Invalid configuration format", http.StatusBadRequest)
		return
	}
	
	// Create temporary service with test configuration
	testService := services.NewADSyncService(&config)
	
	// Test connection
	err := testService.TestConnection()
	
	response := map[string]interface{}{
		"tested_at": time.Now(),
	}
	
	if err != nil {
		response["success"] = false
		response["connected"] = false
		response["error"] = "Connection test failed"
		response["message"] = err.Error()
	} else {
		response["success"] = true
		response["connected"] = true
		response["message"] = "Connection test successful"
	}
	
	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}

// StartADSync manually triggers an AD sync
func HandleStartADSync(w http.ResponseWriter, r *http.Request) {
	log.Printf("[AD_SYNC_HANDLER] Manual sync triggered")
	
	// Get current configuration
	log.Printf("[AD_SYNC_HANDLER] Getting sync configuration...")
	var configData string
	err := database.DB.Get(&configData, `
		SELECT config_data FROM ad_sync_config 
		WHERE config_name = 'default' AND is_active = true
	`)
	
	if err != nil {
		log.Printf("[AD_SYNC_HANDLER] ERROR: Failed to get sync configuration: %v", err)
		http.Error(w, "Failed to get sync configuration", http.StatusInternalServerError)
		return
	}
	
	log.Printf("[AD_SYNC_HANDLER] Retrieved config data: %s", configData)
	var config services.ADSyncConfig
	err = json.Unmarshal([]byte(configData), &config)
	if err != nil {
		log.Printf("[AD_SYNC_HANDLER] ERROR: Failed to parse sync configuration: %v", err)
		http.Error(w, "Failed to parse sync configuration", http.StatusInternalServerError)
		return
	}
	
	log.Printf("[AD_SYNC_HANDLER] Config parsed - Enabled: %t, Mode: %s", config.Enabled, config.SyncMode)
	if !config.Enabled {
		log.Printf("[AD_SYNC_HANDLER] AD sync is disabled in config")
		http.Error(w, "AD sync is disabled", http.StatusBadRequest)
		return
	}
	
	// Create sync service
	log.Printf("[AD_SYNC_HANDLER] Creating sync service")
	syncService := services.NewADSyncService(&config)
	
	// Create sync job record
	jobID := uuid.New()
	log.Printf("[AD_SYNC_HANDLER] Creating sync job with ID: %s", jobID.String())
	_, err = database.DB.Exec(`
		INSERT INTO ad_sync_jobs (id, sync_mode, status, config_snapshot)
		VALUES ($1, $2, 'running', $3)
	`, jobID, config.SyncMode, string(configData))
	
	if err != nil {
		http.Error(w, "Failed to create sync job", http.StatusInternalServerError)
		return
	}
	
	// Start sync in background
	log.Printf("[AD_SYNC_HANDLER] Starting sync in background goroutine")
	go func() {
		log.Printf("[AD_SYNC_HANDLER] Background sync started for job %s", jobID.String())
		result, err := syncService.SyncUsers()
		
		// Update job record
		status := "completed"
		if err != nil || !result.Success {
			status = "failed"
		}
		
		var errorDetails []string
		if result != nil {
			errorDetails = result.Errors
		}
		if err != nil {
			errorDetails = append(errorDetails, err.Error())
		}
		
		errorDetailsJSON, _ := json.Marshal(errorDetails)
		
		if result != nil {
			database.DB.Exec(`
				UPDATE ad_sync_jobs SET 
					status = $1,
					completed_at = NOW(),
					duration_seconds = EXTRACT(EPOCH FROM (NOW() - started_at)),
					users_found = $2,
					users_created = $3,
					users_updated = $4,
					errors_count = $5,
					error_details = $6
				WHERE id = $7
			`, status, result.UsersFound, result.UsersCreated, result.UsersUpdated, 
			   len(errorDetails), string(errorDetailsJSON), jobID)
		}
	}()
	
	response := map[string]interface{}{
		"success": true,
		"message": "AD sync started successfully",
		"job_id":  jobID.String(),
	}
	
	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}

// GetADSyncJobStatus returns the status of a specific sync job
func HandleGetADSyncJobStatus(w http.ResponseWriter, r *http.Request) {
	vars := mux.Vars(r)
	jobID := vars["jobId"]
	
	jobUUID, err := uuid.Parse(jobID)
	if err != nil {
		http.Error(w, "Invalid job ID", http.StatusBadRequest)
		return
	}
	
	var job struct {
		ID              string    `db:"id"`
		SyncMode        string    `db:"sync_mode"`
		Status          string    `db:"status"`
		StartedAt       time.Time `db:"started_at"`
		CompletedAt     *time.Time `db:"completed_at"`
		DurationSeconds *int      `db:"duration_seconds"`
		UsersFound      int       `db:"users_found"`
		UsersCreated    int       `db:"users_created"`
		UsersUpdated    int       `db:"users_updated"`
		ErrorsCount     int       `db:"errors_count"`
		ErrorDetails    []byte    `db:"error_details"`
	}
	
	err = database.DB.Get(&job, `
		SELECT id, sync_mode, status, started_at, completed_at, duration_seconds,
		       users_found, users_created, users_updated, errors_count, error_details
		FROM ad_sync_jobs WHERE id = $1
	`, jobUUID)
	
	if err != nil {
		if err == sql.ErrNoRows {
			http.Error(w, "Sync job not found", http.StatusNotFound)
			return
		}
		
		http.Error(w, "Failed to get sync job", http.StatusInternalServerError)
		return
	}
	
	// Parse error details
	var errorDetails []string
	if len(job.ErrorDetails) > 0 {
		json.Unmarshal(job.ErrorDetails, &errorDetails)
	}
	
	response := map[string]interface{}{
		"success":       true,
		"job_id":        job.ID,
		"sync_mode":     job.SyncMode,
		"status":        job.Status,
		"started_at":    job.StartedAt,
		"users_found":   job.UsersFound,
		"users_created": job.UsersCreated,
		"users_updated": job.UsersUpdated,
		"errors_count":  job.ErrorsCount,
	}
	
	if job.CompletedAt != nil {
		response["completed_at"] = job.CompletedAt
	}
	if job.DurationSeconds != nil {
		response["duration_seconds"] = job.DurationSeconds
	}
	if len(errorDetails) > 0 {
		response["error_details"] = errorDetails
	}
	
	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}

// GetADSyncHistory returns recent sync job history
func HandleGetADSyncHistory(w http.ResponseWriter, r *http.Request) {
	limit := 20 // Default limit
	if limitStr := r.URL.Query().Get("limit"); limitStr != "" {
		if parsedLimit, err := strconv.Atoi(limitStr); err == nil && parsedLimit > 0 && parsedLimit <= 100 {
			limit = parsedLimit
		}
	}
	
	var jobs []struct {
		ID              string     `db:"id" json:"job_id"`
		SyncMode        string     `db:"sync_mode" json:"sync_mode"`
		Status          string     `db:"status" json:"status"`
		StartedAt       time.Time  `db:"started_at" json:"started_at"`
		CompletedAt     *time.Time `db:"completed_at" json:"completed_at"`
		DurationSeconds *int       `db:"duration_seconds" json:"duration_seconds"`
		UsersFound      int        `db:"users_found" json:"users_found"`
		UsersCreated    int        `db:"users_created" json:"users_created"`
		UsersUpdated    int        `db:"users_updated" json:"users_updated"`
		ErrorsCount     int        `db:"errors_count" json:"errors_count"`
	}
	
	err := database.DB.Select(&jobs, `
		SELECT id, sync_mode, status, started_at, completed_at, duration_seconds,
		       users_found, users_created, users_updated, errors_count
		FROM ad_sync_jobs 
		ORDER BY started_at DESC 
		LIMIT $1
	`, limit)
	
	if err != nil {
		http.Error(w, "Failed to get sync history", http.StatusInternalServerError)
		return
	}
	
	response := map[string]interface{}{
		"success": true,
		"data":    jobs,
		"count":   len(jobs),
	}
	
	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}

// GetADSyncStats returns aggregated sync statistics
func HandleGetADSyncStats(w http.ResponseWriter, r *http.Request) {
	// Get last 30 days of sync statistics
	var stats struct {
		TotalJobs       int `db:"total_jobs"`
		SuccessfulJobs  int `db:"successful_jobs"`
		FailedJobs      int `db:"failed_jobs"`
		TotalUsersFound int `db:"total_users_found"`
		TotalCreated    int `db:"total_created"`
		TotalUpdated    int `db:"total_updated"`
	}
	
	err := database.DB.Get(&stats, `
		SELECT 
			COUNT(*) as total_jobs,
			COUNT(CASE WHEN status = 'completed' THEN 1 END) as successful_jobs,
			COUNT(CASE WHEN status = 'failed' THEN 1 END) as failed_jobs,
			COALESCE(SUM(users_found), 0) as total_users_found,
			COALESCE(SUM(users_created), 0) as total_created,
			COALESCE(SUM(users_updated), 0) as total_updated
		FROM ad_sync_jobs 
		WHERE started_at >= NOW() - INTERVAL '30 days'
	`)
	
	if err != nil {
		http.Error(w, "Failed to get sync statistics", http.StatusInternalServerError)
		return
	}
	
	// Get latest sync job info
	var latestSync struct {
		StartedAt *time.Time `db:"started_at"`
		Status    *string    `db:"status"`
	}
	
	database.DB.Get(&latestSync, `
		SELECT started_at, status FROM ad_sync_jobs 
		ORDER BY started_at DESC LIMIT 1
	`)
	
	response := map[string]interface{}{
		"success": true,
		"data": map[string]interface{}{
			"period_days":       30,
			"total_jobs":        stats.TotalJobs,
			"successful_jobs":   stats.SuccessfulJobs,
			"failed_jobs":       stats.FailedJobs,
			"total_users_found": stats.TotalUsersFound,
			"total_created":     stats.TotalCreated,
			"total_updated":     stats.TotalUpdated,
		},
	}
	
	if latestSync.StartedAt != nil {
		response["data"].(map[string]interface{})["last_sync_at"] = latestSync.StartedAt
		response["data"].(map[string]interface{})["last_sync_status"] = latestSync.Status
	}
	
	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}

// ListEntraGroups lists available Entra ID groups for selection
func HandleListEntraGroups(w http.ResponseWriter, r *http.Request) {
	log.Printf("[AD_SYNC_HANDLER] Listing Entra groups")
	
	var config services.ADSyncConfig
	
	if err := json.NewDecoder(r.Body).Decode(&config); err != nil {
		log.Printf("[AD_SYNC_HANDLER] ERROR: Invalid configuration format: %v", err)
		http.Error(w, "Invalid configuration format", http.StatusBadRequest)
		return
	}
	
	if config.SyncMode != "entra" {
		log.Printf("[AD_SYNC_HANDLER] ERROR: Invalid sync mode for group listing: %s", config.SyncMode)
		http.Error(w, "Group listing only available for Entra sync mode", http.StatusBadRequest)
		return
	}
	
	if config.EntraTenantID == "" || config.EntraClientID == "" || config.EntraClientSecret == "" {
		log.Printf("[AD_SYNC_HANDLER] ERROR: Missing Entra credentials")
		http.Error(w, "Missing Entra ID credentials", http.StatusBadRequest)
		return
	}
	
	// Create temporary service to list groups
	log.Printf("[AD_SYNC_HANDLER] Creating temporary sync service for group listing")
	testService := services.NewADSyncService(&config)
	
	// List groups
	groups, err := testService.ListEntraGroups()
	if err != nil {
		log.Printf("[AD_SYNC_HANDLER] ERROR: Failed to list groups: %v", err)
		response := map[string]interface{}{
			"success": false,
			"error":   "Failed to list groups",
			"message": err.Error(),
		}
		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusInternalServerError)
		json.NewEncoder(w).Encode(response)
		return
	}
	
	log.Printf("[AD_SYNC_HANDLER] Successfully listed %d groups", len(groups))
	response := map[string]interface{}{
		"success": true,
		"groups":  groups,
		"count":   len(groups),
	}
	
	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}