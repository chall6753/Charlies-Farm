package httpapi

import (
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"
)

func TestRulesSaveSyncAndRestart(t *testing.T) {
	dir := t.TempDir()
	q := NewWiFiOutlets(wifiTestKey)
	if err := q.OpenRules(dir); err != nil {
		t.Fatal(err)
	}
	values := defaults()
	values["lightOn"] = 1200
	values["lightOff"] = 360
	submit := func(previous, origin string) int {
		b, _ := json.Marshal(map[string]any{"previous": previous, "values": values})
		r := httptest.NewRequest("POST", "http://localhost/api/v1/wifi-outlets?settings=rules", strings.NewReader(string(b)))
		r.Header.Set("Content-Type", "application/json")
		r.Header.Set("Origin", origin)
		r.Header.Set("X-Farm-Local", "outlet-test")
		w := httptest.NewRecorder()
		q.adminRules(w, r, time.Now())
		return w.Code
	}
	if submit(defaults().wire(), "http://other") != 403 || submit(defaults().wire(), "http://localhost") != 200 || submit(defaults().wire(), "http://localhost") != 409 {
		t.Fatal("origin, save or concurrent edit")
	}
	prev := values.wire()
	values["heatOff"] = values["heatOn"]
	if submit(prev, "http://localhost") != 400 {
		t.Fatal("accepted invalid threshold order")
	}
	q = NewWiFiOutlets(wifiTestKey)
	if err := q.OpenRules(dir); err != nil || q.rules.saved.wire() != prev {
		t.Fatal("saved settings lost", err)
	}
	nonce := strings.Repeat("a", 32)
	r := httptest.NewRequest(http.MethodPost, "/", nil)
	const header = "X-Farm-Rules-V1"
	ack := func(wire string) {
		r.Header.Set(header, strings.TrimPrefix(signedOutletMessage(q.key, "rules-ack-v1", nonce+"|"+wire), nonce+"|"))
	}
	ack(defaults().wire())
	w := httptest.NewRecorder()
	q.syncRules(w, r, strings.Repeat("b", 32), time.Now())
	if w.Header().Get(header) != "" || q.rules.applied != "" {
		t.Fatal("accepted stale signature")
	}
	q.syncRules(w, r, nonce, time.Now())
	if w.Header().Get(header) != signedOutletMessage(q.key, "rules-set-v1", nonce+"|"+prev) {
		t.Fatal("missing signed update")
	}
	ack(prev)
	w = httptest.NewRecorder()
	q.syncRules(w, r, nonce, time.Now())
	if q.rules.applied != prev || w.Header().Get(header) != "" {
		t.Fatal("applied settings not acknowledged")
	}
}
