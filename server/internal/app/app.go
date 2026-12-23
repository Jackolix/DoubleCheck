// Package app holds DoubleCheck's business logic. Every operation is scoped
// to a tenant; transports (HTTP, CLI, jobs) resolve the tenant first.
package app

import (
	"context"
	"crypto/rand"
	"crypto/sha256"
	"encoding/base64"
	"encoding/hex"
	"errors"
	"fmt"
	"log/slog"
	"time"

	"github.com/google/uuid"

	"github.com/Jackolix/DoubleCheck/server/internal/clientmsi"
	"github.com/Jackolix/DoubleCheck/server/internal/config"
	"github.com/Jackolix/DoubleCheck/server/internal/entra"
	"github.com/Jackolix/DoubleCheck/server/internal/secrets"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

// Version is set at build time.
var Version = "dev"

// App wires the store, keyring and configuration together.
type App struct {
	Store *store.Store
	Keys  *secrets.Keyring
	Cfg   *config.Config
	Log   *slog.Logger
	// ClientMSI is the Windows client that machines update themselves with;
	// nil when the server was built without one.
	ClientMSI *clientmsi.Package
	// ReleaseURL is where the server asks for its newest release; tests
	// replace it.
	ReleaseURL string
	// Now returns the current time; tests replace it.
	Now func() time.Time
	// PasswordCost is the bcrypt cost of new password hashes; tests lower it,
	// because the race detector makes bcrypt many times slower.
	PasswordCost int

	directory DirectoryConnector
	microsoft microsoftSignIns
	// Entra signs users in at Microsoft; tests replace its address.
	Entra *entra.Client
}

// New creates an App.
func New(st *store.Store, keys *secrets.Keyring, cfg *config.Config, log *slog.Logger) *App {
	a := &App{Store: st, Keys: keys, Cfg: cfg, Log: log, Now: store.Now, PasswordCost: bcryptCost,
		ReleaseURL: latestReleaseURL, directory: defaultConnector{}, microsoft: newMicrosoftSignIns()}
	a.Entra = &entra.Client{Now: func() time.Time { return a.Now() }}
	return a
}

// Mode returns the deployment mode.
func (a *App) Mode() config.Mode { return a.Cfg.Mode }

func (a *App) now() time.Time { return a.Now().UTC().Truncate(time.Microsecond) }

// ------------------------------------------------------------------ errors

// Error is a failure the caller can show to the user.
type Error struct {
	Status  int    // HTTP status
	Code    string // machine-readable code
	Message string
}

func (e *Error) Error() string { return e.Message }

func newErr(status int, code, format string, args ...any) *Error {
	return &Error{Status: status, Code: code, Message: fmt.Sprintf(format, args...)}
}

func Invalid(format string, args ...any) *Error {
	return newErr(400, "invalid_request", format, args...)
}
func Unauthorized(format string, args ...any) *Error {
	return newErr(401, "unauthorized", format, args...)
}
func Forbidden(format string, args ...any) *Error { return newErr(403, "forbidden", format, args...) }
func NotFound(what string) *Error                 { return newErr(404, "not_found", "%s not found", what) }
func Conflict(format string, args ...any) *Error  { return newErr(409, "conflict", format, args...) }
func TooMany(format string, args ...any) *Error   { return newErr(429, "rate_limited", format, args...) }

// notFound maps store.ErrNotFound to a 404 for what, passing other errors on.
func notFound(err error, what string) error {
	if errors.Is(err, store.ErrNotFound) {
		return NotFound(what)
	}
	return err
}

// ----------------------------------------------------------------- helpers

func newID() string {
	id, err := uuid.NewV7()
	if err != nil {
		return uuid.NewString()
	}
	return id.String()
}

// randomToken returns n random bytes, base64url-encoded without padding.
func randomToken(n int) string {
	b := make([]byte, n)
	if _, err := rand.Read(b); err != nil {
		panic(err)
	}
	return base64.RawURLEncoding.EncodeToString(b)
}

// hashToken hashes a high-entropy token for storage.
func hashToken(token string) string {
	sum := sha256.Sum256([]byte(token))
	return hex.EncodeToString(sum[:])
}

// humanCode returns a code like "7KQ2M-X9HTR" with that many groups of five
// characters, about 24 bits each (Crockford base32, no 0/O/1/I/L/U).
func humanCode(groups int) string {
	const alphabet = "23456789ABCDEFGHJKMNPQRSTVWXYZ"
	b := make([]byte, 5*groups)
	if _, err := rand.Read(b); err != nil {
		panic(err)
	}
	out := make([]byte, 0, 6*groups)
	for i, c := range b {
		if i > 0 && i%5 == 0 {
			out = append(out, '-')
		}
		out = append(out, alphabet[int(c)%len(alphabet)])
	}
	return string(out)
}

func ptr[T any](v T) *T { return &v }

func deref[T any](p *T) T {
	var zero T
	if p == nil {
		return zero
	}
	return *p
}

// tenantCipher returns the secret cipher of a tenant.
func (a *App) tenantCipher(t *store.Tenant) (*secrets.TenantCipher, error) {
	return a.Keys.Tenant(t.ID, t.DataKey)
}

func (a *App) tenantCipherByID(ctx context.Context, tenantID string) (*secrets.TenantCipher, error) {
	t, err := a.Store.GetTenant(ctx, tenantID)
	if err != nil {
		return nil, err
	}
	return a.tenantCipher(t)
}
