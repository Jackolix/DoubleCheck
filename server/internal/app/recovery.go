package app

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

// Recovery codes replace the second factor for one sign-in at one machine, for
// when it cannot be used: a lost phone while the PC has no network, or a
// server the PC cannot reach. The Windows password is still needed.
//
// The PC checks the code itself, so it must hold something to check it with,
// and whoever can read the PC's registry can read that too. It gets only a
// hash, and the code is random and long enough (about 98 bits) that the hash
// does not lead back to it. The code itself is kept here, encrypted.

// recoveryCodeGroups is the length of a recovery code, in groups of five characters.
const recoveryCodeGroups = 4

// recoveryCodeShownFor is how long a code stays on a machine after it was
// shown: whoever saw it but did not need it should not keep it.
const recoveryCodeShownFor = 24 * time.Hour

// recoveryVerifier is what the machine checks a code with. The ID is the salt.
// windows-credential-provider/RecoveryCode.cpp computes the same.
func recoveryVerifier(id, code string) string {
	sum := sha256.Sum256([]byte("doublecheck-recovery-code:" + id + ":" + normalizeHumanCode(code)))
	return hex.EncodeToString(sum[:])
}

// RecoveryCode is a machine's code as the console shows it.
type RecoveryCode struct {
	Code      string
	Confirmed bool // the machine said that it has this code
}

// ShowRecoveryCodes returns the code of a machine: none if it has not fetched
// one, two if it was offered a new one and did not confirm it yet. The one the
// machine confirmed comes first.
func (a *App) ShowRecoveryCodes(ctx context.Context, actor Actor, machineID string) ([]RecoveryCode, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, err
	}
	m, err := a.Store.GetMachine(ctx, actor.TenantID, machineID)
	if err != nil {
		return nil, notFound(err, "machine")
	}
	c, err := a.tenantCipherByID(ctx, actor.TenantID)
	if err != nil {
		return nil, err
	}
	var rows []store.RecoveryCode
	err = a.Store.Tx(ctx, func(q *store.Q) error {
		// Not while the machine fetches a new code: a code that is shown has to
		// be marked as shown.
		if err := q.LockMachine(ctx, m.TenantID, m.ID); err != nil {
			return notFound(err, "machine")
		}
		if rows, err = q.ListRecoveryCodes(ctx, m.TenantID, m.ID); err != nil {
			return err
		}
		return q.ShowRecoveryCodes(ctx, m.TenantID, m.ID, a.now())
	})
	if err != nil {
		return nil, err
	}
	var confirmed, offered []RecoveryCode
	for _, r := range rows {
		code, err := c.DecryptString("recovery.code", r.ID, r.Code)
		if err != nil {
			return nil, err
		}
		if r.ConfirmedAt != nil {
			confirmed = append(confirmed, RecoveryCode{Code: code, Confirmed: true})
		} else {
			offered = append(offered, RecoveryCode{Code: code})
		}
	}
	if len(rows) > 0 {
		a.audit(ctx, actor, Event{Type: "recovery.shown", Outcome: OutcomeInfo,
			Message: "Showed the recovery code of " + m.Hostname, MachineID: m.ID, MachineName: m.Hostname})
	}
	return append(confirmed, offered...), nil
}

// RecoveryUse is a recovery code that was used at a machine.
type RecoveryUse struct {
	Account
	CodeID string
	At     time.Time // by the machine's clock
}

// RecoveryOffer is the code a machine should have. Verifier is set when the
// machine has to store it and confirm.
type RecoveryOffer struct {
	CodeID, Verifier string
}

// SyncRecoveryCode records a used code and makes sure that the machine has an
// unused one. current is the code the machine says it has ("" for none).
//
// A new code only takes the place of the old one when the machine confirms it,
// by calling again with its ID. Until then the machine may have either: the
// answer can get lost, and a PC can be offline for weeks.
func (a *App) SyncRecoveryCode(ctx context.Context, ms *MachineSession, current string, used *RecoveryUse, ip string) (*RecoveryOffer, error) {
	c, err := a.tenantCipher(ms.Tenant)
	if err != nil {
		return nil, err
	}
	now := a.now()
	tenantID, machineID := ms.Tenant.ID, ms.Machine.ID
	var offer RecoveryOffer
	reported := false
	err = a.Store.Tx(ctx, func(q *store.Q) error {
		if err := q.LockMachine(ctx, tenantID, machineID); err != nil {
			return err
		}
		codes, err := q.ListRecoveryCodes(ctx, tenantID, machineID)
		if err != nil {
			return err
		}
		var mine, pending *store.RecoveryCode
		for i := range codes {
			r := &codes[i]
			switch {
			case used != nil && r.ID == used.CodeID:
				// Unknown IDs are reports that were answered before, but the
				// answer got lost.
				if err := q.DeleteRecoveryCode(ctx, tenantID, machineID, r.ID); err != nil {
					return err
				}
				if err := q.SetMachineRecoveryCodeAt(ctx, tenantID, machineID, nil); err != nil {
					return err
				}
				reported = true
			case r.ID == current:
				mine = r
			case r.ConfirmedAt == nil:
				pending = r
			}
		}
		due := func(r *store.RecoveryCode) bool {
			return r.ShownAt != nil && now.Sub(*r.ShownAt) >= recoveryCodeShownFor
		}

		if mine != nil && mine.ConfirmedAt == nil {
			if err := q.ConfirmRecoveryCode(ctx, tenantID, machineID, mine.ID, now); err != nil {
				return err
			}
			pending = nil
		}
		if mine != nil && !due(mine) {
			offer.CodeID = mine.ID
			return nil
		}
		if pending != nil && due(pending) {
			if err := q.DeleteRecoveryCode(ctx, tenantID, machineID, pending.ID); err != nil {
				return err
			}
			pending = nil
		}
		if pending != nil {
			code, err := c.DecryptString("recovery.code", pending.ID, pending.Code)
			if err != nil {
				return err
			}
			offer = RecoveryOffer{CodeID: pending.ID, Verifier: recoveryVerifier(pending.ID, code)}
			return nil
		}
		code := humanCode(recoveryCodeGroups)
		r := &store.RecoveryCode{ID: newID(), TenantID: tenantID, MachineID: machineID, CreatedAt: now}
		if r.Code, err = c.EncryptString("recovery.code", r.ID, code); err != nil {
			return err
		}
		if err := q.CreateRecoveryCode(ctx, r); err != nil {
			return err
		}
		offer = RecoveryOffer{CodeID: r.ID, Verifier: recoveryVerifier(r.ID, code)}
		return nil
	})
	if err != nil {
		return nil, err
	}
	if reported {
		a.auditRecoveryUse(ctx, ms, used, ip)
	}
	return &offer, nil
}

func (a *App) auditRecoveryUse(ctx context.Context, ms *MachineSession, used *RecoveryUse, ip string) {
	ev := Event{Type: "recovery.used", Outcome: OutcomeInfo, Message: "Signed in with the machine's recovery code",
		UserName: used.key(), Details: map[string]any{"used_at": used.At.UTC()}}
	if a.now().Sub(used.At) > 5*time.Minute {
		ev.Message += ", reported now"
	}
	if used.normalize(ms) == nil {
		ev.UserName = used.key()
		if u, err := a.findAccount(ctx, ms, used.Account); err == nil {
			ev.UserID, ev.UserName = u.ID, u.Key()
		}
	}
	a.audit(ctx, ms.Actor(ip), ev)
}
