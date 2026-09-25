package app

import (
	"context"
	"encoding/hex"
	"errors"
	"strings"
	"time"

	"github.com/Jackolix/DoubleCheck/server/internal/otp"
	"github.com/Jackolix/DoubleCheck/server/internal/secrets"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

const (
	hotpWindow      = 10
	hotpSetupWindow = 20
	totpSkew        = 1
	pendingTTL      = 30 * time.Minute
)

// Touch policies for YubiKey OATH credentials.
const (
	TouchNever  = "NEVER"
	TouchAlways = "ALWAYS"
)

func isOTPType(t string) bool {
	return t == store.MethodTOTP || t == store.MethodYubiKeyTOTP || t == store.MethodYubiKeyHOTP
}

// offlineCapable reports whether a method can be verified locally by the
// client with the method secret (time-based codes only).
func offlineCapable(t string) bool { return t == store.MethodTOTP || t == store.MethodYubiKeyTOTP }

// PendingOTP is a started enrollment.
type PendingOTP struct {
	Method *store.Method
	Secret string // base32
	URI    string
	QR     string // data URL; only for authenticator apps
}

// startOTPMethod creates a pending TOTP/HOTP method for user. Any other
// pending method of the user is replaced.
func (a *App) startOTPMethod(ctx context.Context, tenant *store.Tenant, user *store.User, typ, name, touch, createdBy string) (*PendingOTP, error) {
	if !isOTPType(typ) {
		return nil, Invalid("unsupported method type %q", typ)
	}
	if touch == "" {
		touch = TouchNever
	}
	if touch != TouchNever && touch != TouchAlways {
		return nil, Invalid("touch policy must be NEVER or ALWAYS")
	}
	name = strings.TrimSpace(name)
	if name == "" {
		name = defaultMethodName(typ)
	}
	c, err := a.tenantCipher(tenant)
	if err != nil {
		return nil, err
	}
	secret := otp.GenerateSecret(20) // 160 bits: RFC 4226 recommendation and the YubiKey OATH maximum
	now := a.now()
	m := &store.Method{ID: newID(), TenantID: tenant.ID, UserID: user.ID, Type: typ, Name: truncate(name, 128),
		Status: store.MethodPending, AllowOffline: true, TouchPolicy: touch, CreatedBy: createdBy,
		CreatedAt: now, UpdatedAt: now}
	if m.Secret, err = c.EncryptString("method.secret", m.ID, secret); err != nil {
		return nil, err
	}
	if err := a.Store.DeleteUserPendingMethods(ctx, tenant.ID, user.ID); err != nil {
		return nil, err
	}
	if err := a.Store.CreateMethod(ctx, m); err != nil {
		return nil, err
	}
	kind := "totp"
	if typ == store.MethodYubiKeyHOTP {
		kind = "hotp"
	}
	p := &PendingOTP{Method: m, Secret: secret, URI: otp.KeyURI(kind, a.Cfg.Issuer, user.Key(), secret, 0)}
	if typ == store.MethodTOTP {
		if p.QR, err = otp.QRDataURL(p.URI); err != nil {
			return nil, err
		}
	}
	return p, nil
}

func defaultMethodName(typ string) string {
	switch typ {
	case store.MethodTOTP:
		return "Authenticator app"
	case store.MethodYubiKeyOTP:
		return "YubiKey (Yubico OTP)"
	default:
		return "YubiKey"
	}
}

// PendingYubico is a started Yubico OTP enrollment.
type PendingYubico struct {
	Method    *store.Method
	AESKey    string // hex
	PrivateID string // hex
	Slot      int
}

func (a *App) startYubicoMethod(ctx context.Context, tenant *store.Tenant, user *store.User, name string, slot int, createdBy string) (*PendingYubico, error) {
	if slot == 0 {
		slot = 1
	}
	if slot != 1 && slot != 2 {
		return nil, Invalid("YubiKey slot must be 1 or 2")
	}
	c, err := a.tenantCipher(tenant)
	if err != nil {
		return nil, err
	}
	creds := otp.NewYubicoCredentials()
	aesHex, privHex := hex.EncodeToString(creds.AESKey), hex.EncodeToString(creds.PrivateID)
	now := a.now()
	if strings.TrimSpace(name) == "" {
		name = defaultMethodName(store.MethodYubiKeyOTP)
	}
	m := &store.Method{ID: newID(), TenantID: tenant.ID, UserID: user.ID, Type: store.MethodYubiKeyOTP,
		Name: truncate(strings.TrimSpace(name), 128), Status: store.MethodPending, AllowOffline: false,
		TouchPolicy: TouchAlways, YubiKeySlot: &slot, CreatedBy: createdBy, CreatedAt: now, UpdatedAt: now}
	if m.Secret, err = c.EncryptString("method.secret", m.ID, aesHex); err != nil {
		return nil, err
	}
	priv, err := c.EncryptString("method.private_id", m.ID, privHex)
	if err != nil {
		return nil, err
	}
	m.YubiKeyPrivateID = &priv
	if err := a.Store.DeleteUserPendingMethods(ctx, tenant.ID, user.ID); err != nil {
		return nil, err
	}
	if err := a.Store.CreateMethod(ctx, m); err != nil {
		return nil, err
	}
	return &PendingYubico{Method: m, AESKey: aesHex, PrivateID: privHex, Slot: slot}, nil
}

// looksLikeYubicoOTP distinguishes a YubiKey button press from a 6-digit code.
func looksLikeYubicoOTP(code string) bool {
	code = strings.ToLower(strings.TrimSpace(code))
	if len(code) < 33 || len(code) > 64 {
		return false
	}
	for _, r := range code {
		if !strings.ContainsRune("cbdefghijklnrtuv", r) {
			return false
		}
	}
	return true
}

// checkCode verifies code against m and, when it matches, advances the
// method's replay state in m (the caller persists it). setup widens the
// HOTP window for a freshly programmed key.
func (a *App) checkCode(c *secrets.TenantCipher, m *store.Method, code string, setup bool) (bool, error) {
	secret, err := c.DecryptString("method.secret", m.ID, m.Secret)
	if err != nil {
		return false, err
	}
	switch m.Type {
	case store.MethodTOTP, store.MethodYubiKeyTOTP:
		key, err := otp.DecodeSecret(secret)
		if err != nil {
			return false, err
		}
		step, ok := otp.VerifyTOTP(key, code, a.now(), m.LastStep, totpSkew)
		if ok {
			m.LastStep = step
		}
		return ok, nil
	case store.MethodYubiKeyHOTP:
		key, err := otp.DecodeSecret(secret)
		if err != nil {
			return false, err
		}
		window := uint64(hotpWindow)
		if setup {
			window = hotpSetupWindow
		}
		next, ok := otp.VerifyHOTP(key, code, uint64(m.Counter), window)
		if ok {
			m.Counter = int64(next)
		}
		return ok, nil
	case store.MethodYubiKeyOTP:
		aesKey, err := hex.DecodeString(secret)
		if err != nil {
			return false, err
		}
		privHex, err := c.DecryptString("method.private_id", m.ID, deref(m.YubiKeyPrivateID))
		if err != nil {
			return false, err
		}
		priv, err := hex.DecodeString(privHex)
		if err != nil {
			return false, err
		}
		res, err := otp.VerifyYubico(code, otp.YubicoCredentials{AESKey: aesKey, PrivateID: priv},
			deref(m.YubiKeyPublicID), m.Counter, m.SessionCounter)
		if err != nil {
			if errors.Is(err, otp.ErrYubicoFormat) || errors.Is(err, otp.ErrYubicoKey) || errors.Is(err, otp.ErrYubicoReplay) {
				return false, nil
			}
			return false, err
		}
		m.Counter, m.SessionCounter = res.UsageCounter, res.SessionCounter
		if m.YubiKeyPublicID == nil {
			m.YubiKeyPublicID = &res.PublicID
		}
		return true, nil
	}
	return false, Invalid("unknown method type %q", m.Type)
}

// activate turns a verified pending method active. The first method of a
// user becomes primary.
func (a *App) activate(ctx context.Context, m *store.Method) error {
	active, err := a.Store.ListActiveMethods(ctx, m.TenantID, m.UserID)
	if err != nil {
		return err
	}
	now := a.now()
	m.Status, m.VerifiedAt, m.LastUsedAt, m.UpdatedAt = store.MethodActive, &now, &now, now
	m.IsPrimary = len(active) == 0
	return a.Store.UpdateMethod(ctx, m)
}
