package httpapi

import (
	"os"
	"path/filepath"
	"testing"
)

func TestPumpHistoryReplayAndPersistence(t *testing.T) {
	dir := t.TempDir()
	a := dosingActivity{runsPath: filepath.Join(dir, "pump-history.json")}
	send := func(wire string) {
		s := signedOutletMessage("key", "pump-run-v1", "nonce|"+wire)
		a.recordPumpRun("key", "nonce", s[len("nonce|"):])
	}
	a.recordPumpRun("key", "nonce", "1,0,1,1|invalid")
	if len(a.runs) != 0 {
		t.Fatal("accepted invalid signature")
	}
	send("2,1796120000,1,1")
	send("2,1796120000,3,1")
	send("2,1796120000,1,1")
	send("1,0,4,1")
	if len(a.runs) != 2 || a.runs[0].LocalTime != "" || a.runs[1].Confirmed != 3 || a.runs[1].ML != 1 || a.runs[1].LocalTime == "" {
		t.Fatal(a.runs)
	}
	q := NewWiFiOutlets("key")
	if err := q.OpenActivity(dir, nil); err != nil || len(q.activity.runs) != 2 {
		t.Fatal("reload", err)
	}
	if _, err := os.Stat(a.runsPath); err != nil {
		t.Fatal(err)
	}
}
