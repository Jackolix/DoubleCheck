package app

import (
	"context"
	"errors"
	"regexp"
	"strings"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

// ClientConfig is the policy the Windows client applies.
type ClientConfig struct {
	Enforcement            string
	OfflineEnabled         bool
	OfflineRequireTPM      bool
	OfflineMaxDays         int
	LockoutThreshold       int
	LockoutMinutes         int
	ClientHeartbeatMinutes int
}

func clientConfig(s Settings) ClientConfig {
	return ClientConfig{Enforcement: s.Enforcement, OfflineEnabled: s.Offline.Enabled, OfflineRequireTPM: s.Offline.RequireTPM,
		OfflineMaxDays: s.Offline.MaxDays, LockoutThreshold: s.LockoutThreshold, LockoutMinutes: s.LockoutMinutes,
		ClientHeartbeatMinutes: s.ClientHeartbeatMinutes}
}

// HeartbeatInput updates what the server knows about a machine.
type HeartbeatInput struct {
	Hostname, OSVersion, ClientVersion, IP string
	TPMAvailable                           *bool
}

// Heartbeat records machine details and returns the current policy.
func (a *App) Heartbeat(ctx context.Context, ms *MachineSession, in HeartbeatInput) (ClientConfig, error) {
	m := ms.Machine
	if in.Hostname != "" {
		m.Hostname = truncate(in.Hostname, 256)
	}
	if in.OSVersion != "" {
		m.OSVersion = truncate(in.OSVersion, 256)
	}
	if in.ClientVersion != "" {
		m.ClientVersion = truncate(in.ClientVersion, 64)
	}
	if in.IP != "" {
		m.IPAddress = truncate(in.IP, 64)
	}
	if in.TPMAvailable != nil {
		m.TPMAvailable = *in.TPMAvailable
	}
	now := a.now()
	m.LastSeenAt, m.UpdatedAt = &now, now
	if err := a.Store.UpdateMachine(ctx, m); err != nil {
		return ClientConfig{}, err
	}
	return clientConfig(parseSettings(ms.Tenant.Settings)), nil
}

// Config returns the policy for a machine.
func (a *App) Config(ms *MachineSession) ClientConfig {
	return clientConfig(parseSettings(ms.Tenant.Settings))
}

// ---------------------------------------------------------------- accounts

// Account is a Windows account as the client reports it.
type Account struct {
	Type     string // store.AccountDomain (default), store.AccountEntra or store.AccountLocal
	Username string
	Domain   string // NetBIOS domain; UPN suffix for Entra ID; set to the machine's name for local accounts
	SID      string // required for local accounts; recognizes domain and Entra ID accounts when sent
}

var sidPattern = regexp.MustCompile(`^S-1-\d+(-\d+)+$`)

// normalize trims the fields and checks them. A local account's domain is
// always the name of the machine asking, whatever the client sent.
func (acc *Account) normalize(ms *MachineSession) error {
	acc.Username, acc.Domain = strings.TrimSpace(acc.Username), strings.TrimSpace(acc.Domain)
	acc.SID = strings.ToUpper(strings.TrimSpace(acc.SID))
	switch acc.Type {
	case "":
		acc.Type = store.AccountDomain // clients before account types
	case store.AccountDomain, store.AccountEntra:
		if acc.SID != "" && !sidPattern.MatchString(acc.SID) {
			return clientFail("INVALID_REQUEST", "malformed SID")
		}
	case store.AccountLocal:
		if !sidPattern.MatchString(acc.SID) {
			return clientFail("INVALID_REQUEST", "a local account needs its SID")
		}
		acc.Domain = strings.ToUpper(ms.Machine.Hostname)
	default:
		return clientFail("INVALID_REQUEST", "unknown account type "+acc.Type)
	}
	if acc.Username == "" {
		return clientFail("INVALID_REQUEST", "username is required")
	}
	return nil
}

func (acc *Account) key() string { return userKey(acc.Username, acc.Domain) }

// passwordOnly reports whether the tenant never asks this account for a
// second factor.
func (acc *Account) passwordOnly(s Settings) bool {
	return acc.Type == store.AccountLocal && s.LocalAccounts == LocalPasswordOnly
}

// findAccount returns the user a Windows account maps to at a machine. Local
// accounts belong to the machine: the same name elsewhere is another user.
func (a *App) findAccount(ctx context.Context, ms *MachineSession, acc Account) (*store.User, error) {
	if acc.Type != store.AccountLocal {
		return a.findDirectoryAccount(ctx, ms, acc)
	}
	u, err := a.Store.FindLocalUser(ctx, ms.Tenant.ID, ms.Machine.ID, acc.SID)
	if err != nil {
		return nil, err
	}
	// The SID stays when the account or the machine is renamed; follow the names.
	if u.Username != acc.Username || u.Domain != acc.Domain {
		u.Username, u.Domain, u.UpdatedAt = acc.Username, acc.Domain, a.now()
		if err := a.Store.UpdateUser(ctx, u); err != nil {
			return nil, err
		}
	}
	return u, nil
}

// findDirectoryAccount finds a domain or Entra ID account. When the client
// sends the account's SID, the SID decides:
//
//  1. the user with that SID;
//  2. else a user with that name and no SID of that kind yet, which is then
//     linked to the SID (users added by hand or before SIDs were known);
//  3. a user with that name but another SID is a different account (deleted,
//     renamed or recreated) and never matches.
//
// Without a SID (older clients) the name must be unambiguous.
func (a *App) findDirectoryAccount(ctx context.Context, ms *MachineSession, acc Account) (*store.User, error) {
	tenantID := ms.Tenant.ID
	if acc.SID != "" {
		u, err := a.Store.FindUserBySID(ctx, tenantID, acc.SID)
		if err == nil {
			return a.followRename(ctx, u, acc)
		}
		if !errors.Is(err, store.ErrNotFound) {
			return nil, err
		}
	}
	users, err := a.Store.FindUsersByName(ctx, tenantID, acc.Username, acc.Domain)
	if err != nil {
		return nil, err
	}
	if acc.SID == "" {
		switch len(users) {
		case 0:
			return nil, store.ErrNotFound
		case 1:
			return &users[0], nil
		default:
			return nil, clientFail("ACCOUNT_AMBIGUOUS",
				"Several accounts with this name are known to DoubleCheck. Update the DoubleCheck client or ask your administrator.")
		}
	}
	for i := range users {
		u := &users[i]
		if u.SIDLike(acc.SID) != "" {
			continue // another account that had this name
		}
		bound, err := a.Store.BindSID(ctx, tenantID, u.ID, acc.SID, a.now())
		if errors.Is(err, store.ErrConflict) {
			return a.Store.FindUserBySID(ctx, tenantID, acc.SID) // linked by a concurrent sign-in
		}
		if err != nil {
			return nil, err
		}
		if !bound {
			continue
		}
		if store.IsEntraSID(acc.SID) {
			u.EntraSID = acc.SID
		} else {
			u.SID = acc.SID
		}
		a.audit(ctx, ms.Actor(""), Event{Type: "user.sid_linked", Outcome: OutcomeInfo,
			Message: "Linked " + u.Key() + " to its Windows account", UserID: u.ID, UserName: u.Key(),
			Details: map[string]any{"sid": acc.SID}})
		return u, nil
	}
	return nil, store.ErrNotFound
}

// followRename keeps the name of a user found by SID current. Directory users
// get their names from directory sync, and an account signing in under its
// other identity (a hybrid user on an Entra-joined device) keeps the name.
func (a *App) followRename(ctx context.Context, u *store.User, acc Account) (*store.User, error) {
	if u.Source == store.SourceLDAP || u.Source == store.SourceEntra || u.AccountType != acc.Type ||
		(strings.EqualFold(u.Username, acc.Username) && strings.EqualFold(u.Domain, acc.Domain)) {
		return u, nil
	}
	u.Username, u.Domain, u.UpdatedAt = acc.Username, strings.ToUpper(acc.Domain), a.now()
	if err := a.Store.UpdateUser(ctx, u); err != nil {
		return nil, err
	}
	return u, nil
}

// newAccountUser builds the user created when an account enrolls at a machine.
func (a *App) newAccountUser(ms *MachineSession, acc Account) *store.User {
	now := a.now()
	u := &store.User{ID: newID(), TenantID: ms.Tenant.ID, Username: acc.Username, Domain: strings.ToUpper(acc.Domain),
		AccountType: acc.Type, Source: store.SourceWorkstation, Enabled: true, CreatedAt: now, UpdatedAt: now}
	switch {
	case acc.Type == store.AccountLocal:
		u.MachineID, u.SID = &ms.Machine.ID, acc.SID
	case store.IsEntraSID(acc.SID):
		u.EntraSID = acc.SID
	default:
		u.SID = acc.SID
	}
	return u
}

// ------------------------------------------------------------ user status

// UserStatus tells the login screen what to ask a user for.
type UserStatus struct {
	User               *store.User // nil if unknown
	TwoFA              bool        // a second factor is required
	RequireSetup       bool        // must enroll before the login completes
	CanEnroll          bool        // enrollment at this workstation is allowed now
	Locked             bool
	LockedUntil        *time.Time
	Methods            []store.Method
	Primary            *store.Method
	SeamlessAuth       bool
	TouchPolicy        string
	Enforcement        string
	OfflineEnabled     bool
	LocalSecretAllowed bool
	AllowedTypes       []string
}

// UserStatus evaluates the policy for a Windows account.
func (a *App) UserStatus(ctx context.Context, ms *MachineSession, acc Account) (*UserStatus, error) {
	if err := acc.normalize(ms); err != nil {
		return nil, err
	}
	s := parseSettings(ms.Tenant.Settings)
	st := &UserStatus{Enforcement: s.Enforcement, OfflineEnabled: s.Offline.Enabled, TouchPolicy: TouchNever,
		AllowedTypes: s.AllowedMethods}
	if acc.passwordOnly(s) {
		return st, nil
	}
	u, err := a.findAccount(ctx, ms, acc)
	if errors.Is(err, store.ErrNotFound) {
		st.TwoFA = s.Enforcement == EnforceAllUsers
		st.RequireSetup = st.TwoFA
		st.CanEnroll = st.TwoFA && s.SelfEnrollment && s.AutoCreateUsers
		return st, nil
	}
	if err != nil {
		return nil, err
	}
	st.User = u
	now := a.now()
	if !u.Enabled {
		// Disabled accounts cannot pass the second factor.
		st.TwoFA, st.Locked = true, true
		return st, nil
	}
	st.Locked, st.LockedUntil = u.IsLocked(now), u.LockedUntil
	if !st.Locked {
		st.LockedUntil = nil
	}
	methods, err := a.Store.ListActiveMethods(ctx, ms.Tenant.ID, u.ID)
	if err != nil {
		return nil, err
	}
	for _, m := range methods {
		if s.MethodAllowed(m.Type) {
			st.Methods = append(st.Methods, m)
		}
	}
	has := len(st.Methods) > 0
	switch {
	case u.MFAExempt || s.Enforcement == EnforceDisabled:
		st.TwoFA = false
	case s.Enforcement == EnforceAllUsers:
		st.TwoFA = true
	default: // enrolled_only
		st.TwoFA = has
	}
	st.RequireSetup = st.TwoFA && !has
	st.CanEnroll = !has && s.SelfEnrollment
	if has {
		st.Primary = &st.Methods[0]
		st.SeamlessAuth = st.Primary.Type == store.MethodYubiKeyTOTP || st.Primary.Type == store.MethodYubiKeyHOTP
		st.TouchPolicy = st.Primary.TouchPolicy
	}
	st.LocalSecretAllowed = a.offlineAllowed(ctx, ms, s, u, st.Primary)
	return st, nil
}

// offlineAllowed reports whether this machine may keep (or request) an
// offline secret for the user's primary method.
func (a *App) offlineAllowed(ctx context.Context, ms *MachineSession, s Settings, u *store.User, m *store.Method) bool {
	if !s.Offline.Enabled || m == nil || !m.AllowOffline || !offlineCapable(m.Type) || !u.Enabled || u.MFAExempt {
		return false
	}
	if s.Offline.RequireTPM && !ms.Machine.TPMAvailable {
		return false
	}
	g, err := a.Store.GetOfflineGrant(ctx, ms.Tenant.ID, ms.Machine.ID, u.ID)
	if err == nil && (g.RevokedAt != nil || g.MethodID != m.ID) {
		return false // revoked, or the secret belongs to a method that is no longer primary
	}
	return true
}

// --------------------------------------------------------------- verify

// VerifyInput is a code entered (or read from a YubiKey) at the login screen.
type VerifyInput struct {
	Account
	Code, MethodID, MethodType, SessionID string
	RequestOfflineSecret, TPMAvailable    bool
}

// VerifyResult is the outcome of a login verification.
type VerifyResult struct {
	Success           bool
	Code, Message     string
	User              *store.User
	Method            *store.Method
	LockedUntil       *time.Time
	RemainingAttempts *int
	OfflineSecret     string
	OfflineMaxDays    int
}

func (r *VerifyResult) fail(code, msg string) *VerifyResult {
	r.Success, r.Code, r.Message = false, code, msg
	return r
}

// Verify checks a login code for a user at a machine.
func (a *App) Verify(ctx context.Context, ms *MachineSession, in VerifyInput, ip string) (*VerifyResult, error) {
	if err := in.normalize(ms); err != nil {
		var cf *ClientFailure
		if errors.As(err, &cf) {
			return (&VerifyResult{}).fail(cf.Code, cf.Message), nil
		}
		return nil, err
	}
	s := parseSettings(ms.Tenant.Settings)
	actor := ms.Actor(ip)
	res := &VerifyResult{}
	ev := Event{Type: "auth.verify", Outcome: OutcomeFailure, UserName: in.key(),
		Details: map[string]any{"session_id": in.SessionID}}
	record := func(r *VerifyResult) *VerifyResult {
		if r.Success {
			ev.Outcome, ev.Message = OutcomeSuccess, "Second factor accepted"
		} else {
			ev.Message = auditReasons[r.Code]
			if ev.Message == "" {
				ev.Message = r.Message
			}
			ev.Details["reason"] = r.Code
		}
		if r.Method != nil {
			ev.Details["method"] = r.Method.Type
		}
		a.audit(ctx, actor, ev)
		return r
	}

	u, err := a.findAccount(ctx, ms, in.Account)
	var cf *ClientFailure
	switch {
	case errors.Is(err, store.ErrNotFound):
		return record(res.fail("USER_NOT_FOUND", "This account has no second factor set up.")), nil
	case errors.As(err, &cf):
		return record(res.fail(cf.Code, cf.Message)), nil
	case err != nil:
		return nil, err
	}
	res.User, ev.UserID, ev.UserName = u, u.ID, u.Key()
	now := a.now()
	if !u.Enabled {
		return record(res.fail("USER_DISABLED", "This account is disabled for sign-in.")), nil
	}
	if u.IsLocked(now) {
		res.LockedUntil = u.LockedUntil
		return record(res.fail("ACCOUNT_LOCKED", "Too many wrong codes. Try again later or ask your administrator.")), nil
	}

	candidates, err := a.candidateMethods(ctx, ms.Tenant.ID, u.ID, s, in)
	if err != nil {
		return nil, err
	}
	if len(candidates) == 0 {
		return record(res.fail("METHOD_NOT_REGISTERED", "No second factor is registered for this account.")), nil
	}
	c, err := a.tenantCipher(ms.Tenant)
	if err != nil {
		return nil, err
	}
	var matched *store.Method
	for i := range candidates {
		m := &candidates[i]
		ok, err := a.checkCode(c, m, in.Code, false)
		if err != nil {
			a.Log.Error("verify code", "method", m.ID, "err", err)
			continue
		}
		if ok {
			// Persist the replay state atomically; losing the race means the
			// same code was used concurrently.
			if advanced, err := a.Store.AdvanceMethodCounters(ctx, m, now); err != nil {
				return nil, err
			} else if advanced {
				matched = m
			}
			break
		}
	}
	if matched == nil {
		n, until, err := a.Store.RecordFailedAttempt(ctx, ms.Tenant.ID, u.ID, s.LockoutThreshold,
			time.Duration(s.LockoutMinutes)*time.Minute, now)
		if err != nil {
			return nil, err
		}
		if until != nil {
			res.LockedUntil = until
			res.fail("ACCOUNT_LOCKED", "Too many wrong codes. The account is locked for a while.")
			ev.Message, ev.Details["reason"], ev.Details["locked_until"] = auditReasons["LOCKED_NOW"], "LOCKED_NOW", until
			a.audit(ctx, actor, ev)
			return res, nil
		}
		res.RemainingAttempts = ptr(s.LockoutThreshold - n)
		return record(res.fail("INVALID_CODE", "The code is not valid.")), nil
	}

	if matched.YubiKeyPublicID != nil && matched.Type == store.MethodYubiKeyOTP {
		_ = a.Store.UpdateMethod(ctx, matched) // remember the key's public ID after first use
	}
	if err := a.Store.RecordSuccessfulLogin(ctx, ms.Tenant.ID, u.ID, now); err != nil {
		return nil, err
	}
	res.Success, res.Method = true, matched
	record(res)

	if in.RequestOfflineSecret {
		a.provisionOffline(ctx, ms, s, u, matched, in.TPMAvailable || ms.Machine.TPMAvailable, res, ip)
	}
	return res, nil
}

// auditReasons describe rejected sign-ins for administrators (the client
// shows its own text to the user).
var auditReasons = map[string]string{
	"USER_NOT_FOUND":        "Rejected: account not known to DoubleCheck",
	"USER_DISABLED":         "Rejected: account disabled",
	"ACCOUNT_LOCKED":        "Rejected: account locked",
	"METHOD_NOT_REGISTERED": "Rejected: no second factor enrolled",
	"INVALID_CODE":          "Wrong code",
	"LOCKED_NOW":            "Wrong code; account locked",
}

// candidateMethods returns the methods a code may belong to, best guess first.
func (a *App) candidateMethods(ctx context.Context, tenantID, userID string, s Settings, in VerifyInput) ([]store.Method, error) {
	all, err := a.Store.ListActiveMethods(ctx, tenantID, userID)
	if err != nil {
		return nil, err
	}
	yubico := looksLikeYubicoOTP(in.Code)
	var first, rest []store.Method
	for _, m := range all {
		if !s.MethodAllowed(m.Type) || (m.Type == store.MethodYubiKeyOTP) != yubico {
			continue
		}
		switch {
		case in.MethodID != "" && m.ID == in.MethodID, in.MethodID == "" && in.MethodType != "" && m.Type == in.MethodType:
			first = append(first, m)
		case in.MethodID == "":
			rest = append(rest, m)
		}
	}
	return append(first, rest...), nil
}

// provisionOffline hands the method secret to the machine when policy allows.
func (a *App) provisionOffline(ctx context.Context, ms *MachineSession, s Settings, u *store.User, m *store.Method, tpm bool, res *VerifyResult, ip string) {
	if !s.Offline.Enabled || !m.AllowOffline || !offlineCapable(m.Type) || u.MFAExempt {
		return
	}
	if s.Offline.RequireTPM && !tpm {
		return
	}
	if g, err := a.Store.GetOfflineGrant(ctx, ms.Tenant.ID, ms.Machine.ID, u.ID); err == nil && g.RevokedAt != nil && g.MethodID == m.ID {
		// An admin revoked this machine's grant for this method. A fresh
		// grant needs the revocation to be cleared by re-registration or a
		// new method, so a stolen machine cannot re-arm itself.
		return
	}
	c, err := a.tenantCipher(ms.Tenant)
	if err != nil {
		return
	}
	secret, err := c.DecryptString("method.secret", m.ID, m.Secret)
	if err != nil {
		a.Log.Error("decrypt secret for offline grant", "err", err)
		return
	}
	g := &store.OfflineGrant{ID: newID(), TenantID: ms.Tenant.ID, UserID: u.ID, MachineID: ms.Machine.ID,
		MethodID: m.ID, TPMProtected: tpm, GrantedAt: a.now()}
	if err := a.Store.UpsertOfflineGrant(ctx, g); err != nil {
		a.Log.Error("store offline grant", "err", err)
		return
	}
	res.OfflineSecret, res.OfflineMaxDays = secret, s.Offline.MaxDays
	a.audit(ctx, ms.Actor(ip), Event{Type: "offline.granted", Outcome: OutcomeInfo,
		Message: "Offline sign-in enabled on " + ms.Machine.Hostname, UserID: u.ID, UserName: u.Key(),
		Details: map[string]any{"method_id": m.ID, "tpm": tpm}})
}

func userKey(username, domain string) string {
	if domain = strings.TrimSpace(domain); domain == "" {
		return strings.TrimSpace(username)
	}
	return domain + `\` + strings.TrimSpace(username)
}

// ------------------------------------------------------------ enrollment

// EnrollInput starts an enrollment at the workstation.
type EnrollInput struct {
	Account
	DeviceName, MethodType, TouchPolicy, EnrollmentCode string
	Slot                                                int
}

// enrollUser finds (or creates) the user and checks that enrolling a new
// method from a workstation is allowed right now.
func (a *App) enrollUser(ctx context.Context, ms *MachineSession, s Settings, in EnrollInput, methodType, ip string) (*store.User, error) {
	if err := in.normalize(ms); err != nil {
		return nil, err
	}
	if in.passwordOnly(s) {
		return nil, clientFail("METHOD_NOT_ALLOWED", "Local accounts sign in with the password only in your organization.")
	}
	if !s.MethodAllowed(methodType) {
		return nil, clientFail("METHOD_NOT_ALLOWED", "This kind of second factor is not allowed by your organization.")
	}
	u, err := a.findAccount(ctx, ms, in.Account)
	if errors.Is(err, store.ErrNotFound) {
		if !s.AutoCreateUsers || !s.SelfEnrollment {
			return nil, clientFail("USER_NOT_FOUND", "This account is not known to DoubleCheck. Ask your administrator.")
		}
		u = a.newAccountUser(ms, in.Account)
		if err := a.Store.CreateUser(ctx, u); err != nil {
			if errors.Is(err, store.ErrConflict) {
				return a.findAccount(ctx, ms, in.Account)
			}
			return nil, err
		}
		a.audit(ctx, ms.Actor(ip), Event{Type: "user.created", Outcome: OutcomeInfo,
			Message: "Created " + u.Key() + " at first sign-in", UserID: u.ID, UserName: u.Key()})
		return u, nil
	}
	if err != nil {
		return nil, err
	}
	if !u.Enabled {
		return nil, clientFail("USER_DISABLED", "This account is disabled for sign-in.")
	}
	if u.IsLocked(a.now()) {
		return nil, clientFail("ACCOUNT_LOCKED", "This account is locked.")
	}
	active, err := a.Store.ListActiveMethods(ctx, ms.Tenant.ID, u.ID)
	if err != nil {
		return nil, err
	}
	if len(active) > 0 || !s.SelfEnrollment {
		// Adding a factor next to an existing one (or when self-service is
		// off) needs a one-time code from an administrator; otherwise anyone
		// who knows the password could add their own second factor.
		if !a.consumeEnrollmentCode(ctx, u, in.EnrollmentCode) {
			code := "ENROLLMENT_CODE_REQUIRED"
			if in.EnrollmentCode != "" {
				code = "INVALID_ENROLLMENT_CODE"
			}
			a.audit(ctx, ms.Actor(ip), Event{Type: "method.enroll_started", Outcome: OutcomeFailure,
				Message: "Enrollment refused: enrollment code missing or invalid", UserID: u.ID, UserName: u.Key()})
			return nil, clientFail(code, "Ask your administrator for an enrollment code to add another second factor.")
		}
	}
	return u, nil
}

// EnrollOTP starts enrolling an authenticator app or YubiKey OATH credential.
func (a *App) EnrollOTP(ctx context.Context, ms *MachineSession, in EnrollInput, ip string) (*PendingOTP, error) {
	s := parseSettings(ms.Tenant.Settings)
	typ := in.MethodType
	switch typ {
	case "", "app":
		typ = store.MethodTOTP
	case "yubikey_oath", "yubikey":
		typ = store.MethodYubiKeyTOTP
	}
	if !isOTPType(typ) {
		return nil, clientFail("INVALID_REQUEST", "unsupported method type "+in.MethodType)
	}
	u, err := a.enrollUser(ctx, ms, s, in, typ, ip)
	if err != nil {
		return nil, err
	}
	p, err := a.startOTPMethod(ctx, ms.Tenant, u, typ, in.DeviceName, in.TouchPolicy, "machine:"+ms.Machine.ID)
	if err != nil {
		var ae *Error
		if errors.As(err, &ae) {
			return nil, clientFail("INVALID_REQUEST", ae.Message)
		}
		return nil, err
	}
	a.audit(ctx, ms.Actor(ip), Event{Type: "method.enroll_started", Outcome: OutcomeInfo,
		Message: "Started enrolling " + p.Method.Name, UserID: u.ID, UserName: u.Key(),
		Details: map[string]any{"method_id": p.Method.ID, "type": typ}})
	return p, nil
}

// EnrollYubico starts enrolling a YubiKey in Yubico OTP mode.
func (a *App) EnrollYubico(ctx context.Context, ms *MachineSession, in EnrollInput, ip string) (*PendingYubico, error) {
	s := parseSettings(ms.Tenant.Settings)
	u, err := a.enrollUser(ctx, ms, s, in, store.MethodYubiKeyOTP, ip)
	if err != nil {
		return nil, err
	}
	p, err := a.startYubicoMethod(ctx, ms.Tenant, u, in.DeviceName, in.Slot, "machine:"+ms.Machine.ID)
	if err != nil {
		var ae *Error
		if errors.As(err, &ae) {
			return nil, clientFail("INVALID_REQUEST", ae.Message)
		}
		return nil, err
	}
	a.audit(ctx, ms.Actor(ip), Event{Type: "method.enroll_started", Outcome: OutcomeInfo,
		Message: "Started enrolling " + p.Method.Name, UserID: u.ID, UserName: u.Key(),
		Details: map[string]any{"method_id": p.Method.ID, "type": store.MethodYubiKeyOTP}})
	return p, nil
}

// EnrollVerify activates a pending method with its first code.
func (a *App) EnrollVerify(ctx context.Context, ms *MachineSession, acc Account, methodID, code, ip string) error {
	if err := acc.normalize(ms); err != nil {
		return err
	}
	u, err := a.findAccount(ctx, ms, acc)
	if err != nil {
		return clientFail("METHOD_NOT_FOUND", "Start the enrollment again.")
	}
	m, err := a.Store.GetMethod(ctx, ms.Tenant.ID, u.ID, methodID)
	if err != nil || m.Status != store.MethodPending {
		return clientFail("METHOD_NOT_FOUND", "Start the enrollment again.")
	}
	if m.CreatedAt.Add(pendingTTL).Before(a.now()) {
		return clientFail("ENROLLMENT_EXPIRED", "The enrollment took too long. Start again.")
	}
	c, err := a.tenantCipher(ms.Tenant)
	if err != nil {
		return err
	}
	ok, err := a.checkCode(c, m, code, true)
	if err != nil {
		return err
	}
	if !ok {
		a.audit(ctx, ms.Actor(ip), Event{Type: "method.enrolled", Outcome: OutcomeFailure, Message: "Wrong verification code",
			UserID: u.ID, UserName: u.Key(), Details: map[string]any{"method_id": m.ID}})
		return clientFail("INVALID_VERIFICATION_CODE", "The code is not valid. Check the time on your device and try again.")
	}
	if err := a.activate(ctx, m); err != nil {
		return err
	}
	a.audit(ctx, ms.Actor(ip), Event{Type: "method.enrolled", Outcome: OutcomeSuccess, Message: "Enrolled " + m.Name,
		UserID: u.ID, UserName: u.Key(), Details: map[string]any{"method_id": m.ID, "type": m.Type}})
	return nil
}
