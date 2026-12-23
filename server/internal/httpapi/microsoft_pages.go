package httpapi

import (
	"html/template"
	"net/http"
	"net/url"
	"strings"

	"github.com/Jackolix/DoubleCheck/server/internal/app"
	"github.com/Jackolix/DoubleCheck/server/internal/entra"
)

// The pages for Microsoft MFA on the phone (see app/microsoft_phone.go). They
// work without scripts and without the web console.

// phoneCookie ties Microsoft's answer to the browser whose user pressed the
// button. Microsoft posts the answer from its own site, so the cookie has to
// be SameSite=None.
const phoneCookie = "dc_microsoft"

func (h *Handler) phoneRoutes(root *http.ServeMux) {
	page := func(f http.HandlerFunc) http.HandlerFunc {
		return func(w http.ResponseWriter, r *http.Request) {
			hd := w.Header()
			hd.Set("Cache-Control", "no-store")
			hd.Set("Referrer-Policy", "same-origin")
			login := entra.LoginBase
			if h.app.Entra.Base != "" {
				login = h.app.Entra.Base
			}
			// Browsers apply form-action to the redirect after the form too.
			hd.Set("Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'; frame-ancestors 'none'; base-uri 'none'; form-action 'self' "+login)
			if err := h.limits.allow("microsoftPhone", info(r.Context()).IP); err != nil {
				showPhone(w, http.StatusTooManyRequests, (&app.MicrosoftPhonePage{Title: "Too many requests", Text: "Wait a minute and try again."}))
				return
			}
			f(w, r)
		}
	}
	root.HandleFunc("GET "+app.MicrosoftPhonePath+"{token}", page(func(w http.ResponseWriter, r *http.Request) {
		showPhone(w, http.StatusOK, h.app.OpenMicrosoftPhone(r.PathValue("token")))
	}))
	root.HandleFunc("POST "+app.MicrosoftPhonePath+"{token}", page(func(w http.ResponseWriter, r *http.Request) {
		token := r.PathValue("token")
		if !sameOrigin(r, info(r.Context()).Host, h.app.Cfg.PublicURL) {
			// Another site pressed the button. Show the page: the user decides.
			showPhone(w, http.StatusForbidden, h.app.OpenMicrosoftPhone(token))
			return
		}
		r.Body = http.MaxBytesReader(w, r.Body, 4<<10)
		location, browser, ok := h.app.BeginMicrosoftPhone(token, r.PostFormValue("other") != "")
		if !ok {
			showPhone(w, http.StatusOK, h.app.OpenMicrosoftPhone(token))
			return
		}
		http.SetCookie(w, &http.Cookie{Name: phoneCookie, Value: browser, Path: app.MicrosoftCallbackPath, MaxAge: 600,
			HttpOnly: true, Secure: true, SameSite: http.SameSiteNoneMode})
		http.Redirect(w, r, location, http.StatusSeeOther)
	}))
	root.HandleFunc("POST "+app.MicrosoftCallbackPath, page(func(w http.ResponseWriter, r *http.Request) {
		r.Body = http.MaxBytesReader(w, r.Body, 256<<10)
		in := app.MicrosoftAnswer{State: r.PostFormValue("state"), IDToken: r.PostFormValue("id_token"),
			Error: r.PostFormValue("error"), ErrorText: r.PostFormValue("error_description")}
		if c, err := r.Cookie(phoneCookie); err == nil {
			in.Browser = c.Value
		}
		http.SetCookie(w, &http.Cookie{Name: phoneCookie, Path: app.MicrosoftCallbackPath, MaxAge: -1,
			HttpOnly: true, Secure: true, SameSite: http.SameSiteNoneMode})
		showPhone(w, http.StatusOK, h.app.FinishMicrosoftPhone(r.Context(), in))
	}))
}

// sameOrigin reports whether this server's own page sent a form. Browsers say
// where a form comes from; a request that does not is refused.
func sameOrigin(r *http.Request, host, publicURL string) bool {
	if s := r.Header.Get("Sec-Fetch-Site"); s != "" {
		return s == "same-origin"
	}
	origin := r.Header.Get("Origin")
	u, err := url.Parse(origin)
	return err == nil && u.Host != "" && (strings.EqualFold(u.Host, host) || strings.EqualFold(origin, publicURL))
}

func showPhone(w http.ResponseWriter, status int, p *app.MicrosoftPhonePage) {
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	w.WriteHeader(status)
	_ = phoneTemplate.Execute(w, p)
}

var phoneTemplate = template.Must(template.New("phone").Parse(`<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="robots" content="noindex"><title>DoubleCheck</title>
<style>
:root{color-scheme:light dark;--bg:#f4f5f7;--card:#fff;--text:#16181d;--soft:#5b616e;--line:#dfe2e8;--main:#1f5fd6;--on:#fff}
@media (prefers-color-scheme:dark){:root{--bg:#121419;--card:#1c1f26;--text:#eceef2;--soft:#a3a9b6;--line:#333843;--main:#7aa7ff;--on:#0d1526}}
*{box-sizing:border-box}
body{margin:0;min-height:100vh;display:flex;align-items:center;justify-content:center;padding:1rem;background:var(--bg);color:var(--text);font:1rem/1.5 system-ui,sans-serif}
main{width:100%;max-width:26rem;background:var(--card);border:1px solid var(--line);border-radius:.75rem;padding:1.5rem}
h1{font-size:1.375rem;line-height:1.3;margin:0 0 .75rem}
p{margin:0 0 1rem}
dl{margin:0 0 1rem;padding:.75rem 1rem;border:1px solid var(--line);border-radius:.5rem}
dt{color:var(--soft);font-size:.875rem}dd{margin:0 0 .5rem;font-weight:600;overflow-wrap:anywhere}dd:last-child{margin:0}
.soft{color:var(--soft);font-size:.875rem;overflow-wrap:anywhere}
button{width:100%;min-height:3rem;font:inherit;font-weight:600;border-radius:.5rem;border:1px solid var(--main);background:var(--main);color:var(--on);cursor:pointer}
button.second{background:none;color:var(--main);margin-top:.75rem}
form :last-child{margin-bottom:0}
</style></head><body><main>
{{if .Title}}<h1>{{.Title}}</h1><p>{{.Text}}</p>{{if .Detail}}<p class="soft">{{.Detail}}</p>{{end}}
{{else if .Test}}<h1>Test Microsoft MFA</h1><p>Sign in at Microsoft to check the settings. No computer is waiting for this.</p>
{{else}}<h1>Sign in to {{.Machine}}?</h1>
<dl><dt>Computer</dt><dd>{{.Machine}}</dd><dt>Account</dt><dd>{{.Account}}</dd></dl>
<p>Go on only if you are signing in at this computer yourself, right now. If someone sent you this link, close the page and tell your administrator.</p>
{{end}}
{{if .Token}}<form method="post" action="/m/{{.Token}}">
<button>{{if .Title}}Try again{{else}}Continue with Microsoft{{end}}</button>
{{if .Title}}<button class="second" name="other" value="1">Use another account</button>{{end}}
</form>{{end}}
</main></body></html>
`))
