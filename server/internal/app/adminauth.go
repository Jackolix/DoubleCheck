package app

import (
	"context"
	"crypto/subtle"
	"errors"
	"os"
	"strings"
	"time"
	"unicode/utf8"

	"golang.org/x/crypto/bcrypt"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/otp"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

const (
	sessionIdle     = 12 * time.Hour
	sessionAbsolute = 7 * 24 * time.Hour
	sessionMFA      = 10 * time.Minute
	bcryptCost      = 12
)

// dummyHash is compared against when an account does not exist, so a failed
// login takes the same time either way.
var dummyHash, _ = bcrypt.GenerateFromPassword([]byte("doublecheck-timing-equaliser"), bcryptCost)

func checkPassword(pw string) error {
	if utf8.RuneCountInString(pw) < 12 {
		return Invalid("passwords must be at least 12 characters")
	}
	if len(pw) > 72 {
		return Invalid("passwords must be at most 72 bytes")
	}
	return nil
}

func (a *App) hashPassword(pw string) (string, error) {
	h, err := bcrypt.GenerateFromPassword([]byte(pw), a.PasswordCost)
	return string(h), err
}

func validEmail(email string) bool {
	at := strings.IndexByte(email, '@')
	return at > 0 && at < len(email)-1 && !strings.ContainsAny(email, " \t\r\n") && len(email) <= 320
}

// AdminSession is an authenticated console session.
type AdminSession struct {
	Session *store.Session
	Admin   *store.Admin
	// Tenant is the tenant the console shows: the default tenant in single
	// mode; in multi mode the active customer tenant, or the platform tenant
	// while none is open.
	Tenant *store.Tenant
	// Role is the administrator's role in Tenant: their tenant role, owner
	// for a platform administrator in a customer tenant, else Admin.Role.
	Role string
}

// InTenant reports whether the session shows a tenant's users and machines
// (always in single mode), rather than the platform pages or none.
func (s *AdminSession) InTenant() bool { return s.Tenant.Kind != store.TenantPlatform }

// Actor returns the audit actor of the session.
func (s *AdminSession) Actor(ip string) Actor {
	return Actor{TenantID: s.Tenant.ID, Type: ActorAdmin, ID: s.Admin.ID, Name: s.Admin.Email, Role: s.Role,
		Platform: s.IsPlatform(), IP: ip}
}

// PlatformActor is the session's actor for platform operations, which are
// recorded in the platform tenant's log whichever tenant is open.
func (s *AdminSession) PlatformActor(ip string) Actor {
	a := s.Actor(ip)
	a.TenantID, a.Role = s.Admin.TenantID, s.Admin.Role
	return a
}

// IsPlatform reports whether this is a platform admin session.
func (s *AdminSession) IsPlatform() bool { return s.Admin.Role == store.RolePlatformAdmin }

// ----------------------------------------------------------------- setup

// SetupInput creates the first administrator.
type SetupInput struct {
	SetupToken, Email, Name, Password, OrganizationName string
}

// RunSetup creates the first administrator and signs them in.
func (a *App) RunSetup(ctx context.Context, in SetupInput, ip, userAgent string) (token string, s *AdminSession, err error) {
	required, err := a.SetupRequired(ctx)
	if err != nil {
		return "", nil, err
	}
	if !required {
		return "", nil, Conflict("setup has already been completed")
	}
	want, err := a.Store.GetState(ctx, setupTokenKey)
	if err != nil || subtle.ConstantTimeCompare([]byte(strings.ToUpper(strings.TrimSpace(in.SetupToken))), []byte(want)) != 1 {
		return "", nil, Forbidden("the setup token is not valid; it is printed in the server log and stored in %s", a.Cfg.SetupTokenFile())
	}
	admin, err := a.createFirstAdmin(ctx, in.Email, in.Name, in.Password, in.OrganizationName)
	if err != nil {
		return "", nil, err
	}
	_ = a.Store.DeleteState(ctx, setupTokenKey)
	_ = os.Remove(a.Cfg.SetupTokenFile())
	tenant, err := a.Store.GetTenant(ctx, admin.TenantID)
	if err != nil {
		return "", nil, err
	}
	token, sess, err := a.newSession(ctx, admin, nil, false, ip, userAgent)
	if err != nil {
		return "", nil, err
	}
	s = &AdminSession{Session: sess, Admin: admin, Tenant: tenant, Role: admin.Role}
	a.audit(ctx, s.Actor(ip), Event{Type: "setup.completed", Outcome: OutcomeInfo, Message: "Initial setup completed"})
	return token, s, nil
}

// createFirstAdmin creates the owner (single mode) or the first platform
// admin (multi mode).
func (a *App) createFirstAdmin(ctx context.Context, email, name, password, orgName string) (*store.Admin, error) {
	var tenant *store.Tenant
	var err error
	role := store.RoleOwner
	if a.Mode() == config.ModeMulti {
		tenant, err = a.PlatformTenant(ctx)
		role = store.RolePlatformAdmin
	} else {
		tenant, err = a.DefaultTenant(ctx)
	}
	if err != nil {
		return nil, err
	}
	if orgName = strings.TrimSpace(orgName); orgName != "" && a.Mode() == config.ModeSingle {
		tenant.Name, tenant.UpdatedAt = orgName, a.now()
		if err := a.Store.UpdateTenant(ctx, tenant); err != nil {
			return nil, err
		}
	}
	return a.insertAdmin(ctx, a.Store.Q, tenant.ID, email, name, role, password)
}

func (a *App) insertAdmin(ctx context.Context, q *store.Q, tenantID, email, name, role, password string) (*store.Admin, error) {
	email = strings.TrimSpace(email)
	if !validEmail(email) {
		return nil, Invalid("enter a valid email address")
	}
	if strings.TrimSpace(name) == "" {
		return nil, Invalid("name is required")
	}
	if err := checkPassword(password); err != nil {
		return nil, err
	}
	hash, err := a.hashPassword(password)
	if err != nil {
		return nil, err
	}
	now := a.now()
	admin := &store.Admin{ID: newID(), TenantID: tenantID, Email: email, EmailNorm: store.NormalizeName(email),
		Name: strings.TrimSpace(name), Role: role, PasswordHash: hash, CreatedAt: now, UpdatedAt: now}
	if err := q.CreateAdmin(ctx, admin); err != nil {
		if errors.Is(err, store.ErrConflict) {
			return nil, Conflict("an administrator with this email already exists")
		}
		return nil, err
	}
	return admin, nil
}

// ----------------------------------------------------------------- login

// LoginInput is a console sign-in. In multi mode every administrator signs in
// with the same form; TenantSlug or HostTenant (the tenant's own subdomain, if
// the deployment has a base domain) only choose the tenant to open first.
type LoginInput struct {
	Email, Password string
	TenantSlug      string        // multi mode: tenant to open first
	HostTenant      *store.Tenant // multi mode: tenant resolved from the host name
	IP, UserAgent   string
}

// Login checks credentials and creates a session. mfaRequired means the
// session must be completed with LoginMFA before it can be used.
func (a *App) Login(ctx context.Context, in LoginInput) (token string, s *AdminSession, mfaRequired bool, err error) {
	tenant, err := a.homeTenant(ctx)
	fail := Unauthorized("wrong email or password")
	if err != nil {
		_ = bcrypt.CompareHashAndPassword(dummyHash, []byte(in.Password))
		return "", nil, false, fail
	}
	admin, err := a.Store.GetAdminByEmail(ctx, tenant.ID, store.NormalizeName(in.Email))
	if err != nil {
		_ = bcrypt.CompareHashAndPassword(dummyHash, []byte(in.Password))
		return "", nil, false, fail
	}
	actor := Actor{TenantID: tenant.ID, Type: ActorAdmin, ID: admin.ID, Name: admin.Email, Role: admin.Role, IP: in.IP}
	if bcrypt.CompareHashAndPassword([]byte(admin.PasswordHash), []byte(in.Password)) != nil {
		a.audit(ctx, actor, Event{Type: "admin.login", Outcome: OutcomeFailure, Message: "Wrong password"})
		return "", nil, false, fail
	}
	if admin.Disabled || !tenant.Enabled {
		a.audit(ctx, actor, Event{Type: "admin.login", Outcome: OutcomeFailure, Message: "Account or tenant disabled"})
		return "", nil, false, Unauthorized("this account is disabled")
	}
	active, err := a.firstTenant(ctx, admin, in)
	if err != nil {
		return "", nil, false, err
	}
	token, sess, err := a.newSession(ctx, admin, active, admin.MFAEnabled, in.IP, in.UserAgent)
	if err != nil {
		return "", nil, false, err
	}
	if s, err = a.resolveSession(ctx, sess, admin); err != nil {
		return "", nil, false, err
	}
	if admin.MFAEnabled {
		return token, s, true, nil
	}
	a.finishLogin(ctx, s, in.IP)
	return token, s, false, nil
}

// homeTenant is the tenant that holds the administrator accounts: the default
// tenant in single mode, the platform tenant in multi mode.
func (a *App) homeTenant(ctx context.Context) (*store.Tenant, error) {
	if a.Mode() == config.ModeSingle {
		return a.DefaultTenant(ctx)
	}
	return a.PlatformTenant(ctx)
}

// firstTenant chooses the tenant a new session opens in multi mode: the one
// the sign-in named, if the administrator may open it, else their only
// tenant. Platform administrators and those with several tenants choose.
func (a *App) firstTenant(ctx context.Context, admin *store.Admin, in LoginInput) (*string, error) {
	if a.Mode() != config.ModeMulti {
		return nil, nil
	}
	want := in.HostTenant
	if slug := strings.ToLower(strings.TrimSpace(in.TenantSlug)); slug != "" {
		if t, err := a.Store.GetTenantBySlug(ctx, slug); err == nil {
			want = t
		}
	}
	if want != nil && want.Kind == store.TenantCustomer {
		if _, err := a.tenantRole(ctx, admin, want); err == nil {
			return &want.ID, nil
		}
	}
	if admin.Role == store.RolePlatformAdmin {
		return nil, nil
	}
	ts, err := a.Store.ListAdminTenants(ctx, admin.ID)
	if err != nil {
		return nil, err
	}
	if len(ts) == 1 && ts[0].Enabled {
		return &ts[0].TenantID, nil
	}
	return nil, nil
}

func (a *App) finishLogin(ctx context.Context, s *AdminSession, ip string) {
	now := a.now()
	s.Admin.LastLoginAt = &now
	if err := a.Store.SetAdminLastLogin(ctx, s.Admin.TenantID, s.Admin.ID, now); err != nil {
		a.Log.Error("update last login", "err", err)
	}
	a.audit(ctx, s.Actor(ip), Event{Type: "admin.login", Outcome: OutcomeSuccess, Message: "Signed in"})
}

// LoginMFA completes a session that is waiting for the admin's TOTP code.
func (a *App) LoginMFA(ctx context.Context, token, code, ip string) (*AdminSession, error) {
	s, err := a.sessionFromToken(ctx, token, true)
	if err != nil {
		return nil, err
	}
	if !s.Session.MFAPending {
		return s, nil
	}
	if s.Session.CreatedAt.Add(sessionMFA).Before(a.now()) {
		_ = a.Store.DeleteSession(ctx, s.Session.ID)
		return nil, Unauthorized("the sign-in timed out; start again")
	}
	if err := a.checkAdminTOTP(ctx, s.Admin, code); err != nil {
		msg := "Wrong authenticator code"
		if errors.Is(err, errAdminMFALocked) {
			// Locked: this half-finished sign-in is over; start again after the lock.
			_ = a.Store.DeleteSession(ctx, s.Session.ID)
			msg = "Too many wrong authenticator codes"
		}
		a.audit(ctx, s.Actor(ip), Event{Type: "admin.login", Outcome: OutcomeFailure, Message: msg})
		return nil, err
	}
	if err := a.Store.CompleteSessionMFA(ctx, s.Session.ID); err != nil {
		return nil, err
	}
	s.Session.MFAPending = false
	a.finishLogin(ctx, s, ip)
	return s, nil
}

func (a *App) checkAdminTOTP(ctx context.Context, admin *store.Admin, code string) error {
	if admin.MFASecret == nil {
		return Unauthorized("no authenticator is set up")
	}
	c, err := a.tenantCipherByID(ctx, admin.TenantID)
	if err != nil {
		return err
	}
	secret, err := c.DecryptString("admin.mfa", admin.ID, *admin.MFASecret)
	if err != nil {
		return err
	}
	key, err := otp.DecodeSecret(secret)
	if err != nil {
		return err
	}
	now := a.now()
	if admin.MFALockedUntil != nil && admin.MFALockedUntil.After(now) {
		return errAdminMFALocked
	}
	step, ok := otp.VerifyTOTP(key, code, now, admin.MFALastStep, 1)
	if ok {
		// Atomic, so that one code is accepted once even in parallel requests.
		if ok, err = a.Store.AdvanceAdminMFAStep(ctx, admin.TenantID, admin.ID, step, now); err != nil {
			return err
		}
	}
	if !ok {
		until, err := a.Store.RecordAdminMFAFailure(ctx, admin.TenantID, admin.ID, adminMFAThreshold, adminMFALock, now)
		if err != nil {
			return err
		}
		if until != nil {
			admin.MFALockedUntil = until
			return errAdminMFALocked
		}
		return Unauthorized("the code is not valid")
	}
	admin.MFALastStep, admin.MFAFailedAttempts, admin.MFALockedUntil, admin.UpdatedAt = step, 0, nil, now
	return nil
}

// Wrong authenticator codes an administrator may enter before code sign-in is
// locked, and for how long. Counted per administrator in the database, so
// neither more IP addresses nor more replicas give more guesses.
const (
	adminMFAThreshold = 5
	adminMFALock      = 15 * time.Minute
)

var errAdminMFALocked = Unauthorized("too many wrong codes; try again in 15 minutes")

func (a *App) newSession(ctx context.Context, admin *store.Admin, activeTenantID *string, mfaPending bool, ip, ua string) (string, *store.Session, error) {
	token := randomToken(32)
	now := a.now()
	s := &store.Session{ID: newID(), TokenHash: hashToken(token), AdminID: admin.ID, TenantID: admin.TenantID,
		ActiveTenantID: activeTenantID, MFAPending: mfaPending, IP: ip, UserAgent: truncate(ua, 512), CreatedAt: now, LastSeenAt: now,
		ExpiresAt: now.Add(sessionIdle)}
	if mfaPending {
		s.ExpiresAt = now.Add(sessionMFA)
	}
	return token, s, a.Store.CreateSession(ctx, s)
}

// Authenticate validates a session cookie. Sessions waiting for MFA are rejected.
func (a *App) Authenticate(ctx context.Context, token string) (*AdminSession, error) {
	s, err := a.sessionFromToken(ctx, token, false)
	if err != nil {
		return nil, err
	}
	// Slide the idle timeout, at most once a minute, never past the absolute limit.
	now := a.now()
	if now.Sub(s.Session.LastSeenAt) > time.Minute {
		exp := now.Add(sessionIdle)
		if abs := s.Session.CreatedAt.Add(sessionAbsolute); exp.After(abs) {
			exp = abs
		}
		_ = a.Store.TouchSession(ctx, s.Session.ID, now, exp)
	}
	return s, nil
}

func (a *App) sessionFromToken(ctx context.Context, token string, allowPending bool) (*AdminSession, error) {
	unauth := Unauthorized("sign in to continue")
	if token == "" {
		return nil, unauth
	}
	sess, err := a.Store.GetSessionByTokenHash(ctx, hashToken(token))
	if err != nil {
		return nil, unauth
	}
	if !sess.ExpiresAt.After(a.now()) || (sess.MFAPending && !allowPending) {
		return nil, unauth
	}
	admin, err := a.Store.GetAdmin(ctx, sess.TenantID, sess.AdminID)
	if err != nil || admin.Disabled {
		return nil, unauth
	}
	s, err := a.resolveSession(ctx, sess, admin)
	if errors.Is(err, store.ErrNotFound) {
		return nil, unauth
	}
	return s, err
}

// Logout ends a session.
func (a *App) Logout(ctx context.Context, s *AdminSession) error {
	return a.Store.DeleteSession(ctx, s.Session.ID)
}

// ChangePassword changes the signed-in admin's password and signs out their
// other sessions.
func (a *App) ChangePassword(ctx context.Context, s *AdminSession, current, next, ip string) error {
	if bcrypt.CompareHashAndPassword([]byte(s.Admin.PasswordHash), []byte(current)) != nil {
		return Unauthorized("the current password is wrong")
	}
	if err := checkPassword(next); err != nil {
		return err
	}
	hash, err := a.hashPassword(next)
	if err != nil {
		return err
	}
	s.Admin.PasswordHash, s.Admin.UpdatedAt = hash, a.now()
	if err := a.Store.UpdateAdmin(ctx, s.Admin); err != nil {
		return err
	}
	_ = a.Store.DeleteAdminSessions(ctx, s.Admin.ID, s.Session.ID)
	a.audit(ctx, s.Actor(ip), Event{Type: "admin.password_changed", Outcome: OutcomeInfo, Message: "Changed own password"})
	return nil
}

// TOTPSetup is a new authenticator secret for display.
type TOTPSetup struct {
	Secret, URI, QR string
}

// BeginAdminMFA generates a pending TOTP secret for the signed-in admin.
func (a *App) BeginAdminMFA(ctx context.Context, s *AdminSession) (*TOTPSetup, error) {
	if s.Admin.MFAEnabled {
		return nil, Conflict("two-factor sign-in is already enabled")
	}
	secret := otp.GenerateSecret(20)
	// Encrypted with the key of the tenant that holds the account, whichever
	// tenant the console shows.
	c, err := a.tenantCipherByID(ctx, s.Admin.TenantID)
	if err != nil {
		return nil, err
	}
	enc, err := c.EncryptString("admin.mfa", s.Admin.ID, secret)
	if err != nil {
		return nil, err
	}
	s.Admin.MFASecret, s.Admin.MFALastStep, s.Admin.UpdatedAt = &enc, 0, a.now()
	if err := a.Store.UpdateAdmin(ctx, s.Admin); err != nil {
		return nil, err
	}
	uri := otp.KeyURI("totp", a.Cfg.Issuer+" Console", s.Admin.Email, secret, 0)
	qr, err := otp.QRDataURL(uri)
	if err != nil {
		return nil, err
	}
	return &TOTPSetup{Secret: secret, URI: uri, QR: qr}, nil
}

// EnableAdminMFA activates the pending secret after checking a code.
func (a *App) EnableAdminMFA(ctx context.Context, s *AdminSession, code, ip string) error {
	if s.Admin.MFAEnabled {
		return nil
	}
	if s.Admin.MFASecret == nil {
		return Invalid("start the setup first")
	}
	if err := a.checkAdminTOTP(ctx, s.Admin, code); err != nil {
		return Invalid("the code is not valid; check the time on your phone and try again")
	}
	s.Admin.MFAEnabled, s.Admin.UpdatedAt = true, a.now()
	if err := a.Store.UpdateAdmin(ctx, s.Admin); err != nil {
		return err
	}
	a.audit(ctx, s.Actor(ip), Event{Type: "admin.mfa_enabled", Outcome: OutcomeInfo, Message: "Enabled two-factor sign-in"})
	return nil
}

// DisableAdminMFA turns off the admin's TOTP after re-checking the password.
func (a *App) DisableAdminMFA(ctx context.Context, s *AdminSession, password, ip string) error {
	if bcrypt.CompareHashAndPassword([]byte(s.Admin.PasswordHash), []byte(password)) != nil {
		return Unauthorized("the password is wrong")
	}
	s.Admin.MFAEnabled, s.Admin.MFASecret, s.Admin.MFALastStep, s.Admin.UpdatedAt = false, nil, 0, a.now()
	if err := a.Store.UpdateAdmin(ctx, s.Admin); err != nil {
		return err
	}
	a.audit(ctx, s.Actor(ip), Event{Type: "admin.mfa_disabled", Outcome: OutcomeInfo, Message: "Disabled two-factor sign-in"})
	return nil
}

func truncate(s string, n int) string {
	if len(s) <= n {
		return s
	}
	return s[:n]
}
