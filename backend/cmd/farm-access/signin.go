package main

import (
	"crypto/rand"
	_ "embed"
	"encoding/json"
	"html/template"
	"net/http"
	"net/url"
)

//go:embed signin.html
var signInHTML string
var signInTemplate = template.Must(template.New("sign-in").Parse(signInHTML))

type adminDestination struct{ Key, Label, Path string }

// Only these local, read-only page destinations can follow a sign-in.
var adminPages = map[string]adminDestination{
	"overview":    {"overview", "Farm overview", "/?view=telemetry"},
	"grows":       {"grows", "Grow tracker", "/?view=grows"},
	"outlets":     {"outlets", "Outlet controls", "/?view=wifi-outlets"},
	"rules":       {"rules", "System rules", "/?view=telemetry&tab=rules"},
	"camera":      {"camera", "Grow camera", "/?view=camera"},
	"camera-live": {"camera-live", "Live camera", "/?view=camera&live=1"},
}

func signInDestination(key string) adminDestination {
	if page, ok := adminPages[key]; ok {
		return page
	}
	return adminPages["overview"]
}

func requestedAdminPage(query url.Values) adminDestination {
	switch query.Get("view") {
	case "grows":
		return adminPages["grows"]
	case "wifi-outlets":
		return adminPages["outlets"]
	case "telemetry":
		if query.Get("tab") == "rules" {
			return adminPages["rules"]
		}
	case "camera":
		if query.Get("live") == "1" {
			return adminPages["camera-live"]
		}
		return adminPages["camera"]
	}
	return adminPages["overview"]
}

func signInResponse(w http.ResponseWriter, r *http.Request, status int, dest adminDestination, message string) {
	if r.Method == http.MethodPost && r.Header.Get("Accept") == "application/json" {
		w.Header().Set("Content-Type", "application/json")
		w.WriteHeader(status)
		if status == http.StatusOK {
			_ = json.NewEncoder(w).Encode(map[string]string{"destination": dest.Path})
		} else {
			_ = json.NewEncoder(w).Encode(map[string]string{"message": message})
		}
		return
	}
	if r.Method == http.MethodPost && status == http.StatusOK {
		http.Redirect(w, r, dest.Path, http.StatusSeeOther)
		return
	}
	nonce := rand.Text()
	w.Header().Set("Content-Security-Policy", "default-src 'none'; style-src 'nonce-"+nonce+"'; script-src 'nonce-"+nonce+"'; connect-src 'self'; form-action 'self'; frame-ancestors 'none'; base-uri 'none'")
	w.Header().Set("Content-Type", "text/html; charset=utf-8")
	w.WriteHeader(status)
	_ = signInTemplate.Execute(w, struct {
		Nonce, Message string
		Destination    adminDestination
	}{nonce, message, dest})
}
