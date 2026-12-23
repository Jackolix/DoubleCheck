package app

import (
	"context"
	"crypto/subtle"
	"errors"
	"fmt"
	"strings"
	"time"

	"github.com/google/uuid"

	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

const (
	machineTokenPrefix    = "dcm_"
	enrollmentTokenPrefix = "dce_"
)

// machineInactiveAfter is how long a machine may be out of contact before the
// console points it out: longer than a weekend or a few days off.
const machineInactiveAfter = 7 * 24 * time.Hour

// ---------------------------------------------------------------- console

// ListMachines returns a page of machines, or only of those with a status (see
// store.MachineFilter) or whose client is older than the server.
func (a *App) ListMachines(ctx context.Context, actor Actor, query, status string, outdated bool, offset, limit int) ([]store.Machine, int, error) {
	f := store.MachineFilter{Query: strings.TrimSpace(query), Status: status,
		InactiveSince: a.now().Add(-machineInactiveAfter), ByVersion: outdated, Offset: offset, Limit: limit}
	if outdated {
		var err error
		if f.ClientVersions, _, err = a.outdatedClients(ctx, actor.TenantID); err != nil {
			return nil, 0, err
		}
	}
	return a.Store.ListMachines(ctx, actor.TenantID, f)
}

// GetMachine returns one machine.
func (a *App) GetMachine(ctx context.Context, actor Actor, id string) (*store.Machine, error) {
	m, err := a.Store.GetMachine(ctx, actor.TenantID, id)
	return m, notFound(err, "machine")
}

// UpdateMachine enables/disables a machine or edits its notes.
func (a *App) UpdateMachine(ctx context.Context, actor Actor, id string, enabled *bool, notes *string) (*store.Machine, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, err
	}
	m, err := a.Store.GetMachine(ctx, actor.TenantID, id)
	if err != nil {
		return nil, notFound(err, "machine")
	}
	if enabled != nil {
		m.Enabled = *enabled
	}
	if notes != nil {
		m.Notes = truncate(*notes, 2000)
	}
	m.UpdatedAt = a.now()
	if err := a.Store.UpdateMachine(ctx, m); err != nil {
		return nil, err
	}
	a.audit(ctx, actor, Event{Type: "machine.updated", Outcome: OutcomeInfo, Message: "Changed machine " + m.Hostname,
		MachineID: m.ID, MachineName: m.Hostname, Details: map[string]any{"enabled": m.Enabled}})
	return m, nil
}

// DeleteMachine removes a machine; its credential stops working immediately.
func (a *App) DeleteMachine(ctx context.Context, actor Actor, id string) error {
	if err := actor.requireWrite(); err != nil {
		return err
	}
	m, err := a.Store.GetMachine(ctx, actor.TenantID, id)
	if err != nil {
		return notFound(err, "machine")
	}
	locals, err := a.Store.CountLocalUsers(ctx, actor.TenantID, id)
	if err != nil {
		return err
	}
	// Deleting the machine also deletes its local accounts (ON DELETE CASCADE).
	if err := a.Store.DeleteMachine(ctx, actor.TenantID, id); err != nil {
		return notFound(err, "machine")
	}
	msg := "Removed machine " + m.Hostname
	switch {
	case locals == 1:
		msg += " and its local account"
	case locals > 1:
		msg += fmt.Sprintf(" and its %d local accounts", locals)
	}
	a.audit(ctx, actor, Event{Type: "machine.deleted", Outcome: OutcomeInfo, Message: msg,
		MachineID: m.ID, MachineName: m.Hostname})
	return nil
}

// ------------------------------------------------------ enrollment tokens

// ListEnrollmentTokens lists a tenant's tokens.
func (a *App) ListEnrollmentTokens(ctx context.Context, actor Actor) ([]store.EnrollmentToken, error) {
	return a.Store.ListEnrollmentTokens(ctx, actor.TenantID)
}

// CreateEnrollmentToken creates a token and returns it with its secret value.
func (a *App) CreateEnrollmentToken(ctx context.Context, actor Actor, name string, maxUses *int, expires *time.Time) (*store.EnrollmentToken, string, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, "", err
	}
	name = strings.TrimSpace(name)
	if name == "" {
		return nil, "", Invalid("name is required")
	}
	if maxUses != nil && *maxUses < 1 {
		return nil, "", Invalid("maximum uses must be at least 1")
	}
	now := a.now()
	if expires != nil {
		e := expires.UTC()
		if !e.After(now) {
			return nil, "", Invalid("the expiry must be in the future")
		}
		expires = &e
	}
	secret := enrollmentTokenPrefix + randomToken(32)
	t := &store.EnrollmentToken{ID: newID(), TenantID: actor.TenantID, Name: truncate(name, 128),
		TokenHash: hashToken(secret), Prefix: secret[:12], MaxUses: maxUses, ExpiresAt: expires, Enabled: true,
		CreatedBy: actor.Name, CreatedAt: now}
	if err := a.Store.CreateEnrollmentToken(ctx, t); err != nil {
		return nil, "", err
	}
	a.audit(ctx, actor, Event{Type: "token.created", Outcome: OutcomeInfo, Message: "Created enrollment token " + t.Name,
		Details: map[string]any{"token_id": t.ID, "max_uses": maxUses, "expires_at": expires}})
	return t, secret, nil
}

// UpdateEnrollmentToken renames or enables/disables a token.
func (a *App) UpdateEnrollmentToken(ctx context.Context, actor Actor, id string, name *string, enabled *bool) (*store.EnrollmentToken, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, err
	}
	t, err := a.Store.GetEnrollmentToken(ctx, actor.TenantID, id)
	if err != nil {
		return nil, notFound(err, "enrollment token")
	}
	if name != nil {
		if strings.TrimSpace(*name) == "" {
			return nil, Invalid("name is required")
		}
		t.Name = truncate(strings.TrimSpace(*name), 128)
	}
	if enabled != nil {
		t.Enabled = *enabled
	}
	if err := a.Store.UpdateEnrollmentToken(ctx, t); err != nil {
		return nil, err
	}
	a.audit(ctx, actor, Event{Type: "token.updated", Outcome: OutcomeInfo, Message: "Changed enrollment token " + t.Name,
		Details: map[string]any{"token_id": t.ID, "enabled": t.Enabled}})
	return t, nil
}

// DeleteEnrollmentToken deletes a token; machines registered with it stay.
func (a *App) DeleteEnrollmentToken(ctx context.Context, actor Actor, id string) error {
	if err := actor.requireWrite(); err != nil {
		return err
	}
	t, err := a.Store.GetEnrollmentToken(ctx, actor.TenantID, id)
	if err != nil {
		return notFound(err, "enrollment token")
	}
	if err := a.Store.DeleteEnrollmentToken(ctx, actor.TenantID, id); err != nil {
		return notFound(err, "enrollment token")
	}
	a.audit(ctx, actor, Event{Type: "token.deleted", Outcome: OutcomeInfo, Message: "Deleted enrollment token " + t.Name,
		Details: map[string]any{"token_id": t.ID}})
	return nil
}

// ----------------------------------------------------------- registration

// RegisterInput is what a Windows machine reports when it registers.
type RegisterInput struct {
	EnrollmentToken, MachineGUID, Hostname, OSVersion, ClientVersion, IP string
	TPMAvailable                                                         bool
}

// ClientFailure is a business failure reported to the Windows client.
type ClientFailure struct {
	Code, Message string
}

func (f *ClientFailure) Error() string { return f.Message }

func clientFail(code, msg string) *ClientFailure { return &ClientFailure{Code: code, Message: msg} }

// Registration is the result of a successful registration.
type Registration struct {
	Machine    *store.Machine
	Credential string
	Config     ClientConfig
}

// RegisterMachine registers (or re-registers) a Windows machine.
func (a *App) RegisterMachine(ctx context.Context, in RegisterInput) (*Registration, error) {
	in.MachineGUID, in.Hostname = strings.TrimSpace(in.MachineGUID), strings.TrimSpace(in.Hostname)
	if in.MachineGUID == "" || in.Hostname == "" {
		return nil, clientFail("INVALID_REQUEST", "machine_guid and hostname are required")
	}
	// Every machine needs an enrollment token: a registered machine can look
	// up users and check their codes, so registration must never be open.
	if strings.TrimSpace(in.EnrollmentToken) == "" {
		return nil, clientFail("TOKEN_REQUIRED", "An enrollment token is required.")
	}
	token, err := a.Store.GetEnrollmentTokenByHash(ctx, hashToken(strings.TrimSpace(in.EnrollmentToken)))
	if err != nil || !token.Usable(a.now()) {
		a.Log.Warn("registration with invalid enrollment token", "hostname", in.Hostname, "ip", in.IP)
		return nil, clientFail("INVALID_TOKEN", "The enrollment token is invalid, expired or used up.")
	}
	tenant, err := a.Store.GetTenant(ctx, token.TenantID)
	if err != nil {
		return nil, err
	}
	if !tenant.Enabled {
		return nil, clientFail("TENANT_DISABLED", "This organization is disabled.")
	}

	secret := randomToken(32)
	now := a.now()
	m := &store.Machine{ID: newID(), TenantID: tenant.ID, MachineGUID: truncate(in.MachineGUID, 128),
		Hostname: truncate(in.Hostname, 256), OSVersion: truncate(in.OSVersion, 256), ClientVersion: truncate(in.ClientVersion, 64),
		IPAddress: truncate(in.IP, 64), SecretHash: hashToken(secret), Enabled: true, RegisteredVia: token.Name,
		TPMAvailable: in.TPMAvailable, LastSeenAt: &now, CreatedAt: now, UpdatedAt: now, EnrollmentTokenID: &token.ID}
	var stored *store.Machine
	err = a.Store.Tx(ctx, func(q *store.Q) error {
		ok, err := q.UseEnrollmentToken(ctx, token)
		if err != nil {
			return err
		}
		if !ok {
			return clientFail("INVALID_TOKEN", "The enrollment token is used up.")
		}
		stored, err = q.UpsertMachine(ctx, m)
		return err
	})
	if err != nil {
		return nil, err
	}
	actor := Actor{TenantID: tenant.ID, Type: ActorMachine, ID: stored.ID, Name: stored.Hostname, IP: in.IP}
	reregistered := stored.ID != m.ID
	if reregistered {
		// A new credential replaces the old one; the new installation holds no
		// offline secrets, so forget the grants of the previous one.
		_ = a.Store.DeleteMachineOfflineGrants(ctx, stored.TenantID, stored.ID)
	}
	a.audit(ctx, actor, Event{Type: "machine.registered", Outcome: OutcomeSuccess,
		Message: "Registered " + stored.Hostname + " via " + stored.RegisteredVia,
		Details: map[string]any{"machine_guid": stored.MachineGUID, "reregistered": reregistered}})
	return &Registration{
		Machine:    stored,
		Credential: machineTokenPrefix + stored.ID + "_" + secret,
		Config:     clientConfig(parseSettings(tenant.Settings), m.ID),
	}, nil
}

// MachineSession is an authenticated Windows machine.
type MachineSession struct {
	Machine *store.Machine
	Tenant  *store.Tenant
}

// Actor returns the audit actor of the machine.
func (s *MachineSession) Actor(ip string) Actor {
	return Actor{TenantID: s.Tenant.ID, Type: ActorMachine, ID: s.Machine.ID, Name: s.Machine.Hostname, IP: ip}
}

// unknownMachine is the code of a 401 that says the credential itself is not
// valid (any more): the machine was removed or has registered again. Only then
// does a client with an enrollment token register anew, so a blocked machine, a
// disabled organization and a failing database must not answer with it.
const unknownMachine = "unknown_machine"

// AuthenticateMachine validates a machine credential "dcm_<id>_<secret>".
func (a *App) AuthenticateMachine(ctx context.Context, credential string) (*MachineSession, error) {
	unauth := newErr(401, unknownMachine, "invalid machine credential")
	rest, ok := strings.CutPrefix(strings.TrimSpace(credential), machineTokenPrefix)
	if !ok || len(rest) < 38 || rest[36] != '_' {
		return nil, unauth
	}
	id, secret := rest[:36], rest[37:]
	if _, err := uuid.Parse(id); err != nil {
		return nil, unauth
	}
	m, err := a.Store.GetMachineByID(ctx, id)
	if errors.Is(err, store.ErrNotFound) {
		return nil, unauth
	}
	if err != nil {
		return nil, err
	}
	if subtle.ConstantTimeCompare([]byte(hashToken(secret)), []byte(m.SecretHash)) != 1 {
		return nil, unauth
	}
	if !m.Enabled {
		return nil, Unauthorized("this machine is disabled")
	}
	t, err := a.Store.GetTenant(ctx, m.TenantID)
	if err != nil || !t.Enabled {
		return nil, Unauthorized("this organization is disabled")
	}
	if now := a.now(); m.LastSeenAt == nil || now.Sub(*m.LastSeenAt) > time.Minute {
		_ = a.Store.TouchMachine(ctx, m.TenantID, m.ID, now)
		m.LastSeenAt = &now
	}
	return &MachineSession{Machine: m, Tenant: t}, nil
}

// clockSkewJitter is how much a machine's reported clock may move without
// being stored again (network delay, whole seconds).
const clockSkewJitter = 2

// ReportMachineClock records how far the machine's clock (Unix seconds, as
// the client sent it with a request) is from the server's. The server checks
// codes against its own clock and the client asks a YubiKey for codes at the
// server's time, so a machine that is off still signs in online; codes
// checked on the machine itself (offline sign-in) depend on its clock.
func (a *App) ReportMachineClock(ctx context.Context, ms *MachineSession, clientUnix int64) {
	skew := clientUnix - a.now().Unix()
	if cur := ms.Machine.ClockSkewSeconds; cur != nil && *cur-skew <= clockSkewJitter && skew-*cur <= clockSkewJitter {
		return
	}
	if err := a.Store.SetMachineClockSkew(ctx, ms.Machine.TenantID, ms.Machine.ID, skew); err != nil {
		a.Log.Warn("store machine clock skew", "machine", ms.Machine.Hostname, "err", err)
		return
	}
	ms.Machine.ClockSkewSeconds = &skew
}
