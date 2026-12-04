package main

import (
	"encoding/json"
	"net"
	"net/http"
	"net/http/httptest"
	"reflect"
	"slices"
	"testing"
	"time"
)

func requireFields(t *testing.T, object map[string]any, expected ...string) {
	t.Helper()
	actual := make([]string, 0, len(object))
	for key := range object {
		actual = append(actual, key)
	}
	slices.Sort(actual)
	slices.Sort(expected)
	if !slices.Equal(actual, expected) {
		t.Fatalf("public fields = %v, want %v", actual, expected)
	}
}

func TestSpectatorSnapshotPublicFields(t *testing.T) {
	now := time.Date(2026, 11, 27, 16, 24, 12, 0, time.UTC)
	w := httptest.NewRecorder()
	spectatorHandler(func() time.Time { return now }, nil).ServeHTTP(w, httptest.NewRequest(http.MethodGet, "/api/spectator", nil))
	if w.Code != http.StatusOK || w.Header().Get("Content-Type") != "application/json" {
		t.Fatalf("unexpected API response: %d", w.Code)
	}
	var snapshot map[string]any
	if err := json.Unmarshal(w.Body.Bytes(), &snapshot); err != nil {
		t.Fatal(err)
	}
	requireFields(t, snapshot, "mode", "updatedAt", "readings", "history")
	if snapshot["mode"] != "simulation" || snapshot["updatedAt"] != "2026-11-27T16:15:00Z" {
		t.Fatalf("incorrect simulation timestamp or mode: %v", snapshot)
	}
	checkReadings := func(value any) {
		t.Helper()
		readings, ok := value.(map[string]any)
		if !ok {
			t.Fatalf("expected readings object, got %T", value)
		}
		requireFields(t, readings, "airTemperatureC", "relativeHumidityPct", "waterTemperatureC", "ph", "ecMicrosiemensCm")
		for key, value := range readings {
			if _, ok := value.(float64); !ok {
				t.Errorf("reading %s is not numeric", key)
			}
		}
	}
	checkReadings(snapshot["readings"])
	history, ok := snapshot["history"].([]any)
	if !ok || len(history) != 25 {
		t.Fatalf("expected 25 hourly readings, got %v", snapshot["history"])
	}
	latest := now.Truncate(15 * time.Minute)
	for i, value := range history {
		sample, ok := value.(map[string]any)
		if !ok {
			t.Fatalf("expected sample object, got %T", value)
		}
		requireFields(t, sample, "at", "readings")
		want := latest.Add(time.Duration(i-24) * time.Hour).Format(time.RFC3339)
		if sample["at"] != want {
			t.Errorf("history[%d] time = %v, want %v", i, sample["at"], want)
		}
		checkReadings(sample["readings"])
	}
	if !reflect.DeepEqual(snapshot["readings"], history[24].(map[string]any)["readings"]) {
		t.Error("latest readings differ from the final history sample")
	}
}

func TestSpectatorRouteBoundary(t *testing.T) {
	// A live spectator still exposes the same public routes. A nil upstream
	// response is sufficient here because the live data contract is tested below.
	handler := spectatorHandler(time.Now, newLiveTelemetry(1))
	for _, path := range []string{
		"/api/v1/state", "/api/v1/commands", "/api/v1/scenario", "/api/v1/reset",
		"/api/v1/wifi-outlets", "/api/v1/outlet-link",
		"/api/v1/telemetry", "/api/v1/health", "/api/v1/openapi.json", "/api/camera", "/api/camera/2026-11-26.jpg",
		"/stream.html", "/admin", "/.local/grow-camera/daily-photo.clixml", "/site/index.html",
	} {
		for _, method := range []string{http.MethodGet, http.MethodPost} {
			w := httptest.NewRecorder()
			handler.ServeHTTP(w, httptest.NewRequest(method, path, nil))
			if w.Code != http.StatusNotFound {
				t.Errorf("%s %s returned %d, want 404", method, path, w.Code)
			}
		}
	}
	for _, path := range []string{"/", "/favicon.svg", "/spectator.css", "/spectator.js", "/chart-scale.mjs", "/api/spectator"} {
		for _, method := range []string{http.MethodGet, http.MethodHead, http.MethodPost, http.MethodOptions} {
			w := httptest.NewRecorder()
			handler.ServeHTTP(w, httptest.NewRequest(method, path, nil))
			want := http.StatusOK
			if method == http.MethodPost || method == http.MethodOptions {
				want = http.StatusMethodNotAllowed
			}
			if w.Code != want || (method == http.MethodHead && w.Body.Len() != 0) {
				t.Errorf("%s %s returned %d (%d body bytes), want %d", method, path, w.Code, w.Body.Len(), want)
			}
		}
	}
}

func TestLiveSpectatorProjection(t *testing.T) {
	const timestamp = "2026-11-28T18:05:42Z"
	const current = `{"status":"current","receivedAt":"` + timestamp + `","report":{"source":"esp32","readings":{"air":15.8,"water":14.7,"humidity":32.7,"ph":null,"ec":549.2,"private":123},"deviceId":"private"},"cameraUrl":"private"}`
	for _, test := range []struct {
		name, body, wantStatus string
		upstreamStatus         int
		wantTimestamp          bool
	}{
		{"current", current, "current", http.StatusOK, true},
		{"waiting", `{"status":"waiting","report":null}`, "waiting", http.StatusOK, false},
		{"stale", `{"status":"stale","receivedAt":"` + timestamp + `","report":{"source":"esp32","readings":{"ph":7.6}}}`, "stale", http.StatusOK, true},
		{"fixture", `{"status":"current","receivedAt":"` + timestamp + `","report":{"source":"fixture","readings":{"ph":7.6}}}`, "unavailable", http.StatusOK, false},
		{"missing field", `{"status":"current","receivedAt":"` + timestamp + `","report":{"source":"esp32","readings":{"air":1,"water":2,"humidity":3,"ph":4}}}`, "unavailable", http.StatusOK, false},
		{"invalid payload", `{"status":`, "unavailable", http.StatusOK, false},
		{"receiver error", current, "unavailable", http.StatusBadGateway, false},
		{"redirect", current, "unavailable", http.StatusFound, false},
	} {
		t.Run(test.name, func(t *testing.T) {
			upstream := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
				if r.Method != http.MethodGet || r.URL.RequestURI() != "/api/v1/telemetry" || r.Header.Get("Authorization") != "" {
					t.Errorf("unexpected upstream request: %s %s", r.Method, r.URL.RequestURI())
				}
				w.Header().Set("Location", "/private")
				w.WriteHeader(test.upstreamStatus)
				_, _ = w.Write([]byte(test.body))
			}))
			defer upstream.Close()
			port := upstream.Listener.Addr().(*net.TCPAddr).Port
			handler := spectatorHandler(time.Now, newLiveTelemetry(port))
			req := httptest.NewRequest(http.MethodGet, "/api/spectator?path=/admin", nil)
			req.Header.Set("Authorization", "Bearer public-request-header")
			w := httptest.NewRecorder()
			handler.ServeHTTP(w, req)
			if w.Code != http.StatusOK || w.Header().Get("Cache-Control") != "no-store" {
				t.Fatalf("unexpected public response: %d", w.Code)
			}
			var snapshot map[string]any
			if err := json.Unmarshal(w.Body.Bytes(), &snapshot); err != nil {
				t.Fatal(err)
			}
			requireFields(t, snapshot, "mode", "status", "updatedAt", "readings")
			if snapshot["mode"] != "live" || snapshot["status"] != test.wantStatus {
				t.Fatalf("unexpected public status: %v", snapshot)
			}
			var wantTimestamp any
			if test.wantTimestamp {
				wantTimestamp = timestamp
			}
			if snapshot["updatedAt"] != wantTimestamp {
				t.Errorf("timestamp = %v, want %v", snapshot["updatedAt"], wantTimestamp)
			}
			if test.wantStatus != "current" {
				if snapshot["readings"] != nil {
					t.Errorf("expected readings to be withheld: %v", snapshot)
				}
				return
			}
			want := map[string]any{"airTemperatureC": 15.8, "waterTemperatureC": 14.7, "relativeHumidityPct": 32.7, "ph": nil, "ecCircuitUnits": 549.2}
			if !reflect.DeepEqual(snapshot["readings"], want) {
				t.Errorf("public readings = %v, want %v", snapshot["readings"], want)
			}
		})
	}
}
