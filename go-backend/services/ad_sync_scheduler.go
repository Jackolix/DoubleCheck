package services

import (
	"encoding/json"
	"fmt"
	"log"
	"time"

	"2fa-backend/database"

	"github.com/robfig/cron/v3"
)

type ADSyncScheduler struct {
	cron       *cron.Cron
	syncJob    cron.EntryID
	isRunning  bool
	lastConfig *ADSyncConfig
}

func NewADSyncScheduler() *ADSyncScheduler {
	// Create cron with seconds precision
	c := cron.New(cron.WithSeconds())
	
	return &ADSyncScheduler{
		cron: c,
	}
}

// Start starts the sync scheduler
func (ass *ADSyncScheduler) Start() error {
	if ass.isRunning {
		return nil
	}
	
	// Load and apply current configuration
	err := ass.loadAndApplyConfig()
	if err != nil {
		log.Printf("Warning: Failed to load AD sync config: %v", err)
	}
	
	ass.cron.Start()
	ass.isRunning = true
	
	log.Println("AD sync scheduler started")
	return nil
}

// Stop stops the sync scheduler
func (ass *ADSyncScheduler) Stop() {
	if !ass.isRunning {
		return
	}
	
	ass.cron.Stop()
	ass.isRunning = false
	
	log.Println("AD sync scheduler stopped")
}

// UpdateConfig updates the scheduler configuration
func (ass *ADSyncScheduler) UpdateConfig(config *ADSyncConfig) error {
	if !ass.isRunning {
		ass.lastConfig = config
		return nil
	}
	
	// Remove existing job if any
	if ass.syncJob != 0 {
		ass.cron.Remove(ass.syncJob)
		ass.syncJob = 0
	}
	
	// Add new job if enabled and schedule is provided
	if config.Enabled && config.Schedule != "" {
		jobID, err := ass.cron.AddFunc(config.Schedule, func() {
			ass.runScheduledSync(config)
		})
		
		if err != nil {
			return fmt.Errorf("failed to schedule sync job: %v", err)
		}
		
		ass.syncJob = jobID
		log.Printf("AD sync scheduled with cron pattern: %s", config.Schedule)
	}
	
	ass.lastConfig = config
	return nil
}

// GetStatus returns current scheduler status
func (ass *ADSyncScheduler) GetStatus() map[string]interface{} {
	status := map[string]interface{}{
		"running":     ass.isRunning,
		"job_active":  ass.syncJob != 0,
		"next_run":    nil,
		"schedule":    nil,
		"sync_enabled": false,
	}
	
	if ass.lastConfig != nil {
		status["sync_enabled"] = ass.lastConfig.Enabled
		status["schedule"] = ass.lastConfig.Schedule
		status["sync_mode"] = ass.lastConfig.SyncMode
	}
	
	// Get next run time if job is scheduled
	if ass.syncJob != 0 {
		entries := ass.cron.Entries()
		for _, entry := range entries {
			if entry.ID == ass.syncJob {
				status["next_run"] = entry.Next
				break
			}
		}
	}
	
	return status
}

// loadAndApplyConfig loads configuration from database and applies it
func (ass *ADSyncScheduler) loadAndApplyConfig() error {
	var configData string
	err := database.DB.Get(&configData, `
		SELECT config_data FROM ad_sync_config 
		WHERE config_name = 'default' AND is_active = true
	`)
	
	if err != nil {
		return fmt.Errorf("failed to load config: %v", err)
	}
	
	var config ADSyncConfig
	err = json.Unmarshal([]byte(configData), &config)
	if err != nil {
		return fmt.Errorf("failed to parse config: %v", err)
	}
	
	return ass.UpdateConfig(&config)
}

// runScheduledSync executes a scheduled sync operation
func (ass *ADSyncScheduler) runScheduledSync(config *ADSyncConfig) {
	log.Printf("Starting scheduled AD sync (mode: %s)", config.SyncMode)
	
	// Create sync service
	syncService := NewADSyncService(config)
	
	// Create sync job record
	jobRecord := NewSyncJobRecord(config.SyncMode, config)
	err := jobRecord.Start()
	if err != nil {
		log.Printf("Failed to create sync job record: %v", err)
		return
	}
	
	// Execute sync
	result, err := syncService.SyncUsers()
	
	// Update job record with results
	if err != nil {
		jobRecord.Fail(err, result)
		log.Printf("Scheduled AD sync failed: %v", err)
	} else {
		jobRecord.Complete(result)
		log.Printf("Scheduled AD sync completed: %d users found, %d created, %d updated, %d errors",
			result.UsersFound, result.UsersCreated, result.UsersUpdated, len(result.Errors))
	}
}

// SyncJobRecord tracks individual sync job execution
type SyncJobRecord struct {
	JobID      string
	SyncMode   string
	Config     *ADSyncConfig
	StartTime  time.Time
}

func NewSyncJobRecord(syncMode string, config *ADSyncConfig) *SyncJobRecord {
	return &SyncJobRecord{
		JobID:     generateJobID(),
		SyncMode:  syncMode,
		Config:    config,
		StartTime: time.Now(),
	}
}

// Start creates the initial job record in database
func (sjr *SyncJobRecord) Start() error {
	configData, _ := json.Marshal(sjr.Config)
	
	_, err := database.DB.Exec(`
		INSERT INTO ad_sync_jobs (id, sync_mode, status, config_snapshot, started_at)
		VALUES ($1, $2, 'running', $3, $4)
	`, sjr.JobID, sjr.SyncMode, string(configData), sjr.StartTime)
	
	return err
}

// Complete updates job record with successful completion
func (sjr *SyncJobRecord) Complete(result *SyncResult) error {
	errorDetails, _ := json.Marshal(result.Errors)
	
	_, err := database.DB.Exec(`
		UPDATE ad_sync_jobs SET 
			status = 'completed',
			completed_at = NOW(),
			duration_seconds = EXTRACT(EPOCH FROM (NOW() - started_at)),
			users_found = $1,
			users_created = $2,
			users_updated = $3,
			errors_count = $4,
			error_details = $5
		WHERE id = $6
	`, result.UsersFound, result.UsersCreated, result.UsersUpdated, 
	   len(result.Errors), string(errorDetails), sjr.JobID)
	
	return err
}

// Fail updates job record with failure information
func (sjr *SyncJobRecord) Fail(syncErr error, result *SyncResult) error {
	errorDetails := []string{}
	if result != nil {
		errorDetails = result.Errors
	}
	if syncErr != nil {
		errorDetails = append(errorDetails, syncErr.Error())
	}
	
	errorDetailsJSON, _ := json.Marshal(errorDetails)
	
	usersFound := 0
	usersCreated := 0
	usersUpdated := 0
	if result != nil {
		usersFound = result.UsersFound
		usersCreated = result.UsersCreated
		usersUpdated = result.UsersUpdated
	}
	
	_, err := database.DB.Exec(`
		UPDATE ad_sync_jobs SET 
			status = 'failed',
			completed_at = NOW(),
			duration_seconds = EXTRACT(EPOCH FROM (NOW() - started_at)),
			users_found = $1,
			users_created = $2,
			users_updated = $3,
			errors_count = $4,
			error_details = $5
		WHERE id = $6
	`, usersFound, usersCreated, usersUpdated, 
	   len(errorDetails), string(errorDetailsJSON), sjr.JobID)
	
	return err
}

// generateJobID creates a unique job ID
func generateJobID() string {
	return fmt.Sprintf("sync_%d", time.Now().Unix())
}

// Global scheduler instance
var globalSyncScheduler *ADSyncScheduler

// InitializeSyncScheduler initializes the global sync scheduler
func InitializeSyncScheduler() error {
	if globalSyncScheduler != nil {
		return nil // Already initialized
	}
	
	globalSyncScheduler = NewADSyncScheduler()
	return globalSyncScheduler.Start()
}

// GetSyncScheduler returns the global sync scheduler instance
func GetSyncScheduler() *ADSyncScheduler {
	return globalSyncScheduler
}

// ShutdownSyncScheduler stops the global sync scheduler
func ShutdownSyncScheduler() {
	if globalSyncScheduler != nil {
		globalSyncScheduler.Stop()
	}
}