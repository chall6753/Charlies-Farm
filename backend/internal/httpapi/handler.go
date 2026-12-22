// Package httpapi exposes the simulator and optional manual outlet tests.
// Both operator surfaces bind to loopback. Acceptance is separate from an ACK.
package httpapi

import (
	"bytes"
	"charlies-farm/simulator/api"
	"charlies-farm/simulator/internal/grows"
	"charlies-farm/simulator/internal/sim"
	"encoding/json"
	"io"
	"mime"
	"net"
	"net/http"
	"net/url"
	"strings"
	"time"
)

type Handler struct {
	Telemetry *Telemetry
	Outlets   *WiFiOutlets
	Engine    *sim.Engine
	Now       func() time.Time
	Static    http.Handler
	Camera    http.Handler
	Grows     *grows.Store
}

func failure(w http.ResponseWriter, status int, code, message string) {
	respond(w, status, map[string]any{"error": map[string]string{"code": code, "message": message}})
}
func respond(w http.ResponseWriter, status int, body any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(body)
}
func localHost(host string) bool {
	if name, _, err := net.SplitHostPort(host); err == nil {
		host = name
	}
	return host == "127.0.0.1" || host == "localhost" || host == "[::1]" || host == "::1"
}

// Strict JSON rejects unknown fields (including any proposed live/dosing switch),
// oversized input and trailing JSON. No cookie/session authorization is implied.
func body(w http.ResponseWriter, r *http.Request, target any) bool {
	media, _, err := mime.ParseMediaType(r.Header.Get("Content-Type"))
	if err != nil || media != "application/json" {
		failure(w, 415, "content_type", "Send application/json.")
		return false
	}
	r.Body = http.MaxBytesReader(w, r.Body, 4096)
	payload, readErr := io.ReadAll(r.Body)
	if readErr != nil || !bytes.HasPrefix(bytes.TrimSpace(payload), []byte("{")) {
		failure(w, 400, "invalid_json", "Send one JSON object, at most 4096 bytes.")
		return false
	}
	d := json.NewDecoder(bytes.NewReader(payload))
	d.DisallowUnknownFields()
	if d.Decode(target) != nil {
		failure(w, 400, "invalid_json", "Invalid JSON, unknown fields or body too large.")
		return false
	}
	if d.Decode(new(any)) != io.EOF {
		failure(w, 400, "invalid_json", "Send exactly one JSON object.")
		return false
	}
	return true
}

func (h Handler) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("X-Content-Type-Options", "nosniff")
	// Loopback binding plus Host/Origin checks prevent an unrelated website from
	// silently operating this local demo. This is not production authentication.
	if !localHost(r.Host) {
		failure(w, 403, "host_rejected", "This simulator accepts loopback hosts only.")
		return
	}
	if h.Camera != nil && (r.URL.Path == "/api/camera" || strings.HasPrefix(r.URL.Path, "/api/camera/")) {
		h.Camera.ServeHTTP(w, r)
		return
	}
	if !strings.HasPrefix(r.URL.Path, "/api/") {
		if r.Method != "GET" && r.Method != "HEAD" {
			failure(w, 405, "method_not_allowed", "Use GET.")
			return
		}
		if h.Static != nil {
			h.Static.ServeHTTP(w, r)
		} else {
			failure(w, 503, "dashboard_missing", "Build dashboard first; the API is available at /api/v1/state.")
		}
		return
	}
	method := "GET"
	switch r.URL.Path {
	case grows.Path:
		if h.Grows == nil {
			failure(w, 503, "disabled", "Grow journal unavailable.")
			return
		}
		h.Grows.ServeHTTP(w, r)
		return
	case wifiOutletAdmin:
		if r.URL.Query().Get("activity") == "pump-history" {
			h.Outlets.adminPumpHistory(w, r)
			return
		}
		if r.URL.Query().Get("activity") == "dosing" {
			h.Outlets.adminActivity(w, r)
			return
		}
		if r.URL.Query().Get("settings") == "rules" {
			h.Outlets.adminRules(w, r, h.Now())
			return
		}
		h.Outlets.admin(w, r, h.Now())
		return
	case "/api/v1/telemetry", "/api/v1/health", "/api/v1/state", "/api/v1/openapi.json":
	case "/api/v1/commands", "/api/v1/scenario", "/api/v1/reset":
		method = "POST"
	default:
		failure(w, 404, "not_found", "Unknown API route.")
		return
	}
	if r.Method != method {
		w.Header().Set("Allow", method)
		failure(w, 405, "method_not_allowed", "Use "+method+".")
		return
	}
	if r.Method == "POST" && r.Header.Get("Origin") != "" {
		origin, err := url.Parse(r.Header.Get("Origin"))
		if err != nil || origin.Scheme != "http" || !localHost(origin.Host) ||
			(origin.Host != r.Host && origin.Host != "127.0.0.1:5173" && origin.Host != "localhost:5173") {
			failure(w, 403, "origin_rejected", "Cross-origin mutations are disabled.")
			return
		}
	}
	switch r.URL.Path {
	case "/api/v1/telemetry":
		if r.URL.Query().Get("history") == "24h" {
			if h.Telemetry == nil || h.Telemetry.history == nil {
				failure(w, 404, "history_disabled", "Saved telemetry history is disabled.")
				return
			}
			respond(w, 200, h.Telemetry.history.view(h.Now()))
			return
		}
		respond(w, 200, h.Telemetry.view(h.Now()))
	case "/api/v1/health":
		respond(w, 200, map[string]any{"status": "ok", "mode": "simulation", "dosingEnabled": false, "hardwareConnected": false})
	case "/api/v1/openapi.json":
		w.Header().Set("Content-Type", "application/json")
		w.Header().Set("Cache-Control", "no-store")
		_, _ = w.Write(api.OpenAPI)
	case "/api/v1/state":
		respond(w, 200, h.Engine.View(h.Now()))
	case "/api/v1/commands":
		var command sim.Command
		if !body(w, r, &command) {
			return
		}
		receipt, err := h.Engine.Command(command, h.Now())
		if err != nil {
			failure(w, err.Status, err.Code, err.Message)
			return
		}
		respond(w, 202, receipt)
	case "/api/v1/scenario":
		var request struct {
			ID string `json:"id"`
		}
		if !body(w, r, &request) {
			return
		}
		if err := h.Engine.Scenario(request.ID, h.Now()); err != nil {
			failure(w, err.Status, err.Code, err.Message)
			return
		}
		respond(w, 200, map[string]bool{"ok": true})
	case "/api/v1/reset":
		var request struct{}
		if !body(w, r, &request) {
			return
		}
		h.Engine.Reset(h.Now())
		respond(w, 200, map[string]bool{"ok": true})
	}
}
