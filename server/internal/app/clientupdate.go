package app

import (
	"context"
	"fmt"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

// updateRetry is how long a machine whose update failed is left alone before
// it tries the same version again by itself.
const updateRetry = 24 * time.Hour

// What the console shows about the update of a machine's client.
const (
	UpdateNone      = "none"      // up to date
	UpdateManual    = "manual"    // outdated; has no updater, or it has not asked yet
	UpdateAvailable = "available" // outdated; waits for an administrator
	UpdateWaiting   = "waiting"   // installs the next time the machine checks in
	UpdateFailed    = "failed"    // the last attempt failed
)

// clientOffer reports whether the server has a client newer than version.
func (a *App) clientOffer(version string) bool {
	return a.ClientMSI != nil && a.ClientMSI.Version == Version && ClientOutdated(version)
}

// updateFailed reports whether the machine failed to install the version the
// server has now.
func (a *App) updateFailed(m *store.Machine) bool {
	return m.UpdateFailedAt != nil && a.ClientMSI != nil && m.UpdateFailedVersion == a.ClientMSI.Version
}

// updateDue decides whether a machine that asks gets the update.
func (a *App) updateDue(m *store.Machine, s Settings) bool {
	switch {
	case !a.clientOffer(m.ClientVersion):
		return false
	case m.UpdateRequestedAt != nil:
		return true
	case !s.AutoUpdateClients:
		return false
	}
	return !a.updateFailed(m) || a.now().Sub(*m.UpdateFailedAt) >= updateRetry
}

// UpdateState returns one of the Update constants for a machine.
func (a *App) UpdateState(m *store.Machine, s Settings) string {
	switch {
	case !ClientOutdated(m.ClientVersion):
		return UpdateNone
	case m.UpdateCheckedAt == nil || !a.clientOffer(m.ClientVersion):
		return UpdateManual
	case m.UpdateRequestedAt != nil:
		return UpdateWaiting
	case a.updateFailed(m):
		return UpdateFailed
	case s.AutoUpdateClients:
		return UpdateWaiting
	}
	return UpdateAvailable
}

// UpdateCheck is what a machine's updater reports when it asks for an update.
type UpdateCheck struct {
	ClientVersion string
	// FailedVersion is set when the update to that version just failed.
	FailedVersion, Error string
	IP                   string
}

// UpdateOffer tells the updater what to install, and when to ask again.
type UpdateOffer struct {
	CheckMinutes int
	// Manifest and Signature are nil when there is nothing to install.
	Manifest, Signature []byte
}

// CheckUpdate records what the updater of a machine reports and returns the
// update it should install now, if any.
func (a *App) CheckUpdate(ctx context.Context, ms *MachineSession, in UpdateCheck) (*UpdateOffer, error) {
	m, now := ms.Machine, a.now()
	a.auditClientVersion(ctx, ms, in.ClientVersion, in.IP)
	m.ClientVersion = truncate(in.ClientVersion, 64)
	m.UpdateCheckedAt, m.LastSeenAt = &now, &now
	if err := a.Store.SetUpdateChecked(ctx, m); err != nil {
		return nil, err
	}
	if in.FailedVersion != "" {
		// A client that could not even read the offer does not know the version.
		if _, ok := parseRelease(in.FailedVersion); !ok && a.ClientMSI != nil {
			in.FailedVersion = a.ClientMSI.Version
		}
		m.UpdateFailedAt, m.UpdateFailedVersion, m.UpdateError = &now, truncate(in.FailedVersion, 64), truncate(in.Error, 500)
		m.UpdateRequestedAt = nil
		if err := a.Store.SetUpdateResult(ctx, m); err != nil {
			return nil, err
		}
		a.audit(ctx, ms.Actor(in.IP), Event{Type: "machine.update_failed", Outcome: OutcomeFailure,
			Message: fmt.Sprintf("Client update to %s failed: %s", m.UpdateFailedVersion, m.UpdateError)})
	} else if !ClientOutdated(m.ClientVersion) && (m.UpdateRequestedAt != nil || m.UpdateFailedAt != nil) {
		m.UpdateRequestedAt, m.UpdateFailedAt, m.UpdateFailedVersion, m.UpdateError = nil, nil, "", ""
		if err := a.Store.SetUpdateResult(ctx, m); err != nil {
			return nil, err
		}
	}
	s := parseSettings(ms.Tenant.Settings)
	offer := &UpdateOffer{CheckMinutes: s.ClientHeartbeatMinutes}
	if in.FailedVersion == "" && a.updateDue(m, s) {
		offer.Manifest, offer.Signature = a.ClientMSI.Manifest, a.ClientMSI.Signature
	}
	return offer, nil
}

// auditClientVersion records that a machine has a newer client than before.
func (a *App) auditClientVersion(ctx context.Context, ms *MachineSession, version, ip string) {
	before, ok := parseRelease(ms.Machine.ClientVersion)
	after, ok2 := parseRelease(version)
	if !ok || !ok2 || after.compare(before) <= 0 {
		return
	}
	a.audit(ctx, ms.Actor(ip), Event{Type: "machine.client_updated", Outcome: OutcomeInfo,
		Message: "Client updated to " + version, Details: map[string]any{"before": ms.Machine.ClientVersion, "after": version}})
}

// ClientMSIFile returns the MSI of the update.
func (a *App) ClientMSIFile() ([]byte, error) {
	if a.ClientMSI == nil || a.ClientMSI.Version != Version {
		return nil, NotFound("client update")
	}
	return a.ClientMSI.MSI, nil
}

// RequestClientUpdate makes one machine (or, with an empty ID, every one with
// an outdated client) install the update the next time it checks in, whatever
// the settings say. It returns how many machines will.
func (a *App) RequestClientUpdate(ctx context.Context, actor Actor, machineID string) (int, error) {
	if err := actor.requireWrite(); err != nil {
		return 0, err
	}
	if a.ClientMSI == nil || a.ClientMSI.Version != Version {
		return 0, Conflict("this server was built without the Windows client, so it cannot update machines")
	}
	var m *store.Machine
	if machineID != "" {
		var err error
		if m, err = a.Store.GetMachine(ctx, actor.TenantID, machineID); err != nil {
			return 0, notFound(err, "machine")
		}
		if !a.clientOffer(m.ClientVersion) {
			return 0, Conflict("the client of %s is up to date", m.Hostname)
		}
		if m.UpdateCheckedAt == nil {
			return 0, Conflict("the client of %s has not asked for updates yet; if it is 2.6.1 or older, install the MSI there once", m.Hostname)
		}
	}
	versions, _, err := a.outdatedClients(ctx, actor.TenantID)
	if err != nil {
		return 0, err
	}
	n, err := a.Store.RequestUpdates(ctx, actor.TenantID, machineID, versions, a.now())
	if err != nil || n == 0 {
		return n, err
	}
	e := Event{Type: "machine.update_requested", Outcome: OutcomeInfo, Message: fmt.Sprintf("Update to client %s requested for %d machines", Version, n)}
	if n == 1 {
		e.Message = "Update to client " + Version + " requested for 1 machine"
	}
	if m != nil {
		e.Message, e.MachineID, e.MachineName = "Update to client "+Version+" requested", m.ID, m.Hostname
	}
	a.audit(ctx, actor, e)
	return n, nil
}
