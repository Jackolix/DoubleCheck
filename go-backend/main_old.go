package main

import (
	"crypto/rand"
	"encoding/base64"
	"encoding/json"
	"fmt"
	"log"
	"net/http"
	"strings"
	"time"

	"github.com/gorilla/mux"
	"github.com/pquerna/otp/totp"
	"github.com/skip2/go-qrcode"
)

// User represents a user in our system
type User struct {
	ID           string    `json:"id"`
	Username     string    `json:"username"`
	Domain       string    `json:"domain"`
	DisplayName  string    `json:"display_name"`
	TOTPSecret   string    `json:"-"` // Never expose in JSON
	IsRegistered bool      `json:"is_registered"`
	CreatedAt    time.Time `json:"created_at"`
	LastSeen     time.Time `json:"last_seen"`
}

// AuthRequest represents an authentication request
type AuthRequest struct {
	MachineGUID string `json:"machine_guid"`
	Username    string `json:"username"`
	Domain      string `json:"domain"`
	OTPCode     string `json:"otp_code"`
	MethodType  string `json:"method_type"`
	SessionID   string `json:"session_id"`
}

// AuthResponse represents an authentication response
type AuthResponse struct {
	Success              bool          `json:"success"`
	Message              string        `json:"message,omitempty"`
	RequiresRegistration bool          `json:"requires_registration,omitempty"`
	CacheDurationHours   int           `json:"cache_duration_hours,omitempty"`
	OfflineCodes         []OfflineCode `json:"offline_codes,omitempty"`
}

// OfflineCode represents a cached OTP code
type OfflineCode struct {
	OTPHash    string    `json:"otp_hash"`
	ValidUntil time.Time `json:"valid_until"`
}

// RegistrationRequest for TOTP setup
type RegistrationRequest struct {
	Username string `json:"username"`
	Domain   string `json:"domain"`
}

// RegistrationResponse with QR code and secret
type RegistrationResponse struct {
	Success    bool   `json:"success"`
	Message    string `json:"message,omitempty"`
	Secret     string `json:"secret,omitempty"`
	QRCodeData string `json:"qr_code_data,omitempty"`
	QRCodeURL  string `json:"qr_code_url,omitempty"`
}

// VerificationRequest to confirm TOTP setup
type VerificationRequest struct {
	Username string `json:"username"`
	Domain   string `json:"domain"`
	OTPCode  string `json:"otp_code"`
}

// MachineRegistrationRequest represents a machine registration request
type MachineRegistrationRequest struct {
	MachineGUID string `json:"machine_guid"`
	Hostname    string `json:"hostname"`
	IPAddress   string `json:"ip_address"`
	OSVersion   string `json:"os_version"`
	CPVersion   string `json:"credential_provider_version"`
}

// MachineRegistrationResponse represents a machine registration response
type MachineRegistrationResponse struct {
	Success   bool   `json:"success"`
	Message   string `json:"message"`
	MachineID string `json:"machine_id,omitempty"`
}

// Simple in-memory storage - replace with database in production
var users = make(map[string]*User) // key: username@domain
var registeredMachines = make(map[string]MachineRegistrationRequest)
var qrCodes = make(map[string]string) // key: username@domain, value: QR code data

func main() {
	r := mux.NewRouter()

	// API routes
	api := r.PathPrefix("/api/v1").Subrouter()

	// Authentication endpoints
	api.HandleFunc("/auth/validate", handleAuthValidate).Methods("POST")
	api.HandleFunc("/auth/machine/register", handleMachineRegister).Methods("POST")
	api.HandleFunc("/auth/machine/heartbeat", handleMachineHeartbeat).Methods("POST")

	// TOTP Registration endpoints
	api.HandleFunc("/totp/register", handleTOTPRegister).Methods("POST")
	api.HandleFunc("/totp/verify", handleTOTPVerify).Methods("POST")
	api.HandleFunc("/users/{username}/status", handleUserStatus).Methods("GET")

	// QR Code display endpoint
	api.HandleFunc("/qr/{username}", handleQRCodeDisplay).Methods("GET")

	// Health check
	api.HandleFunc("/health", handleHealth).Methods("GET")

	// Add CORS middleware
	r.Use(corsMiddleware)
	r.Use(loggingMiddleware)

	fmt.Println("Starting 2FA Go Backend Server with TOTP support on :8080")
	fmt.Println("Available endpoints:")
	fmt.Println("  POST /api/v1/auth/validate")
	fmt.Println("  POST /api/v1/auth/machine/register")
	fmt.Println("  POST /api/v1/auth/machine/heartbeat")
	fmt.Println("  POST /api/v1/totp/register")
	fmt.Println("  POST /api/v1/totp/verify")
	fmt.Println("  GET  /api/v1/users/{username}/status")
	fmt.Println("  GET  /api/v1/qr/{username}?domain=DOMAIN")
	fmt.Println("  GET  /api/v1/health")

	log.Fatal(http.ListenAndServe(":8080", r))
}

func handleAuthValidate(w http.ResponseWriter, r *http.Request) {
	var req AuthRequest
	if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
		http.Error(w, "Invalid JSON", http.StatusBadRequest)
		return
	}

	log.Printf("Auth request from machine %s for user %s\\%s with OTP %s",
		req.MachineGUID, req.Domain, req.Username, req.OTPCode)

	userKey := getUserKey(req.Username, req.Domain)
	user, exists := users[userKey]

	if !exists {
		log.Printf("User %s not found - registration required", userKey)
		response := AuthResponse{
			Success:              false,
			Message:              "User not registered for 2FA",
			RequiresRegistration: true,
		}
		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusUnauthorized)
		json.NewEncoder(w).Encode(response)
		return
	}

	if !user.IsRegistered {
		log.Printf("User %s exists but not registered - registration required", userKey)
		response := AuthResponse{
			Success:              false,
			Message:              "Please complete 2FA registration",
			RequiresRegistration: true,
		}
		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusUnauthorized)
		json.NewEncoder(w).Encode(response)
		return
	}

	// Validate TOTP code
	valid := totp.Validate(req.OTPCode, user.TOTPSecret)
	if !valid {
		log.Printf("Invalid TOTP code for user %s: %s", userKey, req.OTPCode)
		response := AuthResponse{
			Success: false,
			Message: "Invalid TOTP code",
		}
		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusUnauthorized)
		json.NewEncoder(w).Encode(response)
		return
	}

	// Update last seen
	user.LastSeen = time.Now()

	// Generate offline codes for caching
	offlineCodes := generateOfflineCodes(user)

	response := AuthResponse{
		Success:            true,
		Message:            "Authentication successful",
		CacheDurationHours: 24,
		OfflineCodes:       offlineCodes,
	}

	log.Printf("TOTP authentication successful for user %s", userKey)

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}

func handleTOTPRegister(w http.ResponseWriter, r *http.Request) {
	var req RegistrationRequest
	if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
		http.Error(w, "Invalid JSON", http.StatusBadRequest)
		return
	}

	log.Printf("TOTP registration request for user %s\\%s", req.Domain, req.Username)

	userKey := getUserKey(req.Username, req.Domain)

	// Check if user already exists
	user, exists := users[userKey]
	if !exists {
		// Create new user
		user = &User{
			ID:          generateID(),
			Username:    req.Username,
			Domain:      req.Domain,
			DisplayName: req.Username,
			CreatedAt:   time.Now(),
			LastSeen:    time.Now(),
		}
		users[userKey] = user
	}

	if user.IsRegistered {
		response := RegistrationResponse{
			Success: false,
			Message: "User already registered for 2FA",
		}
		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusConflict)
		json.NewEncoder(w).Encode(response)
		return
	}

	// Generate TOTP secret
	key, err := totp.Generate(totp.GenerateOpts{
		Issuer:      "2FA Enterprise System",
		AccountName: fmt.Sprintf("%s@%s", req.Username, req.Domain),
		SecretSize:  32,
	})
	if err != nil {
		log.Printf("Failed to generate TOTP secret: %v", err)
		http.Error(w, "Failed to generate TOTP secret", http.StatusInternalServerError)
		return
	}

	user.TOTPSecret = key.Secret()

	// Generate QR code
	qrCode, err := qrcode.Encode(key.String(), qrcode.Medium, 256)
	if err != nil {
		log.Printf("Failed to generate QR code: %v", err)
		http.Error(w, "Failed to generate QR code", http.StatusInternalServerError)
		return
	}

	qrCodeBase64 := base64.StdEncoding.EncodeToString(qrCode)

	// Store QR code for web display
	qrCodes[userKey] = qrCodeBase64

	response := RegistrationResponse{
		Success:    true,
		Message:    "TOTP secret generated. Please scan QR code with authenticator app.",
		Secret:     key.Secret(),
		QRCodeData: "data:image/png;base64," + qrCodeBase64,
		QRCodeURL:  key.String(),
	}

	log.Printf("TOTP secret generated for user %s", userKey)

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}

func handleTOTPVerify(w http.ResponseWriter, r *http.Request) {
	var req VerificationRequest
	if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
		http.Error(w, "Invalid JSON", http.StatusBadRequest)
		return
	}

	log.Printf("TOTP verification request for user %s\\%s with code %s", req.Domain, req.Username, req.OTPCode)

	userKey := getUserKey(req.Username, req.Domain)
	user, exists := users[userKey]

	if !exists {
		response := RegistrationResponse{
			Success: false,
			Message: "User not found. Please register first.",
		}
		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusNotFound)
		json.NewEncoder(w).Encode(response)
		return
	}

	if user.TOTPSecret == "" {
		response := RegistrationResponse{
			Success: false,
			Message: "No TOTP secret found. Please register first.",
		}
		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusBadRequest)
		json.NewEncoder(w).Encode(response)
		return
	}

	// Validate TOTP code
	valid := totp.Validate(req.OTPCode, user.TOTPSecret)
	if !valid {
		log.Printf("Invalid TOTP verification code for user %s: %s", userKey, req.OTPCode)
		response := RegistrationResponse{
			Success: false,
			Message: "Invalid TOTP code. Please try again.",
		}
		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(http.StatusUnauthorized)
		json.NewEncoder(w).Encode(response)
		return
	}

	// Mark user as registered
	user.IsRegistered = true
	user.LastSeen = time.Now()

	response := RegistrationResponse{
		Success: true,
		Message: "TOTP setup completed successfully!",
	}

	log.Printf("TOTP registration completed for user %s", userKey)

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}

func handleUserStatus(w http.ResponseWriter, r *http.Request) {
	vars := mux.Vars(r)
	username := vars["username"]

	// Extract domain from query parameters or use default
	domain := r.URL.Query().Get("domain")
	if domain == "" {
		domain = "local"
	}

	userKey := getUserKey(username, domain)
	user, exists := users[userKey]

	if !exists {
		response := map[string]interface{}{
			"exists":        false,
			"is_registered": false,
			"message":       "User not found",
		}
		w.Header().Set("Content-Type", "application/json")
		json.NewEncoder(w).Encode(response)
		return
	}

	response := map[string]interface{}{
		"exists":        true,
		"is_registered": user.IsRegistered,
		"username":      user.Username,
		"domain":        user.Domain,
		"display_name":  user.DisplayName,
		"created_at":    user.CreatedAt,
		"last_seen":     user.LastSeen,
	}

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}

func handleMachineRegister(w http.ResponseWriter, r *http.Request) {
	var req MachineRegistrationRequest
	if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
		http.Error(w, "Invalid JSON", http.StatusBadRequest)
		return
	}

	log.Printf("Machine registration request: %s (%s)", req.Hostname, req.MachineGUID)

	// Store machine registration
	registeredMachines[req.MachineGUID] = req

	response := MachineRegistrationResponse{
		Success:   true,
		Message:   "Machine registered successfully",
		MachineID: req.MachineGUID,
	}

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}

func handleMachineHeartbeat(w http.ResponseWriter, r *http.Request) {
	var req struct {
		MachineGUID string `json:"machine_guid"`
		Status      string `json:"status"`
	}

	if err := json.NewDecoder(r.Body).Decode(&req); err != nil {
		http.Error(w, "Invalid JSON", http.StatusBadRequest)
		return
	}

	log.Printf("Heartbeat from machine: %s (status: %s)", req.MachineGUID, req.Status)

	response := map[string]interface{}{
		"success": true,
		"message": "Heartbeat received",
	}

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}

func handleQRCodeDisplay(w http.ResponseWriter, r *http.Request) {
	vars := mux.Vars(r)
	username := vars["username"]
	
	// Extract domain from query parameters or use default
	domain := r.URL.Query().Get("domain")
	if domain == "" {
		domain = "local"
	}

	userKey := getUserKey(username, domain)
	qrCodeData, exists := qrCodes[userKey]

	if !exists {
		http.Error(w, "QR code not found. Please register first.", http.StatusNotFound)
		return
	}

	// Generate HTML page with QR code
	html := fmt.Sprintf(`
<!DOCTYPE html>
<html>
<head>
    <title>2FA Setup - QR Code</title>
    <style>
        body { 
            font-family: Arial, sans-serif; 
            margin: 40px; 
            text-align: center; 
            background-color: #f5f5f5;
        }
        .container { 
            background: white; 
            padding: 30px; 
            border-radius: 10px; 
            box-shadow: 0 2px 10px rgba(0,0,0,0.1);
            max-width: 500px;
            margin: 0 auto;
        }
        h1 { color: #333; }
        .qr-code { margin: 20px 0; }
        .instructions { 
            text-align: left; 
            margin: 20px 0; 
            padding: 15px; 
            background-color: #e8f4f8; 
            border-radius: 5px;
        }
        .user-info { 
            background-color: #f8f9fa; 
            padding: 10px; 
            border-radius: 5px; 
            margin: 10px 0;
        }
    </style>
</head>
<body>
    <div class="container">
        <h1>🔐 2FA Setup</h1>
        <div class="user-info">
            <strong>User:</strong> %s@%s
        </div>
        
        <div class="instructions">
            <h3>Setup Instructions:</h3>
            <ol>
                <li>Install an authenticator app on your phone:
                    <ul>
                        <li>Google Authenticator</li>
                        <li>Microsoft Authenticator</li>
                        <li>Authy</li>
                    </ul>
                </li>
                <li>Open the app and scan this QR code:</li>
            </ol>
        </div>
        
        <div class="qr-code">
            <img src="data:image/png;base64,%s" alt="QR Code for 2FA Setup" style="border: 1px solid #ddd; padding: 10px; background: white;">
        </div>
        
        <div class="instructions">
            <h3>Next Steps:</h3>
            <ol>
                <li>After scanning, your app will show a 6-digit code</li>
                <li>Go back to the login screen</li>
                <li>Enter the 6-digit code in the OTP field</li>
                <li>Your 2FA setup will be complete!</li>
            </ol>
        </div>
        
        <p><small>This page will automatically refresh every 30 seconds to show updated QR codes if needed.</small></p>
        
        <script>
            // Auto-refresh every 30 seconds
            setTimeout(function() {
                window.location.reload();
            }, 30000);
        </script>
    </div>
</body>
</html>`, username, domain, qrCodeData)

	w.Header().Set("Content-Type", "text/html")
	w.Write([]byte(html))
}

func handleHealth(w http.ResponseWriter, r *http.Request) {
	response := map[string]interface{}{
		"status":      "healthy",
		"timestamp":   time.Now().UTC().Format(time.RFC3339),
		"service":     "2FA Authentication Backend with TOTP",
		"version":     "2.0.0",
		"users_count": len(users),
		"features":    []string{"TOTP", "QR Codes", "User Management"},
	}

	w.Header().Set("Content-Type", "application/json")
	json.NewEncoder(w).Encode(response)
}

func generateOfflineCodes(user *User) []OfflineCode {
	// Generate some offline codes for caching
	// In production, these would be derived from the user's TOTP secret
	codes := make([]OfflineCode, 3)
	for i := range codes {
		codes[i] = OfflineCode{
			OTPHash:    fmt.Sprintf("hash_of_valid_otp_%d_%s", i+1, user.ID),
			ValidUntil: time.Now().Add(24 * time.Hour),
		}
	}
	return codes
}

func getUserKey(username, domain string) string {
	return fmt.Sprintf("%s@%s", strings.ToLower(username), strings.ToLower(domain))
}

func generateID() string {
	bytes := make([]byte, 16)
	rand.Read(bytes)
	return base64.URLEncoding.EncodeToString(bytes)
}

func corsMiddleware(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Access-Control-Allow-Origin", "*")
		w.Header().Set("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS")
		w.Header().Set("Access-Control-Allow-Headers", "Accept, Content-Type, Content-Length, Accept-Encoding, X-CSRF-Token, Authorization")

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
