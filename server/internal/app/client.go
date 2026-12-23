package app

import (
	"context"
	"errors"
	"regexp"
	"slices"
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
	// Whether any account is asked on this machine, at its own screen and over
	// Remote Desktop.
	ComputerSignIn, RDPSignIn bool
}

func clientConfig(s Settings, machineID string) ClientConfig {
	return ClientConfig{Enforcement: s.Enforcement, OfflineEnabled: s.Offline.Enabled, OfflineRequireTPM: s.Offline.RequireTPM,
		OfflineMaxDays: s.Offline.MaxDays, LockoutThreshold: s.LockoutThreshold, LockoutMinutes: s.LockoutMinutes,
		ClientHeartbeatMinutes: s.ClientHeartbeatMinutes,
		ComputerSignIn:         s.anyoneAsked(machineID, PlaceComputer), RDPSignIn: s.anyoneAsked(machineID, PlaceRDP)}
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
		a.auditClientVersion(ctx, ms, in.ClientVersion, in.IP)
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
	if err := a.Store.ReportMachine(ctx, m); err != nil {
		return ClientConfig{}, err
	}
	return clientConfig(parseSettings(ms.Tenant.Settings), m.ID), nil
}

// Config returns the policy for a machine.
func (a *App) Config(ms *MachineSession) ClientConfig {
	return clientConfig(parseSettings(ms.Tenant.Settings), ms.Machine.ID)
}

// ---------------------------------------------------------------- accounts

// Account is a Windows account as the client reports it.
type Account struct {
	Type     string // store.AccountDomain (default), store.AccountEntra or store.AccountLocal
	Username string
	Domain   string // NetBIOS domain; UPN suffix for Entra ID; set to the machine's name for local accounts
	SID      string // required for local accounts; recognizes domain and Entra ID accounts when sent
	// LAPSManaged marks the local account whose password Windows LAPS manages
	// on the machine, as the client reads it from the LAPS policy.
	LAPSManaged bool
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
	acc.LAPSManaged = acc.LAPSManaged && acc.Type == store.AccountLocal
	if acc.Username == "" {
		return clientFail("INVALID_REQUEST", "username is required")
	}
	return nil
}

func (acc *Account) key() string { return userKey(acc.Username, acc.Domain) }

// passwordOnly reports whether the tenant never asks this account for a
// second factor.
func (acc *Account) passwordOnly(s Settings) bool {
	if acc.LAPSManaged {
		return s.LAPSAccounts == LAPSPasswordOnly
	}
	return acc.Type == store.AccountLocal && s.LocalAccounts == LocalPasswordOnly
}

// mayEnrollUnknown reports whether this account may enroll although it is not
// a user yet. AutoCreateUsers is about domain and Entra ID accounts only:
// nobody can add a local account by hand or by directory sync, so refusing an
// unknown one would keep it out for good. LocalAccounts decides about those.
func (acc *Account) mayEnrollUnknown(s Settings) bool {
	return s.SelfEnrollment && (s.AutoCreateUsers || acc.Type == store.AccountLocal)
}

// technicianCode reports whether signing in with this account needs the
// second factor of the person using it: the LAPS-managed account is shared,
// so it has no second factor of its own.
func (acc *Account) technicianCode(s Settings) bool {
	return acc.LAPSManaged && s.LAPSAccounts == LAPSTechnicianCode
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
		if err := a.Store.RenameUser(ctx, u.TenantID, u.ID, u.Username, u.Domain, u.UpdatedAt); err != nil {
			return nil, err
		}
	}
	return u, nil
}

// findDirectoryAccount finds a domain or Entra ID account. When the client
// sends the account's SID, the SID decides:
//
//  1. the user with that SID;
//  2. else a user with that name and no SID of that kind yet (users added by
//     hand or before SIDs were known). The SID is not stored here: linkSID
//     does that once the account proved itself with a code;
//  3. a user with that name but another SID is a different account (deleted,
//     renamed or recreated) and never matches.
//
// Without a SID (older clients) the name must be unambiguous.
//
// Looking an account up never changes which SID a user has: the status check
// needs no code, and whoever holds a machine credential could otherwise tie
// an invented SID to an enrolled user, after which the real account no
// longer finds its user and, with "enrolled users only", needs no code.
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
		return u, nil // linked by linkSID after a code
	}
	return nil, store.ErrNotFound
}

// linkSID records the account's SID on a user found by name (rule 2 of
// findDirectoryAccount). Call it only after the account proved itself with a
// code of that user's second factor: a correct code at sign-in, or the first
// code of a factor being enrolled.
func (a *App) linkSID(ctx context.Context, ms *MachineSession, u *store.User, acc Account, ip string) {
	if acc.Type == store.AccountLocal || acc.SID == "" || u.SIDLike(acc.SID) != "" {
		return
	}
	bound, err := a.Store.BindSID(ctx, ms.Tenant.ID, u.ID, acc.SID, a.now())
	if err != nil || !bound {
		// Another user has the SID, or a concurrent sign-in linked this one first.
		if err != nil && !errors.Is(err, store.ErrConflict) {
			a.Log.Error("link SID", "user", u.ID, "err", err)
		}
		return
	}
	if store.IsEntraSID(acc.SID) {
		u.EntraSID = acc.SID
	} else {
		u.SID = acc.SID
	}
	a.audit(ctx, ms.Actor(ip), Event{Type: "user.sid_linked", Outcome: OutcomeInfo,
		Message: "Linked " + u.Key() + " to its Windows account", UserID: u.ID, UserName: u.Key(),
		Details: map[string]any{"sid": acc.SID}})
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
	if err := a.Store.RenameUser(ctx, u.TenantID, u.ID, u.Username, u.Domain, u.UpdatedAt); err != nil {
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
	CanSkipSetup       bool        // with RequireSetup: the user may put the enrollment off
	SetupDaysLeft      *int        // with CanSkipSetup: for how many more days; nil without a limit
	CanAddMethods      bool        // may add another second factor after a code of one it has (ConfirmForEnrollment)
	Locked             bool
	LockedUntil        *time.Time
	Methods            []store.Method
	Primary            *store.Method
	SeamlessAuth       bool
	TouchPolicy        string
	LocalSecretAllowed bool
	Policy             Policy // the policy that applies to the account
	// MicrosoftMFA: Microsoft can ask the account for its second factor
	// (StartMicrosoftMFA). An account without a factor of its own has
	// RequireSetup and no CanEnroll then, which a client that does not know
	// Microsoft MFA refuses.
	MicrosoftMFA bool
	Technician   bool // LAPS-managed account: ask who is signing in, and for their code
}

// UserStatus evaluates the policy for a Windows account that signs in at a
// place (PlaceComputer, PlaceRDP, or "" when the client does not say).
func (a *App) UserStatus(ctx context.Context, ms *MachineSession, acc Account, place string) (*UserStatus, error) {
	if err := acc.normalize(ms); err != nil {
		return nil, err
	}
	s := parseSettings(ms.Tenant.Settings)
	st := &UserStatus{TouchPolicy: TouchNever, Policy: s.PolicyFor(nil, ms.Machine.ID)}
	if acc.passwordOnly(s) {
		return st, nil
	}
	if acc.technicianCode(s) {
		st.TwoFA = st.Policy.asks(place)
		st.Technician = st.TwoFA
		return st, nil
	}
	u, err := a.findAccount(ctx, ms, acc)
	if errors.Is(err, store.ErrNotFound) {
		st.TwoFA = st.Policy.Enforcement == EnforceAllUsers && st.Policy.asks(place)
		st.RequireSetup = st.TwoFA
		if acc.mayEnrollUnknown(s) {
			if st.MicrosoftMFA, err = a.microsoftAvailable(ctx, ms.Tenant.ID, st.Policy, acc, nil); err != nil {
				return nil, err
			}
		}
		st.CanEnroll = st.TwoFA && acc.mayEnrollUnknown(s) && !st.MicrosoftMFA && st.Policy.enrollable()
		return st, a.applyEnrollmentLimit(ctx, ms, s, acc, st)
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
	p, err := a.userPolicy(ctx, s, u, ms.Machine.ID)
	if err != nil {
		return nil, err
	}
	st.Policy = p
	methods, err := a.Store.ListActiveMethods(ctx, ms.Tenant.ID, u.ID)
	if err != nil {
		return nil, err
	}
	for _, m := range methods {
		if p.MethodAllowed(m.Type) {
			st.Methods = append(st.Methods, m)
		}
	}
	has := len(st.Methods) > 0
	switch {
	case u.MFAExempt || p.Enforcement == EnforceDisabled:
		st.TwoFA = false
	case p.Enforcement == EnforceAllUsers:
		st.TwoFA = true
	default: // enrolled_only
		st.TwoFA = has
	}
	if !p.asks(place) {
		// Wrong codes lock the second factor, which is not needed here.
		st.TwoFA, st.Locked, st.LockedUntil = false, false, nil
	}
	st.RequireSetup = st.TwoFA && !has
	if st.MicrosoftMFA, err = a.microsoftAvailable(ctx, ms.Tenant.ID, p, acc, u); err != nil {
		return nil, err
	}
	st.CanEnroll = !has && s.SelfEnrollment && !st.MicrosoftMFA && p.enrollable()
	st.CanAddMethods = has && s.SelfServiceMethods && !st.Locked
	if has {
		st.Primary = &st.Methods[0]
		st.SeamlessAuth = st.Primary.Type == store.MethodYubiKeyTOTP || st.Primary.Type == store.MethodYubiKeyHOTP
		st.TouchPolicy = st.Primary.TouchPolicy
	}
	st.LocalSecretAllowed = a.offlineAllowed(ctx, ms, p, u, st.Primary)
	return st, a.applyEnrollmentLimit(ctx, ms, s, acc, st)
}

// applyEnrollmentLimit decides whether a user who has to enroll may put it
// off. The time runs from the first time the user is asked while a limit is
// set, and is kept here, where nobody at the machine can reset it.
func (a *App) applyEnrollmentLimit(ctx context.Context, ms *MachineSession, s Settings, acc Account, st *UserStatus) error {
	if !st.RequireSetup || !st.CanEnroll {
		return nil
	}
	if !s.EnrollmentLimit.Enabled {
		st.CanSkipSetup = true
		return nil
	}
	now := a.now()
	first, err := a.Store.FirstEnrollmentPrompt(ctx, ms.Tenant.ID, enrollmentPromptKeys(ms, acc, st.User), now)
	if err != nil {
		return err
	}
	const day = 24 * time.Hour
	left := first.Add(time.Duration(s.EnrollmentLimit.Days) * day).Sub(now)
	if left <= 0 {
		return nil
	}
	days := int((left + day - 1) / day)
	st.CanSkipSetup, st.SetupDaysLeft = true, &days
	return nil
}

// enrollmentPromptKeys names an account in enrollment_prompts. Accounts are
// asked before DoubleCheck knows them as users, so one account can have
// several names there: its time must not start again when the user is created,
// synced or deleted.
func enrollmentPromptKeys(ms *MachineSession, acc Account, u *store.User) []string {
	if acc.Type == store.AccountLocal {
		return []string{"local:" + ms.Machine.ID + ":" + acc.SID}
	}
	var keys []string
	sids := []string{acc.SID}
	if u != nil {
		keys = append(keys, "user:"+u.ID)
		sids = append(sids, u.SID, u.EntraSID)
	}
	for _, sid := range sids {
		if k := "sid:" + sid; sid != "" && !slices.Contains(keys, k) {
			keys = append(keys, k)
		}
	}
	if len(keys) == 0 { // unknown account, and the client sent no SID
		keys = append(keys, "name:"+store.NormalizeName(acc.key()))
	}
	return keys
}

// offlineAllowed reports whether this machine may keep (or request) an
// offline secret for the user's primary method.
func (a *App) offlineAllowed(ctx context.Context, ms *MachineSession, p Policy, u *store.User, m *store.Method) bool {
	if !p.Offline.Enabled || m == nil || !m.AllowOffline || !offlineCapable(m.Type) || !u.Enabled || u.MFAExempt {
		return false
	}
	if p.Offline.RequireTPM && !ms.Machine.TPMAvailable {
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
	// Technician is the user name of the person signing in with a LAPS-managed
	// account; Code is then a code of their second factor.
	Technician string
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
	technician := in.technicianCode(s)
	record := func(r *VerifyResult) *VerifyResult {
		if r.Success {
			ev.Outcome, ev.Message = OutcomeSuccess, "Second factor accepted"
			if technician {
				ev.Message = in.key() + " used by " + r.User.Key()
			}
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

	var u *store.User
	var err error
	if technician {
		// The account is shared; the second factor is the technician's own.
		ev.UserName, ev.Details["laps_account"] = strings.TrimSpace(in.Technician), in.key()
		u, err = a.findTechnician(ctx, ms.Tenant.ID, in.Technician)
	} else {
		u, err = a.findAccount(ctx, ms, in.Account)
	}
	var cf *ClientFailure
	switch {
	case errors.Is(err, store.ErrNotFound) && technician:
		return record(res.fail("TECHNICIAN_NOT_FOUND", `DoubleCheck does not know this user name. Enter your own, for example CORP\jsmith.`)), nil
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

	p, err := a.userPolicy(ctx, s, u, ms.Machine.ID)
	if err != nil {
		return nil, err
	}
	candidates, err := a.candidateMethods(ctx, ms.Tenant.ID, u.ID, p, in)
	if err != nil {
		return nil, err
	}
	if len(candidates) == 0 {
		if technician {
			return record(res.fail("METHOD_NOT_REGISTERED", "You need a second factor of your own to use this account.")), nil
		}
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
		// Remember the key's public ID after first use
		if err := a.Store.SetYubiKeyPublicID(ctx, ms.Tenant.ID, matched.ID, *matched.YubiKeyPublicID); err != nil {
			a.Log.Error("store YubiKey public ID", "method", matched.ID, "err", err)
		}
	}
	if notLocked, err := a.Store.RecordSuccessfulLogin(ctx, ms.Tenant.ID, u.ID, now); err != nil {
		return nil, err
	} else if !notLocked {
		// Wrong codes in parallel requests locked the account while this one was checked.
		return record(res.fail("ACCOUNT_LOCKED", "Too many wrong codes. Try again later or ask your administrator.")), nil
	}
	if !technician {
		a.linkSID(ctx, ms, u, in.Account, ip)
	}
	res.Success, res.Method = true, matched
	record(res)

	if in.RequestOfflineSecret && !technician {
		a.provisionOffline(ctx, ms, p, u, matched, in.TPMAvailable || ms.Machine.TPMAvailable, res, ip)
	}
	return res, nil
}

// findTechnician finds the user a technician names at a LAPS sign-in:
// DOMAIN\name, name@domain or a bare name that only one user has. Local
// accounts cannot vouch for a LAPS-managed account.
func (a *App) findTechnician(ctx context.Context, tenantID, name string) (*store.User, error) {
	name = strings.TrimSpace(name)
	if name == "" {
		return nil, clientFail("TECHNICIAN_REQUIRED", "Enter your own user name and a code of your second factor to use this account.")
	}
	var users []store.User
	var err error
	if domain, username, ok := strings.Cut(name, `\`); ok {
		users, err = a.Store.FindUsersByName(ctx, tenantID, username, domain)
	} else {
		if username, domain, ok := strings.Cut(name, "@"); ok {
			if users, err = a.Store.FindUsersByName(ctx, tenantID, username, domain); err != nil {
				return nil, err
			}
			name = username // an Active Directory user's UPN: look for the name before the @
		}
		if len(users) == 0 {
			users, err = a.Store.FindUsersByUsername(ctx, tenantID, name)
		}
	}
	if err != nil {
		return nil, err
	}
	switch len(users) {
	case 0:
		return nil, store.ErrNotFound
	case 1:
		return &users[0], nil
	}
	return nil, clientFail("ACCOUNT_AMBIGUOUS", `Several users have this name. Enter yours with its domain, for example CORP\jsmith.`)
}

// auditReasons describe rejected sign-ins for administrators (the client
// shows its own text to the user).
var auditReasons = map[string]string{
	"USER_NOT_FOUND":        "Rejected: account not known to DoubleCheck",
	"TECHNICIAN_REQUIRED":   "Rejected: nobody named as the user of the LAPS-managed account",
	"TECHNICIAN_NOT_FOUND":  "Rejected: the named user of the LAPS-managed account is not known to DoubleCheck",
	"USER_DISABLED":         "Rejected: account disabled",
	"ACCOUNT_LOCKED":        "Rejected: account locked",
	"METHOD_NOT_REGISTERED": "Rejected: no second factor enrolled",
	"INVALID_CODE":          "Wrong code",
	"LOCKED_NOW":            "Wrong code; account locked",

	"MICROSOFT_REJECTED":      "Microsoft MFA refused: declined, not answered, or not set up for this account",
	"MICROSOFT_TIMEOUT":       "Microsoft MFA: the Network Policy Server did not answer in time",
	"MICROSOFT_UNAVAILABLE":   "Microsoft MFA: the Network Policy Server could not be asked",
	"MICROSOFT_WRONG_ACCOUNT": "Microsoft MFA: signed in on the phone with another account",
	"MICROSOFT_NO_MFA":        "Microsoft MFA: Microsoft did not ask for a second factor, or did not say so",
	"MICROSOFT_UNPROTECTED":   "Microsoft MFA: the Network Policy Server accepts sign-ins without asking for a second factor",
}

// candidateMethods returns the methods a code may belong to, best guess first.
func (a *App) candidateMethods(ctx context.Context, tenantID, userID string, p Policy, in VerifyInput) ([]store.Method, error) {
	all, err := a.Store.ListActiveMethods(ctx, tenantID, userID)
	if err != nil {
		return nil, err
	}
	yubico := looksLikeYubicoOTP(in.Code)
	var first, rest []store.Method
	for _, m := range all {
		if !p.MethodAllowed(m.Type) || (m.Type == store.MethodYubiKeyOTP) != yubico {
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
func (a *App) provisionOffline(ctx context.Context, ms *MachineSession, p Policy, u *store.User, m *store.Method, tpm bool, res *VerifyResult, ip string) {
	if !p.Offline.Enabled || !m.AllowOffline || !offlineCapable(m.Type) || u.MFAExempt {
		return
	}
	if p.Offline.RequireTPM && !tpm {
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
	res.OfflineSecret, res.OfflineMaxDays = secret, p.Offline.MaxDays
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
	if in.LAPSManaged {
		return nil, clientFail("METHOD_NOT_ALLOWED", "The LAPS-managed account is shared and has no second factor of its own.")
	}
	if in.passwordOnly(s) {
		return nil, clientFail("METHOD_NOT_ALLOWED", "Local accounts sign in with the password only in your organization.")
	}
	u, err := a.findAccount(ctx, ms, in.Account)
	unknown := errors.Is(err, store.ErrNotFound)
	if unknown {
		u = nil
	} else if err != nil {
		return nil, err
	}
	p, err := a.userPolicy(ctx, s, u, ms.Machine.ID)
	if err != nil {
		return nil, err
	}
	if !p.MethodAllowed(methodType) {
		return nil, clientFail("METHOD_NOT_ALLOWED", "This kind of second factor is not allowed by your organization.")
	}
	// Microsoft's MFA is a second factor the account has already, also when
	// this machine's policy does not use it.
	microsoft, err := a.microsoftAnywhere(ctx, s, ms.Tenant.ID, in.Account, u)
	if err != nil {
		return nil, err
	}
	if unknown {
		if !in.mayEnrollUnknown(s) {
			return nil, clientFail("USER_NOT_FOUND", "This account is not known to DoubleCheck. Ask your administrator.")
		}
		if microsoft {
			return nil, clientFail("ENROLLMENT_CODE_REQUIRED", "Ask your administrator for an enrollment code to add another second factor.")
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
	if len(active) > 0 || microsoft || !s.SelfEnrollment {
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

// selfServiceCodeTTL is how long the enrollment code that ConfirmForEnrollment
// hands out stays valid: long enough to choose and set up the new factor.
const selfServiceCodeTTL = 10 * time.Minute

// ConfirmForEnrollment lets a user add another second factor at a workstation
// when the organization allows it (Settings.SelfServiceMethods). A code of
// one of the user's active second factors stands in for the administrator's
// enrollment code: it is checked like a sign-in (wrong codes count towards the
// lockout, a code is never accepted twice), and a correct one returns a
// one-time enrollment code for EnrollOTP or EnrollYubico.
//
// Knowing the password, or holding the machine's credential, is not enough:
// whoever adds a factor has to have one of the account's factors already.
func (a *App) ConfirmForEnrollment(ctx context.Context, ms *MachineSession, acc Account, code, ip string) (*VerifyResult, string, time.Time, error) {
	if err := acc.normalize(ms); err != nil {
		return nil, "", time.Time{}, err
	}
	s := parseSettings(ms.Tenant.Settings)
	if acc.LAPSManaged {
		return nil, "", time.Time{}, clientFail("METHOD_NOT_ALLOWED", "The LAPS-managed account is shared and has no second factor of its own.")
	}
	if acc.passwordOnly(s) {
		return nil, "", time.Time{}, clientFail("METHOD_NOT_ALLOWED", "Local accounts sign in with the password only in your organization.")
	}
	if !s.SelfServiceMethods {
		return nil, "", time.Time{}, clientFail("SELF_SERVICE_DISABLED",
			"Your organization doesn’t let you add second factors yourself. Ask your administrator.")
	}
	res, err := a.Verify(ctx, ms, VerifyInput{Account: acc, Code: code}, ip)
	if err != nil || !res.Success {
		return res, "", time.Time{}, err
	}
	enrollCode, expires, err := a.issueEnrollmentCode(ctx, res.User, selfServiceCodeTTL)
	if err != nil {
		return nil, "", time.Time{}, err
	}
	a.audit(ctx, ms.Actor(ip), Event{Type: "user.enrollment_code", Outcome: OutcomeInfo,
		Message: "Issued an enrollment code to " + res.User.Key() + " after a code of their own second factor",
		UserID:  res.User.ID, UserName: res.User.Key(), Details: map[string]any{"method": res.Method.Type, "self_service": true}})
	return res, enrollCode, expires, nil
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
	a.linkSID(ctx, ms, u, acc, ip)
	a.audit(ctx, ms.Actor(ip), Event{Type: "method.enrolled", Outcome: OutcomeSuccess, Message: "Enrolled " + m.Name,
		UserID: u.ID, UserName: u.Key(), Details: map[string]any{"method_id": m.ID, "type": m.Type}})
	return nil
}
