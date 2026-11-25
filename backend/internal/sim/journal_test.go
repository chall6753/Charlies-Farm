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
	blocked("test-lock", "dose_ph", later)
	run("test-review", "dose_review", later)
	end := later.Add(5 * time.Minute)
	blocked("test-wait", "dose_ph", end.Add(-time.Millisecond))
	blocked("test-old-sample", "dose_ph", end)
	fresh := end.Add(2 * time.Second)
	blocked("test-budget", "dose_pair", fresh)
	run("test-single", "dose_ph", fresh)
	run("test-finish", "dose_confirm", fresh)
	run("test-reboot2", "dose_restart", fresh.Add(time.Minute))
	s := e.View(fresh.Add(time.Minute))
	j = s.Dosing.Journal
	if s.Dosing.Enabled || j.MixSecondsRemaining != 300 || len(j.History) != 2 || !j.History[0].Reviewed || j.Pumps[2].Reserved != 1 || j.Pumps[3].Reserved != 1 {
		t.Fatal(j)
	}
	e.Reset(fresh.Add(time.Minute))
	if j := e.View(fresh.Add(time.Minute)).Dosing.Journal; len(j.History) != 0 || j.Pumps[3].Reserved != 0 || j.Phase != "idle" {
		t.Fatal(j)
	}
}
