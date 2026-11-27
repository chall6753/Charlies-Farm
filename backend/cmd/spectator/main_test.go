package main

import (
	"encoding/json"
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
	spectatorHandler(func() time.Time { return now }).ServeHTTP(w, httptest.NewRequest(http.MethodGet, "/api/spectator", nil))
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
	handler := spectatorHandler(time.Now)
	for _, path := range []string{
		"/api/v1/state", "/api/v1/commands", "/api/v1/scenario", "/api/v1/reset",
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
	for _, path := range []string{"/", "/spectator.css", "/spectator.js", "/api/spectator"} {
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
