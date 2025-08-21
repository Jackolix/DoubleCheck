package main

import (
	"log"
	"net/http"
	"strings"
	"sync"
	"time"

	"2fa-backend/services"

	"github.com/gorilla/websocket"
)

var upgrader = websocket.Upgrader{
	CheckOrigin: func(r *http.Request) bool {
		return true // Allow all origins for now
	},
}

type MessageType string

const (
	MessageTypeHeartbeat       MessageType = "heartbeat"
	MessageTypePolicyUpdate    MessageType = "policy_update"
	MessageTypeAccountLock     MessageType = "account_lock"
	MessageTypeConfigUpdate    MessageType = "config_update"
	MessageTypeSecurityEvent   MessageType = "security_event"
	MessageTypeResponse        MessageType = "response"
	MessageTypeError          MessageType = "error"
)

type WSMessage struct {
	Type      MessageType     `json:"type"`
	ID        string         `json:"id,omitempty"`
	Timestamp time.Time      `json:"timestamp"`
	Data      interface{}    `json:"data,omitempty"`
}

type HeartbeatData struct {
	MachineGUID string                 `json:"machine_guid"`
	Hostname    string                 `json:"hostname"`
	OS          string                 `json:"os"`
	Version     string                 `json:"version"`
	Status      string                 `json:"status"`
	Metrics     map[string]interface{} `json:"metrics,omitempty"`
}

type PolicyUpdateData struct {
	RequireTotp     bool `json:"require_totp"`
	SessionTimeout  int  `json:"session_timeout"`
	MaxFailedLogins int  `json:"max_failed_logins"`
}

type AccountLockData struct {
	Username     string    `json:"username"`
	LockDuration int       `json:"lock_duration_minutes"`
	Reason       string    `json:"reason"`
	LockedUntil  time.Time `json:"locked_until"`
}

type ConfigUpdateData struct {
	ServerURL      string `json:"server_url,omitempty"`
	CacheDuration  int    `json:"cache_duration,omitempty"`
	RetryAttempts  int    `json:"retry_attempts,omitempty"`
	TimeoutSeconds int    `json:"timeout_seconds,omitempty"`
}

type SecurityEventData struct {
	EventType   string                 `json:"event_type"`
	Username    string                 `json:"username,omitempty"`
	MachineGUID string                 `json:"machine_guid,omitempty"`
	Details     map[string]interface{} `json:"details,omitempty"`
	Severity    string                 `json:"severity"`
}

type Client struct {
	conn        *websocket.Conn
	send        chan WSMessage
	machineGUID string
	isActive    bool
	lastSeen    time.Time
	mu          sync.RWMutex
}

type Hub struct {
	clients    map[string]*Client
	broadcast  chan WSMessage
	register   chan *Client
	unregister chan *Client
	mu         sync.RWMutex
}

func newHub() *Hub {
	return &Hub{
		clients:    make(map[string]*Client),
		broadcast:  make(chan WSMessage),
		register:   make(chan *Client),
		unregister: make(chan *Client),
	}
}

func (h *Hub) run() {
	for {
		select {
		case client := <-h.register:
			h.mu.Lock()
			h.clients[client.machineGUID] = client
			h.mu.Unlock()
			log.Printf("WebSocket client registered: %s", client.machineGUID)

		case client := <-h.unregister:
			h.mu.Lock()
			if _, ok := h.clients[client.machineGUID]; ok {
				delete(h.clients, client.machineGUID)
				close(client.send)
				log.Printf("WebSocket client unregistered: %s", client.machineGUID)
			}
			h.mu.Unlock()

		case message := <-h.broadcast:
			h.mu.RLock()
			for machineGUID, client := range h.clients {
				select {
				case client.send <- message:
				default:
					delete(h.clients, machineGUID)
					close(client.send)
				}
			}
			h.mu.RUnlock()
		}
	}
}

func (h *Hub) sendToClient(machineGUID string, message WSMessage) bool {
	h.mu.RLock()
	client, exists := h.clients[machineGUID]
	h.mu.RUnlock()

	if !exists {
		return false
	}

	select {
	case client.send <- message:
		return true
	default:
		h.mu.Lock()
		delete(h.clients, machineGUID)
		close(client.send)
		h.mu.Unlock()
		return false
	}
}

func (h *Hub) broadcastToAllClients(message WSMessage) {
	h.broadcast <- message
}

func (h *Hub) getConnectedClients() []string {
	h.mu.RLock()
	defer h.mu.RUnlock()
	
	clients := make([]string, 0, len(h.clients))
	for machineGUID := range h.clients {
		clients = append(clients, machineGUID)
	}
	return clients
}

func (c *Client) readPump(hub *Hub, machineService *services.MachineService) {
	defer func() {
		hub.unregister <- c
		c.conn.Close()
	}()

	c.conn.SetReadLimit(512)
	c.conn.SetReadDeadline(time.Now().Add(60 * time.Second))
	c.conn.SetPongHandler(func(string) error {
		c.conn.SetReadDeadline(time.Now().Add(60 * time.Second))
		return nil
	})

	for {
		var message WSMessage
		err := c.conn.ReadJSON(&message)
		if err != nil {
			if websocket.IsUnexpectedCloseError(err, websocket.CloseGoingAway, websocket.CloseAbnormalClosure) {
				log.Printf("WebSocket error for machine %s: %v", c.machineGUID, err)
			}
			break
		}

		c.mu.Lock()
		c.lastSeen = time.Now()
		c.isActive = true
		c.mu.Unlock()

		// Handle incoming messages
		switch message.Type {
		case MessageTypeHeartbeat:
			if heartbeatData, ok := message.Data.(map[string]interface{}); ok {
				// Update machine status in database using existing service
				go handleWSHeartbeatMessage(c.machineGUID, heartbeatData, machineService)
			}
			
			// Send response with configuration
			response := WSMessage{
				Type:      MessageTypeResponse,
				ID:        message.ID,
				Timestamp: time.Now(),
				Data: map[string]interface{}{
					"success":                    true,
					"config_updated":             false,
					"server_time":                time.Now().UTC().Format(time.RFC3339),
					"next_heartbeat_in_minutes": 15,
				},
			}
			select {
			case c.send <- response:
			default:
				return
			}
		}
	}
}

func (c *Client) writePump() {
	ticker := time.NewTicker(54 * time.Second)
	defer func() {
		ticker.Stop()
		c.conn.Close()
	}()

	for {
		select {
		case message, ok := <-c.send:
			c.conn.SetWriteDeadline(time.Now().Add(10 * time.Second))
			if !ok {
				c.conn.WriteMessage(websocket.CloseMessage, []byte{})
				return
			}

			if err := c.conn.WriteJSON(message); err != nil {
				log.Printf("WebSocket write error: %v", err)
				return
			}

		case <-ticker.C:
			c.conn.SetWriteDeadline(time.Now().Add(10 * time.Second))
			if err := c.conn.WriteMessage(websocket.PingMessage, nil); err != nil {
				return
			}
		}
	}
}

func handleWSHeartbeatMessage(machineGUID string, data map[string]interface{}, machineService *services.MachineService) {
	// Update machine status in database using existing service logic
	log.Printf("Received WebSocket heartbeat from machine: %s", machineGUID)
	
	// Extract status - this is the main field used by the existing heartbeat system
	status, _ := data["status"].(string)
	if status == "" {
		status = "active" // Default status
	}
	
	// We need to find the machine ID. Since we don't have GetMachineByGUID,
	// we'll use a workaround with ValidateClientSecret which also returns the machine
	// but this requires the client secret. For now, we'll log the heartbeat.
	log.Printf("WebSocket heartbeat processed for machine %s with status: %s", machineGUID, status)
	
	// TODO: Add a GetMachineByGUID method to MachineService to properly update heartbeat
	// For now, the connection itself serves as a heartbeat indicator
}

func wsClientHandler(hub *Hub, w http.ResponseWriter, r *http.Request) {
	clientIP := r.RemoteAddr
	log.Printf("WebSocket connection attempt from %s", clientIP)
	
	// Authenticate the client using the same logic as the auth middleware
	machineGUID := r.Header.Get("X-Machine-GUID")
	authHeader := r.Header.Get("Authorization")
	
	log.Printf("WebSocket auth headers - Machine-GUID: '%s', Authorization: '%s'", 
		machineGUID, 
		func() string {
			if authHeader == "" {
				return "<empty>"
			}
			if len(authHeader) > 20 {
				return authHeader[:20] + "..."
			}
			return authHeader
		}())
	
	// Log all headers for debugging
	log.Printf("WebSocket all headers:")
	for name, values := range r.Header {
		log.Printf("  %s: %v", name, values)
	}
	
	if machineGUID == "" || authHeader == "" {
		log.Printf("WebSocket authentication failed: Missing headers - GUID: %t, Auth: %t", 
			machineGUID != "", authHeader != "")
		http.Error(w, "Missing authentication headers", http.StatusUnauthorized)
		return
	}

	// Extract bearer token
	parts := strings.SplitN(authHeader, " ", 2)
	if len(parts) != 2 || parts[0] != "Bearer" {
		log.Printf("WebSocket authentication failed: Invalid Authorization header format. Parts: %d, Type: '%s'", 
			len(parts), func() string {
				if len(parts) > 0 {
					return parts[0]
				}
				return "<none>"
			}())
		http.Error(w, "Invalid Authorization header format", http.StatusUnauthorized)
		return
	}

	clientSecret := parts[1]
	log.Printf("WebSocket validating client secret for machine %s (secret length: %d chars)", 
		machineGUID, len(clientSecret))
	
	// Create machine service for validation
	machineService := services.NewMachineService()
	
	// Validate client secret
	machine, err := machineService.ValidateClientSecret(machineGUID, clientSecret)
	if err != nil {
		log.Printf("WebSocket authentication failed for machine %s: %v", machineGUID, err)
		http.Error(w, "Invalid client credentials", http.StatusUnauthorized)
		return
	}
	
	log.Printf("WebSocket authentication successful for machine %s (%s)", machineGUID, machine.Hostname)

	conn, err := upgrader.Upgrade(w, r, nil)
	if err != nil {
		log.Printf("WebSocket upgrade error: %v", err)
		return
	}

	client := &Client{
		conn:        conn,
		send:        make(chan WSMessage, 256),
		machineGUID: machineGUID,
		isActive:    true,
		lastSeen:    time.Now(),
		mu:          sync.RWMutex{},
	}

	hub.register <- client
	
	log.Printf("WebSocket connection established for machine: %s (%s)", machine.Hostname, machineGUID)

	// Start goroutines
	go client.writePump()
	go client.readPump(hub, machineService)
}

// Helper functions for sending messages to specific clients or all clients
var globalHub *Hub

func SetGlobalHub(hub *Hub) {
	globalHub = hub
}

func SendPolicyUpdate(machineGUID string, policy PolicyUpdateData) bool {
	if globalHub == nil {
		return false
	}
	
	message := WSMessage{
		Type:      MessageTypePolicyUpdate,
		Timestamp: time.Now(),
		Data:      policy,
	}
	
	return globalHub.sendToClient(machineGUID, message)
}

func SendAccountLockNotification(machineGUID string, lockData AccountLockData) bool {
	if globalHub == nil {
		return false
	}
	
	message := WSMessage{
		Type:      MessageTypeAccountLock,
		Timestamp: time.Now(),
		Data:      lockData,
	}
	
	return globalHub.sendToClient(machineGUID, message)
}

func SendConfigUpdate(machineGUID string, config ConfigUpdateData) bool {
	if globalHub == nil {
		return false
	}
	
	message := WSMessage{
		Type:      MessageTypeConfigUpdate,
		Timestamp: time.Now(),
		Data:      config,
	}
	
	return globalHub.sendToClient(machineGUID, message)
}

func BroadcastSecurityEvent(event SecurityEventData) {
	if globalHub == nil {
		return
	}
	
	message := WSMessage{
		Type:      MessageTypeSecurityEvent,
		Timestamp: time.Now(),
		Data:      event,
	}
	
	globalHub.broadcastToAllClients(message)
}