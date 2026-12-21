package httpapi

import (
	"context"
	"encoding/json"
	"net/http"

	"github.com/Jackolix/DoubleCheck/server/internal/api"
	"github.com/Jackolix/DoubleCheck/server/internal/app"
	"github.com/Jackolix/DoubleCheck/server/internal/config"
)

// withCookie writes a JSON body and sets (or clears) the session cookie.
type withCookie struct {
	status int
	body   any
	cookie *http.Cookie
}

func (r withCookie) visit(w http.ResponseWriter) error {
	if r.cookie != nil {
		http.SetCookie(w, r.cookie)
	}
	if r.body == nil {
		w.WriteHeader(r.status)
		return nil
	}
	w.Header().Set("Content-Type", "application/json")
	w.WriteHeader(r.status)
	return json.NewEncoder(w).Encode(r.body)
}

func (r withCookie) VisitLoginResponse(w http.ResponseWriter) error    { return r.visit(w) }
func (r withCookie) VisitLoginMfaResponse(w http.ResponseWriter) error { return r.visit(w) }
func (r withCookie) VisitLogoutResponse(w http.ResponseWriter) error   { return r.visit(w) }
func (r withCookie) VisitRunSetupResponse(w http.ResponseWriter) error { return r.visit(w) }

func (h *Handler) sessionCookie(token string) *http.Cookie {
	return &http.Cookie{Name: cookieName, Value: token, Path: "/", HttpOnly: true, Secure: h.app.Cfg.SecureCookies(),
		SameSite: http.SameSiteStrictMode, MaxAge: 7 * 24 * 3600}
}

func (h *Handler) clearCookie() *http.Cookie {
	return &http.Cookie{Name: cookieName, Value: "", Path: "/", HttpOnly: true, Secure: h.app.Cfg.SecureCookies(),
		SameSite: http.SameSiteStrictMode, MaxAge: -1}
}

func (h *Handler) GetMeta(ctx context.Context, _ api.GetMetaRequestObject) (api.GetMetaResponseObject, error) {
	required, err := h.app.SetupRequired(ctx)
	if err != nil {
		return nil, err
	}
	m := api.Meta{Mode: api.DeploymentMode(h.app.Mode()), Version: app.Version, SetupRequired: required}
	m.Features.DirectorySyncLdap = h.app.Mode() == config.ModeSingle
	if h.app.Mode() == config.ModeMulti && h.app.Cfg.BaseDomain != "" {
		m.BaseDomain = ptr(h.app.Cfg.BaseDomain)
	}
	if t := h.app.TenantFromHost(ctx, info(ctx).Host); t != nil {
		m.Tenant = &api.TenantRef{Id: t.ID, Slug: t.Slug, Name: t.Name}
	}
	return api.GetMeta200JSONResponse(m), nil
}

func (h *Handler) RunSetup(ctx context.Context, req api.RunSetupRequestObject) (api.RunSetupResponseObject, error) {
	ri := info(ctx)
	b := req.Body
	token, s, err := h.app.RunSetup(ctx, app.SetupInput{SetupToken: b.SetupToken, Email: string(b.Email), Name: b.Name,
		Password: b.Password, OrganizationName: deref(b.OrganizationName)}, ri.IP, ri.UserAgent)
	if err != nil {
		return nil, err
	}
	me, err := h.toMe(ctx, s)
	if err != nil {
		return nil, err
	}
	return withCookie{status: http.StatusCreated, body: me, cookie: h.sessionCookie(token)}, nil
}

func (h *Handler) Login(ctx context.Context, req api.LoginRequestObject) (api.LoginResponseObject, error) {
	ri := info(ctx)
	token, s, mfa, err := h.app.Login(ctx, app.LoginInput{Email: req.Body.Email, Password: req.Body.Password,
		TenantSlug: deref(req.Body.Tenant), HostTenant: h.app.TenantFromHost(ctx, ri.Host), IP: ri.IP, UserAgent: ri.UserAgent})
	if err != nil {
		return nil, err
	}
	resp := api.LoginResponse{Status: api.Ok}
	if mfa {
		resp.Status = api.MfaRequired
	} else {
		me, err := h.toMe(ctx, s)
		if err != nil {
			return nil, err
		}
		resp.Me = &me
	}
	return withCookie{status: http.StatusOK, body: resp, cookie: h.sessionCookie(token)}, nil
}

func (h *Handler) LoginMfa(ctx context.Context, req api.LoginMfaRequestObject) (api.LoginMfaResponseObject, error) {
	ri := info(ctx)
	s, err := h.app.LoginMFA(ctx, ri.Cookie, req.Body.Code, ri.IP)
	if err != nil {
		return nil, err
	}
	me, err := h.toMe(ctx, s)
	if err != nil {
		return nil, err
	}
	return withCookie{status: http.StatusOK, body: me}, nil
}

func (h *Handler) Logout(ctx context.Context, _ api.LogoutRequestObject) (api.LogoutResponseObject, error) {
	if err := h.app.Logout(ctx, adminFrom(ctx)); err != nil {
		return nil, err
	}
	return withCookie{status: http.StatusNoContent, cookie: h.clearCookie()}, nil
}

func (h *Handler) GetMe(ctx context.Context, _ api.GetMeRequestObject) (api.GetMeResponseObject, error) {
	me, err := h.toMe(ctx, adminFrom(ctx))
	if err != nil {
		return nil, err
	}
	return api.GetMe200JSONResponse(me), nil
}

func (h *Handler) OpenTenant(ctx context.Context, req api.OpenTenantRequestObject) (api.OpenTenantResponseObject, error) {
	id := ""
	if req.Body.TenantId != nil {
		id = req.Body.TenantId.String()
	}
	s, err := h.app.OpenTenant(ctx, adminFrom(ctx), id, info(ctx).IP)
	if err != nil {
		return nil, err
	}
	me, err := h.toMe(ctx, s)
	if err != nil {
		return nil, err
	}
	return api.OpenTenant200JSONResponse(me), nil
}

func (h *Handler) ChangePassword(ctx context.Context, req api.ChangePasswordRequestObject) (api.ChangePasswordResponseObject, error) {
	err := h.app.ChangePassword(ctx, adminFrom(ctx), req.Body.CurrentPassword, req.Body.NewPassword, info(ctx).IP)
	if err != nil {
		return nil, err
	}
	return api.ChangePassword204Response{}, nil
}

func (h *Handler) BeginAdminMfaSetup(ctx context.Context, _ api.BeginAdminMfaSetupRequestObject) (api.BeginAdminMfaSetupResponseObject, error) {
	s, err := h.app.BeginAdminMFA(ctx, adminFrom(ctx))
	if err != nil {
		return nil, err
	}
	return api.BeginAdminMfaSetup200JSONResponse{Secret: s.Secret, OtpauthUri: s.URI, QrCodeImage: s.QR}, nil
}

func (h *Handler) EnableAdminMfa(ctx context.Context, req api.EnableAdminMfaRequestObject) (api.EnableAdminMfaResponseObject, error) {
	if err := h.app.EnableAdminMFA(ctx, adminFrom(ctx), req.Body.Code, info(ctx).IP); err != nil {
		return nil, err
	}
	return api.EnableAdminMfa204Response{}, nil
}

func (h *Handler) DisableAdminMfa(ctx context.Context, req api.DisableAdminMfaRequestObject) (api.DisableAdminMfaResponseObject, error) {
	if err := h.app.DisableAdminMFA(ctx, adminFrom(ctx), req.Body.Password, info(ctx).IP); err != nil {
		return nil, err
	}
	return api.DisableAdminMfa204Response{}, nil
}
