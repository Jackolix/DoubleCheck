// Package httpapi exposes the app over HTTP: the REST API generated from
// api/openapi.yaml, the embedded web console, and health endpoints.
package httpapi

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"log/slog"
	"net"
	"net/http"
	"net/netip"
	"runtime/debug"
	"strconv"
	"strings"
	"time"

	"github.com/getkin/kin-openapi/openapi3"
	"github.com/getkin/kin-openapi/openapi3filter"
	"github.com/getkin/kin-openapi/routers"
	"github.com/getkin/kin-openapi/routers/gorillamux"

	"github.com/Jackolix/DoubleCheck/server/internal/api"
	"github.com/Jackolix/DoubleCheck/server/internal/app"
	"github.com/Jackolix/DoubleCheck/server/internal/store"
)

const (
	cookieName   = "dc_session"
	csrfHeader   = "X-Requested-With"
	csrfValue    = "doublecheck"
	maxBodyBytes = 1 << 20

	// Clocks, in Unix seconds. Every API response carries the server's time:
	// the server checks codes against it, so the Windows client asks a YubiKey
	// for codes at that time instead of the PC's, and the console compares it
	// with the browser's. The Windows client sends the PC's time with every
	// request, so that the console can show machines whose clock is off.
	serverTimeHeader = "X-Server-Time"
	clientTimeHeader = "X-Client-Time"
)

// Handler implements api.StrictServerInterface.
type Handler struct {
	app      *app.App
	log      *slog.Logger
	security map[string][]string // operation ID -> accepted security schemes (empty = public)
	limits   *limiters
}

var _ api.StrictServerInterface = (*Handler)(nil)

// New returns the complete HTTP handler: API, web console and health checks.
func New(a *app.App, web http.Handler) (http.Handler, error) {
	spec, err := api.GetSpec()
	if err != nil {
		return nil, err
	}
	security, err := operationSecurity(spec)
	if err != nil {
		return nil, err
	}
	h := &Handler{app: a, log: a.Log, security: security, limits: newLimiters()}

	validator, err := requestValidator(spec)
	if err != nil {
		return nil, err
	}
	apiMux := http.NewServeMux()
	strict := api.NewStrictHandlerWithOptions(h, []api.StrictMiddlewareFunc{h.authenticate},
		api.StrictHTTPServerOptions{RequestErrorHandlerFunc: h.requestError, ResponseErrorHandlerFunc: h.responseError})
	api.HandlerWithOptions(strict, api.StdHTTPServerOptions{
		BaseURL: "/api/v1", BaseRouter: apiMux, ErrorHandlerFunc: h.requestError,
	})

	root := http.NewServeMux()
	root.Handle("/api/", validator(apiMux))
	root.HandleFunc("GET /healthz", func(w http.ResponseWriter, r *http.Request) { w.Write([]byte("ok\n")) })
	root.HandleFunc("GET /readyz", func(w http.ResponseWriter, r *http.Request) {
		ctx, cancel := context.WithTimeout(r.Context(), 3*time.Second)
		defer cancel()
		if err := a.Store.Ping(ctx); err != nil {
			http.Error(w, "database unavailable", http.StatusServiceUnavailable)
			return
		}
		w.Write([]byte("ok\n"))
	})
	// For reverse proxies that issue TLS certificates on demand (Caddy "ask"):
	// only the base domain and hosts of existing tenants get a certificate.
	root.HandleFunc("GET /tls-allowed", func(w http.ResponseWriter, r *http.Request) {
		domain := strings.ToLower(strings.TrimSuffix(r.URL.Query().Get("domain"), "."))
		if base := a.Cfg.BaseDomain; base != "" && (domain == base || a.TenantFromHost(r.Context(), domain) != nil) {
			w.WriteHeader(http.StatusOK)
			return
		}
		http.NotFound(w, r)
	})
	h.phoneRoutes(root)
	root.Handle("/", web)

	return h.recoverer(h.requestInfo(securityHeaders(root))), nil
}

// operationSecurity reads the security requirements of every operation.
func operationSecurity(spec *openapi3.T) (map[string][]string, error) {
	out := map[string][]string{}
	for path, item := range spec.Paths.Map() {
		for method, op := range item.Operations() {
			if op.Security == nil {
				return nil, fmt.Errorf("%s %s must declare security (use [] for public)", method, path)
			}
			schemes := []string{}
			for _, req := range *op.Security {
				for name := range req {
					schemes = append(schemes, name)
				}
			}
			out[op.OperationID] = schemes
		}
	}
	return out, nil
}

// requestValidator checks requests against the OpenAPI schemas. Security is
// enforced separately by authenticate.
func requestValidator(spec *openapi3.T) (func(http.Handler) http.Handler, error) {
	spec.Servers = openapi3.Servers{{URL: "/api/v1"}}
	router, err := gorillamux.NewRouter(spec)
	if err != nil {
		return nil, err
	}
	opts := &openapi3filter.Options{
		AuthenticationFunc: func(context.Context, *openapi3filter.AuthenticationInput) error { return nil },
		MultiError:         false,
	}
	return func(next http.Handler) http.Handler {
		return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
			route, params, err := router.FindRoute(r)
			if err != nil {
				if errors.Is(err, routers.ErrMethodNotAllowed) {
					writeError(w, http.StatusMethodNotAllowed, "method_not_allowed", "method not allowed")
				} else {
					writeError(w, http.StatusNotFound, "not_found", "no such API endpoint")
				}
				return
			}
			r.Body = http.MaxBytesReader(w, r.Body, maxBodyBytes)
			in := &openapi3filter.RequestValidationInput{Request: r, PathParams: params, Route: route, Options: opts}
			if err := openapi3filter.ValidateRequest(r.Context(), in); err != nil {
				writeError(w, http.StatusBadRequest, "invalid_request", validationMessage(err))
				return
			}
			next.ServeHTTP(w, r)
		})
	}, nil
}

func validationMessage(err error) string {
	var re *openapi3filter.RequestError
	if errors.As(err, &re) {
		var se *openapi3.SchemaError
		if errors.As(re.Err, &se) {
			field := strings.Join(se.JSONPointer(), ".")
			if field != "" {
				return field + ": " + se.Reason
			}
			return se.Reason
		}
		if re.Parameter != nil {
			return "parameter " + re.Parameter.Name + ": " + re.Err.Error()
		}
		if re.Err != nil {
			return re.Err.Error()
		}
	}
	return "the request does not match the API schema"
}

// ------------------------------------------------------------ middleware

type ctxKey int

const (
	infoKey ctxKey = iota
	adminKey
	machineKey
)

type reqInfo struct {
	IP, Host, UserAgent string
	Cookie              string
	Request             *http.Request
	Writer              http.ResponseWriter
}

func info(ctx context.Context) *reqInfo {
	if v, ok := ctx.Value(infoKey).(*reqInfo); ok {
		return v
	}
	return &reqInfo{}
}

func adminFrom(ctx context.Context) *app.AdminSession {
	s, _ := ctx.Value(adminKey).(*app.AdminSession)
	return s
}

func machineFrom(ctx context.Context) *app.MachineSession {
	s, _ := ctx.Value(machineKey).(*app.MachineSession)
	return s
}

// actor returns the audit actor of the signed-in admin.
func actor(ctx context.Context) app.Actor {
	return adminFrom(ctx).Actor(info(ctx).IP)
}

func (h *Handler) requestInfo(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		ri := &reqInfo{IP: clientIP(r, h.app.Cfg.TrustedProxies), Host: r.Host, UserAgent: r.UserAgent(), Request: r, Writer: w}
		if c, err := r.Cookie(cookieName); err == nil {
			ri.Cookie = c.Value
		}
		if len(h.app.Cfg.TrustedProxies) > 0 && ri.IP != remoteIP(r) {
			if fh := r.Header.Get("X-Forwarded-Host"); fh != "" {
				ri.Host = fh
			}
		}
		if strings.HasPrefix(r.URL.Path, "/api/") {
			w.Header().Set(serverTimeHeader, strconv.FormatInt(h.app.Now().Unix(), 10))
		}
		start := time.Now()
		sw := &statusWriter{ResponseWriter: w, status: 200}
		ri.Writer = sw
		next.ServeHTTP(sw, r.WithContext(context.WithValue(r.Context(), infoKey, ri)))
		if strings.HasPrefix(r.URL.Path, "/api/") {
			h.log.Debug("request", "method", r.Method, "path", r.URL.Path, "status", sw.status,
				"duration", time.Since(start).Round(time.Millisecond), "ip", ri.IP)
		}
	})
}

type statusWriter struct {
	http.ResponseWriter
	status int
}

func (w *statusWriter) WriteHeader(code int) {
	w.status = code
	w.ResponseWriter.WriteHeader(code)
}

func (w *statusWriter) Unwrap() http.ResponseWriter { return w.ResponseWriter }

func remoteIP(r *http.Request) string {
	host, _, err := net.SplitHostPort(r.RemoteAddr)
	if err != nil {
		return r.RemoteAddr
	}
	return host
}

// clientIP returns the caller's address, trusting X-Forwarded-For only when
// the connection comes from a configured proxy.
func clientIP(r *http.Request, trusted []netip.Prefix) string {
	ip := remoteIP(r)
	if len(trusted) == 0 {
		return ip
	}
	isTrusted := func(s string) bool {
		a, err := netip.ParseAddr(strings.TrimSpace(s))
		if err != nil {
			return false
		}
		for _, p := range trusted {
			if p.Contains(a.Unmap()) {
				return true
			}
		}
		return false
	}
	if !isTrusted(ip) {
		return ip
	}
	hops := strings.Split(r.Header.Get("X-Forwarded-For"), ",")
	for i := len(hops) - 1; i >= 0; i-- {
		hop := strings.TrimSpace(hops[i])
		if hop != "" && !isTrusted(hop) {
			return hop
		}
	}
	return ip
}

func securityHeaders(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		hd := w.Header()
		hd.Set("X-Content-Type-Options", "nosniff")
		hd.Set("X-Frame-Options", "DENY")
		hd.Set("Referrer-Policy", "same-origin")
		hd.Set("Content-Security-Policy", "default-src 'self'; img-src 'self' data:; style-src 'self' 'unsafe-inline'; "+
			"script-src 'self'; connect-src 'self'; font-src 'self' data:; frame-ancestors 'none'; base-uri 'none'; form-action 'self'")
		if strings.HasPrefix(r.URL.Path, "/api/") {
			hd.Set("Cache-Control", "no-store")
		}
		next.ServeHTTP(w, r)
	})
}

func (h *Handler) recoverer(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		defer func() {
			if p := recover(); p != nil {
				if p == http.ErrAbortHandler {
					panic(p)
				}
				h.log.Error("panic", "err", p, "path", r.URL.Path, "stack", string(debug.Stack()))
				writeError(w, http.StatusInternalServerError, "internal", "internal server error")
			}
		}()
		next.ServeHTTP(w, r)
	})
}

// authenticate enforces the security schemes declared for each operation.
func (h *Handler) authenticate(f api.StrictHandlerFunc, operationID string) api.StrictHandlerFunc {
	return func(ctx context.Context, w http.ResponseWriter, r *http.Request, request any) (any, error) {
		schemes, ok := h.security[operationID]
		if !ok {
			return nil, fmt.Errorf("operation %s has no security definition", operationID)
		}
		ri := info(ctx)
		if err := h.limits.allow(operationID, ri.IP); err != nil {
			return nil, err
		}
		if len(schemes) == 0 {
			return f(ctx, w, r, request)
		}
		var lastErr error = app.Unauthorized("sign in to continue")
		for _, scheme := range schemes {
			switch scheme {
			case "machineToken":
				token, ok := strings.CutPrefix(r.Header.Get("Authorization"), "Bearer ")
				if !ok {
					continue
				}
				ms, err := h.app.AuthenticateMachine(ctx, token)
				if err != nil {
					lastErr = err
					continue
				}
				if err := h.limits.allowMachine(operationID, ms.Machine.ID); err != nil {
					return nil, err
				}
				if t, err := strconv.ParseInt(r.Header.Get(clientTimeHeader), 10, 64); err == nil {
					h.app.ReportMachineClock(ctx, ms, t)
				}
				return f(context.WithValue(ctx, machineKey, ms), w, r, request)
			case "adminSession", "platformSession", "accountSession":
				s, err := h.app.Authenticate(ctx, ri.Cookie)
				if err != nil {
					lastErr = err
					continue
				}
				// adminSession: a tenant is open (always in single mode);
				// platformSession: a platform administrator, whichever
				// tenant is open; accountSession: anyone signed in.
				if (scheme == "adminSession" && !s.InTenant()) || (scheme == "platformSession" && !s.IsPlatform()) {
					lastErr = app.Forbidden("this action is not available to your account")
					if scheme == "adminSession" {
						lastErr = app.Forbidden("open a tenant first")
					}
					continue
				}
				// Cookies are sent automatically by browsers, so require a
				// header that cross-site forms cannot set.
				if r.Method != http.MethodGet && r.Header.Get(csrfHeader) != csrfValue {
					return nil, app.Forbidden("missing %s header", csrfHeader)
				}
				return f(context.WithValue(ctx, adminKey, s), w, r, request)
			}
		}
		return nil, lastErr
	}
}

// ---------------------------------------------------------------- errors

func (h *Handler) requestError(w http.ResponseWriter, r *http.Request, err error) {
	var mbe *http.MaxBytesError
	if errors.As(err, &mbe) {
		writeError(w, http.StatusRequestEntityTooLarge, "too_large", "request body too large")
		return
	}
	// IDs are UUIDs: one in the path that is not names nothing, like an
	// unknown ID. It never reaches the database, where PostgreSQL (UUID
	// columns) would fail the query and SQLite (TEXT) would find no row.
	var pe *api.InvalidParamFormatError
	if errors.As(err, &pe) && r.PathValue(pe.ParamName) != "" {
		writeError(w, http.StatusNotFound, "not_found", "not found")
		return
	}
	writeError(w, http.StatusBadRequest, "invalid_request", err.Error())
}

func (h *Handler) responseError(w http.ResponseWriter, r *http.Request, err error) {
	var ae *app.Error
	switch {
	case errors.As(err, &ae):
		if ae.Status == http.StatusTooManyRequests {
			w.Header().Set("Retry-After", "60")
		}
		writeError(w, ae.Status, ae.Code, ae.Message)
	case errors.Is(err, store.ErrNotFound):
		writeError(w, http.StatusNotFound, "not_found", "not found")
	case errors.Is(err, store.ErrConflict):
		writeError(w, http.StatusConflict, "conflict", "already exists")
	case errors.Is(err, context.Canceled):
		// client went away
	default:
		h.log.Error("request failed", "method", r.Method, "path", r.URL.Path, "err", err)
		writeError(w, http.StatusInternalServerError, "internal", "internal server error")
	}
}

func writeError(w http.ResponseWriter, status int, code, msg string) {
	w.Header().Set("Content-Type", "application/json")
	w.WriteHeader(status)
	var body api.Error
	body.Error.Code, body.Error.Message = code, msg
	_ = json.NewEncoder(w).Encode(body)
}
