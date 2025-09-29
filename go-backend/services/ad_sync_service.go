package services

import (
	"crypto/tls"
	"encoding/json"
	"fmt"
	"io"
	"log"
	"net/http"
	"strings"
	"time"

	"2fa-backend/database"
	"2fa-backend/models"

	"github.com/go-ldap/ldap/v3"
	"github.com/google/uuid"
)

type ADSyncService struct {
	config *ADSyncConfig
}

type ADSyncConfig struct {
	// Common settings
	Enabled     bool   `json:"enabled"`
	SyncMode    string `json:"sync_mode"` // "ldap" or "entra"
	Schedule    string `json:"schedule"`  // cron format
	
	// LDAP settings (on-premises AD)
	LDAPServer   string `json:"ldap_server"`
	LDAPPort     int    `json:"ldap_port"`
	LDAPBaseDN   string `json:"ldap_base_dn"`
	LDAPBindUser string `json:"ldap_bind_user"`
	LDAPBindPass string `json:"ldap_bind_pass"`
	LDAPFilter   string `json:"ldap_filter"`
	LDAPTLSSkip  bool   `json:"ldap_tls_skip_verify"`
	
	// Entra ID settings (Azure AD)
	EntraTenantID     string `json:"entra_tenant_id"`
	EntraClientID     string `json:"entra_client_id"`
	EntraClientSecret string `json:"entra_client_secret"`
	EntraFilter       string `json:"entra_filter"`
	EntraGroupID      string `json:"entra_group_id"`      // Optional: Only sync users from this group
	EntraGroupName    string `json:"entra_group_name"`    // Optional: Group name for reference
	
	// Attribute mappings
	AttributeMap ADAttributeMap `json:"attribute_map"`
}

type ADAttributeMap struct {
	Username    string `json:"username"`    // sAMAccountName, userPrincipalName
	Domain      string `json:"domain"`      // domain from UPN or static
	DisplayName string `json:"display_name"` // displayName, cn
	Email       string `json:"email"`       // mail, userPrincipalName
	UserSID     string `json:"user_sid"`    // objectSid
	Department  string `json:"department"`  // department
	Title       string `json:"title"`       // title
}

type SyncResult struct {
	Success      bool              `json:"success"`
	StartTime    time.Time         `json:"start_time"`
	EndTime      time.Time         `json:"end_time"`
	Duration     string            `json:"duration"`
	UsersFound   int               `json:"users_found"`
	UsersCreated int               `json:"users_created"`
	UsersUpdated int               `json:"users_updated"`
	Errors       []string          `json:"errors"`
	Details      map[string]string `json:"details"`
}

type ADUser struct {
	Username    string `json:"username"`
	Domain      string `json:"domain"`
	DisplayName string `json:"display_name"`
	Email       string `json:"email"`
	UserSID     string `json:"user_sid"`
	Department  string `json:"department"`
	Title       string `json:"title"`
	Enabled     bool   `json:"enabled"`
}

type EntraToken struct {
	AccessToken string `json:"access_token"`
	TokenType   string `json:"token_type"`
	ExpiresIn   int    `json:"expires_in"`
}

type EntraUser struct {
	ID                string `json:"id"`
	UserPrincipalName string `json:"userPrincipalName"`
	DisplayName       string `json:"displayName"`
	GivenName         string `json:"givenName"`
	Surname           string `json:"surname"`
	Mail              string `json:"mail"`
	Department        string `json:"department"`
	JobTitle          string `json:"jobTitle"`
	AccountEnabled    bool   `json:"accountEnabled"`
}

type EntraResponse struct {
	Value    []EntraUser `json:"value"`
	NextLink string      `json:"@odata.nextLink"`
}

type EntraGroup struct {
	ID              string   `json:"id"`
	DisplayName     string   `json:"displayName"`
	Description     string   `json:"description"`
	GroupTypes      []string `json:"groupTypes"`
	MailEnabled     bool     `json:"mailEnabled"`
	SecurityEnabled bool     `json:"securityEnabled"`
}

type EntraGroupsResponse struct {
	Value    []EntraGroup `json:"value"`
	NextLink string       `json:"@odata.nextLink"`
}

func NewADSyncService(config *ADSyncConfig) *ADSyncService {
	if config == nil {
		config = &ADSyncConfig{
			Enabled:  false,
			SyncMode: "ldap",
			AttributeMap: ADAttributeMap{
				Username:    "sAMAccountName",
				DisplayName: "displayName",
				Email:       "mail",
				UserSID:     "objectSid",
				Department:  "department",
				Title:       "title",
			},
		}
	}
	return &ADSyncService{config: config}
}

// SyncUsers performs user synchronization from AD
func (ads *ADSyncService) SyncUsers() (*SyncResult, error) {
	log.Printf("[AD_SYNC] Starting sync - Mode: %s, Enabled: %t", ads.config.SyncMode, ads.config.Enabled)
	
	if !ads.config.Enabled {
		log.Printf("[AD_SYNC] Sync is disabled, exiting")
		return &SyncResult{
			Success: false,
			Errors:  []string{"AD sync is disabled"},
		}, fmt.Errorf("AD sync is disabled")
	}

	result := &SyncResult{
		StartTime: time.Now(),
		Details:   make(map[string]string),
	}

	log.Printf("[AD_SYNC] Fetching users from %s", ads.config.SyncMode)
	var users []ADUser
	var err error

	switch ads.config.SyncMode {
	case "ldap":
		log.Printf("[AD_SYNC] Using LDAP mode")
		users, err = ads.syncFromLDAP()
	case "entra":
		log.Printf("[AD_SYNC] Using Entra mode")
		users, err = ads.syncFromEntra()
	default:
		log.Printf("[AD_SYNC] ERROR: Unsupported sync mode: %s", ads.config.SyncMode)
		err = fmt.Errorf("unsupported sync mode: %s", ads.config.SyncMode)
	}

	if err != nil {
		log.Printf("[AD_SYNC] ERROR: Failed to fetch users: %v", err)
		result.Success = false
		result.Errors = append(result.Errors, err.Error())
		result.EndTime = time.Now()
		result.Duration = result.EndTime.Sub(result.StartTime).String()
		return result, err
	}

	log.Printf("[AD_SYNC] Successfully fetched %d users", len(users))
	result.UsersFound = len(users)

	// Process users and update database
	log.Printf("[AD_SYNC] Processing users and updating database")
	created, updated, errors := ads.processUsers(users)
	log.Printf("[AD_SYNC] Processing completed - Created: %d, Updated: %d, Errors: %d", created, updated, len(errors))
	result.UsersCreated = created
	result.UsersUpdated = updated
	result.Errors = errors
	result.Success = len(errors) == 0

	result.EndTime = time.Now()
	result.Duration = result.EndTime.Sub(result.StartTime).String()

	log.Printf("[AD_SYNC] Sync completed successfully in %s", result.Duration)
	return result, nil
}

// syncFromLDAP syncs users from on-premises Active Directory via LDAP
func (ads *ADSyncService) syncFromLDAP() ([]ADUser, error) {
	// Connect to LDAP server
	conn, err := ads.connectLDAP()
	if err != nil {
		return nil, fmt.Errorf("LDAP connection failed: %v", err)
	}
	defer conn.Close()

	// Search for users
	searchFilter := ads.config.LDAPFilter
	if searchFilter == "" {
		searchFilter = "(&(objectClass=user)(!(objectClass=computer)))"
	}

	attributes := []string{
		ads.config.AttributeMap.Username,
		ads.config.AttributeMap.DisplayName,
		ads.config.AttributeMap.Email,
		ads.config.AttributeMap.UserSID,
		ads.config.AttributeMap.Department,
		ads.config.AttributeMap.Title,
		"userAccountControl",
	}

	searchRequest := ldap.NewSearchRequest(
		ads.config.LDAPBaseDN,
		ldap.ScopeWholeSubtree,
		ldap.NeverDerefAliases,
		0, 0, false,
		searchFilter,
		attributes,
		nil,
	)

	sr, err := conn.Search(searchRequest)
	if err != nil {
		return nil, fmt.Errorf("LDAP search failed: %v", err)
	}

	var users []ADUser
	for _, entry := range sr.Entries {
		user := ads.mapLDAPEntry(entry)
		if user.Username != "" {
			users = append(users, user)
		}
	}

	return users, nil
}

// syncFromEntra syncs users from Entra ID (Azure AD) via Microsoft Graph API
func (ads *ADSyncService) syncFromEntra() ([]ADUser, error) {
	log.Printf("[AD_SYNC] Starting Entra ID sync")
	
	// Get access token
	log.Printf("[AD_SYNC] Getting Entra access token...")
	token, err := ads.getEntraToken()
	if err != nil {
		log.Printf("[AD_SYNC] ERROR: Failed to get Entra token: %v", err)
		return nil, fmt.Errorf("failed to get Entra token: %v", err)
	}
	log.Printf("[AD_SYNC] Successfully obtained access token")

	var allUsers []ADUser
	
	// Check if group-based sync is configured
	if ads.config.EntraGroupID != "" {
		log.Printf("[AD_SYNC] Group-based sync enabled for group ID: %s", ads.config.EntraGroupID)
		if ads.config.EntraGroupName != "" {
			log.Printf("[AD_SYNC] Group name: %s", ads.config.EntraGroupName)
		}
		return ads.syncFromEntraGroup(token)
	}
	
	// Traditional user-based sync
	nextLink := fmt.Sprintf("https://graph.microsoft.com/v1.0/users?$select=id,userPrincipalName,displayName,givenName,surname,mail,department,jobTitle,accountEnabled")
	
	if ads.config.EntraFilter != "" {
		log.Printf("[AD_SYNC] Using filter: %s", ads.config.EntraFilter)
		nextLink += "&$filter=" + ads.config.EntraFilter
	} else {
		log.Printf("[AD_SYNC] No filter specified, fetching all users")
	}

	log.Printf("[AD_SYNC] Starting user fetch from: %s", nextLink)
	pageCount := 0
	for nextLink != "" {
		pageCount++
		log.Printf("[AD_SYNC] Fetching page %d...", pageCount)
		users, next, err := ads.fetchEntraUsers(token, nextLink)
		if err != nil {
			log.Printf("[AD_SYNC] ERROR: Failed to fetch users page %d: %v", pageCount, err)
			return nil, err
		}
		
		log.Printf("[AD_SYNC] Page %d: Found %d users", pageCount, len(users))
		allUsers = append(allUsers, users...)
		nextLink = next
		
		if nextLink != "" {
			log.Printf("[AD_SYNC] More pages available, continuing...")
		}
	}

	log.Printf("[AD_SYNC] Entra sync completed: %d total users across %d pages", len(allUsers), pageCount)
	return allUsers, nil
}

// syncFromEntraGroup syncs users from a specific Entra ID group
func (ads *ADSyncService) syncFromEntraGroup(token string) ([]ADUser, error) {
	log.Printf("[AD_SYNC] Starting group-based Entra ID sync")
	
	var allUsers []ADUser
	nextLink := fmt.Sprintf("https://graph.microsoft.com/v1.0/groups/%s/members?$select=id,userPrincipalName,displayName,givenName,surname,mail,department,jobTitle,accountEnabled", ads.config.EntraGroupID)
	
	log.Printf("[AD_SYNC] Starting group member fetch from: %s", nextLink)
	pageCount := 0
	
	for nextLink != "" {
		pageCount++
		log.Printf("[AD_SYNC] Fetching group members page %d...", pageCount)
		users, next, err := ads.fetchEntraGroupMembers(token, nextLink)
		if err != nil {
			log.Printf("[AD_SYNC] ERROR: Failed to fetch group members page %d: %v", pageCount, err)
			return nil, err
		}
		
		log.Printf("[AD_SYNC] Page %d: Found %d group members", pageCount, len(users))
		allUsers = append(allUsers, users...)
		nextLink = next
		
		if nextLink != "" {
			log.Printf("[AD_SYNC] More group member pages available, continuing...")
		}
	}
	
	log.Printf("[AD_SYNC] Group sync completed: %d total users across %d pages", len(allUsers), pageCount)
	return allUsers, nil
}

func (ads *ADSyncService) connectLDAP() (*ldap.Conn, error) {
	address := fmt.Sprintf("%s:%d", ads.config.LDAPServer, ads.config.LDAPPort)
	
	var conn *ldap.Conn
	var err error
	
	if ads.config.LDAPPort == 636 {
		// LDAPS
		tlsConfig := &tls.Config{
			ServerName:         ads.config.LDAPServer,
			InsecureSkipVerify: ads.config.LDAPTLSSkip,
		}
		conn, err = ldap.DialTLS("tcp", address, tlsConfig)
	} else {
		// LDAP with StartTLS
		conn, err = ldap.Dial("tcp", address)
		if err == nil && !ads.config.LDAPTLSSkip {
			tlsConfig := &tls.Config{
				ServerName:         ads.config.LDAPServer,
				InsecureSkipVerify: ads.config.LDAPTLSSkip,
			}
			err = conn.StartTLS(tlsConfig)
		}
	}
	
	if err != nil {
		return nil, err
	}

	// Bind with credentials
	err = conn.Bind(ads.config.LDAPBindUser, ads.config.LDAPBindPass)
	if err != nil {
		conn.Close()
		return nil, fmt.Errorf("LDAP bind failed: %v", err)
	}

	return conn, nil
}

func (ads *ADSyncService) mapLDAPEntry(entry *ldap.Entry) ADUser {
	user := ADUser{
		Enabled: true, // Default to enabled
	}

	// Map username
	if ads.config.AttributeMap.Username != "" {
		user.Username = entry.GetAttributeValue(ads.config.AttributeMap.Username)
	}

	// Extract domain from username if it contains @
	if strings.Contains(user.Username, "@") {
		parts := strings.Split(user.Username, "@")
		user.Username = parts[0]
		user.Domain = parts[1]
	} else if ads.config.AttributeMap.Domain != "" {
		user.Domain = entry.GetAttributeValue(ads.config.AttributeMap.Domain)
	}

	// Map other attributes
	if ads.config.AttributeMap.DisplayName != "" {
		user.DisplayName = entry.GetAttributeValue(ads.config.AttributeMap.DisplayName)
	}
	if ads.config.AttributeMap.Email != "" {
		user.Email = entry.GetAttributeValue(ads.config.AttributeMap.Email)
	}
	if ads.config.AttributeMap.UserSID != "" {
		user.UserSID = entry.GetAttributeValue(ads.config.AttributeMap.UserSID)
	}
	if ads.config.AttributeMap.Department != "" {
		user.Department = entry.GetAttributeValue(ads.config.AttributeMap.Department)
	}
	if ads.config.AttributeMap.Title != "" {
		user.Title = entry.GetAttributeValue(ads.config.AttributeMap.Title)
	}

	// Check if account is disabled (userAccountControl bit 2)
	uac := entry.GetAttributeValue("userAccountControl")
	if uac != "" {
		// Parse userAccountControl and check if account is disabled
		// Bit 2 (value 2) indicates disabled account
		user.Enabled = !strings.Contains(uac, "2") // Simplified check
	}

	return user
}

func (ads *ADSyncService) getEntraToken() (string, error) {
	tokenURL := fmt.Sprintf("https://login.microsoftonline.com/%s/oauth2/v2.0/token", ads.config.EntraTenantID)
	
	data := fmt.Sprintf("client_id=%s&client_secret=%s&scope=https://graph.microsoft.com/.default&grant_type=client_credentials",
		ads.config.EntraClientID, ads.config.EntraClientSecret)

	req, err := http.NewRequest("POST", tokenURL, strings.NewReader(data))
	if err != nil {
		return "", err
	}
	
	req.Header.Set("Content-Type", "application/x-www-form-urlencoded")
	
	client := &http.Client{Timeout: 30 * time.Second}
	resp, err := client.Do(req)
	if err != nil {
		return "", err
	}
	defer resp.Body.Close()

	if resp.StatusCode != http.StatusOK {
		body, _ := io.ReadAll(resp.Body)
		return "", fmt.Errorf("token request failed: %d - %s", resp.StatusCode, string(body))
	}

	var token EntraToken
	if err := json.NewDecoder(resp.Body).Decode(&token); err != nil {
		return "", err
	}

	return token.AccessToken, nil
}

func (ads *ADSyncService) fetchEntraUsers(token, url string) ([]ADUser, string, error) {
	req, err := http.NewRequest("GET", url, nil)
	if err != nil {
		return nil, "", err
	}
	
	req.Header.Set("Authorization", "Bearer "+token)
	req.Header.Set("Content-Type", "application/json")
	
	client := &http.Client{Timeout: 60 * time.Second}
	resp, err := client.Do(req)
	if err != nil {
		return nil, "", err
	}
	defer resp.Body.Close()

	if resp.StatusCode != http.StatusOK {
		body, _ := io.ReadAll(resp.Body)
		return nil, "", fmt.Errorf("users request failed: %d - %s", resp.StatusCode, string(body))
	}

	var entraResp EntraResponse
	if err := json.NewDecoder(resp.Body).Decode(&entraResp); err != nil {
		return nil, "", err
	}

	var users []ADUser
	for _, entraUser := range entraResp.Value {
		user := ads.mapEntraUser(entraUser)
		if user.Username != "" {
			users = append(users, user)
		}
	}

	return users, entraResp.NextLink, nil
}

func (ads *ADSyncService) fetchEntraGroupMembers(token, url string) ([]ADUser, string, error) {
	req, err := http.NewRequest("GET", url, nil)
	if err != nil {
		return nil, "", err
	}
	
	req.Header.Set("Authorization", "Bearer "+token)
	req.Header.Set("Content-Type", "application/json")
	
	client := &http.Client{Timeout: 60 * time.Second}
	resp, err := client.Do(req)
	if err != nil {
		return nil, "", err
	}
	defer resp.Body.Close()

	if resp.StatusCode != http.StatusOK {
		body, _ := io.ReadAll(resp.Body)
		return nil, "", fmt.Errorf("group members request failed: %d - %s", resp.StatusCode, string(body))
	}

	var entraResp EntraResponse
	if err := json.NewDecoder(resp.Body).Decode(&entraResp); err != nil {
		return nil, "", err
	}

	var users []ADUser
	for _, entraUser := range entraResp.Value {
		// Only process if this is a user (not a service principal, group, etc.)
		if entraUser.UserPrincipalName != "" {
			user := ads.mapEntraUser(entraUser)
			if user.Username != "" {
				users = append(users, user)
			}
		}
	}

	return users, entraResp.NextLink, nil
}

func (ads *ADSyncService) mapEntraUser(entraUser EntraUser) ADUser {
	user := ADUser{
		Enabled: entraUser.AccountEnabled,
	}

	// Extract username and domain from UPN
	if entraUser.UserPrincipalName != "" {
		if strings.Contains(entraUser.UserPrincipalName, "@") {
			parts := strings.Split(entraUser.UserPrincipalName, "@")
			user.Username = parts[0]
			user.Domain = parts[1]
		} else {
			user.Username = entraUser.UserPrincipalName
		}
	}

	user.DisplayName = entraUser.DisplayName
	user.Email = entraUser.Mail
	if user.Email == "" {
		user.Email = entraUser.UserPrincipalName
	}
	user.Department = entraUser.Department
	user.Title = entraUser.JobTitle
	user.UserSID = entraUser.ID // Use Entra ID as UserSID

	return user
}

func (ads *ADSyncService) processUsers(adUsers []ADUser) (created, updated int, errors []string) {
	log.Printf("[AD_SYNC] Processing %d users", len(adUsers))
	
	// Get or create single default organization for single-tenant setup
	orgID, err := ads.getOrCreateDefaultOrganization()
	if err != nil {
		log.Printf("[AD_SYNC] ERROR: Failed to get/create organization: %v", err)
		errors = append(errors, fmt.Sprintf("Failed to get/create organization: %v", err))
		return
	}
	
	log.Printf("[AD_SYNC] Using organization ID: %s", orgID.String())

	for i, adUser := range adUsers {
		log.Printf("[AD_SYNC] Processing user %d/%d: %s", i+1, len(adUsers), adUser.Username)
		if adUser.Username == "" {
			log.Printf("[AD_SYNC] Skipping user with empty username")
			continue
		}

		// Check if user exists
		var existingUser models.User
		var userExists bool
		
		if adUser.Domain != "" {
			err := database.DB.Get(&existingUser, `
				SELECT * FROM users WHERE username = $1 AND domain = $2
			`, strings.ToLower(adUser.Username), strings.ToLower(adUser.Domain))
			userExists = (err == nil)
		} else {
			err := database.DB.Get(&existingUser, `
				SELECT * FROM users WHERE username = $1 AND (domain IS NULL OR domain = '')
			`, strings.ToLower(adUser.Username))
			userExists = (err == nil)
		}

		if userExists {
			// Update existing user
			if ads.updateUser(&existingUser, adUser) {
				updated++
			}
		} else {
			// Create new user
			if ads.createUser(orgID, adUser) {
				created++
			} else {
				errors = append(errors, fmt.Sprintf("Failed to create user: %s", adUser.Username))
			}
		}
	}

	return
}

func (ads *ADSyncService) createUser(orgID uuid.UUID, adUser ADUser) bool {
	var domainPtr *string
	if adUser.Domain != "" {
		lowercaseDomain := strings.ToLower(adUser.Domain)
		domainPtr = &lowercaseDomain
	}

	var displayNamePtr, emailPtr, userSIDPtr *string
	if adUser.DisplayName != "" {
		displayNamePtr = &adUser.DisplayName
	}
	if adUser.Email != "" {
		emailPtr = &adUser.Email
	}
	if adUser.UserSID != "" {
		userSIDPtr = &adUser.UserSID
	}

	user := models.User{
		ID:             uuid.New(),
		OrganizationID: &orgID,
		Username:       strings.ToLower(adUser.Username),
		Domain:         domainPtr,
		DisplayName:    displayNamePtr,
		Email:          emailPtr,
		UserSID:        userSIDPtr,
		IsEnabled:      adUser.Enabled,
		Require2FA:     true,
		CreatedAt:      time.Now(),
		UpdatedAt:      time.Now(),
	}

	_, err := database.DB.NamedExec(`
		INSERT INTO users (
			id, organization_id, username, domain, display_name, email, user_sid,
			is_enabled, require_2fa, created_at, updated_at
		) VALUES (
			:id, :organization_id, :username, :domain, :display_name, :email, :user_sid,
			:is_enabled, :require_2fa, :created_at, :updated_at
		)
	`, user)

	return err == nil
}

func (ads *ADSyncService) updateUser(existingUser *models.User, adUser ADUser) bool {
	updated := false

	// Update display name if different
	if adUser.DisplayName != "" && (existingUser.DisplayName == nil || *existingUser.DisplayName != adUser.DisplayName) {
		existingUser.DisplayName = &adUser.DisplayName
		updated = true
	}

	// Update email if different
	if adUser.Email != "" && (existingUser.Email == nil || *existingUser.Email != adUser.Email) {
		existingUser.Email = &adUser.Email
		updated = true
	}

	// Update UserSID if different
	if adUser.UserSID != "" && (existingUser.UserSID == nil || *existingUser.UserSID != adUser.UserSID) {
		existingUser.UserSID = &adUser.UserSID
		updated = true
	}

	// Update enabled status if different
	if existingUser.IsEnabled != adUser.Enabled {
		existingUser.IsEnabled = adUser.Enabled
		updated = true
	}

	if updated {
		existingUser.UpdatedAt = time.Now()
		_, err := database.DB.NamedExec(`
			UPDATE users SET 
				display_name = :display_name, 
				email = :email, 
				user_sid = :user_sid,
				is_enabled = :is_enabled,
				updated_at = :updated_at
			WHERE id = :id
		`, existingUser)
		
		return err == nil
	}

	return false
}

// getOrCreateDefaultOrganization ensures a default organization exists for single-tenant setup
func (ads *ADSyncService) getOrCreateDefaultOrganization() (uuid.UUID, error) {
	log.Printf("[AD_SYNC] Getting or creating default organization")
	var orgID uuid.UUID
	
	// Try to get any existing organization first
	log.Printf("[AD_SYNC] Checking for existing organizations...")
	err := database.DB.Get(&orgID, "SELECT id FROM organizations LIMIT 1")
	if err == nil {
		log.Printf("[AD_SYNC] Found existing organization: %s", orgID.String())
		return orgID, nil
	}
	
	log.Printf("[AD_SYNC] No existing organization found, creating default one")
	// No organization exists, create default one
	orgID = uuid.New()
	log.Printf("[AD_SYNC] Creating organization with ID: %s", orgID.String())
	_, err = database.DB.Exec(`
		INSERT INTO organizations (id, name, domain, created_at, updated_at)
		VALUES ($1, 'Default Organization', 'default', NOW(), NOW())
	`, orgID)
	
	if err != nil {
		log.Printf("[AD_SYNC] ERROR: Failed to create default organization: %v", err)
		return uuid.UUID{}, fmt.Errorf("failed to create default organization: %v", err)
	}
	
	log.Printf("[AD_SYNC] Successfully created default organization: %s", orgID.String())
	return orgID, nil
}

// GetSyncConfig returns current sync configuration
func (ads *ADSyncService) GetSyncConfig() *ADSyncConfig {
	return ads.config
}

// UpdateSyncConfig updates the sync configuration
func (ads *ADSyncService) UpdateSyncConfig(config *ADSyncConfig) error {
	ads.config = config
	return nil
}

// TestConnection tests the AD connection without syncing
func (ads *ADSyncService) TestConnection() error {
	switch ads.config.SyncMode {
	case "ldap":
		conn, err := ads.connectLDAP()
		if err != nil {
			return err
		}
		conn.Close()
		return nil
	case "entra":
		_, err := ads.getEntraToken()
		return err
	default:
		return fmt.Errorf("unsupported sync mode: %s", ads.config.SyncMode)
	}
}

// ListEntraGroups lists all available Entra ID groups for selection
func (ads *ADSyncService) ListEntraGroups() ([]EntraGroup, error) {
	log.Printf("[AD_SYNC] Starting Entra groups listing")
	
	// Get access token
	token, err := ads.getEntraToken()
	if err != nil {
		log.Printf("[AD_SYNC] ERROR: Failed to get Entra token for group listing: %v", err)
		return nil, fmt.Errorf("failed to get Entra token: %v", err)
	}
	log.Printf("[AD_SYNC] Successfully obtained access token for group listing")
	
	var allGroups []EntraGroup
	nextLink := "https://graph.microsoft.com/v1.0/groups?$select=id,displayName,description,groupTypes,mailEnabled,securityEnabled"
	
	log.Printf("[AD_SYNC] Starting group fetch from: %s", nextLink)
	pageCount := 0
	
	for nextLink != "" {
		pageCount++
		log.Printf("[AD_SYNC] Fetching groups page %d...", pageCount)
		groups, next, err := ads.fetchEntraGroupsPage(token, nextLink)
		if err != nil {
			log.Printf("[AD_SYNC] ERROR: Failed to fetch groups page %d: %v", pageCount, err)
			return nil, err
		}
		
		log.Printf("[AD_SYNC] Page %d: Found %d groups", pageCount, len(groups))
		allGroups = append(allGroups, groups...)
		nextLink = next
		
		if nextLink != "" {
			log.Printf("[AD_SYNC] More group pages available, continuing...")
		}
	}
	
	log.Printf("[AD_SYNC] Group listing completed: %d total groups across %d pages", len(allGroups), pageCount)
	return allGroups, nil
}

func (ads *ADSyncService) fetchEntraGroupsPage(token, url string) ([]EntraGroup, string, error) {
	req, err := http.NewRequest("GET", url, nil)
	if err != nil {
		return nil, "", err
	}
	
	req.Header.Set("Authorization", "Bearer "+token)
	req.Header.Set("Content-Type", "application/json")
	
	client := &http.Client{Timeout: 60 * time.Second}
	resp, err := client.Do(req)
	if err != nil {
		return nil, "", err
	}
	defer resp.Body.Close()

	if resp.StatusCode != http.StatusOK {
		body, _ := io.ReadAll(resp.Body)
		return nil, "", fmt.Errorf("groups request failed: %d - %s", resp.StatusCode, string(body))
	}

	var groupsResp EntraGroupsResponse
	if err := json.NewDecoder(resp.Body).Decode(&groupsResp); err != nil {
		return nil, "", err
	}

	return groupsResp.Value, groupsResp.NextLink, nil
}