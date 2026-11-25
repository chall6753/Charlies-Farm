package sim

import "time"

// The journal belongs to one Go simulation session. Controller restarts keep it;
// resetting the whole simulation starts a new experiment with example limits.
type PumpAllowance struct {
	Name     string `json:"name"`
	Limit    int    `json:"limitMl"`
	Reserved int    `json:"reservedMl"`
}
type DosePortion struct {
	Pump      int  `json:"pump"` // index in Pumps
	Confirmed bool `json:"confirmed"`
}
type DoseEntry struct {
	At       time.Time     `json:"at"`
	Portions []DosePortion `json:"portions"` // exactly 1 mL reserved per portion
	Reviewed bool          `json:"reviewed"`
}
type DoseJournal struct {
	Pumps               [4]PumpAllowance `json:"pumps"`
	History             []DoseEntry      `json:"history"`
	Phase               string           `json:"phase"`
	MixSecondsRemaining int              `json:"mixSecondsRemaining"`
	MixUntil            time.Time        `json:"-"`
}

func newJournal() DoseJournal {
	return DoseJournal{Phase: "idle", History: []DoseEntry{}, Pumps: [4]PumpAllowance{
		{"pH up", 1, 0}, {"pH down", 1, 0}, {"Nutrient A", 2, 0}, {"Nutrient B", 1, 0},
	}}
}
func (j DoseJournal) snapshot(now time.Time) DoseJournal {
	if j.Phase == "mixing" && now.Before(j.MixUntil) {
		j.MixSecondsRemaining = int((j.MixUntil.Sub(now) + time.Second - 1) / time.Second)
	}
	history := make([]DoseEntry, len(j.History))
	copy(history, j.History)
	for i := range history {
		history[i].Portions = append([]DosePortion(nil), history[i].Portions...)
	}
	j.History = history
	return j
}
func (j *DoseJournal) mix(now time.Time) { j.Phase = "mixing"; j.MixUntil = now.Add(5 * time.Minute) }

// Confirmations are manually stepped so a reboot can interrupt either member
// of a pair. Review never changes confirmed volume or releases a reservation.
func (e *Engine) doseAction(action string, now time.Time) string {
	j := &e.journal
	var last *DoseEntry
	if n := len(j.History); n > 0 {
		last = &j.History[n-1]
	}
	switch action {
	case "dose_restart":
		if last == nil {
			return ""
		}
		for _, p := range last.Portions {
			if !p.Confirmed && !last.Reviewed {
				j.Phase = "review"
				return ""
			}
		}
		j.mix(now)
	case "dose_review":
		if j.Phase != "review" {
			return "There is no uncertain dose to review."
		}
		last.Reviewed = true
		j.mix(now)
	case "dose_confirm":
		if j.Phase != "dispensing" {
			return "There is no pending simulated delivery."
		}
		for i := range last.Portions {
			if !last.Portions[i].Confirmed {
				last.Portions[i].Confirmed = true
				if i == len(last.Portions)-1 {
					j.mix(now)
				}
				break
			}
		}
	case "dose_pair", "dose_ph":
		if j.Phase == "review" || j.Phase == "dispensing" {
			return "Resolve the previous simulated dose first."
		}
		preview := dosingPreview(e.readings, now, e.scenario != "dosing_unknown_units")
		pumps := []int{2, 3}
		sensors := []string{"ec", "water"}
		if action == "dose_ph" {
			sensors = []string{"ph"}
			switch preview.Ph {
			case "raise-pH":
				pumps = []int{0}
			case "lower-pH":
				pumps = []int{1}
			default:
				return "A fresh pH correction recommendation is required."
			}
		} else if !preview.Nutrients {
			return "A fresh nutrient recommendation is required."
		}
		for _, r := range e.readings {
			for _, id := range sensors {
				if r.ID == id && (r.SampledAt == nil || r.SampledAt.Before(j.MixUntil)) {
					return "Wait five minutes for mixing and a fresh sample."
				}
			}
		}
		// Validate the entire plan before reserving either nutrient.
		for _, i := range pumps {
			if j.Pumps[i].Reserved >= j.Pumps[i].Limit {
				return j.Pumps[i].Name + " has reached its simulated limit."
			}
		}
		entry := DoseEntry{At: now}
		for _, i := range pumps {
			j.Pumps[i].Reserved++
			entry.Portions = append(entry.Portions, DosePortion{Pump: i})
		}
		j.History = append(j.History, entry)
		j.Phase = "dispensing"
	}
	return ""
}
