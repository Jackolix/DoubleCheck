package app

import (
	"context"
	"crypto/subtle"
	"errors"
	"net/url"
	"strings"
	"time"

	"github.com/google/uuid"

	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/directory"
	"github.com/Jackolix/DoubleCheck/server/internal/entra"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

// Microsoft MFA on the user's phone, for every Entra ID account, with or
// without an Active Directory.
//
// The Windows sign-in shows a QR code with a link to this server. The page
// there names the computer; its button leads to Microsoft, where the user
// signs in with whatever MFA they have. Microsoft sends the browser back with
// a signed ID token that says who signed in and that MFA was done.
//
// Somebody who knows the password can send the link to the user and hope that
// they sign in. So the user has to press the button below the computer's name
// (the browser gets a cookie then, and only that browser can finish), and the
// link works only while the computer waits.

const (
	// MicrosoftCallbackPath is where Microsoft sends the browser back to.
	MicrosoftCallbackPath = "/microsoft/callback"
	// MicrosoftPhonePath is what the QR code opens, followed by the token.
	MicrosoftPhonePath = "/m/"
	// microsoftPhoneTime is how long a user may take.
	microsoftPhoneTime = 3 * time.Minute
	// microsoftTestTime is the same for a test of the settings.
	microsoftTestTime = 10 * time.Minute
)

type phoneSignIn struct {
	token    string // in the QR code
	redirect string // the redirect URI
	// Of the browser that pressed the button last. Empty before, and once
	// Microsoft's answer was used.
	state, nonce, browser string
}

// phoneBase is the address of this server for phones, or "" if it has none:
// Microsoft sends browsers to https addresses only (and to localhost).
func (a *App) phoneBase(t *store.Tenant) string {
	base := a.Cfg.PublicURL
	if a.Mode() == config.ModeMulti && a.Cfg.BaseDomain != "" {
		base = "https://" + t.Slug + "." + a.Cfg.BaseDomain
	}
	u, err := url.Parse(base)
	if err != nil || u.Host == "" || (u.Scheme != "https" && (u.Scheme != "http" || u.Hostname() != "localhost")) {
		return ""
	}
	return strings.TrimRight(base, "/")
}

func (a *App) validatePhone(ctx context.Context, tenantID string, in *MicrosoftMFASettings) error {
	for _, f := range []struct {
		id   *string
		name string
	}{{&in.EntraTenantID, "directory (tenant) ID"}, {&in.ClientID, "application (client) ID"}} {
		*f.id = strings.TrimSpace(*f.id)
		if *f.id == "" && !in.Enabled {
			continue
		}
		id, err := uuid.Parse(*f.id)
		if err != nil {
			return Invalid("enter the %s of the app registration, for example 1b4e28ba-2fa1-4d3b-a3f5-ef19b5a7633b", f.name)
		}
		*f.id = id.String()
	}
	if !in.Enabled {
		return nil
	}
	t, err := a.Store.GetTenant(ctx, tenantID)
	if err != nil {
		return err
	}
	if a.phoneBase(t) == "" {
		return Invalid("phones need an https address of this server: set DOUBLECHECK_PUBLIC_URL, for example to https://2fa.example.com")
	}
	return nil
}

func (t *microsoftSignIn) startPhone(base string, until time.Time) {
	t.phone = &phoneSignIn{token: randomToken(16), redirect: base + MicrosoftCallbackPath}
	t.URL, t.expires = base+MicrosoftPhonePath+t.phone.token, until
}

// testPhone checks that Microsoft knows the tenant and prepares a sign-in
// that shows the administrator what Microsoft says about them.
func (a *App) testPhone(ctx context.Context, actor Actor, in MicrosoftMFASettings) (*MicrosoftMFATest, error) {
	if err := a.Entra.Check(ctx, in.EntraTenantID); err != nil {
		return &MicrosoftMFATest{Message: sentence(err.Error())}, nil
	}
	tenant, err := a.Store.GetTenant(ctx, actor.TenantID)
	if err != nil {
		return nil, err
	}
	t := &microsoftSignIn{config: &store.MicrosoftMFAConfig{TenantID: actor.TenantID, Mode: in.Mode,
		EntraTenantID: in.EntraTenantID, ClientID: in.ClientID}}
	t.ID, t.Status = newID(), MicrosoftWaiting
	t.ctx, t.cancel = context.WithCancel(context.WithoutCancel(ctx))
	now := a.now()
	t.startPhone(a.phoneBase(tenant), now.Add(microsoftTestTime))
	reg := &a.microsoft
	reg.mu.Lock()
	defer reg.mu.Unlock()
	reg.sweep(now)
	reg.byID[t.ID], reg.byPhone[t.phone.token] = t, t
	return &MicrosoftMFATest{OK: true, URL: t.URL,
		Message: "Microsoft knows this tenant. Open the test page and sign in there to check the app registration."}, nil
}

// MicrosoftPhonePage is what a page on the phone says.
type MicrosoftPhonePage struct {
	Test             bool   // of the settings: no computer waits
	Machine, Account string // which sign-in this is about
	Token            string // to try again with; "" when that is pointless
	Done             bool
	Title, Text      string // the outcome; empty on the first page
	Detail           string // for administrators
}

func (t *microsoftSignIn) page() *MicrosoftPhonePage {
	p := &MicrosoftPhonePage{Test: t.user == nil, Token: t.phone.token}
	if t.user != nil {
		p.Machine, p.Account = t.ms.Machine.Hostname, t.user.Key()
	}
	return p
}

func (p *MicrosoftPhonePage) say(title, text string) *MicrosoftPhonePage {
	p.Title, p.Text = title, text
	return p
}

func phoneExpired() *MicrosoftPhonePage {
	return (&MicrosoftPhonePage{}).say("This sign-in is over", "The computer no longer waits for it. Start again at the computer and scan the new code.")
}

// waiting reports whether the phone can still finish the sign-in: it is not
// over, and the computer is there and asks. reg.mu is held.
func (t *microsoftSignIn) waiting(now time.Time) bool {
	return t != nil && t.phone != nil && t.Status == MicrosoftWaiting && !now.After(t.expires) &&
		(t.user == nil || now.Sub(t.seen) < microsoftAbandoned)
}

// OpenMicrosoftPhone returns the page that the QR code leads to.
func (a *App) OpenMicrosoftPhone(token string) *MicrosoftPhonePage {
	reg := &a.microsoft
	reg.mu.Lock()
	defer reg.mu.Unlock()
	if t := reg.byPhone[token]; t.waiting(a.now()) {
		return t.page()
	}
	return phoneExpired()
}

// BeginMicrosoftPhone returns Microsoft's sign-in page and the secret for the
// browser's cookie, after the user pressed the button. ok is false when the
// sign-in is over.
func (a *App) BeginMicrosoftPhone(token string, otherAccount bool) (location, browser string, ok bool) {
	reg := &a.microsoft
	reg.mu.Lock()
	defer reg.mu.Unlock()
	t := reg.byPhone[token]
	if !t.waiting(a.now()) {
		return "", "", false
	}
	t.phone.state, t.phone.nonce, t.phone.browser = randomToken(24), randomToken(24), randomToken(24)
	r := t.request()
	r.SelectAccount = otherAccount
	if t.user != nil && t.acc.Type == store.AccountEntra && strings.Contains(t.user.Domain, ".") {
		r.LoginHint = strings.ToLower(t.user.Username + "@" + t.user.Domain)
	}
	return a.Entra.AuthorizeURL(r), t.phone.browser, true
}

func (t *microsoftSignIn) request() entra.Request {
	return entra.Request{TenantID: t.config.EntraTenantID, ClientID: t.config.ClientID, RedirectURI: t.phone.redirect,
		State: t.phone.state, Nonce: t.phone.nonce}
}

// MicrosoftAnswer is what Microsoft sends through the browser.
type MicrosoftAnswer struct {
	State, IDToken   string
	Error, ErrorText string
	Browser          string // from the cookie
}

// FinishMicrosoftPhone evaluates Microsoft's answer.
func (a *App) FinishMicrosoftPhone(ctx context.Context, in MicrosoftAnswer) *MicrosoftPhonePage {
	reg := &a.microsoft
	same := func(a, b string) bool { return a != "" && subtle.ConstantTimeCompare([]byte(a), []byte(b)) == 1 }
	reg.mu.Lock()
	var t *microsoftSignIn
	for _, o := range reg.byPhone {
		if same(o.phone.state, in.State) {
			t = o
		}
	}
	if !t.waiting(a.now()) || !same(t.phone.browser, in.Browser) {
		reg.mu.Unlock()
		return phoneExpired()
	}
	r, p := t.request(), t.page()
	t.phone.state, t.phone.nonce, t.phone.browser = "", "", "" // one answer only
	reg.mu.Unlock()

	if in.Error != "" || in.IDToken == "" {
		p.Detail = truncate(strings.TrimSpace(in.Error+" "+in.ErrorText), 600)
		a.Log.Warn("Microsoft refused a sign-in on the phone", "tenant", t.config.TenantID, "answer", p.Detail)
		return p.say("Not signed in", "Microsoft did not complete the sign-in. Try again.")
	}
	id, err := a.Entra.Verify(ctx, r, in.IDToken)
	if err != nil {
		a.Log.Error("check Microsoft's answer", "tenant", t.config.TenantID, "err", err)
		p.Detail = sentence(err.Error())
		return p.say("Not signed in", "Microsoft's answer could not be checked. Try again, and ask your administrator if that does not help.")
	}
	if t.user == nil {
		return a.finishPhoneTest(t, id, p)
	}

	refuse := func(code string) {
		a.audit(ctx, t.ms.Actor(t.ip), Event{Type: "auth.verify", Outcome: OutcomeFailure, Message: auditReasons[code],
			UserID: t.user.ID, UserName: t.user.Key(),
			Details: map[string]any{"method": store.MethodMicrosoft, "reason": code, "microsoft_account": truncate(id.UPN, 256)}})
	}
	u, err := a.Store.GetUser(ctx, t.user.TenantID, t.user.ID)
	if err != nil || !u.Enabled {
		if err != nil && !errors.Is(err, store.ErrNotFound) {
			a.Log.Error("Microsoft MFA on the phone", "user", t.user.ID, "err", err)
		}
		return phoneExpired()
	}
	switch {
	case !samePerson(id, u, t.acc):
		refuse("MICROSOFT_WRONG_ACCOUNT")
		return p.say("Wrong account", "You signed in as "+id.UPN+", which is not the account at the computer. Use the other account. If this is the right one, ask your administrator to link it.")
	case !id.MFA:
		refuse("MICROSOFT_NO_MFA")
		return p.say("No second factor", "Microsoft did not ask you for a second factor, so this does not count. Ask your administrator.")
	}

	// Only one answer can get here with the sign-in still waiting: the state
	// was used up above, and a later answer finds another status.
	reg.mu.Lock()
	if !t.waiting(a.now()) || reg.byID[t.ID] != t {
		reg.mu.Unlock()
		return phoneExpired()
	}
	reg.mu.Unlock()
	notLocked, err := a.Store.RecordSuccessfulLogin(ctx, u.TenantID, u.ID, a.now())
	if err != nil {
		a.Log.Error("record Microsoft MFA sign-in", "user", u.ID, "err", err)
		return p.say("Not signed in", "The sign-in could not be completed. Try again.")
	}
	if !notLocked {
		refuse("ACCOUNT_LOCKED")
		p.Token = ""
		return p.say("Account locked", "Too many wrong codes. Try again later or ask your administrator.")
	}
	a.linkSID(ctx, &t.ms, u, t.acc, t.ip)
	a.audit(ctx, t.ms.Actor(t.ip), Event{Type: "auth.verify", Outcome: OutcomeSuccess, Message: "Second factor accepted",
		UserID: u.ID, UserName: u.Key(), Details: map[string]any{"method": store.MethodMicrosoft, "microsoft_account": truncate(id.UPN, 256)}})
	reg.mu.Lock()
	t.Status, t.expires = MicrosoftAccepted, a.now().Add(microsoftCodeTime)
	reg.mu.Unlock()
	p.Done, p.Token = true, ""
	return p.say("Signed in", "Go on at "+p.Machine+". You can close this page.")
}

// samePerson reports whether the Microsoft account belongs to the user of the
// Windows account. Only IDs that never change and are never used again count.
//
// A user added by hand has no such ID yet. The computer then says which
// Windows account it is, but it could claim another one: the name has to fit
// as well before the two are linked.
func samePerson(id *entra.Identity, u *store.User, acc Account) bool {
	entraSID, adSID := directory.EntraSID(id.ObjectID), id.OnPremSID
	same := func(a, b string) bool { return a != "" && strings.EqualFold(a, b) }
	if u.EntraSID != "" || u.SID != "" {
		return same(u.EntraSID, entraSID) || same(u.SID, adSID)
	}
	name, domain, _ := strings.Cut(id.UPN, "@")
	if !same(u.Username, name) {
		return false
	}
	// The domain is part of the name when it is one of Entra ID.
	if (acc.Type == store.AccountEntra || strings.Contains(u.Domain, ".")) && !same(u.Domain, domain) {
		return false
	}
	if acc.Type == store.AccountEntra {
		return acc.SID == "" || same(acc.SID, entraSID)
	}
	return same(acc.SID, adSID)
}

func (a *App) finishPhoneTest(t *microsoftSignIn, id *entra.Identity, p *MicrosoftPhonePage) *MicrosoftPhonePage {
	reg := &a.microsoft
	p.Detail = "On-premises SID (claim onprem_sid): "
	if id.OnPremSID != "" {
		p.Detail += id.OnPremSID
	} else {
		p.Detail += "none. That is right for accounts that exist only in Entra ID. Accounts from an Active Directory need the optional claim, or directory sync from Entra ID."
	}
	switch {
	case !id.HasAMR:
		return p.say("Almost", "Microsoft signed in "+id.UPN+", but does not say how. Add the optional claim amr to the ID token of the app registration.")
	case !id.MFA:
		return p.say("Almost", "Microsoft signed in "+id.UPN+" without a second factor. Require MFA for this app with Conditional Access or security defaults, and check that the account has it set up.")
	}
	reg.mu.Lock()
	t.Status = MicrosoftAccepted
	reg.mu.Unlock()
	p.Done, p.Token = true, ""
	return p.say("It works", "Microsoft signed in "+id.UPN+" with a second factor. You can close this page and save the settings.")
}

// MicrosoftPhoneURL returns what the QR code of a sign-in opens (tests).
func (a *App) MicrosoftPhoneURL(id string) string {
	a.microsoft.mu.Lock()
	defer a.microsoft.mu.Unlock()
	if t := a.microsoft.byID[id]; t != nil {
		return t.URL
	}
	return ""
}
