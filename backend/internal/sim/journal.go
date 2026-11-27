package sim

import "time"

const (
	nutrientA = iota
	nutrientB
	phPump
	pumpCount
)

// The journal belongs to one Go simulation session. Controller restarts keep it;
// resetting the whole simulation starts a new experiment with example limits.
type PumpAllowance struct {
	Name        string          `json:"name"`
	Address     int             `json:"address"`
	Limit       int             `json:"limitMl"`
	Reserved    int             `json:"reservedMl"`
	Calibration PumpCalibration `json:"calibration"`
}
type PumpCalibration struct {
	InputML float64   `json:"inputMl"`
	TenML   []float64 `json:"tenMlResults"`
	OneML   float64   `json:"oneMlResult,omitempty"`
}
type DosePortion struct {
	Pump        int  `json:"pump"` // index in Pumps
	Confirmed   bool `json:"confirmed"`
	StartFailed bool `json:"startFailed"`
}
type DoseEntry struct {
	At       time.Time     `json:"at"`
	Portions []DosePortion `json:"portions"` // exactly 1 mL reserved per portion
	Reviewed bool          `json:"reviewed"`
}
type DoseJournal struct {
	Pumps               [pumpCount]PumpAllowance `json:"pumps"`
	History             []DoseEntry              `json:"history"`
	Phase               string                   `json:"phase"`
	MixSecondsRemaining int                      `json:"mixSecondsRemaining"`
	MixUntil            time.Time                `json:"-"`
}

func newJournal() DoseJournal {
	// Accepted plain-water bench results from the wiring guide. Pump 3 is
	// pH Down. The dose journal only exercises nutrient pairs.
	return DoseJournal{Phase: "idle", History: []DoseEntry{}, Pumps: [pumpCount]PumpAllowance{
		nutrientA: {Name: "Nutrient A", Address: 4, Limit: 2, Calibration: PumpCalibration{7.9, []float64{9.6, 9.6}, 1}},
		nutrientB: {Name: "Nutrient B", Address: 3, Limit: 1, Calibration: PumpCalibration{9.0, []float64{10.0}, 0}},
		phPump:    {Name: "Pump 3 · pH Down", Address: phDownPumpAddress, Calibration: PumpCalibration{7.8, []float64{10.4}, 0}},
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
	for i := range j.Pumps {
		j.Pumps[i].Calibration.TenML = append([]float64(nil), j.Pumps[i].Calibration.TenML...)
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
		for i, portion := range last.Portions {
			if !portion.Confirmed && !portion.StartFailed {
				last.Portions[i].Confirmed = true
				break
			}
		}
		for _, portion := range last.Portions {
			if !portion.Confirmed {
				if portion.StartFailed {
					j.Phase = "review"
				}
				return ""
			}
		}
		j.mix(now)
	case "dose_ph":
		return "pH Down is a recommendation only. pH dosing is disabled."
	case "dose_pair", "dose_pair_fail":
		if j.Phase == "review" || j.Phase == "dispensing" {
			return "Resolve the previous simulated dose first."
		}
		if now.Before(j.MixUntil) {
			return "Wait five minutes for mixing and a fresh sample."
		}
		preview := dosingPreview(e.readings, now, e.scenario != "dosing_unknown_units")
		if !preview.Nutrients {
			return "A fresh nutrient recommendation is required."
		}
		for _, r := range e.readings {
			if (r.ID == "ec" || r.ID == "water") && (r.SampledAt == nil || r.SampledAt.Before(j.MixUntil)) {
				return "Wait five minutes for mixing and a fresh sample."
			}
		}
		pumps := [...]int{nutrientA, nutrientB}
		// Validate the entire plan before reserving either nutrient.
		for _, i := range pumps {
			if j.Pumps[i].Reserved >= j.Pumps[i].Limit {
				return j.Pumps[i].Name + " has reached its simulated limit."
			}
		}
		// Both starts share this timestamp. A simulated B start failure keeps
		// both reservations and lets A's delivery be recorded before review.
		entry := DoseEntry{At: now}
		for _, i := range pumps {
			j.Pumps[i].Reserved++
			entry.Portions = append(entry.Portions, DosePortion{Pump: i, StartFailed: i == nutrientB && action == "dose_pair_fail"})
		}
		j.History = append(j.History, entry)
		j.Phase = "dispensing"
	}
	return ""
}
