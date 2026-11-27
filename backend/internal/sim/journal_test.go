package sim

import (
	"testing"
	"time"
)

func TestDoseJournalRestartAndLimits(t *testing.T) {
	e := New(epoch)
	e.Scenario("dosing_low", epoch)
	run := func(id, action string, at time.Time) { accepted(t, e, Command{id, action, 0}, at) }
	blocked := func(id, action string, at time.Time) {
		t.Helper()
		_, err := e.Command(Command{id, action, 0}, at)
		if err == nil || err.Code != "dose_blocked" {
			t.Fatalf("expected blocked %s: %v", action, err)
		}
	}
	run("test-pair", "dose_pair", epoch)
	run("test-confirm", "dose_confirm", epoch)
	run("test-confirm", "dose_confirm", epoch) // replay cannot also confirm B
	run("test-reboot", "dose_restart", epoch)
	j := e.View(epoch).Dosing.Journal
	if j.Phase != "review" || len(j.History) != 1 || !j.History[0].Portions[0].Confirmed || j.History[0].Portions[1].Confirmed {
		t.Fatal(j)
	}
	later := epoch.Add(10 * time.Minute)
	blocked("test-lock", "dose_pair", later)
	run("test-review", "dose_review", later)
	end := later.Add(5 * time.Minute)
	blocked("test-wait", "dose_pair", end.Add(-time.Millisecond))
	blocked("test-old-sample", "dose_pair", end)
	fresh := end.Add(2 * time.Second)
	blocked("test-budget", "dose_pair", fresh)
	blocked("test-ph-disabled", "dose_ph", fresh)
	run("test-reboot2", "dose_restart", fresh.Add(time.Minute))
	s := e.View(fresh.Add(time.Minute))
	j = s.Dosing.Journal
	if s.Dosing.Enabled || j.MixSecondsRemaining != 300 || len(j.History) != 1 || !j.History[0].Reviewed || j.Pumps[nutrientA].Reserved != 1 || j.Pumps[nutrientB].Reserved != 1 || j.Pumps[phPump].Reserved != 0 {
		t.Fatal(j)
	}
	e.Reset(fresh.Add(time.Minute))
	if j := e.View(fresh.Add(time.Minute)).Dosing.Journal; len(j.History) != 0 || j.Pumps[nutrientB].Reserved != 0 || j.Phase != "idle" {
		t.Fatal(j)
	}
}

func TestPhDownPreviewDoesNotReserveDoses(t *testing.T) {
	e := New(epoch)
	for _, tc := range []struct {
		scenario, recommendation, reason string
		address                          int
	}{
		{"dosing_low", "none", "low-pH-attention", 0},
		{"dosing_high_ph", "lower-pH", "threshold-crossed", 0x01},
		{"sensor_stale", "none", "invalid-sensor", 0},
	} {
		e.Scenario(tc.scenario, epoch)
		view := e.View(epoch)
		got := view.Dosing.Preview
		if got.Ph != tc.recommendation || got.PhReason != tc.reason || got.PhPumpAddress != tc.address || view.Dosing.Enabled {
			t.Fatalf("%s preview: %+v", tc.scenario, view.Dosing)
		}
		_, err := e.Command(Command{"ph-" + tc.scenario, "dose_ph", 0}, epoch)
		if err == nil || err.Code != "dose_blocked" {
			t.Fatalf("%s should block pH dosing: %v", tc.scenario, err)
		}
		journal := e.View(epoch).Dosing.Journal
		if len(journal.History) != 0 || journal.Pumps[phPump].Address != 0x01 || journal.Pumps[phPump].Reserved != 0 {
			t.Fatalf("%s journal: %+v", tc.scenario, journal)
		}
	}
}

func TestPairedDoseWaitsForMixingAndFreshSample(t *testing.T) {
	e := New(epoch)
	e.Scenario("dosing_low", epoch)
	e.journal.Pumps[nutrientB].Limit = 2 // Isolate the mixing gate from the example limit.
	accepted(t, e, Command{"start-pair", "dose_pair", 0}, epoch)
	j := e.View(epoch).Dosing.Journal
	want := [2]DosePortion{{Pump: nutrientA}, {Pump: nutrientB}}
	if len(j.History) != 1 || !j.History[0].At.Equal(epoch) || len(j.History[0].Portions) != 2 ||
		j.History[0].Portions[0] != want[0] || j.History[0].Portions[1] != want[1] ||
		j.Pumps[nutrientA].Reserved != 1 || j.Pumps[nutrientB].Reserved != 1 {
		t.Fatal(j)
	}
	accepted(t, e, Command{"confirm-a", "dose_confirm", 0}, epoch)
	finished := epoch.Add(time.Second)
	accepted(t, e, Command{"confirm-b", "dose_confirm", 0}, finished)
	if got := e.View(finished).Dosing.Journal.MixSecondsRemaining; got != 300 {
		t.Fatalf("mixing seconds = %d, want 300", got)
	}
	end := finished.Add(5 * time.Minute)
	for i, at := range []time.Time{end.Add(-time.Millisecond), end} {
		_, err := e.Command(Command{[]string{"before-end", "sample-old"}[i], "dose_pair", 0}, at)
		if err == nil || err.Code != "dose_blocked" || err.Message != "Wait five minutes for mixing and a fresh sample." {
			t.Fatalf("expected mixing or sample gate at %s, got %v", at, err)
		}
	}
	accepted(t, e, Command{"fresh-pair", "dose_pair", 0}, end.Add(2*time.Second))
}

func TestFailedBStartPreservesReservationsAndRequiresReview(t *testing.T) {
	e := New(epoch)
	e.Scenario("dosing_low", epoch)
	accepted(t, e, Command{"fail-pair", "dose_pair_fail", 0}, epoch)
	j := e.View(epoch).Dosing.Journal
	if j.Phase != "dispensing" || j.History[0].Portions[0].StartFailed || !j.History[0].Portions[1].StartFailed {
		t.Fatal(j)
	}
	accepted(t, e, Command{"confirm-a", "dose_confirm", 0}, epoch)
	for _, action := range []string{"dose_pair", "dose_confirm"} {
		_, err := e.Command(Command{"blocked-" + action, action, 0}, epoch)
		if err == nil || err.Code != "dose_blocked" {
			t.Fatalf("expected %s blocked, got %v", action, err)
		}
	}
	j = e.View(epoch).Dosing.Journal
	if j.Phase != "review" || !j.History[0].Portions[0].Confirmed || j.History[0].Portions[1].Confirmed ||
		j.Pumps[nutrientA].Reserved != 1 || j.Pumps[nutrientB].Reserved != 1 {
		t.Fatal(j)
	}
	accepted(t, e, Command{"review-b", "dose_review", 0}, epoch)
	j = e.View(epoch).Dosing.Journal
	if !j.History[0].Reviewed || j.MixSecondsRemaining != 300 {
		t.Fatal(j)
	}
}
