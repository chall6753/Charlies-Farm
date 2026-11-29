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
	return parts[1] + "|" + parts[2]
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
