package httpapi

import (
	"net/http/httptest"
	"strings"
	"testing"
	"time"
)

func TestTelemetryLifecycle(t *testing.T) {
	now := time.Now()
	var feed Telemetry
	if feed.view(now).Status != "waiting" {
		t.Fatal("expected waiting")
	}
	receiver := feed.Receiver("test-receiver-token", func() time.Time { return now })
	post := func(path, token, payload string) int {
		r := httptest.NewRequest("POST", path, strings.NewReader(payload))
		r.Header.Set("Content-Type", "application/json")
		r.Header.Set("Authorization", "Bearer "+token)
		w := httptest.NewRecorder()
		receiver.ServeHTTP(w, r)
		return w.Code
	}
	const path = "/api/v1/telemetry"
	const token = "test-receiver-token"
	const sample = `{"source":"esp32","readings":{"ph":6.250,"ec":null,"water":20.000,"air":21.000,"humidity":null}}`
	if post(path, "wrong", sample) != 401 || post("/api/v1/commands", token, sample) != 404 || post(path, token, sample) != 204 {
		t.Fatal("ingestion boundary")
	}
	original := feed.view(now)
	if original.Status != "current" || original.Report.Readings["ec"] != nil || *original.Report.Readings["ph"] != 6.25 {
		t.Fatal(original)
	}
	for _, bad := range []string{strings.Replace(sample, "6.250", "15", 1), strings.Replace(sample, `"ec":null,`, "", 1), strings.Replace(sample, "esp32", "unknown", 1), strings.Replace(sample, `"ph"`, `"dose"`, 1)} {
		if post(path, token, bad) != 400 {
			t.Fatal(bad)
		}
	}
	if feed.view(now.Add(20*time.Second)).Status != "stale" {
		t.Fatal("missing stale status")
	}
	if feed.view(now).Report != original.Report {
		t.Fatal("bad input replaced the last report")
	}
}
