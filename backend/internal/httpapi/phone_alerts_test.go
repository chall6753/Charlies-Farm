package httpapi

import (
	"context"
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func TestPhoneAlertTransitions(t *testing.T) {
	a := phoneAlerts{path: filepath.Join(t.TempDir(), "state.json")}
	now := time.Now()
	check := func(state byte, reason, ec string) { a.observe(state, reason, ec, now) }
	check('0', "", "v")
	check('s', doseStopLabels["dashboard-pause"], "")
	check('0', "", "")
	check('s', doseStopLabels["manual-stop"], "")
	check('0', "", "")
	if len(a.state.Pending) != 0 {
		t.Fatal("intentional pause alerted")
	}
	check('p', "", "")
	check('A', "Pump failure", "f")
	check('A', "Pump failure", "f")
	check('c', "", "")
	check('0', "", "v")
	check('0', "", "v")
	if len(a.state.Pending) != 4 {
		t.Fatal(a.state.Pending)
	}
	for i, s := range []string{"disarmed unexpectedly", "after the sensor reset", "armed again", "valid EC reading"} {
		if !strings.Contains(a.state.Pending[i], s) {
			t.Fatal(a.state.Pending)
		}
	}
	var restored alertState
	b, err := os.ReadFile(a.path)
	if err != nil || json.Unmarshal(b, &restored) != nil || len(restored.Pending) != 4 {
		t.Fatal("queue not persisted")
	}
	a.send = func(context.Context, string) error { return errors.New("offline") }
	if a.deliver(context.Background()) == nil || len(a.state.Pending) != 4 {
		t.Fatal("lost undelivered alert")
	}
	a.send = func(context.Context, string) error { return nil }
	if a.deliver(context.Background()) != nil || len(a.state.Pending) != 3 {
		t.Fatal("did not acknowledge")
	}
}
func TestSignedECHealth(t *testing.T) {
	signed := signedOutletMessage("key", "ec-health-v1", "nonce|f")
	h := strings.TrimPrefix(signed, "nonce|")
	if verifiedECHealth("key", "nonce", h) != "f" || verifiedECHealth("key", "other", h) != "" || verifiedECHealth("key", "nonce", "f") != "" {
		t.Fatal("EC report authentication")
	}
}
