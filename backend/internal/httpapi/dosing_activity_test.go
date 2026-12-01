package httpapi

import (
	"strings"
	"testing"
	"time"
)

func TestDosingActivityTransitions(t *testing.T) {
	dir := t.TempDir()
	now := time.Now()
	ec, ph := 300.1, 6.1
	telemetry := &Telemetry{received: now, report: &DeviceReport{Source: "esp32", Readings: map[string]*float64{"ec": &ec, "ph": &ph}}}
	broker := NewWiFiOutlets("test")
	if err := broker.OpenActivity(dir, telemetry); err != nil {
		t.Fatal(err)
	}
	a := broker.activity
	a.observe('p', now, "")
	a.observe('s', now, "")
	a.observe('A', now, "")
	a.observe('0', now, "")
	a.observe('g', now, "")
	if len(a.events) != 2 || !a.events[0].Initial || a.events[1].Initial || !a.events[1].Armed || *a.events[1].EC != ec || *a.events[1].PH != ph {
		t.Fatalf("unexpected events %+v", a.events)
	}
	later := now.Add(time.Minute)
	poll := "0123456789abcdef0123456789abcdef|0000000000000000|!"
	header := strings.TrimPrefix(signedOutletMessage("test", "dose-stop-v1", poll+"|partial-pair"), poll+"|")
	reason := verifiedDoseStop("test", poll, header)
	if reason != doseStopLabels["partial-pair"] || verifiedDoseStop("test", poll+"x", header) != "" || verifiedDoseStop("test", poll, "") != "" {
		t.Fatal("stop reason authentication")
	}
	a.observe('!', later, reason)
	if len(a.events) != 3 || a.events[2].Armed || !a.events[2].Review || a.events[2].EC != nil || a.events[2].PH != nil {
		t.Fatal(a.events)
	}
	if err := broker.OpenActivity(dir, telemetry); err != nil {
		t.Fatal(err)
	}
	broker.activity.observe('r', later, "")
	if len(broker.activity.events) != 3 || broker.activity.events[2].Reason != reason {
		t.Fatal("restart duplicated transition")
	}
	telemetry.received = later
	telemetry.report.Source = "fixture"
	broker.activity.observe('0', later, "")
	if broker.activity.events[3].ReadingsAt != nil {
		t.Fatal("fixture reading included")
	}
}
