package httpapi

import (
	"charlies-farm/simulator/api"
	"charlies-farm/simulator/internal/grows"
	"charlies-farm/simulator/internal/sim"
	"encoding/json"
	"net/http/httptest"
	"strings"
	"testing"
	"time"
)

func TestAPIContractAndBoundary(t *testing.T) {
	now := time.Date(2026, 11, 19, 12, 0, 0, 0, time.UTC)
	h := Handler{Engine: sim.New(now), Now: func() time.Time { return now }, Grows: &grows.Store{Directory: t.TempDir()}}
	call := func(method, path, body, origin string) *httptest.ResponseRecorder {
		r := httptest.NewRequest(method, path, strings.NewReader(body))
		r.Host = "127.0.0.1:8080"
		r.Header.Set("Content-Type", "application/json")
		r.Header.Set("Origin", origin)
		w := httptest.NewRecorder()
		h.ServeHTTP(w, r)
		return w
	}
	if w := call("GET", "/api/v1/state", "", ""); w.Code != 200 || !strings.Contains(w.Body.String(), `"enabled":false`) || !strings.Contains(w.Body.String(), `"mode":"simulation"`) {
		t.Fatal(w.Body.String())
	}
	var contract map[string]any
	if err := json.Unmarshal(api.OpenAPI, &contract); err != nil {
		t.Fatal(err)
	}
	for path := range contract["paths"].(map[string]any) {
		method := "GET"
		body := ""
		if path == "/api/v1/commands" {
			method = "POST"
			body = `{"requestId":"connect-01","action":"connect"}`
		} else if path == "/api/v1/scenario" {
			method = "POST"
			body = `{"id":"normal"}`
		} else if path == "/api/v1/reset" {
			method = "POST"
			body = `{}`
		}
		if w := call(method, path, body, ""); w.Code >= 300 {
			t.Fatalf("contract path %s: %s", path, w.Body.String())
		}
	}
	for _, body := range []string{`{"requestId":"test-0001","action":"dose"}`, `{"requestId":"test-0002","action":"connect","live":true}`, `{"enabled":true}`, `{} {}`, strings.Repeat("x", 5000)} {
		if w := call("POST", "/api/v1/commands", body, ""); w.Code != 400 {
			t.Fatalf("unsafe/invalid body: %d", w.Code)
		}
	}
	if w := call("POST", "/api/v1/reset", `{}`, "https://other.example"); w.Code != 403 {
		t.Fatal("foreign origin allowed")
	}
	if w := call("GET", "/api/v1/reset", "", ""); w.Code != 405 {
		t.Fatal("mutating GET allowed")
	}
	if w := call("POST", "/api/v1/dosing/enable", `{}`, ""); w.Code != 404 {
		t.Fatal("dosing endpoint exists")
	}
	if w := call("POST", "/api/v1/reset", "null", ""); w.Code != 400 {
		t.Fatal("null is not a JSON object")
	}
	r := httptest.NewRequest("POST", "/api/v1/reset", strings.NewReader(`{}`))
	r.Host = "evil.example"
	w := httptest.NewRecorder()
	h.ServeHTTP(w, r)
	if w.Code != 403 {
		t.Fatal("foreign Host accepted")
	}
	r = httptest.NewRequest("POST", "/api/v1/reset", strings.NewReader(`{}`))
	r.Host = "localhost:8080"
	w = httptest.NewRecorder()
	h.ServeHTTP(w, r)
	if w.Code != 415 {
		t.Fatal("non-JSON accepted")
	}
}
