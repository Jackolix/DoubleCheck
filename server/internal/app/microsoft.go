package app

import (
	"context"
	"errors"
	"net"
	"slices"
	"strconv"
	"strings"
	"sync"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/radius"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

// Microsoft MFA as a second factor.
//
// There are two ways, and a tenant uses one. Either the user signs in at
// Microsoft on the phone, which works for every Entra ID account (see
// microsoft_phone.go), or a Network Policy Server asks, as follows.
//
// Microsoft has no API to ask a user for the MFA they set up with it. What it
// supports is its extension for the Network Policy Server (NPS), the RADIUS
// server of Windows Server: DoubleCheck sends NPS the user name, the extension
// has Microsoft notify the user's phone or ask for a code, and NPS answers
// Accept or Reject. NPS answers with a Challenge when a code is needed.
//
// NPS is set to not check the password, which Windows did already and which
// DoubleCheck never gets. That makes an NPS without a working extension accept
// everyone, so an Accept only counts while guardMicrosoft finds that NPS does
// ask (see there).

const (
	microsoftDefaultTimeout = 75 // seconds; Microsoft recommends at least 60
	// microsoftMinApproval: nobody gets a notification and approves it in less.
	microsoftMinApproval = time.Second
	// microsoftGuardAge is how long a passed guard check counts.
	microsoftGuardAge = 10 * time.Minute
	// microsoftGuardWait is how long NPS has to refuse the invented user.
	microsoftGuardWait = 10 * time.Second
	// microsoftCodeTime is how long a user may take to type a code, and how
	// long the outcome is kept for the client to fetch.
	microsoftCodeTime = 3 * time.Minute
	// microsoftAbandoned: a client that has not asked for that long is gone,
	// and another machine may start a sign-in for the user.
	microsoftAbandoned = 10 * time.Second
	// microsoftPlaceholder goes where RADIUS wants a password.
	microsoftPlaceholder = "not-the-password"
)

// ---------------------------------------------------------- configuration

// MicrosoftMFASettings is how a tenant uses Microsoft MFA.
type MicrosoftMFASettings struct {
	Enabled bool
	Mode    string // store.MicrosoftPhone or store.MicrosoftNPS
	// The app registration, for the phone. RedirectURI is what it needs, on
	// output; "" when this server has no address that phones can use.
	EntraTenantID, ClientID string
	RedirectURI             string
	// The Network Policy Server
	Server         string // host or host:port
	TimeoutSeconds int
	AllowUnsigned  bool // accept answers without a Message-Authenticator
	HasSecret      bool
	// Secret is only set on input: nil keeps the stored secret.
	Secret *string
}

// GetMicrosoftMFA returns the configuration (without the secret).
func (a *App) GetMicrosoftMFA(ctx context.Context, actor Actor) (*MicrosoftMFASettings, error) {
	t, err := a.Store.GetTenant(ctx, actor.TenantID)
	if err != nil {
		return nil, err
	}
	redirect := ""
	if base := a.phoneBase(t); base != "" {
		redirect = base + MicrosoftCallbackPath
	}
	c, err := a.Store.GetMicrosoftMFAConfig(ctx, actor.TenantID)
	if errors.Is(err, store.ErrNotFound) {
		return &MicrosoftMFASettings{Mode: store.MicrosoftPhone, RedirectURI: redirect, TimeoutSeconds: microsoftDefaultTimeout}, nil
	}
	if err != nil {
		return nil, err
	}
	return &MicrosoftMFASettings{Enabled: c.Enabled, Mode: c.Mode, EntraTenantID: c.EntraTenantID, ClientID: c.ClientID,
		RedirectURI: redirect, Server: c.Server, TimeoutSeconds: c.TimeoutSeconds,
		AllowUnsigned: c.AllowUnsigned, HasSecret: c.Secret != nil}, nil
}

func (a *App) validateMicrosoftMFA(ctx context.Context, tenantID string, in *MicrosoftMFASettings) error {
	switch in.Mode {
	case store.MicrosoftPhone:
		if err := a.validatePhone(ctx, tenantID, in); err != nil {
			return err
		}
	case store.MicrosoftNPS:
		if a.Mode() == config.ModeMulti {
			return Invalid("a Network Policy Server has to be in the network of the DoubleCheck server, and cannot be used with the cloud service")
		}
	default:
		return Invalid("unknown way to use Microsoft MFA")
	}
	in.Server = strings.TrimSpace(in.Server)
	if in.Server != "" {
		host, port, err := net.SplitHostPort(in.Server)
		if err != nil {
			host, port = strings.Trim(in.Server, "[]"), "1812"
		}
		if n, err := strconv.Atoi(port); err != nil || n < 1 || n > 65535 || host == "" || strings.ContainsAny(host, "/ @") {
			return Invalid("enter the Network Policy Server as a name or IP address, with a port if it is not 1812")
		}
		in.Server = net.JoinHostPort(host, port)
	} else if in.Enabled && in.Mode == store.MicrosoftNPS {
		return Invalid("enter the Network Policy Server")
	}
	if in.TimeoutSeconds < 30 || in.TimeoutSeconds > 180 {
		return Invalid("the time to wait for Microsoft must be between 30 and 180 seconds")
	}
	return nil
}

// SaveMicrosoftMFA validates and stores the configuration.
func (a *App) SaveMicrosoftMFA(ctx context.Context, actor Actor, in MicrosoftMFASettings) (*MicrosoftMFASettings, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, err
	}
	if err := a.validateMicrosoftMFA(ctx, actor.TenantID, &in); err != nil {
		return nil, err
	}
	if !in.Enabled {
		s, err := a.GetSettings(ctx, actor.TenantID)
		if err != nil {
			return nil, err
		}
		if s.anyPolicyAllows(store.MethodMicrosoft) {
			return nil, Conflict("a policy still allows Microsoft MFA; its users could not sign in anymore. Change the policies first")
		}
	}
	old, err := a.Store.GetMicrosoftMFAConfig(ctx, actor.TenantID)
	if err != nil && !errors.Is(err, store.ErrNotFound) {
		return nil, err
	}
	c := &store.MicrosoftMFAConfig{TenantID: actor.TenantID, Enabled: in.Enabled, Mode: in.Mode,
		EntraTenantID: in.EntraTenantID, ClientID: in.ClientID, Server: in.Server,
		TimeoutSeconds: in.TimeoutSeconds, AllowUnsigned: in.AllowUnsigned, UpdatedAt: a.now()}
	newSecret := in.Secret != nil && *in.Secret != ""
	switch {
	case newSecret:
		cipher, err := a.tenantCipherByID(ctx, actor.TenantID)
		if err != nil {
			return nil, err
		}
		enc, err := cipher.EncryptString("microsoft_mfa.secret", actor.TenantID, *in.Secret)
		if err != nil {
			return nil, err
		}
		c.Secret = &enc
	case old != nil && strings.EqualFold(old.Server, in.Server):
		c.Secret = old.Secret
	}
	if c.Enabled && c.Mode == store.MicrosoftNPS && c.Secret == nil {
		return nil, Invalid("enter the shared secret")
	}
	if err := a.Store.SaveMicrosoftMFAConfig(ctx, c); err != nil {
		return nil, err
	}
	a.audit(ctx, actor, Event{Type: "microsoft_mfa.updated", Outcome: OutcomeInfo, Message: "Changed the Microsoft MFA settings",
		Details: map[string]any{"enabled": c.Enabled, "mode": c.Mode, "entra_tenant_id": c.EntraTenantID, "client_id": c.ClientID,
			"server": c.Server, "allow_unsigned": c.AllowUnsigned, "secret_changed": newSecret}})
	return a.GetMicrosoftMFA(ctx, actor)
}

// microsoftConfig returns the configuration in use, or nil when Microsoft MFA
// is off.
func (a *App) microsoftConfig(ctx context.Context, tenantID string) (*store.MicrosoftMFAConfig, error) {
	c, err := a.Store.GetMicrosoftMFAConfig(ctx, tenantID)
	if errors.Is(err, store.ErrNotFound) {
		return nil, nil
	}
	if err != nil {
		return nil, err
	}
	ready := c.ClientID != ""
	if c.Mode == store.MicrosoftNPS {
		ready = c.Secret != nil && a.Mode() != config.ModeMulti
	}
	if !c.Enabled || !ready {
		return nil, nil
	}
	return c, nil
}

func (a *App) radiusClient(ctx context.Context, tenantID, server string, encrypted string, allowUnsigned bool) (*radius.Client, error) {
	cipher, err := a.tenantCipherByID(ctx, tenantID)
	if err != nil {
		return nil, err
	}
	secret, err := cipher.DecryptString("microsoft_mfa.secret", tenantID, encrypted)
	if err != nil {
		return nil, err
	}
	return &radius.Client{Addr: server, Secret: secret, NASIdentifier: "DoubleCheck", AllowUnsigned: allowUnsigned}, nil
}

// MicrosoftMFATest is the result of a test.
type MicrosoftMFATest struct {
	OK      bool
	Message string
	URL     string // phone: where to try a sign-in
}

// TestMicrosoftMFA tries a configuration without saving it: NPS has to answer
// and refuse an invented user. With a user name, that user is asked too.
func (a *App) TestMicrosoftMFA(ctx context.Context, actor Actor, in MicrosoftMFASettings, userName string) (*MicrosoftMFATest, error) {
	if err := actor.requireWrite(); err != nil {
		return nil, err
	}
	in.Enabled = true
	if err := a.validateMicrosoftMFA(ctx, actor.TenantID, &in); err != nil {
		return nil, err
	}
	if in.Mode == store.MicrosoftPhone {
		return a.testPhone(ctx, actor, in)
	}
	client := &radius.Client{Addr: in.Server, NASIdentifier: "DoubleCheck", AllowUnsigned: in.AllowUnsigned}
	if in.Secret != nil && *in.Secret != "" {
		client.Secret = *in.Secret
	} else {
		c, err := a.Store.GetMicrosoftMFAConfig(ctx, actor.TenantID)
		if err != nil && !errors.Is(err, store.ErrNotFound) {
			return nil, err
		}
		if err != nil || c.Secret == nil {
			return nil, Invalid("enter the shared secret")
		}
		if !strings.EqualFold(c.Server, in.Server) {
			return nil, Invalid("the server changed: enter the shared secret again")
		}
		if client, err = a.radiusClient(ctx, actor.TenantID, in.Server, *c.Secret, in.AllowUnsigned); err != nil {
			return nil, err
		}
	}

	userName = strings.TrimSpace(userName)
	fail := func(msg string) (*MicrosoftMFATest, error) { return &MicrosoftMFATest{Message: msg}, nil }
	guard, cancel := context.WithTimeout(ctx, microsoftGuardWait)
	defer cancel()
	ans, err := client.Exchange(guard, radius.Request{UserName: inventedUser(userName), Password: microsoftPlaceholder})
	switch {
	case errors.Is(err, radius.ErrTimeout):
		return fail("The Network Policy Server did not answer. Check the address, the firewall (UDP), and that DoubleCheck's server is a RADIUS client there with the same shared secret.")
	case err != nil:
		return fail(sentence(err.Error()))
	case ans.Code == radius.AccessAccept:
		return fail("Not safe: the Network Policy Server accepted a user that does not exist, without asking for a second factor. Check that Microsoft's MFA extension is installed and that REQUIRE_USER_MATCH is TRUE.")
	}
	if userName == "" {
		return &MicrosoftMFATest{OK: true, Message: "The Network Policy Server answers and refuses a user that does not exist. Test with a user name to see whether Microsoft asks."}, nil
	}

	// The console waits for this, so it ends before the server's own limit for an answer.
	wait, cancel := context.WithTimeout(ctx, 40*time.Second)
	defer cancel()
	start := time.Now()
	ans, err = client.Exchange(wait, radius.Request{UserName: userName, Password: microsoftPlaceholder})
	res := &MicrosoftMFATest{}
	switch {
	case errors.Is(err, radius.ErrTimeout):
		res.Message = "No answer for " + userName + " within 40 seconds. Nobody approved the notification, the account is not in Entra ID, or the extension cannot reach Microsoft. The event log AuthZAdminCh of the Network Policy Server can tell."
	case err != nil:
		res.Message = sentence(err.Error())
	case ans.Code == radius.AccessChallenge:
		res.OK, res.Message = true, "Microsoft asks "+userName+" for a code."
	case ans.Code == radius.AccessReject:
		res.Message = "Refused for " + userName + ". The request was declined, or the account has no Microsoft MFA set up. The event log of the Network Policy Server has the reason (AuthZAdminCh)."
	case time.Since(start) < a.microsoft.minApproval:
		res.Message = "Not safe: the Network Policy Server accepted " + userName + " at once, without asking for a second factor. Check that Microsoft's MFA extension is installed."
	default:
		res.OK, res.Message = true, "Microsoft accepted "+userName+". If the phone did not ask, the extension is not set up correctly."
	}
	outcome := OutcomeFailure
	if res.OK {
		outcome = OutcomeSuccess
	}
	a.audit(ctx, actor, Event{Type: "microsoft_mfa.tested", Outcome: outcome, Message: res.Message, UserName: userName})
	return res, nil
}

// sentence makes an error message presentable.
func sentence(s string) string {
	if s == "" {
		return s
	}
	return strings.ToUpper(s[:1]) + s[1:] + "."
}

// ----------------------------------------------------------- availability

// enrollable reports whether the policy allows a method that users enroll.
func (p Policy) enrollable() bool {
	return slices.ContainsFunc(p.AllowedMethods, func(t string) bool { return t != store.MethodMicrosoft })
}

// microsoftAvailable reports whether Microsoft can ask an account under a
// policy: the extension Active Directory accounts only, the phone Entra ID
// accounts too. u is nil for an account DoubleCheck does not know yet.
func (a *App) microsoftAvailable(ctx context.Context, tenantID string, p Policy, acc Account, u *store.User) (bool, error) {
	if !p.MethodAllowed(store.MethodMicrosoft) || acc.Type == store.AccountLocal || (u != nil && u.AccountType == store.AccountLocal) {
		return false, nil
	}
	c, err := a.microsoftConfig(ctx, tenantID)
	if c == nil || err != nil {
		return false, err
	}
	if c.Mode == store.MicrosoftPhone {
		return true, nil
	}
	if acc.Type != store.AccountDomain || (u != nil && (u.AccountType != store.AccountDomain || u.Domain == "")) || (u == nil && acc.Domain == "") {
		return false, nil
	}
	return true, nil
}

// microsoftAnywhere reports the same for every policy that applies to the
// account on some machine.
func (a *App) microsoftAnywhere(ctx context.Context, s Settings, tenantID string, acc Account, u *store.User) (bool, error) {
	if !s.anyPolicyAllows(store.MethodMicrosoft) {
		return false, nil
	}
	groups, err := a.policyGroupsOf(ctx, s, u)
	if err != nil {
		return false, err
	}
	for _, p := range append(s.machinePoliciesFor(groups), s.PolicyFor(groups, "")) {
		if ok, err := a.microsoftAvailable(ctx, tenantID, p, acc, u); ok || err != nil {
			return ok, err
		}
	}
	return false, nil
}

// ---------------------------------------------------------------- sign-in

// States of a Microsoft MFA sign-in.
const (
	MicrosoftWaiting  = "waiting"  // for Microsoft, or for the user's phone
	MicrosoftCode     = "code"     // the user has to type a code
	MicrosoftAccepted = "accepted" // done
	MicrosoftRejected = "rejected" // done
)

// MicrosoftSignIn is where a sign-in stands.
type MicrosoftSignIn struct {
	ID                string
	Status            string
	Code, Message     string // why it was rejected, or what was wrong with the last code
	LockedUntil       *time.Time
	RemainingAttempts *int
	URL               string // phone: what the QR code opens
}

// microsoftSignIn is one that runs. Fields after the first group are guarded
// by microsoftSignIns.mu.
type microsoftSignIn struct {
	ms     MachineSession
	acc    Account
	user   *store.User // nil in a test of the settings
	ip     string
	client *radius.Client
	config *store.MicrosoftMFAConfig
	ctx    context.Context // ends when the sign-in is replaced
	cancel context.CancelFunc

	MicrosoftSignIn
	state   []byte // of the challenge
	expires time.Time
	seen    time.Time // when the client last asked
	phone   *phoneSignIn
}

func (t *microsoftSignIn) open() bool {
	return t.Status == MicrosoftWaiting || t.Status == MicrosoftCode
}

// microsoftSignIns holds the running sign-ins in memory. They last a minute
// or so, and a client whose server restarts in between starts again. With
// several server instances, a client has to reach the same one throughout.
type microsoftSignIns struct {
	mu          *sync.Mutex
	byID        map[string]*microsoftSignIn
	byUser      map[string]*microsoftSignIn
	byPhone     map[string]*microsoftSignIn // by token
	guards      map[string]microsoftGuard   // by tenant ID
	minApproval time.Duration
}

type microsoftGuard struct {
	config time.Time // UpdatedAt of the configuration that was checked
	at     time.Time
}

func newMicrosoftSignIns() microsoftSignIns {
	return microsoftSignIns{mu: &sync.Mutex{}, byID: map[string]*microsoftSignIn{}, byUser: map[string]*microsoftSignIn{},
		byPhone: map[string]*microsoftSignIn{}, guards: map[string]microsoftGuard{}, minApproval: microsoftMinApproval}
}

// SetMicrosoftMinApproval shortens the time an approval takes at least (tests).
func (a *App) SetMicrosoftMinApproval(d time.Duration) { a.microsoft.minApproval = d }

// StartMicrosoftMFA has Microsoft ask the user of a Windows account for the
// second factor. ContinueMicrosoftMFA tells how that goes.
func (a *App) StartMicrosoftMFA(ctx context.Context, ms *MachineSession, acc Account, ip string) (*MicrosoftSignIn, error) {
	if err := acc.normalize(ms); err != nil {
		return nil, err
	}
	s := parseSettings(ms.Tenant.Settings)
	notAllowed := clientFail("METHOD_NOT_ALLOWED", "Microsoft MFA cannot be used for this account.")
	u, err := a.findAccount(ctx, ms, acc)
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
	if ok, err := a.microsoftAvailable(ctx, ms.Tenant.ID, p, acc, u); err != nil {
		return nil, err
	} else if !ok {
		return nil, notAllowed
	}
	if unknown {
		if !acc.mayEnrollUnknown(s) {
			return nil, clientFail("USER_NOT_FOUND", "This account is not known to DoubleCheck. Ask your administrator.")
		}
		u = a.newAccountUser(ms, acc)
		if err := a.Store.CreateUser(ctx, u); errors.Is(err, store.ErrConflict) {
			if u, err = a.findAccount(ctx, ms, acc); err != nil {
				return nil, err
			}
		} else if err != nil {
			return nil, err
		} else {
			a.audit(ctx, ms.Actor(ip), Event{Type: "user.created", Outcome: OutcomeInfo,
				Message: "Created " + u.Key() + " at first sign-in", UserID: u.ID, UserName: u.Key()})
		}
	}
	if !u.Enabled {
		return nil, clientFail("USER_DISABLED", "This account is disabled for sign-in.")
	}
	if u.IsLocked(a.now()) {
		return nil, clientFail("ACCOUNT_LOCKED", "Too many wrong codes. Try again later or ask your administrator.")
	}
	c, err := a.microsoftConfig(ctx, ms.Tenant.ID)
	if err != nil {
		return nil, err
	}
	if c == nil { // turned off a moment ago
		return nil, notAllowed
	}
	t := &microsoftSignIn{ms: *ms, acc: acc, user: u, ip: ip, config: c}
	if c.Mode == store.MicrosoftNPS {
		if t.client, err = a.radiusClient(ctx, ms.Tenant.ID, c.Server, *c.Secret, c.AllowUnsigned); err != nil {
			return nil, err
		}
	}
	t.ID, t.Status = newID(), MicrosoftWaiting
	// Not ctx: the sign-in goes on after this request is answered.
	t.ctx, t.cancel = context.WithCancel(context.WithoutCancel(ctx))
	now := a.now()
	t.seen, t.expires = now, now.Add(time.Duration(c.TimeoutSeconds)*time.Second+microsoftCodeTime)

	if c.Mode == store.MicrosoftPhone {
		base := a.phoneBase(ms.Tenant)
		if base == "" {
			t.cancel()
			a.Log.Error("Microsoft MFA on the phone needs DOUBLECHECK_PUBLIC_URL with https")
			return nil, clientFail("MICROSOFT_UNAVAILABLE", "Microsoft MFA is not available right now. Ask your administrator.")
		}
		t.startPhone(base, now.Add(microsoftPhoneTime))
	}

	reg := &a.microsoft
	reg.mu.Lock()
	defer reg.mu.Unlock()
	reg.sweep(now)
	if other := reg.byUser[u.ID]; other != nil {
		// One request at a time: a user who gets several cannot tell which one
		// is their own. The same machine starts over when its user tries again.
		if other.open() && other.ms.Machine.ID != ms.Machine.ID && now.Sub(other.seen) < microsoftAbandoned {
			t.cancel()
			return nil, clientFail("MICROSOFT_BUSY", "Another sign-in with this account is waiting for Microsoft. Try again in a minute.")
		}
		reg.remove(other)
	}
	reg.byID[t.ID], reg.byUser[u.ID] = t, t
	if t.phone != nil {
		reg.byPhone[t.phone.token] = t
		return ptr(t.MicrosoftSignIn), nil
	}
	go a.askMicrosoft(t, radius.Request{UserName: u.Key(), Password: microsoftPlaceholder})
	return ptr(t.MicrosoftSignIn), nil
}

// ContinueMicrosoftMFA returns where a sign-in stands; with a code, it first
// answers Microsoft's question for one.
func (a *App) ContinueMicrosoftMFA(ms *MachineSession, id, code string) (*MicrosoftSignIn, error) {
	code = strings.Join(strings.Fields(code), "")
	if len(code) > 32 {
		return nil, clientFail("INVALID_REQUEST", "the code is too long")
	}
	reg := &a.microsoft
	reg.mu.Lock()
	defer reg.mu.Unlock()
	now := a.now()
	reg.sweep(now)
	t := reg.byID[id]
	if t == nil || t.user == nil || t.ms.Machine.ID != ms.Machine.ID || t.ms.Tenant.ID != ms.Tenant.ID {
		return nil, clientFail("MICROSOFT_EXPIRED", "This sign-in took too long. Try again.")
	}
	t.seen = now
	if code != "" && t.Status == MicrosoftCode {
		t.Status, t.Code, t.Message, t.RemainingAttempts = MicrosoftWaiting, "", "", nil
		t.expires = now.Add(time.Duration(t.config.TimeoutSeconds)*time.Second + microsoftCodeTime)
		go a.askMicrosoft(t, radius.Request{UserName: t.user.Key(), Password: code, State: t.state})
	}
	return ptr(t.MicrosoftSignIn), nil
}

func (r *microsoftSignIns) sweep(now time.Time) {
	for _, t := range r.byID {
		if now.After(t.expires) {
			r.remove(t)
		}
	}
}

func (r *microsoftSignIns) remove(t *microsoftSignIn) {
	t.cancel()
	delete(r.byID, t.ID)
	if t.phone != nil {
		delete(r.byPhone, t.phone.token)
	}
	if t.user != nil && r.byUser[t.user.ID] == t {
		delete(r.byUser, t.user.ID)
	}
}

// askMicrosoft sends one request to NPS, evaluates the answer and records it.
// A refusal counts whether or not the client still asks for it, and also when
// another sign-in replaced this one. Otherwise someone who knows the password
// could start again before the user declines, and make the phone ask without
// end. Anything else that comes in for a replaced sign-in is dropped.
func (a *App) askMicrosoft(t *microsoftSignIn, r radius.Request) {
	ctx := t.ctx
	guarded := make(chan bool, 1)
	go func() { guarded <- a.guardMicrosoft(ctx, t) }()

	always := context.WithoutCancel(ctx)
	wait, cancel := context.WithTimeout(always, time.Duration(t.config.TimeoutSeconds)*time.Second)
	defer cancel()
	start := time.Now()
	ans, err := t.client.Exchange(wait, r)
	refused := err == nil && (ans.Code == radius.AccessReject || ans.Code == radius.AccessChallenge && r.State != nil)
	if ctx.Err() != nil && !refused {
		return // replaced by another sign-in
	}
	next := MicrosoftSignIn{ID: t.ID, Status: MicrosoftRejected}
	details := map[string]any{"method": store.MethodMicrosoft}
	fail := func(code, msg string) { next.Code, next.Message = code, msg }
	var state []byte
	switch {
	case errors.Is(err, radius.ErrTimeout):
		fail("MICROSOFT_TIMEOUT", "Microsoft did not answer in time. Try again.")
	case err != nil:
		a.Log.Error("Microsoft MFA", "server", t.config.Server, "err", err)
		details["error"] = err.Error()
		fail("MICROSOFT_UNAVAILABLE", "Microsoft MFA is not available right now. Ask your administrator.")
	case ans.Code == radius.AccessAccept:
		// After a challenge the extension is at work, and codes are quick.
		// When the first packet was lost, this counts from that one and can miss
		// a server that does not ask; the invented user is checked regardless.
		tooFast := r.State == nil && time.Since(start) < a.microsoft.minApproval
		if tooFast || !<-guarded {
			fail("MICROSOFT_UNPROTECTED", "Microsoft MFA is not set up correctly. Ask your administrator.")
			break
		}
		notLocked, err := a.Store.RecordSuccessfulLogin(ctx, t.user.TenantID, t.user.ID, a.now())
		switch {
		case err != nil:
			a.Log.Error("record Microsoft MFA sign-in", "user", t.user.ID, "err", err)
			fail("INTERNAL_ERROR", "The sign-in could not be completed. Try again.")
		case !notLocked:
			fail("ACCOUNT_LOCKED", "Too many wrong codes. Try again later or ask your administrator.")
		default:
			next.Status = MicrosoftAccepted
			a.linkSID(ctx, &t.ms, t.user, t.acc, t.ip)
		}
	case ans.Code == radius.AccessChallenge && r.State == nil:
		next.Status, state = MicrosoftCode, ans.State
	default: // refused, or asked again after a wrong code
		if ans.Message != "" {
			details["answer"] = truncate(ans.Message, 256)
		}
		again := ans.Code == radius.AccessChallenge
		a.countMicrosoftRefusal(always, t, &next, r.State != nil)
		if again && next.Code == "INVALID_CODE" {
			next.Status, state = MicrosoftCode, ans.State
		}
	}
	if ctx.Err() != nil && !refused {
		return
	}

	if next.Status != MicrosoftCode || next.Code != "" {
		ev := Event{Type: "auth.verify", Outcome: OutcomeFailure, UserID: t.user.ID, UserName: t.user.Key(), Details: details}
		if next.Status == MicrosoftAccepted {
			ev.Outcome, ev.Message = OutcomeSuccess, "Second factor accepted"
		} else {
			details["reason"] = next.Code
			if ev.Message = auditReasons[next.Code]; ev.Message == "" {
				ev.Message = next.Message
			}
			if next.LockedUntil != nil {
				ev.Message, details["locked_until"] = "Microsoft MFA refused; account locked", next.LockedUntil
			}
		}
		a.audit(always, t.ms.Actor(t.ip), ev)
	}

	a.microsoft.mu.Lock()
	defer a.microsoft.mu.Unlock()
	t.MicrosoftSignIn, t.state = next, state
	t.expires = a.now().Add(microsoftCodeTime)
}

// countMicrosoftRefusal counts a refusal like a wrong code. That also limits
// how often someone who knows the password can make the user's phone ask.
func (a *App) countMicrosoftRefusal(ctx context.Context, t *microsoftSignIn, next *MicrosoftSignIn, code bool) {
	next.Code, next.Message = "MICROSOFT_REJECTED", "Microsoft did not confirm the sign-in."
	if code {
		next.Code, next.Message = "INVALID_CODE", "The code is not valid."
	}
	s, err := a.GetSettings(ctx, t.user.TenantID)
	if err != nil {
		s = parseSettings(t.ms.Tenant.Settings)
	}
	n, until, err := a.Store.RecordFailedAttempt(ctx, t.user.TenantID, t.user.ID, s.LockoutThreshold,
		time.Duration(s.LockoutMinutes)*time.Minute, a.now())
	switch {
	case err != nil: // not counted: no further code on this sign-in
		a.Log.Error("record Microsoft MFA refusal", "user", t.user.ID, "err", err)
		next.Code, next.Message = "INTERNAL_ERROR", "The sign-in could not be completed. Try again."
	case until != nil:
		next.LockedUntil = until
		next.Code, next.Message = "ACCOUNT_LOCKED", "Too many failed attempts. The account is locked for a while."
	default:
		next.RemainingAttempts = ptr(s.LockoutThreshold - n)
	}
}

// guardMicrosoft reports whether NPS refuses a user that does not exist. NPS
// does not check passwords here, so without Microsoft's extension, or with
// REQUIRE_USER_MATCH off, it accepts whatever name it gets. A passed check
// counts for microsoftGuardAge, a failed one is repeated at the next sign-in.
func (a *App) guardMicrosoft(ctx context.Context, t *microsoftSignIn) bool {
	reg, tenantID := &a.microsoft, t.user.TenantID
	reg.mu.Lock()
	g, ok := reg.guards[tenantID]
	reg.mu.Unlock()
	if ok && g.config.Equal(t.config.UpdatedAt) && a.now().Sub(g.at) < microsoftGuardAge {
		return true
	}
	wait, cancel := context.WithTimeout(ctx, microsoftGuardWait)
	defer cancel()
	ans, err := t.client.Exchange(wait, radius.Request{UserName: inventedUser(t.user.Key()), Password: microsoftPlaceholder})
	if err != nil {
		// No answer is not an acceptance: some servers drop such requests.
		// Whether NPS answers at all shows in the sign-in itself.
		return errors.Is(err, radius.ErrTimeout)
	}
	if ans.Code == radius.AccessAccept {
		a.Log.Error("the Network Policy Server accepts users that do not exist; Microsoft's MFA extension is missing or REQUIRE_USER_MATCH is off",
			"server", t.config.Server)
		return false
	}
	reg.mu.Lock()
	reg.guards[tenantID] = microsoftGuard{config: t.config.UpdatedAt, at: a.now()}
	reg.mu.Unlock()
	return true
}

// inventedUser names a user that does not exist, in the domain of userName:
// policies of NPS can depend on the domain.
func inventedUser(userName string) string {
	name := "doublecheck-test-" + strings.ToLower(humanCode(2))
	if domain, _, ok := strings.Cut(userName, `\`); ok {
		return domain + `\` + name
	}
	if _, suffix, ok := strings.Cut(userName, "@"); ok {
		return name + "@" + suffix
	}
	return name
}
