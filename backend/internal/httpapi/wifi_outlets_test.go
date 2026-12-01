package httpapi

import (
	"encoding/json"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"
)

const wifiTestKey = "test-only-random-key-example-0123456789"

type wifiOutletFixture struct {
	t      *testing.T
	broker *WiFiOutlets
	now    time.Time
	nonce  uint64
}

func (f *wifiOutletFixture) admin(method, origin, payload string) *httptest.ResponseRecorder {
	r := httptest.NewRequest(method, "http://127.0.0.1:8080"+wifiOutletAdmin, strings.NewReader(payload))
	r.Header.Set("Origin", origin)
	r.Header.Set("Content-Type", "application/json")
	r.Header.Set("X-Farm-Local", "outlet-test")
	w := httptest.NewRecorder()
	Handler{Outlets: f.broker, Now: func() time.Time { return f.now }}.ServeHTTP(w, r)
	return w
}

func (f *wifiOutletFixture) post(payload string, want int) {
	f.t.Helper()
	w := f.admin(http.MethodPost, "http://127.0.0.1:8080", payload)
	if w.Code != want {
		f.t.Fatalf("%s: got %d (%s), want %d", payload, w.Code, w.Body.String(), want)
	}
}

func (f *wifiOutletFixture) poll(key, id, state string, want int) string {
	f.t.Helper()
	f.nonce++
	nonce := fmt.Sprintf("%032x", f.nonce)
	req := httptest.NewRequest(http.MethodPost, WifiOutletDevice,
		strings.NewReader(signedOutletMessage(key, "poll", nonce+"|"+id+"|"+state)))
	w := httptest.NewRecorder()
	f.broker.Poll(w, req, f.now)
	if w.Code != want {
		f.t.Fatalf("poll %s: got %d (%s), want %d", state, w.Code, w.Body.String(), want)
	}
	if want != 200 {
		return ""
	}
	parts := strings.Split(w.Body.String(), "|")
	if len(parts) != 4 || parts[0] != nonce || w.Body.Len() != 116 || w.Header().Get("Content-Length") != "116" ||
		w.Body.String() != signedOutletMessage(key, "grant", strings.Join(parts[:3], "|")) {
		f.t.Fatalf("malformed or unauthenticated grant: %s", w.Body.String())
	}
	wantClock := ""
	if automationReport(state[0]) {
		wantClock = signedOutletClock(f.broker.key, nonce, f.now)
	}
	if got := w.Header().Get("X-Farm-Clock"); got != wantClock {
		f.t.Fatal("unexpected clock header for the device capability")
	}
	return parts[1] + "|" + parts[2]
}

func TestOutletClockMountainTimeAndNonce(t *testing.T) {
	const nonce = "00000000000000000000000000000001"
	for _, tc := range []struct{ utc, wall string }{
		{"2026-03-08T08:59:59Z", "2026-03-08T01:59:59Z"},
		{"2026-03-08T09:00:00Z", "2026-03-08T03:00:00Z"},
		{"2026-11-01T08:00:00Z", "2026-11-01T01:00:00Z"},
		{"2026-11-30T02:00:00Z", "2026-11-29T19:00:00Z"},
	} {
		now, _ := time.Parse(time.RFC3339, tc.utc)
		wall, _ := time.Parse(time.RFC3339, tc.wall)
		payload := fmt.Sprintf("%s|%010d", nonce, wall.Unix())
		got := signedOutletClock(wifiTestKey, nonce, now)
		if got != signedOutletMessage(wifiTestKey, "clock", payload) ||
			got == signedOutletClock(wifiTestKey, noOutletJob, now) ||
			got == signedOutletMessage(wifiTestKey, "grant", payload) {
			t.Fatalf("unexpected signed wall time at %s", tc.utc)
		}
	}
}

func (f *wifiOutletFixture) expectReceipt(status string, ack bool) {
	f.t.Helper()
	w := f.admin(http.MethodGet, "", "")
	var view struct {
		Job *wifiOutletReceipt `json:"job"`
	}
	if w.Code != 200 || json.Unmarshal(w.Body.Bytes(), &view) != nil || view.Job == nil ||
		view.Job.Status != status || view.Job.Acknowledged != ack {
		f.t.Fatalf("wanted %s (ack=%t), got %s", status, ack, w.Body.String())
	}
}

func newWifiOutletFixture(t *testing.T) wifiOutletFixture {
	return wifiOutletFixture{t: t, broker: NewWiFiOutlets(wifiTestKey), now: time.Unix(100, 0)}
}

func TestRemoteDosingArmRequiresFreshReadyReportAndDispatchesOnce(t *testing.T) {
	f := newWifiOutletFixture(t)
	const command = `{"automation":"arm-dosing","circulationConfirmed":true}`
	f.post(`{"automation":"arm-dosing"}`, 400)
	f.poll(wifiTestKey, noOutletJob, "E", 200) // older firmware, grow light commanded
	f.post(command, 409)
	f.poll(wifiTestKey, noOutletJob, "T", 200) // grow light commanded, ready for dosing
	f.post(command, 200)
	if got := f.poll(wifiTestKey, noOutletJob, "E", 200); got != noOutletJob+"|0" {
		t.Fatalf("sent arm after the controller reported unready: %s", got)
	}
	f.expectReceipt("interrupted", false)
	f.poll(wifiTestKey, noOutletJob, "T", 200)
	f.post(command, 200)
	id, action, _ := strings.Cut(f.poll(wifiTestKey, noOutletJob, "T", 200), "|")
	if id == noOutletJob || action != "7" {
		t.Fatalf("missing one-shot arm: %s|%s", id, action)
	}
	if got := f.poll(wifiTestKey, noOutletJob, "T", 200); got != noOutletJob+"|0" {
		t.Fatalf("replayed arm: %s", got)
	}
	f.poll(wifiTestKey, id, "4", 200)
	f.expectReceipt("finished", true)
	f.post(command, 409)
}

func TestDosingWaitingForECLeavesRemotePauseAvailable(t *testing.T) {
	f := newWifiOutletFixture(t)
	for mask, state := range []byte("gh  jk  lm  no") {
		if mask&2 != 0 {
			continue
		}
		f.poll(wifiTestKey, noOutletJob, string(state), 200)
		w := f.admin(http.MethodGet, "", "")
		var view struct {
			Online             bool
			AutomationMode     string
			CommandedMask      int
			DosingArmed        bool
			DosingReady        bool
			DosingReview       bool
			DosingWaitingForEC bool
		}
		if w.Code != 200 || json.Unmarshal(w.Body.Bytes(), &view) != nil ||
			!view.Online || view.AutomationMode != "running" || view.CommandedMask != mask ||
			!view.DosingArmed || !view.DosingWaitingForEC || view.DosingReady || view.DosingReview {
			t.Fatalf("unexpected EC wait report for mask %d: %s", mask, w.Body.String())
		}
	}
	f.post(`{"automation":"arm-dosing","circulationConfirmed":true}`, 409)
	f.post(`{"automation":"pause"}`, 200)
	id, action, _ := strings.Cut(f.poll(wifiTestKey, noOutletJob, "o", 200), "|")
	if id == noOutletJob || action != "6" {
		t.Fatalf("missing pause grant: %s|%s", id, action)
	}
	f.poll(wifiTestKey, id, "s", 200)
	f.expectReceipt("finished", true)
}

func TestWifiAutomationEnablePauseAndStatus(t *testing.T) {
	f := newWifiOutletFixture(t)
	f.post(`{"automation":"enable"}`, 409)
	f.poll(wifiTestKey, noOutletJob, "c", 200)
	f.post(`{"automation":"enable"}`, 409)
	f.poll(wifiTestKey, noOutletJob, "s", 200)
	f.post(`{"outlet":1}`, 409)
	f.post(`{"automation":"enable","outlet":1}`, 400)
	f.post(`{"automation":"enable"}`, 200)
	id, action, _ := strings.Cut(f.poll(wifiTestKey, noOutletJob, "s", 200), "|")
	if id == noOutletJob || action != "5" {
		t.Fatalf("unexpected automation grant %s|%s", id, action)
	}
	if got := f.poll(wifiTestKey, noOutletJob, "s", 200); got != noOutletJob+"|0" {
		t.Fatalf("enable replayed: %s", got)
	}
	f.poll(wifiTestKey, id, "B", 200)
	f.expectReceipt("finished", true)
	view := f.admin(http.MethodGet, "", "").Body.String()
	if !strings.Contains(view, `"automationMode":"running"`) || !strings.Contains(view, `"commandedMask":1`) {
		t.Fatal(view)
	}
	f.poll(wifiTestKey, id, "C", 401) // outlet 2 cannot be reported as active
	f.post(`{"automation":"pause"}`, 200)
	stop := f.poll(wifiTestKey, id, "B", 200)
	pauseID, action, _ := strings.Cut(stop, "|")
	if pauseID == noOutletJob || action != "6" || f.poll(wifiTestKey, id, "B", 200) != stop {
		t.Fatalf("pause was not retried: %s", stop)
	}
	f.poll(wifiTestKey, pauseID, "s", 200)
	f.expectReceipt("finished", true)
	f.now = f.now.Add(deviceFreshFor)
	view = f.admin(http.MethodGet, "", "").Body.String()
	if !strings.Contains(view, `"automationMode":"offline"`) || strings.Contains(view, `"commandedMask"`) {
		t.Fatal(view)
	}
}

func TestWiFiOutletAuthorizationAndPulse(t *testing.T) {
	f := newWifiOutletFixture(t)
	f.post(`{"outlet":3}`, 409)
	f.poll("bad", noOutletJob, "i", 401)
	f.post(`{"outlet":3}`, 409)
	if got := f.poll(wifiTestKey, noOutletJob, "i", 200); got != noOutletJob+"|0" {
		t.Fatal(got)
	}
	if got := f.admin(http.MethodPost, "https://outside.example", `{"outlet":3}`).Code; got != 403 {
		t.Fatal(got)
	}
	f.post(`{"outlet":2}`, 400)
	f.post(`{"outlet":3,"duration":99}`, 400)
	f.post(`{"outlet":3}`, 200)
	f.expectReceipt("queued", false)
	f.post(`{"outlet":4}`, 409)
	start := f.poll(wifiTestKey, noOutletJob, "i", 200)
	id, action, ok := strings.Cut(start, "|")
	if !ok || id == noOutletJob || action != "3" {
		t.Fatal(start)
	}
	f.expectReceipt("sent", false)
	if got := f.poll(wifiTestKey, id, "w", 200); got != id+"|k" {
		t.Fatal(got)
	}
	if got := f.poll(wifiTestKey, id, "a", 200); got != id+"|k" {
		t.Fatal(got)
	}
	f.expectReceipt("acknowledged", true)
	if got := f.poll(wifiTestKey, id, "d", 200); got != noOutletJob+"|0" {
		t.Fatal(got)
	}
	f.expectReceipt("finished", true)
}

func TestWiFiOutletNoReplayAndCancellation(t *testing.T) {
	f := newWifiOutletFixture(t)
	f.poll(wifiTestKey, noOutletJob, "i", 200)
	f.post(`{"outlet":1}`, 200)
	id, _, _ := strings.Cut(f.poll(wifiTestKey, noOutletJob, "i", 200), "|")
	// Simulate losing the start reply or rebooting before it can be applied.
	if got := f.poll(wifiTestKey, noOutletJob, "i", 200); got != noOutletJob+"|0" {
		t.Fatal(got)
	}
	f.expectReceipt("sent", false)
	f.now = f.now.Add(runExpiry)
	f.expectReceipt("interrupted", false)
	f.post(`{"outlet":4}`, 409) // device freshness expired as well
	f.poll(wifiTestKey, noOutletJob, "i", 200)
	f.post(`{"outlet":4}`, 200)
	replacement, _, _ := strings.Cut(f.poll(wifiTestKey, noOutletJob, "i", 200), "|")
	if replacement == id {
		t.Fatal("fresh request reused job ID")
	}
	f.poll(wifiTestKey, replacement, "a", 200)
	f.post(`{"outlet":0}`, 200)
	if got := f.poll(wifiTestKey, replacement, "a", 200); got != noOutletJob+"|0" {
		t.Fatal(got)
	}
	f.expectReceipt("cancelled", true)
	f.post(`{"outlet":1}`, 409)
}

func TestWiFiOutletExpiredAndDisabled(t *testing.T) {
	f := newWifiOutletFixture(t)
	f.poll(wifiTestKey, noOutletJob, "i", 200)
	f.post(`{"outlet":4}`, 200)
	f.now = f.now.Add(queueExpiry)
	if got := f.poll(wifiTestKey, noOutletJob, "i", 200); got != noOutletJob+"|0" {
		t.Fatal(got)
	}
	f.expectReceipt("expired", false)
	f.broker = nil
	if got := f.admin(http.MethodGet, "", "").Code; got != 404 {
		t.Fatal(got)
	}
}
