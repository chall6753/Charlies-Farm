package httpapi

import (
	"encoding/json"
	"net/http/httptest"
	"os"
	"strings"
	"testing"
	"time"
)

func TestSavedTelemetrySurvivesRestart(t *testing.T) {
	now := time.Date(2026, 11, 29, 23, 59, 35, 0, time.UTC)
	dir := t.TempDir()
	feed, err := NewTelemetry(dir, now)
	if err != nil {
		t.Fatal(err)
	}
	const path = "/api/v1/telemetry"
	const sample = `{"source":"esp32","readings":{"ph":6.25,"ec":null,"water":20,"air":21,"humidity":50}}`
	const token = "test-receiver-token"
	receiver := feed.Receiver(token, func() time.Time { return now })
	post := func(payload string) {
		r := httptest.NewRequest("POST", path, strings.NewReader(payload))
		r.Header.Set("Content-Type", "application/json")
		r.Header.Set("Authorization", "Bearer "+token)
		w := httptest.NewRecorder()
		receiver.ServeHTTP(w, r)
		if w.Code != 204 {
			t.Fatalf("ingestion returned %d: %s", w.Code, w.Body)
		}
	}

	post(sample)
	now = now.Add(5 * time.Second)
	post(strings.Replace(sample, "6.25", "6.30", 1))
	post(strings.Replace(sample, "esp32", "fixture", 1))
	if got := feed.history.view(now); len(got) != 1 || *got[0].Readings["ph"] != 6.25 {
		t.Fatalf("expected one real record in its minute, got %v", got)
	}

	now = now.Add(time.Minute)
	post(strings.Replace(sample, "esp32", "fixture", 1))
	post(strings.Replace(sample, "6.25", "6.40", 1))
	// Simulate the last write having been interrupted. The next append must
	// leave the partial line isolated from subsequent valid samples.
	file, err := os.OpenFile(feed.history.path(now), os.O_APPEND|os.O_WRONLY, 0600)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := file.WriteString(`{"at":`); err != nil {
		t.Fatal(err)
	}
	if err := file.Close(); err != nil {
		t.Fatal(err)
	}
	now = now.Add(time.Minute)
	post(strings.Replace(sample, "6.25", "6.50", 1))

	reopened, err := NewTelemetry(dir, now)
	if err != nil {
		t.Fatal(err)
	}
	if reopened.view(now).Status != "waiting" {
		t.Fatal("stored samples must not appear as a fresh device report")
	}
	r := httptest.NewRequest("GET", "http://127.0.0.1"+path+"?history=24h", nil)
	w := httptest.NewRecorder()
	Handler{Telemetry: reopened, Now: func() time.Time { return now }}.ServeHTTP(w, r)
	var records []telemetrySample
	if w.Code != 200 || json.Unmarshal(w.Body.Bytes(), &records) != nil ||
		len(records) != 3 || *records[2].Readings["ph"] != 6.50 || records[2].Readings["ec"] != nil {
		t.Fatalf("unexpected archive response %d: %s", w.Code, w.Body)
	}

	r = httptest.NewRequest("GET", path+"?history=24h", nil)
	w = httptest.NewRecorder()
	reopened.Receiver(token, time.Now).ServeHTTP(w, r)
	if w.Code != 405 {
		t.Fatalf("device listener returned history status %d", w.Code)
	}

	now = now.Add(24 * time.Hour)
	if got := reopened.history.view(now); len(got) != 1 || *got[0].Readings["ph"] != 6.50 {
		t.Fatalf("expected only the last 24 hours, got %v", got)
	}
}
