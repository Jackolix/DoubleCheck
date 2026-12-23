package app

import (
	"context"
	"encoding/json"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

// Actor types.
const (
	ActorAdmin   = "admin"
	ActorMachine = "machine"
	ActorSystem  = "system"
)

// Audit outcomes.
const (
	OutcomeSuccess = "success"
	OutcomeFailure = "failure"
	OutcomeInfo    = "info"
)

// Actor is who performs an operation, in which tenant.
type Actor struct {
	TenantID string
	Type     string
	ID       string
	Name     string
	Role     string // admin role in TenantID
	Platform bool   // a platform administrator (multi mode)
	IP       string
}

// SystemActor is used by background jobs.
func SystemActor(tenantID string) Actor {
	return Actor{TenantID: tenantID, Type: ActorSystem, Name: "DoubleCheck"}
}

// CanWrite reports whether the actor may change data (viewers may not).
func (a Actor) CanWrite() bool { return a.Type != ActorAdmin || a.Role != store.RoleViewer }

func (a Actor) requireWrite() error {
	if !a.CanWrite() {
		return Forbidden("your role is read-only")
	}
	return nil
}

// Event is one audit log entry.
type Event struct {
	Type        string
	Outcome     string
	Message     string
	UserID      string
	UserName    string
	MachineID   string
	MachineName string
	Details     map[string]any
}

func optional(s string) *string {
	if s == "" {
		return nil
	}
	return &s
}

// audit records an event. Failures are logged, never returned: an audit
// write problem must not turn a successful login into a failed one.
func (a *App) audit(ctx context.Context, actor Actor, e Event) {
	details := "{}"
	if len(e.Details) > 0 {
		if b, err := json.Marshal(e.Details); err == nil {
			details = string(b)
		}
	}
	if e.MachineID == "" && actor.Type == ActorMachine {
		e.MachineID, e.MachineName = actor.ID, actor.Name
	}
	ev := &store.AuditEvent{
		ID: newID(), TenantID: actor.TenantID, At: a.now(), Type: e.Type, Outcome: e.Outcome,
		ActorType: actor.Type, ActorID: optional(actor.ID), ActorName: actor.Name,
		UserID: optional(e.UserID), UserName: optional(e.UserName),
		MachineID: optional(e.MachineID), MachineName: optional(e.MachineName),
		IP: optional(actor.IP), Message: e.Message, Details: details,
	}
	if err := a.Store.InsertAuditEvent(context.WithoutCancel(ctx), ev); err != nil {
		a.Log.Error("audit write failed", "type", e.Type, "err", err)
	}
	level := a.Log.Info
	if e.Outcome == OutcomeFailure {
		level = a.Log.Warn
	}
	level("audit", "tenant", actor.TenantID, "type", e.Type, "outcome", e.Outcome, "actor", actor.Name,
		"user", e.UserName, "machine", e.MachineName, "ip", actor.IP, "msg", e.Message)
}

// ListAudit returns a page of audit events.
func (a *App) ListAudit(ctx context.Context, actor Actor, f store.AuditFilter) ([]store.AuditEvent, int, error) {
	return a.Store.ListAuditEvents(ctx, actor.TenantID, f)
}

// Stats are the dashboard numbers.
type Stats struct {
	Users        store.UserCounts
	Machines     store.MachineCounts
	Outdated     int // machines whose client is older than the server
	Success24h   int
	Failure24h   int
	Daily        []DailyAuth
	RecentEvents []store.AuditEvent
}

type DailyAuth struct {
	Date             time.Time
	Success, Failure int
}

// GetStats computes dashboard statistics.
func (a *App) GetStats(ctx context.Context, actor Actor) (*Stats, error) {
	now := a.now()
	var s Stats
	var err error
	if s.Users, err = a.Store.CountUsers(ctx, actor.TenantID, now); err != nil {
		return nil, err
	}
	if s.Machines, err = a.Store.CountMachines(ctx, actor.TenantID, now.Add(-24*time.Hour), now.Add(-machineInactiveAfter)); err != nil {
		return nil, err
	}
	if _, s.Outdated, err = a.outdatedClients(ctx, actor.TenantID); err != nil {
		return nil, err
	}
	today := time.Date(now.Year(), now.Month(), now.Day(), 0, 0, 0, 0, time.UTC)
	first := today.AddDate(0, 0, -13)
	outcomes, err := a.Store.ListAuthOutcomes(ctx, actor.TenantID, first)
	if err != nil {
		return nil, err
	}
	s.Daily = make([]DailyAuth, 14)
	for i := range s.Daily {
		s.Daily[i].Date = first.AddDate(0, 0, i)
	}
	dayAgo := now.Add(-24 * time.Hour)
	for _, o := range outcomes {
		at := o.At.UTC()
		idx := int(at.Sub(first).Hours() / 24)
		success := o.Outcome == OutcomeSuccess
		if idx >= 0 && idx < len(s.Daily) {
			if success {
				s.Daily[idx].Success++
			} else {
				s.Daily[idx].Failure++
			}
		}
		if at.After(dayAgo) {
			if success {
				s.Success24h++
			} else {
				s.Failure24h++
			}
		}
	}
	s.RecentEvents, _, err = a.Store.ListAuditEvents(ctx, actor.TenantID, store.AuditFilter{Limit: 10})
	return &s, err
}
