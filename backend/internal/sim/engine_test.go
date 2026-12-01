package sim

import (
	"fmt"
	"os"
	"regexp"
	"strings"
	"sync"
	"testing"
	"time"
)

var epoch = time.Date(2026, 11, 19, 12, 0, 0, 0, time.UTC)

func accepted(t *testing.T, e *Engine, c Command, at time.Time) Receipt {
	t.Helper()
	receipt, err := e.Command(c, at)
	if err != nil {
		t.Fatal(err)
	}
	return receipt
}
func ready(t *testing.T, e *Engine) {
	accepted(t, e, Command{"connect-0001", "connect", 0}, epoch)
	e.Tick(epoch.Add(120 * time.Millisecond))
	if e.View(epoch.Add(120*time.Millisecond)).Link.State != "ready" {
		t.Fatal("expected acknowledged connection")
	}
}
func TestConfirmedMapAndAcknowledgments(t *testing.T) {
	// Parse C++ map as a second source: changing firmware must force explicit API review.
	bytes, err := os.ReadFile("../../../firmware/shared/include/outlet_map.h")
	if err != nil {
		t.Fatal(err)
	}
	mapText := regexp.MustCompile(`\s+`).ReplaceAllString(string(bytes), "")
	if !strings.Contains(mapText, "{{11,0},{8,1},{10,0},{9,0}}") {
		t.Fatal("C++ confirmed map changed")
	}
	for i, pin := range []int{11, 8, 10, 9} {
		e := New(epoch)
		ready(t, e)
		at := epoch.Add(200 * time.Millisecond)
		accepted(t, e, Command{"run-00001", "test", i + 1}, at)
		s := e.View(at)
		o := s.Outlets[i]
		if o.OnLevel != []string{"LOW", "HIGH", "LOW", "LOW"}[i] || o.Pin != pin || !o.Requested || !o.ControllerCommanded || *o.Acknowledged {
			t.Fatal("request and ACK were conflated")
		}
		s = e.View(at.Add(120 * time.Millisecond))
		if !*s.Outlets[i].Acknowledged {
			t.Fatal("ACK missing")
		}
		for elapsed := 320; elapsed < 3200; elapsed += 100 {
			e.Tick(epoch.Add(time.Duration(elapsed) * time.Millisecond))
		}
		if !e.View(epoch.Add(3199 * time.Millisecond)).Outlets[i].ControllerCommanded {
			t.Fatal("stopped early")
		}
		s = e.View(epoch.Add(3200 * time.Millisecond))
		if s.Link.State != "disconnected" || s.Outlets[i].ControllerCommanded {
			t.Fatal("run did not expire")
		}
		if s.Dosing.Enabled || s.HardwareConnected || o.PhysicalState != "unverified" {
			t.Fatal("simulation boundary violated")
		}
	}
}
func TestLostRepliesLinkLossAndReset(t *testing.T) {
	for _, scenario := range []string{"lost_ack", "link_loss"} {
		e := New(epoch)
		ready(t, e)
		at := epoch.Add(200 * time.Millisecond)
		accepted(t, e, Command{"run-00001", "on", 3}, at)
		e.Tick(at.Add(120 * time.Millisecond))
		if err := e.Scenario(scenario, at.Add(200*time.Millisecond)); err != nil {
			t.Fatal(err)
		}
		e.Tick(at.Add(620 * time.Millisecond))
		e.Tick(at.Add(1120 * time.Millisecond))
		s := e.View(at.Add(1120 * time.Millisecond))
		if s.Link.State != "fault" || s.Link.AckKnown || s.Outlets[2].Requested {
			t.Fatal("missing ACK did not cancel intent")
		}
		if scenario == "link_loss" && !s.Outlets[2].ControllerCommanded {
			t.Fatal("lost STOP should await Uno lease")
		}
		s = e.View(at.Add(1500 * time.Millisecond))
		if s.Outlets[2].ControllerCommanded {
			t.Fatal("independent watchdog failed")
		}
		_ = e.Scenario("normal", at.Add(1600*time.Millisecond))
		if e.View(at.Add(1700*time.Millisecond)).Link.State != "fault" {
			t.Fatal("scenario recovery restored authorization")
		}
	}
	e := New(epoch)
	ready(t, e)
	accepted(t, e, Command{"run-00001", "on", 2}, epoch.Add(200*time.Millisecond))
	_ = e.Scenario("controller_reset", epoch.Add(300*time.Millisecond))
	s := e.View(epoch.Add(300 * time.Millisecond))
	if s.Link.State != "fault" || s.Outlets[1].ControllerCommanded {
		t.Fatal("reset restored an output")
	}
}
func TestIdempotencyAndBounds(t *testing.T) {
	e := New(epoch)
	ready(t, e)
	at := epoch.Add(200 * time.Millisecond)
	c := Command{"run-00001", "on", 1}
	r := accepted(t, e, c, at)
	if accepted(t, e, c, at.Add(100*time.Millisecond)) != r {
		t.Fatal("duplicate receipt changed")
	}
	if _, err := e.Command(Command{c.RequestID, "on", 2}, at); err == nil || err.Status != 409 {
		t.Fatal("conflicting ID accepted")
	}
	if _, err := e.Command(Command{"another-01", "on", 2}, at); err == nil {
		t.Fatal("second outlet accepted")
	}
	for elapsed := 300; elapsed < 30200; elapsed += 100 {
		e.Tick(epoch.Add(time.Duration(elapsed) * time.Millisecond))
	}
	if e.View(epoch.Add(30200 * time.Millisecond)).Outlets[0].ControllerCommanded {
		t.Fatal("30-second limit failed")
	}
	e.Reset(epoch.Add(31000 * time.Millisecond))
	accepted(t, e, c, epoch.Add(32000*time.Millisecond))
	if e.View(epoch.Add(32000*time.Millisecond)).Link.State != "disconnected" {
		t.Fatal("duplicate after reset replayed ON")
	}
	for _, bad := range []Command{{"id-too", "test", 1}, {"invalid-01", "dose", 1}, {"invalid-02", "on", 5}, {"invalid-03", "stop", 1}} {
		if _, err := e.Command(bad, epoch.Add(33000*time.Millisecond)); err == nil {
			t.Fatal("invalid command accepted")
		}
	}
}
func TestSensorsAndBoundedHistory(t *testing.T) {
	e := New(epoch)
	_ = e.Scenario("sensor_missing", epoch)
	if r := e.View(epoch).Readings[0]; r.Value != nil || r.AgeMs != nil || r.Quality != "missing" {
		t.Fatal("failed sensor reused value")
	}
	_ = e.Scenario("normal", epoch.Add(time.Second))
	_ = e.Scenario("sensor_stale", epoch.Add(2*time.Second))
	s := e.View(epoch.Add(3 * time.Second))
	for _, r := range s.Readings {
		if r.Quality != "stale" || *r.AgeMs < 15000 {
			t.Fatal("stale sample marked fresh")
		}
	}
	_ = e.Scenario("normal", epoch.Add(4*time.Second))
	if e.View(epoch.Add(4 * time.Second)).Readings[0].Quality != "valid" {
		t.Fatal("sensor did not recover")
	}
	for i := 0; i < 150; i++ {
		_ = e.Scenario("normal", epoch.Add(time.Duration(i+5)*time.Second))
	}
	s = e.View(epoch.Add(160 * time.Second))
	if len(s.History) > 60 || len(s.Events) > 100 {
		t.Fatal("unbounded history")
	}
	// Concurrent requests/ticks are exercised by go test -race on a supported host.
	var wg sync.WaitGroup
	for i := 0; i < 20; i++ {
		wg.Add(1)
		go func(i int) {
			defer wg.Done()
			e.View(epoch.Add(170 * time.Second))
			e.Command(Command{fmt.Sprintf("stop-%08d", i), "stop", 0}, epoch.Add(170*time.Second))
		}(i)
	}
	wg.Wait()
}

// Snapshot ownership and bounded deduplication remain correct under long sessions.
func TestSnapshotIsolationAndReceiptCapacity(t *testing.T) {
	e := New(epoch)
	first := e.View(epoch)
	want := *first.Readings[0].Value
	*first.Readings[0].Value = 99
	*first.History[0].PH = 99
	if *e.View(epoch).Readings[0].Value != want || *e.View(epoch).History[0].PH == 99 {
		t.Fatal("snapshot aliases engine memory")
	}
	for i := 0; i < maxReceipts; i++ {
		accepted(t, e, Command{fmt.Sprintf("stop-%08d", i), "stop", 0}, epoch)
	}
	if _, err := e.Command(Command{"connect-full", "connect", 0}, epoch); err == nil || err.Code != "session_full" {
		t.Fatal("dedupe cache silently evicted old IDs")
	}
	accepted(t, e, Command{"stop-over-capacity", "stop", 0}, epoch)
	if len(e.receipts) != maxReceipts {
		t.Fatal("receipt capacity exceeded")
	}
}

// Exercise climate demand against the same delayed-ACK and single-run model as
// manual outlet commands. Time is injected so the pending reply is observable.
func TestClimateOutletLink(t *testing.T) {
	for _, first := range []int{1, 4} {
		e := New(epoch)
		ready(t, e)
		at := epoch.Add(200 * time.Millisecond)
		if err := e.Scenario("climate_both", at); err != nil {
			t.Fatal(err)
		}
		accepted(t, e, Command{"climate-test", "climate_test", first}, at)
		s := e.View(at)
		o := s.Outlets[first-1]
		if !s.Climate.Heater || !s.Climate.Fan || !o.Requested || o.Acknowledged == nil || *o.Acknowledged {
			t.Fatal("demand, selected request and pending ACK must be distinct")
		}
		other := 5 - first
		if _, err := e.Command(Command{"competing-run", "climate_test", other}, at); err == nil || err.Code != "not_ready" {
			t.Fatal("overlapping run accepted")
		}
		at = at.Add(ackDelay)
		s = e.View(at)
		if o := s.Outlets[first-1]; o.Acknowledged == nil || !*o.Acknowledged || s.Outlets[other-1].ControllerCommanded {
			t.Fatal("only selected outlet should be acknowledged ON")
		}
		if err := e.Scenario("climate_stale_water", at); err != nil {
			t.Fatal(err)
		}
		s = e.View(at)
		if s.Climate.Heater || !s.Climate.Fan || s.Outlets[0].ControllerCommanded || s.Outlets[3].ControllerCommanded != (first == 4) {
			t.Fatal("stale water must withdraw heater authorization alone")
		}
		if first == 1 {
			accepted(t, e, Command{"reconnect-1", "connect", 0}, at)
			at = at.Add(ackDelay)
			if _, err := e.Command(Command{"reject-stale", "climate_test", 1}, at); err == nil || err.Code != "no_demand" {
				t.Fatal("stale heater request accepted")
			}
			accepted(t, e, Command{"fan-run-1", "climate_test", 4}, at)
		}
		accepted(t, e, Command{"restart-uno", "restart_uno", 0}, at)
		s = e.View(at.Add(time.Second))
		if s.Link.State != "fault" || !s.Climate.Fan || s.Dosing.Enabled || s.HardwareConnected {
			t.Fatal("restart must preserve demand and fault link")
		}
		for _, outlet := range s.Outlets {
			if outlet.Requested || outlet.Acknowledged != nil || outlet.ControllerCommanded {
				t.Fatal("restart retained an outlet command or ACK")
			}
		}
		accepted(t, e, Command{"reconnect-2", "connect", 0}, at.Add(time.Second))
		s = e.View(at.Add(time.Second + ackDelay))
		if !s.Climate.Fan || s.Outlets[3].Requested || s.Outlets[3].Acknowledged == nil || *s.Outlets[3].Acknowledged {
			t.Fatal("reconnecting must acknowledge OFF without replay")
		}
	}
}

func TestConcurrentClimateAcknowledgment(t *testing.T) {
	e := New(epoch)
	ready(t, e)
	start := epoch.Add(200 * time.Millisecond)
	if err := e.Scenario("climate_both", start); err != nil {
		t.Fatal(err)
	}
	accepted(t, e, Command{"joint-climate", "climate_test", 0}, start)
	check := func(s Snapshot, heat, fan, heatAck, fanAck bool) {
		t.Helper()
		h, f := s.Outlets[0], s.Outlets[3]
		if h.ControllerCommanded != heat || f.ControllerCommanded != fan ||
			h.Acknowledged == nil || f.Acknowledged == nil ||
			*h.Acknowledged != heatAck || *f.Acknowledged != fanAck {
			t.Fatalf("command or ACK mismatch: heater=%+v fan=%+v", h, f)
		}
	}
	check(e.View(start), true, true, false, false)
	at := start.Add(ackDelay)
	check(e.View(at), true, true, true, true)
	if err := e.Scenario("climate_stale_water", at); err != nil {
		t.Fatal(err)
	}
	check(e.View(at), false, true, true, true)
	at = at.Add(ackDelay)
	after := e.View(at)
	check(after, false, true, false, true)
	if after.Outlets[3].RemainingMs != 30000-2*ackDelay.Milliseconds() {
		t.Fatal("fan deadline was renewed")
	}
	if err := e.Scenario("climate_both", at); err != nil {
		t.Fatal(err)
	}
	check(e.View(at), false, true, false, true)
	accepted(t, e, Command{"restart-joint", "restart_uno", 0}, at)
	reset := e.View(at)
	if !reset.Climate.Heater || !reset.Climate.Fan || reset.Link.State != "fault" ||
		reset.Outlets[0].Acknowledged != nil || reset.Outlets[3].Acknowledged != nil ||
		reset.Outlets[0].ControllerCommanded || reset.Outlets[3].ControllerCommanded || reset.Dosing.Enabled {
		t.Fatal("restart must clear output and ACK while keeping demand")
	}
	accepted(t, e, Command{"recover-joint", "connect", 0}, at)
	check(e.View(at.Add(ackDelay)), false, false, false, false)
}
