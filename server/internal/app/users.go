package app

import (
	"context"
	"errors"
	"strings"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

const enrollmentCodeTTL = 24 * time.Hour

// UserInput creates a user from the console.
type UserInput struct {
	Username, Domain, DisplayName, Email string
	MFAExempt                            bool
}

// localAccountHint explains why a local account cannot be added by hand.
const localAccountHint = "local accounts appear on their own once they enroll at the Windows sign-in"

// CreateUser adds a domain or Entra ID user manually. A local account is known
// by its machine and SID, which nobody can enter here: a user without a domain,
// or with a machine's name as the domain, would never match a sign-in.
func (a *App) CreateUser(ctx context.Context, actor Actor, in UserInput) (*store.User, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, err
	}
	in.Username, in.Domain = strings.TrimSpace(in.Username), strings.TrimSpace(in.Domain)
	if in.Username == "" {
		return nil, Invalid("username is required")
	}
	if strings.ContainsAny(in.Username, `\@`) {
		return nil, Invalid(`enter the username without domain (put "CORP" into the domain field, not "CORP\user")`)
	}
	if in.Domain == "" || in.Domain == "." {
		return nil, Invalid("domain is required; %s", localAccountHint)
	}
	hostnames, err := a.Store.MachineHostnames(ctx, actor.TenantID)
	if err != nil {
		return nil, err
	}
	for _, name := range hostnames {
		if strings.EqualFold(name, in.Domain) {
			return nil, Invalid("%s is a computer, not a domain; %s", name, localAccountHint)
		}
	}
	now := a.now()
	u := &store.User{ID: newID(), TenantID: actor.TenantID, Username: in.Username, Domain: strings.ToUpper(in.Domain),
		DisplayName: strings.TrimSpace(in.DisplayName), Email: strings.TrimSpace(in.Email), Source: store.SourceManual,
		Enabled: true, MFAExempt: in.MFAExempt, CreatedAt: now, UpdatedAt: now}
	// The database keeps names unique only among users without a SID.
	if same, err := a.Store.FindUsersByName(ctx, actor.TenantID, u.Username, u.Domain); err != nil {
		return nil, err
	} else if len(same) > 0 {
		return nil, Conflict("user %s already exists", u.Key())
	}
	if err := a.Store.CreateUser(ctx, u); err != nil {
		if errors.Is(err, store.ErrConflict) {
			return nil, Conflict("user %s already exists", u.Key())
		}
		return nil, err
	}
	a.audit(ctx, actor, Event{Type: "user.created", Outcome: OutcomeInfo, Message: "Created user " + u.Key(),
		UserID: u.ID, UserName: u.Key()})
	return u, nil
}

// ListUsers returns a page of users.
func (a *App) ListUsers(ctx context.Context, actor Actor, f store.UserFilter) ([]store.UserWithCounts, int, error) {
	f.Now = a.now()
	return a.Store.ListUsers(ctx, actor.TenantID, f)
}

// UserDetail is a user with methods and offline grants.
type UserDetail struct {
	User    *store.UserWithCounts
	Methods []store.Method
	Grants  []store.OfflineGrant
	Policy  Policy // the policy that applies to the user
	// MachinePolicies apply to the user instead, but only on the machines they name.
	MachinePolicies []Policy
}

// GetUser returns a user with its methods.
func (a *App) GetUser(ctx context.Context, actor Actor, id string) (*UserDetail, error) {
	u, err := a.Store.GetUserWithCounts(ctx, actor.TenantID, id)
	if err != nil {
		return nil, notFound(err, "user")
	}
	d := &UserDetail{User: u}
	if d.Methods, err = a.Store.ListMethods(ctx, actor.TenantID, id, false); err != nil {
		return nil, err
	}
	if d.Grants, err = a.Store.ListUserOfflineGrants(ctx, actor.TenantID, id); err != nil {
		return nil, err
	}
	s, err := a.GetSettings(ctx, actor.TenantID)
	if err != nil {
		return nil, err
	}
	groups, err := a.policyGroupsOf(ctx, s, &u.User)
	if err != nil {
		return nil, err
	}
	if u.MachineID != nil { // a local account signs in on one machine only
		d.Policy = s.PolicyFor(groups, *u.MachineID)
	} else {
		d.Policy, d.MachinePolicies = s.PolicyFor(groups, ""), s.machinePoliciesFor(groups)
	}
	return d, nil
}

// UserUpdate changes console-editable fields.
type UserUpdate struct {
	DisplayName, Email *string
	Enabled, MFAExempt *bool
}

// UpdateUser edits a user.
func (a *App) UpdateUser(ctx context.Context, actor Actor, id string, in UserUpdate) (*store.UserWithCounts, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, err
	}
	u, err := a.Store.GetUser(ctx, actor.TenantID, id)
	if err != nil {
		return nil, notFound(err, "user")
	}
	changes := map[string]any{}
	if in.DisplayName != nil {
		u.DisplayName = strings.TrimSpace(*in.DisplayName)
		changes["display_name"] = u.DisplayName
	}
	if in.Email != nil {
		u.Email = strings.TrimSpace(*in.Email)
		changes["email"] = u.Email
	}
	if in.Enabled != nil {
		u.Enabled = *in.Enabled
		changes["enabled"] = u.Enabled
	}
	if in.MFAExempt != nil {
		u.MFAExempt = *in.MFAExempt
		changes["mfa_exempt"] = u.MFAExempt
	}
	u.UpdatedAt = a.now()
	if err := a.Store.UpdateUser(ctx, u); err != nil {
		return nil, err
	}
	if in.Enabled != nil && !*in.Enabled {
		_ = a.Store.RevokeUserOfflineGrants(ctx, actor.TenantID, u.ID, "", a.now())
	}
	a.audit(ctx, actor, Event{Type: "user.updated", Outcome: OutcomeInfo, Message: "Changed user " + u.Key(),
		UserID: u.ID, UserName: u.Key(), Details: changes})
	return a.Store.GetUserWithCounts(ctx, actor.TenantID, id)
}

// DeleteUser removes a user and its methods.
func (a *App) DeleteUser(ctx context.Context, actor Actor, id string) error {
	if err := actor.requireWrite(); err != nil {
		return err
	}
	u, err := a.Store.GetUser(ctx, actor.TenantID, id)
	if err != nil {
		return notFound(err, "user")
	}
	if err := a.Store.DeleteUser(ctx, actor.TenantID, id); err != nil {
		return notFound(err, "user")
	}
	a.audit(ctx, actor, Event{Type: "user.deleted", Outcome: OutcomeInfo, Message: "Deleted user " + u.Key(),
		UserID: u.ID, UserName: u.Key()})
	return nil
}

// UnlockUser clears a lockout.
func (a *App) UnlockUser(ctx context.Context, actor Actor, id string) (*store.UserWithCounts, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, err
	}
	u, err := a.Store.GetUser(ctx, actor.TenantID, id)
	if err != nil {
		return nil, notFound(err, "user")
	}
	u.LockedUntil, u.FailedAttempts, u.UpdatedAt = nil, 0, a.now()
	if err := a.Store.UpdateUser(ctx, u); err != nil {
		return nil, err
	}
	a.audit(ctx, actor, Event{Type: "user.unlocked", Outcome: OutcomeInfo, Message: "Unlocked " + u.Key(),
		UserID: u.ID, UserName: u.Key()})
	return a.Store.GetUserWithCounts(ctx, actor.TenantID, id)
}

// CreateEnrollmentCode issues a one-time code that lets the user enroll a
// method at a workstation although they already have one.
func (a *App) CreateEnrollmentCode(ctx context.Context, actor Actor, id string) (code string, expires time.Time, err error) {
	if err := actor.requireWrite(); err != nil {
		return "", time.Time{}, err
	}
	u, err := a.Store.GetUser(ctx, actor.TenantID, id)
	if err != nil {
		return "", time.Time{}, notFound(err, "user")
	}
	code, expires, err = a.issueEnrollmentCode(ctx, u, enrollmentCodeTTL)
	if err != nil {
		return "", time.Time{}, err
	}
	a.audit(ctx, actor, Event{Type: "user.enrollment_code", Outcome: OutcomeInfo,
		Message: "Issued an enrollment code for " + u.Key(), UserID: u.ID, UserName: u.Key()})
	return code, expires, nil
}

// issueEnrollmentCode gives the user a new one-time enrollment code. It
// replaces one that was issued before.
func (a *App) issueEnrollmentCode(ctx context.Context, u *store.User, ttl time.Duration) (string, time.Time, error) {
	code := humanCode(2)
	expires := a.now().Add(ttl)
	h := hashToken(normalizeHumanCode(code))
	u.EnrollmentCodeHash, u.EnrollmentCodeExpiresAt, u.UpdatedAt = &h, &expires, a.now()
	if err := a.Store.UpdateUser(ctx, u); err != nil {
		return "", time.Time{}, err
	}
	return code, expires, nil
}

func normalizeHumanCode(s string) string {
	return strings.ToUpper(strings.NewReplacer("-", "", " ", "").Replace(strings.TrimSpace(s)))
}

// consumeEnrollmentCode checks and clears a user's enrollment code.
func (a *App) consumeEnrollmentCode(ctx context.Context, u *store.User, code string) bool {
	if code == "" || u.EnrollmentCodeHash == nil || u.EnrollmentCodeExpiresAt == nil ||
		!u.EnrollmentCodeExpiresAt.After(a.now()) || hashToken(normalizeHumanCode(code)) != *u.EnrollmentCodeHash {
		return false
	}
	ok, err := a.Store.ConsumeEnrollmentCode(ctx, u.TenantID, u.ID, *u.EnrollmentCodeHash, a.now())
	if !ok || err != nil {
		return false // used by a concurrent request, or expired since
	}
	u.EnrollmentCodeHash, u.EnrollmentCodeExpiresAt = nil, nil
	return true
}

// ------------------------------------------------------ console methods

// StartUserOTPMethod begins enrolling an authenticator from the console.
func (a *App) StartUserOTPMethod(ctx context.Context, actor Actor, userID, typ, name, touch string) (*PendingOTP, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, err
	}
	tenant, err := a.Store.GetTenant(ctx, actor.TenantID)
	if err != nil {
		return nil, err
	}
	u, err := a.Store.GetUser(ctx, actor.TenantID, userID)
	if err != nil {
		return nil, notFound(err, "user")
	}
	policy, err := a.userPolicy(ctx, parseSettings(tenant.Settings), u, deref(u.MachineID))
	if err != nil {
		return nil, err
	}
	if !policy.MethodAllowed(typ) {
		return nil, Invalid("method type %s is not allowed by the policy of this user (%s)", typ, policy.Name)
	}
	p, err := a.startOTPMethod(ctx, tenant, u, typ, name, touch, "admin:"+actor.ID)
	if err != nil {
		return nil, err
	}
	a.audit(ctx, actor, Event{Type: "method.enroll_started", Outcome: OutcomeInfo,
		Message: "Started enrolling " + p.Method.Name + " for " + u.Key(), UserID: u.ID, UserName: u.Key(),
		Details: map[string]any{"method_id": p.Method.ID, "type": typ}})
	return p, nil
}

// VerifyUserMethod activates a pending method, or tests an active one.
func (a *App) VerifyUserMethod(ctx context.Context, actor Actor, userID, methodID, code string) (*store.Method, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, err
	}
	u, err := a.Store.GetUser(ctx, actor.TenantID, userID)
	if err != nil {
		return nil, notFound(err, "user")
	}
	m, err := a.Store.GetMethod(ctx, actor.TenantID, userID, methodID)
	if err != nil {
		return nil, notFound(err, "method")
	}
	c, err := a.tenantCipherByID(ctx, actor.TenantID)
	if err != nil {
		return nil, err
	}
	pending := m.Status == store.MethodPending
	if pending && m.CreatedAt.Add(pendingTTL).Before(a.now()) {
		return nil, Invalid("this enrollment expired; start again")
	}
	ok, err := a.checkCode(c, m, code, pending)
	if err != nil {
		return nil, err
	}
	outcome, msg := OutcomeSuccess, "Code accepted for "+m.Name
	if !ok {
		outcome, msg = OutcomeFailure, "Wrong code for "+m.Name
	}
	a.audit(ctx, actor, Event{Type: "method.verify", Outcome: outcome, Message: msg, UserID: u.ID, UserName: u.Key(),
		Details: map[string]any{"method_id": m.ID}})
	if !ok {
		return nil, Invalid("the code is not valid")
	}
	if pending {
		err = a.activate(ctx, m)
	} else {
		var advanced bool
		advanced, err = a.Store.AdvanceMethodCounters(ctx, m, a.now())
		if err == nil && !advanced {
			return nil, Invalid("the code was already used")
		}
	}
	return m, err
}

// MethodUpdate changes a method.
type MethodUpdate struct {
	Name                           *string
	Enabled, Primary, AllowOffline *bool
}

// UpdateUserMethod renames, enables/disables or promotes a method.
func (a *App) UpdateUserMethod(ctx context.Context, actor Actor, userID, methodID string, in MethodUpdate) (*store.Method, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, err
	}
	u, err := a.Store.GetUser(ctx, actor.TenantID, userID)
	if err != nil {
		return nil, notFound(err, "user")
	}
	m, err := a.Store.GetMethod(ctx, actor.TenantID, userID, methodID)
	if err != nil || m.Status == store.MethodPending {
		return nil, NotFound("method")
	}
	err = a.Store.Tx(ctx, func(q *store.Q) error {
		if in.Name != nil {
			if strings.TrimSpace(*in.Name) == "" {
				return Invalid("name is required")
			}
			m.Name = truncate(strings.TrimSpace(*in.Name), 128)
		}
		if in.Enabled != nil {
			m.Status = store.MethodDisabled
			if *in.Enabled {
				m.Status = store.MethodActive
			}
		}
		if in.AllowOffline != nil {
			m.AllowOffline = *in.AllowOffline
		}
		if in.Primary != nil && *in.Primary && !m.IsPrimary {
			if err := q.ClearPrimary(ctx, actor.TenantID, userID); err != nil {
				return err
			}
			m.IsPrimary = true
		}
		m.UpdatedAt = a.now()
		return q.UpdateMethod(ctx, m)
	})
	if err != nil {
		return nil, err
	}
	if m.Status != store.MethodActive || !m.AllowOffline {
		_ = a.Store.RevokeUserOfflineGrants(ctx, actor.TenantID, userID, m.ID, a.now())
	}
	a.audit(ctx, actor, Event{Type: "method.updated", Outcome: OutcomeInfo, Message: "Changed " + m.Name + " of " + u.Key(),
		UserID: u.ID, UserName: u.Key(), Details: map[string]any{"method_id": m.ID, "status": m.Status,
			"primary": m.IsPrimary, "allow_offline": m.AllowOffline}})
	return m, nil
}

// DeleteUserMethod removes a method (and offline grants that use it).
func (a *App) DeleteUserMethod(ctx context.Context, actor Actor, userID, methodID string) error {
	if err := actor.requireWrite(); err != nil {
		return err
	}
	u, err := a.Store.GetUser(ctx, actor.TenantID, userID)
	if err != nil {
		return notFound(err, "user")
	}
	m, err := a.Store.GetMethod(ctx, actor.TenantID, userID, methodID)
	if err != nil {
		return notFound(err, "method")
	}
	if err := a.Store.DeleteMethod(ctx, actor.TenantID, userID, methodID); err != nil {
		return notFound(err, "method")
	}
	if m.IsPrimary { // promote the oldest remaining method
		if rest, err := a.Store.ListActiveMethods(ctx, actor.TenantID, userID); err == nil && len(rest) > 0 {
			rest[0].IsPrimary, rest[0].UpdatedAt = true, a.now()
			_ = a.Store.UpdateMethod(ctx, &rest[0])
		}
	}
	a.audit(ctx, actor, Event{Type: "method.deleted", Outcome: OutcomeInfo, Message: "Removed " + m.Name + " from " + u.Key(),
		UserID: u.ID, UserName: u.Key(), Details: map[string]any{"method_id": m.ID, "type": m.Type}})
	return nil
}

// MoveUserMethods gives the second factors of one user to another, for an
// account that was recreated (a new SID is a new user) or handed over. It
// returns the user that received them.
func (a *App) MoveUserMethods(ctx context.Context, actor Actor, fromID, toID string) (*store.UserWithCounts, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, err
	}
	if fromID == toID {
		return nil, Invalid("choose another user to move the second factors to")
	}
	from, err := a.Store.GetUser(ctx, actor.TenantID, fromID)
	if err != nil {
		return nil, notFound(err, "user")
	}
	to, err := a.Store.GetUser(ctx, actor.TenantID, toID)
	if errors.Is(err, store.ErrNotFound) {
		return nil, Invalid("the user to move the second factors to does not exist")
	} else if err != nil {
		return nil, err
	}
	var moved int64
	err = a.Store.Tx(ctx, func(q *store.Q) error {
		mine, err := q.ListMethods(ctx, actor.TenantID, to.ID, false)
		if err != nil {
			return err
		}
		keepPrimary := false
		for _, m := range mine {
			keepPrimary = keepPrimary || m.IsPrimary
		}
		moved, err = q.MoveMethods(ctx, actor.TenantID, from.ID, to.ID, keepPrimary, a.now())
		return err
	})
	if err != nil {
		return nil, err
	}
	if moved == 0 {
		return nil, Invalid("%s has no second factors to move", from.Key())
	}
	details := map[string]any{"from_user_id": from.ID, "from": from.Key(), "to_user_id": to.ID, "to": to.Key(), "methods": moved}
	a.audit(ctx, actor, Event{Type: "user.methods_moved", Outcome: OutcomeInfo,
		Message: "Moved the second factors of " + from.Key() + " to " + to.Key(), UserID: from.ID, UserName: from.Key(), Details: details})
	a.audit(ctx, actor, Event{Type: "user.methods_moved", Outcome: OutcomeInfo,
		Message: "Received the second factors of " + from.Key(), UserID: to.ID, UserName: to.Key(), Details: details})
	return a.Store.GetUserWithCounts(ctx, actor.TenantID, to.ID)
}

// RevokeOfflineGrant stops a machine from verifying a user offline.
func (a *App) RevokeOfflineGrant(ctx context.Context, actor Actor, userID, grantID string) error {
	if err := actor.requireWrite(); err != nil {
		return err
	}
	u, err := a.Store.GetUser(ctx, actor.TenantID, userID)
	if err != nil {
		return notFound(err, "user")
	}
	if err := a.Store.RevokeOfflineGrant(ctx, actor.TenantID, userID, grantID, a.now()); err != nil {
		return notFound(err, "offline grant")
	}
	a.audit(ctx, actor, Event{Type: "offline.revoked", Outcome: OutcomeInfo, Message: "Revoked offline login of " + u.Key(),
		UserID: u.ID, UserName: u.Key(), Details: map[string]any{"grant_id": grantID}})
	return nil
}
